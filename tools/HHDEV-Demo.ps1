#Requires -Version 7
param(
    [string]$Lab = "$PSScriptRoot/../Bench/HeelLab",
    [string]$EngineRoot,
    [string]$FFmpeg = 'ffmpeg.exe',
    [string]$Output = "$PSScriptRoot/../output/HHDEV-1.0.1-Demo.mp4",
    [switch]$UseExistingFrames
)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$Lab=(Resolve-Path -LiteralPath $Lab).Path
$Output=[IO.Path]::GetFullPath($Output)
if(Test-Path -LiteralPath $Output){throw 'Choose a new video filename'}
$encoder=(Get-Command $FFmpeg -CommandType Application).Source
$frames=Join-Path $Lab 'Saved/Demo'
if(!$UseExistingFrames){
    if(!$EngineRoot){throw 'Specify EngineRoot for capture'}
    & "$Lab/Run.ps1" -PrepareOnly -EngineRoot $EngineRoot
    $editor=Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
    $flags=@(('"{0}\HeelLab.uproject"' -f $Lab),'/Engine/Maps/Entry','-game','-nosound',
        '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoCrashDialog',
        '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep',
        '-RenderOffscreen','-dx12','-windowed','-ForceRes','-ResX=1680','-ResY=840','-fps=60','-HeelDemo')
    $started=[datetime]::UtcNow
    foreach($scene in 'terrain','walk','gallery'){
        $options=if($scene -eq 'gallery'){'-HeelRange'}elseif($scene -eq 'walk'){'-HeelMotion'}else{'-HeelMotion','-HeelWorld'}
        $log=Join-Path $Lab "Saved/$scene.log"
        $job=Start-Process -FilePath $editor -ArgumentList ($flags+@($options)+@('-abslog="'+$log+'"')) -WindowStyle Hidden -PassThru
        if(!$job.WaitForExit(900000) -or $job.ExitCode -or !(Select-String -Quiet -SimpleMatch 'HeelStand OK' -Path $log)){
            throw "Failed to record $scene. See $log"
        }
    }
}
# The path in the concat file is relative to the file itself.
$list=Join-Path $frames 'frames.ffconcat'
$lines=@('ffconcat version 1.0')
foreach($part in @('gallery',0,149),@('walk',0,269),@('edge',0,419),@('gallery',300,449),@('gallery',150,299)){
    foreach($n in $part[1]..$part[2]){
        $name='{0}-{1:D3}.png' -f $part[0],$n
        $item=Get-Item -LiteralPath (Join-Path $frames $name)
        if(!$item.Length -or (!$UseExistingFrames -and $item.LastWriteTimeUtc -lt $started)){throw "Stale frame $name"}
        $lines+=@("file '$name'",'option framerate 30','duration 0.033333')
    }
}
$lines | Set-Content -LiteralPath $list -Encoding ascii
New-Item -ItemType Directory -Force -Path (Split-Path $Output) | Out-Null
$filter=Get-Content -Raw -LiteralPath "$PSScriptRoot/HHDEV-Demo.graph"
Push-Location "$env:WINDIR/Fonts"
try{
    & $encoder -hide_banner -loglevel warning -xerror -n -f concat -safe 0 -i $list -vf $filter -r 30 -c:v libx264 -preset fast -crf 16 -pix_fmt yuv420p -threads 8 -movflags +faststart -metadata 'title=HHDEV 1.0.1 | HeelLab | UE 5.8.4' -metadata 'artist=hutler' -an $Output
    if($LASTEXITCODE){throw 'FFmpeg encoding failed'}
} finally {Pop-Location}
