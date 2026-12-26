#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$EngineRoot = (Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [switch]$SkipBuild,
    [switch]$SkipCapture
)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Run-Stage3.ps1" -EngineRoot $EngineRoot -SkipBuild:$SkipBuild -SkipCapture:$SkipCapture
$out = Join-Path $PSScriptRoot 'Saved/Stage4'
$log = Join-Path $PSScriptRoot 'Saved/Logs/HeelLab.log'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$flags=@(('"{0}\HeelLab.uproject"' -f $PSScriptRoot),'/Engine/Maps/Entry','-game','-nosound',
    '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoCrashDialog',
    '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep')
function Invoke-ReleaseTest([string[]]$Options,[string[]]$Files) {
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
$negative=Join-Path $out 'mixed'
New-Item -ItemType Directory -Force $negative|Out-Null
Copy-Item "$PSScriptRoot/Saved/Stage1/invalid-*.json" -Destination $negative
Copy-Item "$PSScriptRoot/Profiles/Variants/8-open.json" -Destination "$negative/valid-after-errors.json"
$incompatible=Get-Content -Raw "$PSScriptRoot/Profiles/Variants/8-flat.json" | ConvertFrom-Json
$incompatible.requiresToes=$true
$incompatible|ConvertTo-Json -Depth 10|Set-Content "$negative/no-digits.json"
& pwsh -NoProfile -File "$PSScriptRoot/Validate-Profiles.ps1" -EngineRoot $EngineRoot -Report "$out/catalog.tsv"
if($LASTEXITCODE){throw 'Catalog failure'}
& pwsh -NoProfile -File "$PSScriptRoot/Validate-Profiles.ps1" -EngineRoot $EngineRoot -Catalog $negative -Report "$out/reject.tsv"
if($LASTEXITCODE -ne 1){throw "Unexpected negative validation code $LASTEXITCODE"}
$headless=@('-NullRHI','-NoShaderCompile')
Invoke-ReleaseTest ($headless+@('-HeelRange','-fps=60')) @('fit.csv','references.csv','straps.csv','limits.csv','geometry.json')
& "$PSScriptRoot/Editor/Build-Samples.ps1" -Geometry "$out/geometry.json"
foreach($rate in 30,60,120){
    Write-Output "HeelLab T09-T11 all rigs $rate Hz"
    $files=@(0..8 | ForEach-Object {"matrix-$_-$rate.csv"})
    Invoke-ReleaseTest ($headless+@('-HeelMVP','-HeelWorld','-HeelMatrix',"-fps=$rate")) $files
}
if(!$SkipCapture){
    Invoke-ReleaseTest @('-HeelRange','-HeelCapture','-RenderOffscreen','-dx12','-windowed',
        '-ForceRes','-ResX=1440','-ResY=720','-fps=60') @(0..11|ForEach-Object {"range-$_.png"})
}
Write-Output 'T16 warmup and three 60 s runs at 60 Hz with paired baselines'
Invoke-ReleaseTest ($headless+@('-HeelPerf','-fps=60')) @('cpu.csv','timing.txt','lod.csv')
& "$PSScriptRoot/Record-Stage4.ps1" -Report $out -SkipCapture:$SkipCapture
exit 0

