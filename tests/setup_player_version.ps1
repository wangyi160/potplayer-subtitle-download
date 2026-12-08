param([string]$Compiler='g++',[string]$Windres='windres')
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$work=Join-Path $project ('build\setup-version-check-'+[guid]::NewGuid().ToString('N').Substring(0,8))
$setup=Join-Path $project 'release\PotPlayer-Subtitle-Download-Setup-1.1.3.exe'
if(Test-Path $work){throw 'Version test directory already exists; use a clean build directory'}
New-Item -ItemType Directory -Path $work|Out-Null
function Invoke-Native([string]$Exe,[string[]]$Arguments){
    & $Exe @Arguments
    if($LASTEXITCODE -ne 0){throw "Native command failed: $Exe"}
}
Push-Location $project
try {
    $stub=Join-Path $work 'stub.cpp'
    [IO.File]::WriteAllText($stub,"#include <windows.h>`nint WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){return 0;}`n")
    $blankExe=Join-Path $work 'blank.exe';$blankDll=Join-Path $work 'blank.dll'
    Invoke-Native $Compiler @('-std=c++17','-s','-municode','-mwindows',$stub,'-o',$blankExe)
    Invoke-Native $Compiler @('-std=c++17','-s','-shared',$stub,'-o',$blankDll)
    $versions=[ordered]@{legacy='1,6,63891,0';minimum='1,7,0,0';numeric='1,10,1,0';future='2,0,0,0';unknown=$null;fallback=$null;'core-preferred'=$null}
    foreach($name in $versions.Keys){
        $folder=Join-Path $work $name;New-Item -ItemType Directory $folder|Out-Null
        Copy-Item $blankExe (Join-Path $folder 'PotPlayerMini64.exe')
        Copy-Item $blankDll (Join-Path $folder 'PotPlayer64.dll')
        [IO.File]::WriteAllText((Join-Path $folder 'PotPlayerMini64.ini'),"[Settings]`r`n")
        if($versions[$name]){
            $rc=Join-Path $folder 'version.rc';$obj=Join-Path $folder 'version.o'
            $resource="1 VERSIONINFO`nFILEVERSION $($versions[$name])`nPRODUCTVERSION $($versions[$name])`nFILEOS 0x40004L`nFILETYPE 0x2L`nBEGIN`n BLOCK `"VarFileInfo`"`n BEGIN`n VALUE `"Translation`", 0x409, 1200`n END`nEND`n"
            [IO.File]::WriteAllText($rc,$resource)
            Invoke-Native $Windres @($rc,'-O','coff','-o',$obj)
            Invoke-Native $Compiler @('-std=c++17','-s','-shared',$stub,$obj,'-o',(Join-Path $folder 'PotPlayer64.dll'))
        }
    }
    $fallback=Join-Path $work 'fallback\PotPlayerMini64.exe'
    Invoke-Native $Compiler @('-std=c++17','-s','-municode','-mwindows',$stub,(Join-Path $work 'minimum\version.o'),'-o',$fallback)
    Copy-Item $fallback (Join-Path $work 'core-preferred\PotPlayerMini64.exe') -Force
    Copy-Item (Join-Path $work 'legacy\PotPlayer64.dll') (Join-Path $work 'core-preferred\PotPlayer64.dll') -Force
    $probe=Join-Path $work 'setup-player-smoke.exe'
    Invoke-Native $Compiler @('-std=c++17','-O2','-municode','-static-libgcc','-static-libstdc++','tests\setup_player_smoke.cpp','-o',$probe,'-lversion','-lwinhttp','-lbcrypt','-lshell32','-lole32')
    $result=& $probe $work
    if($LASTEXITCODE -ne 0){throw 'Version test failed'}
    $result|Set-Content (Join-Path $work 'version-results.json') -Encoding UTF8
    foreach($name in @('legacy','unknown','core-preferred')){
        $folder=Join-Path $work $name;$root=Join-Path $work ($name+'-addon')
        $p=Start-Process $setup -ArgumentList ('--silent --no-register --player-dir "'+$folder+'" --install-root "'+$root+'"') -WindowStyle Hidden -Wait -PassThru
        if($p.ExitCode -ne 1 -or (Test-Path $root)){throw "Unsupported version wrote installation files: $name"}
    }
    $folder=Join-Path $work 'minimum';$root=Join-Path $work 'minimum-addon'
    $p=Start-Process $setup -ArgumentList ('--silent --no-register --player-dir "'+$folder+'" --install-root "'+$root+'"') -WindowStyle Hidden -Wait -PassThru
    if($p.ExitCode -ne 0){throw 'Exact minimum 1.7 installation failed'}
    Copy-Item (Join-Path $folder 'PotPlayer64.dll') (Join-Path $work 'minimum-original.dll')
    Copy-Item (Join-Path $work 'legacy\PotPlayer64.dll') (Join-Path $folder 'PotPlayer64.dll') -Force
    $p=Start-Process $setup -ArgumentList ('--silent --no-register --uninstall "'+$root+'"') -WindowStyle Hidden -Wait -PassThru
    if($p.ExitCode -ne 0){throw 'Version gate incorrectly prevented uninstall'}
    Copy-Item (Join-Path $work 'minimum-original.dll') (Join-Path $folder 'PotPlayer64.dll') -Force
    $result
    'Installer rejected old/unknown versions without writes; 1.7 installed; uninstall after downgrade passed.'
} finally {Pop-Location}
