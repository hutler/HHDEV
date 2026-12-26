#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$EngineRoot = (Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [switch]$SkipBuild,
    [switch]$SkipCapture
)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Run.ps1" -PrepareOnly -SkipBuild:$SkipBuild -EngineRoot $EngineRoot
& pwsh -NoProfile -File "$PSScriptRoot/Test-Core.ps1"
if ($LASTEXITCODE) {throw 'Core failure'}
$out = Join-Path $PSScriptRoot 'Saved/Stage1'
$log = Join-Path $PSScriptRoot 'Saved/Logs/HeelLab.log'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$flags=@(('"{0}\HeelLab.uproject"' -f $PSScriptRoot),'/Engine/Maps/Entry','-game','-nosound',
    '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoCrashDialog',
    '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep')
function Invoke-HeelLabRun([string[]]$Options,[string[]]$Files) {
    $start=[datetime]::UtcNow
    $run=Start-Process -FilePath $editor -WindowStyle Hidden -ArgumentList ($flags+$Options) -PassThru
    if (!$run.WaitForExit(900000)) { throw "UE timeout. PID $($run.Id)" }
    if ($run.ExitCode -ne 0 -or (Get-Item $log).LastWriteTimeUtc -lt $start -or !(Select-String -Quiet -SimpleMatch 'HeelStand OK' -Path $log)) {
        throw "HeelLab failed. See $log. $(Get-Content $log | Select-String 'HeelStand failed')"
    }
    foreach ($name in $Files) {
        $file = Get-Item -LiteralPath "$out/$name"
        if ($file.LastWriteTimeUtc -lt $start -or !$file.Length) { throw "Stale file: $name" }
    }
}
foreach ($hz in 30,60,120) {
    Write-Output "HeelLab T01-T03 $hz Hz"
    $files=@("samples-$hz.csv","reject-$hz.tsv",'calibration.csv') + @(1..13 | ForEach-Object {'invalid-{0:D2}.json' -f $_})
    Invoke-HeelLabRun @('-HeelVerify','-NullRHI','-NoShaderCompile',"-fps=$hz") $files
    $samples=Import-Csv "$out/samples-$hz.csv"
    $errors=Import-Csv "$out/reject-$hz.tsv" -Delimiter ([char]9)
    if ($samples.Count -ne 8*($hz+1) -or $samples.Where({$_.status -ne 'PASS'}).Count -or
        $errors.Count -ne 13 -or $errors.Where({$_.active -ne 'hhdev.pump.100'}).Count) { throw "Incorrect data for $hz Hz" }
}
if (!$SkipCapture) {
    Write-Output 'HeelLab T02 D3D12'
    Invoke-HeelLabRun @('-HeelCapture','-RenderOffscreen','-dx12','-windowed','-ForceRes','-ResX=1600','-ResY=800','-fps=30') (0..8 | ForEach-Object {"view-$_.png"})
}
& "$PSScriptRoot/Check-Stage1.ps1" -Report $out -SkipCapture:$SkipCapture
& "$PSScriptRoot/Record-Stage1.ps1" -EngineRoot $EngineRoot -SkipCapture:$SkipCapture
Write-Output "HeelLab measurements OK / $out"
