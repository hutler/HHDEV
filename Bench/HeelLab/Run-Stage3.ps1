#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$EngineRoot = (Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [switch]$SkipBuild,
    [switch]$SkipCapture
)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Run-Stage2.ps1" -EngineRoot $EngineRoot -SkipBuild:$SkipBuild -SkipCapture:$SkipCapture
$out = Join-Path $PSScriptRoot 'Saved/Stage3'
$log = Join-Path $PSScriptRoot 'Saved/Logs/HeelLab.log'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$flags=@(('"{0}\HeelLab.uproject"' -f $PSScriptRoot),'/Engine/Maps/Entry','-game','-nosound',
    '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoCrashDialog',
    '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep')
function Invoke-Course([string[]]$Options,[string[]]$Files) {
    $start=[datetime]::UtcNow
    $run=Start-Process -FilePath $editor -WindowStyle Hidden -ArgumentList ($flags+$Options) -PassThru
    if (!$run.WaitForExit(900000)) {throw "UE timeout PID $($run.Id)"}
    if ($run.ExitCode -ne 0 -or (Get-Item $log).LastWriteTimeUtc -lt $start -or !(Select-String -Quiet -SimpleMatch 'HeelStand OK' -Path $log)) {
        throw "Failed. See $log. $(Get-Content $log | Select-String 'HeelStand failed')"
    }
    foreach ($name in $Files) {
        $file = Get-Item -LiteralPath "$out/$name"
        if ($file.LastWriteTimeUtc -lt $start -or !$file.Length) {throw "Missing or stale $name"}
    }
}
foreach ($hz in 30,60,120) {
    Write-Output "HeelLab T09-T14 and sequence at $hz Hz"
    $start=[datetime]::UtcNow
    Invoke-Course @('-HeelMVP','-HeelWorld','-NullRHI','-NoShaderCompile',"-fps=$hz") @(
        "frames-$hz.csv","events-$hz.csv","volumes-$hz.csv","save-$hz.json","repeat-$hz.txt")
    $captures=@(Get-ChildItem "$out/course-$hz-*.json" | Where-Object LastWriteTimeUtc -ge $start)
    if ($captures.Count -ne 25) {throw "Missing inputs at $hz Hz"}
    Compress-Archive -LiteralPath $captures.FullName -DestinationPath "$out/inputs-$hz.zip" -Force
}
if (!$SkipCapture) {
    Invoke-Course @('-HeelMotion','-HeelWorld','-HeelFilm','-RenderOffscreen','-dx12','-windowed',
        '-ForceRes','-ResX=1440','-ResY=720','-fps=60') @('edge-0.png','edge-1.png','edge-2.png')
}
$base=Get-Content -Raw "$PSScriptRoot/Saved/Stage1/replay.json" | ConvertFrom-Json
$passport=$base | Select-Object protocol,engine,cl,target,os,cpu,gpu,ram_GiB,scene,measurement,character,rig,level,initialPose,profiles
$passport | Add-Member -NotePropertyMembers @{
    capture=$(if ($SkipCapture) {'none'} else {'D3D12 1440x720'})
    motion='Source/HeelLab/Course.cpp / FCourse::Sample'
    sceneInputs='Source/HeelLab/Course.cpp / FCourse::Start'
    rates=@(30,60,120)
    style=0.75
    clothing=@(32,32)
    story='frames-{hz}.csv / sequence'
}
$passport | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 "$out/passport.json"
Copy-Item "$PSScriptRoot/Saved/Stage2/inputs.csv" -Destination $out
Copy-Item "$PSScriptRoot/Saved/Stage2/summary.csv" -Destination "$out/regression.csv"
& "$PSScriptRoot/Check-Stage3.ps1" -Report $out -SkipCapture:$SkipCapture
