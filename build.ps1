param([string]$Compiler='g++',[string]$Windres='windres',[switch]$SkipCompile)
$ErrorActionPreference='Stop'
$projectRoot=$PSScriptRoot
$out=Join-Path $projectRoot 'build\native-addon'
$payload=Join-Path $out 'payload'
$release=Join-Path $projectRoot 'release'
New-Item -ItemType Directory -Force -Path $out,$payload,$release | Out-Null
$compiler=(Get-Command $Compiler -ErrorAction Stop).Source
$windres=(Get-Command $Windres -ErrorAction Stop).Source
$utf8=[Text.UTF8Encoding]::new($false)
function Build-Component([string]$Name,[string[]]$Arguments) {
    $log=Join-Path $out ($Name+'.log')
    $process=New-Object Diagnostics.Process
    $process.StartInfo.FileName=$compiler
    # Build arguments here contain only controlled workspace paths and flags.
    $process.StartInfo.Arguments=($Arguments|ForEach-Object {'"'+$_.Replace('"','\"')+'"'}) -join ' '
    $process.StartInfo.WorkingDirectory=$projectRoot
    $process.StartInfo.UseShellExecute=$false
    $process.StartInfo.CreateNoWindow=$true
    $process.StartInfo.RedirectStandardOutput=$true
    $process.StartInfo.RedirectStandardError=$true
    [void]$process.Start()
    $stdout=$process.StandardOutput.ReadToEndAsync()
    $stderr=$process.StandardError.ReadToEndAsync()
    $process.WaitForExit()
    [IO.File]::WriteAllText($log,$stdout.Result+$stderr.Result,$utf8)
    if($process.ExitCode -ne 0){throw "Native build failed: $log"}
}
Push-Location $projectRoot
try {
    $base=@('-std=c++17','-Os','-s','-static-libgcc','-static-libstdc++','-Ithird_party/ffmpeg')
    $hostSource='native/search_host.cpp'; $hostName='subtitle-tools.exe'
    $panelSource='native/search_panel.cpp'; $panelName='SubtitleToolsPanel.dll'
    $script='SubtitleSearch - SubtitleCat.as'
    $allowed=@($script,$hostName,$panelName,'subtitle-service.json','THIRD-PARTY.txt','whisper64.dll','whisper.bin')
    $vad=Get-Content -LiteralPath (Join-Path $projectRoot 'third_party\vad\manifest.json') -Raw -Encoding UTF8 | ConvertFrom-Json
    foreach($name in @('whisper64.dll','whisper.bin')){
        $source=Join-Path $projectRoot ('third_party\vad\'+$name)
        if((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash.ToLowerInvariant() -ne $vad.files.$name.sha256){throw "VAD component checksum mismatch: $name"}
        Copy-Item -LiteralPath $source -Destination $payload -Force
    }
    if(!$SkipCompile){
        Build-Component 'host' ($base+@('-municode','-mwindows',$hostSource,'-o',(Join-Path $payload $hostName),'-luuid','-lwinhttp','-lbcrypt','-lshell32','-lole32','-lws2_32','-lcrypt32','-lcomctl32','-luser32'))
        Build-Component 'panel' ($base+@('-shared',$panelSource,'-o',(Join-Path $payload $panelName),'-lcomctl32','-lcomdlg32','-luser32','-lgdi32','-lbcrypt','-lshell32','-lole32','-lcrypt32'))
    }
    Copy-Item -LiteralPath (Join-Path $projectRoot "native\$script") -Destination $payload -Force
    Copy-Item -LiteralPath (Join-Path $projectRoot 'native\THIRD-PARTY.txt') -Destination $payload -Force
    Copy-Item -LiteralPath (Join-Path $projectRoot 'native\subtitle-service.json') -Destination $payload -Force
    $files=[ordered]@{}
    foreach($name in $allowed){$files[$name]=(Get-FileHash -LiteralPath (Join-Path $payload $name) -Algorithm SHA256).Hash.ToLowerInvariant()}
    $manifest=[ordered]@{product='PotPlayerSubtitleDownload';version='1.1.3';component='download';files=$files}
    [IO.File]::WriteAllText((Join-Path $payload 'payload-manifest.json'),($manifest|ConvertTo-Json -Depth 6),$utf8)
    $ddf=@('.OPTION EXPLICIT','.Set CabinetNameTemplate=payload.cab','.Set DiskDirectoryTemplate=..','.Set Cabinet=on','.Set Compress=on','.Set CompressionType=LZX','.Set CompressionMemory=21','.Set MaxDiskSize=0','.Set InfFileName=..\setup.inf','.Set RptFileName=..\setup.rpt')
    foreach($name in ($allowed+@('payload-manifest.json'))){$ddf+='"'+$name+'" "'+$name+'"'}
    $ddfPath=Join-Path $out 'payload.ddf'
    [IO.File]::WriteAllLines($ddfPath,$ddf,[Text.Encoding]::Default)
    Push-Location $payload
    try { & "$env:WINDIR\System32\makecab.exe" /F ..\payload.ddf | Out-File -LiteralPath (Join-Path $out 'cabinet.log') } finally { Pop-Location }
    if($LASTEXITCODE -ne 0){throw 'Cabinet creation failed'}
    $resource=Join-Path $out 'setup.rc'
    [IO.File]::WriteAllText($resource,'101 RCDATA "payload.cab"'+"`n",$utf8)
    Push-Location $out
    try { & $windres -c 65001 setup.rc -O coff -o setup.res.o } finally { Pop-Location }
    if($LASTEXITCODE -ne 0){throw 'Resource compilation failed'}
    $package=Join-Path $release 'PotPlayer-Subtitle-Download-Setup-1.1.3.exe'
    Build-Component 'setup' (@('-std=c++17','-Os','-s','-municode','-mwindows','-static-libgcc','-static-libstdc++','native/setup.cpp',(Join-Path $out 'setup.res.o'),'-o',$package,'-luuid','-lwinhttp','-lbcrypt','-lshell32','-lole32','-lsetupapi','-lcomctl32','-lcomdlg32','-lgdi32','-luser32','-lversion'))
    $hash=(Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash.ToLowerInvariant()
    [IO.File]::WriteAllText([IO.Path]::ChangeExtension($package,'.sha256'),$hash+'  '+[IO.Path]::GetFileName($package)+"`n",[Text.Encoding]::ASCII)
    Get-Item -LiteralPath $package | Select-Object FullName,Length
} finally { Pop-Location }
