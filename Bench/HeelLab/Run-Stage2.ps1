#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$EngineRoot = (Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [switch]$SkipBuild,
    [switch]$SkipCapture
)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Run-Stage1.ps1" -EngineRoot $EngineRoot -SkipBuild:$SkipBuild -SkipCapture:$SkipCapture
& "$PSScriptRoot/Run.ps1" -EngineRoot $EngineRoot -SkipBuild
$out = Join-Path $PSScriptRoot 'Saved/Stage2'
$log = Join-Path $PSScriptRoot 'Saved/Logs/HeelLab.log'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$flags=@(('"{0}\HeelLab.uproject"' -f $PSScriptRoot),'/Engine/Maps/Entry','-game','-nosound',
    '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoCrashDialog',
    '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep')
function Invoke-MotionTest([string[]]$Options,[string[]]$Files) {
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
    Write-Output "HeelLab T04-T08 $hz Hz"
    $opts=@('-HeelMVP','-NullRHI','-NoShaderCompile',"-fps=$hz")
    Invoke-MotionTest $opts @("motion-$hz.csv","checks-$hz.txt","replay-$hz.json")
    Invoke-MotionTest ($opts+'-HeelReplay') @()
    $result=Select-String -Path $log -Pattern 'Replay OK [0-9.]+ mm'
    if (!$result) {throw 'No independent replay result'}
    $result.Matches[0].Value | Add-Content -Encoding utf8 "$out/checks-$hz.txt"
}
if (!$SkipCapture) {
    Invoke-MotionTest @('-HeelMotion','-HeelFilm','-RenderOffscreen','-dx12','-windowed','-ForceRes','-ResX=1440','-ResY=720','-fps=60') (28,44,62,84,108,140 | ForEach-Object {'walk-{0:D3}.png' -f $_})
}
$manifest=Import-Csv "$PSScriptRoot/Saved/Stage1/inputs.csv"
foreach($asset in Import-Csv "$PSScriptRoot/Saved/Baseline/assets.csv") {
    if ($asset.asset -match '(MM_Idle|MF_Unarmed_Walk_Fwd)\.uasset$') {
        $manifest+=[pscustomobject]@{input='Content/Characters/Mannequins/'+$asset.asset.Replace('\','/');sha256=$asset.sha256}
    }
}
$manifest | Sort-Object input | Export-Csv "$out/inputs.csv"
Copy-Item -LiteralPath "$PSScriptRoot/Saved/Stage1/summary.csv" -Destination "$out/static.csv"
Copy-Item -LiteralPath "$PSScriptRoot/Saved/Baseline/summary.csv" -Destination "$out/baseline.csv"
& "$PSScriptRoot/Check-Stage2.ps1" -Report $out -SkipCapture:$SkipCapture
