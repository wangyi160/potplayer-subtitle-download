param(
    [Parameter(Mandatory=$true)][string]$PlayerDir,
    [Parameter(Mandatory=$true)][string]$SpeechWav,
    [string]$PreviousSetup='',
    [string]$Compiler='g++'
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$work=Join-Path $project ('build\vad-package-check-'+[guid]::NewGuid().ToString('N').Substring(0,8))
$setup=Join-Path $project 'release\PotPlayer-Subtitle-Download-Setup-1.1.3.exe'
$SpeechWav=(Resolve-Path -LiteralPath $SpeechWav).Path
$PlayerDir=(Resolve-Path -LiteralPath $PlayerDir).Path
New-Item -ItemType Directory -Path $work|Out-Null
function Invoke-Setup([string]$Exe,[string]$Arguments){
    $p=Start-Process -FilePath $Exe -ArgumentList $Arguments -WindowStyle Hidden -Wait -PassThru
    if($p.ExitCode -ne 0){throw "Installer failed: $($p.ExitCode)"}
}
function Invoke-Native([string]$Exe,[string[]]$Arguments){
    & $Exe @Arguments
    if($LASTEXITCODE -ne 0){throw "Native command failed: $Exe"}
}
$previousAppData=$env:APPDATA
Push-Location $project
try {
    # Isolate the process's roaming directory without modifying the real profile.
    $env:APPDATA=Join-Path $work 'empty-roaming'
    New-Item -ItemType Directory -Path $env:APPDATA|Out-Null
    $probe=Join-Path $work 'vad-bundle-smoke.exe'
    Invoke-Native $Compiler @('-std=c++17','-Os','-s','-municode','-static-libgcc','-static-libstdc++','-Ithird_party/ffmpeg',
        'tests/vad_bundle_smoke.cpp','-o',$probe,'-lwinhttp','-lbcrypt','-lshell32','-lole32')
    $alignment=Join-Path $work 'alignment-smoke.exe'
    Invoke-Native $Compiler @('-std=c++17','-Os','-s','-municode','-static-libgcc','-static-libstdc++','-Ithird_party/ffmpeg',
        'tests/alignment_smoke.cpp','-o',$alignment,'-lwinhttp','-lbcrypt','-lshell32','-lole32')
    $cases=@('fresh');if($PreviousSetup){$cases+=@('upgrade')}
    $report=@()
    foreach($case in $cases){
        $folder=Join-Path $work ($case+'-player');$root=Join-Path $work ($case+'-addon')
        New-Item -ItemType Directory -Path $folder|Out-Null
        # Only the player and its decoder; no Module/Whisper or Engine directories.
        foreach($name in @('PotPlayerMini64.exe','PotPlayer64.dll','ffcodec64.dll')){
            Copy-Item -LiteralPath (Join-Path $PlayerDir $name) -Destination $folder
        }
        [IO.File]::WriteAllText((Join-Path $folder 'PotPlayerMini64.ini'),"[Settings]`r`n")
        $arguments='--silent --no-register --player-dir "'+$folder+'" --install-root "'+$root+'"'
        if($case -eq 'upgrade'){Invoke-Setup $PreviousSetup $arguments}
        Invoke-Setup $setup $arguments
        $version=Join-Path $root 'versions\1.1.3'
        $manifest=Get-Content -LiteralPath (Join-Path $version 'payload-manifest.json') -Raw -Encoding UTF8|ConvertFrom-Json
        foreach($item in $manifest.files.PSObject.Properties){
            if((Get-FileHash -LiteralPath (Join-Path $version $item.Name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $item.Value){
                throw "Installed payload hash mismatch: $($item.Name)"
            }
        }
        $script=Get-Content -LiteralPath (Join-Path $folder 'Extension\Subtitle\Search\SubtitleSearch - SubtitleCat.as') -Raw -Encoding UTF8
        if($script -notmatch '1\.1\.3'){throw 'Player extension still points to the old version'}
        foreach($exe in @($probe,$alignment)){Copy-Item -LiteralPath $exe -Destination $version}
        $check=Invoke-Native (Join-Path $version 'vad-bundle-smoke.exe') @($SpeechWav,(Join-Path $work ($case+'-negative')))
        $check|Set-Content -LiteralPath (Join-Path $work ($case+'-vad.json')) -Encoding UTF8
        $align=Invoke-Native (Join-Path $version 'alignment-smoke.exe') @($folder,$SpeechWav,(Join-Path $work ($case+'-alignment')))
        $align|Set-Content -LiteralPath (Join-Path $work ($case+'-alignment.json')) -Encoding UTF8
        [IO.File]::WriteAllText((Join-Path $version 'keep-user-file.txt'),'preserve')
        Invoke-Setup $setup ('--silent --no-register --uninstall "'+$root+'"')
        foreach($item in $manifest.files.PSObject.Properties){
            if(Test-Path -LiteralPath (Join-Path $version $item.Name)){throw "Uninstall left bundled file: $($item.Name)"}
        }
        if(!(Test-Path -LiteralPath (Join-Path $version 'keep-user-file.txt'))){throw 'Uninstall removed an unrelated file'}
        foreach($rel in @('Extension\Subtitle\Search\SubtitleSearch - SubtitleCat.as','Menus\SubtitleDownload.xml')){
            if(Test-Path -LiteralPath (Join-Path $folder $rel)){throw 'Uninstall did not restore the original player state'}
        }
        $report+=@{case=$case;no_player_whisper=$true;payload_verified=$true;vad=($check -join "`n"|ConvertFrom-Json);alignment=($align -join "`n"|ConvertFrom-Json);uninstall_verified=$true}
    }
    $report|ConvertTo-Json -Depth 8|Set-Content -LiteralPath (Join-Path $work 'results.json') -Encoding UTF8
    $report|ConvertTo-Json -Depth 8
    Write-Output ('Evidence: '+$work)
} finally {
    $env:APPDATA=$previousAppData
    Pop-Location
}
