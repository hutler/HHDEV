#Requires -Version 7.0
[CmdletBinding()]
param(
    [string]$EngineRoot = (Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [switch]$SkipBuild,
    [switch]$PrepareOnly
)
$ErrorActionPreference = 'Stop'
if (!$EngineRoot) { throw 'Specify -EngineRoot with the path to UE_5.8' }
$engine = Join-Path $EngineRoot 'Engine'
$version = Get-Content -Raw -LiteralPath "$engine/Build/Build.version" | ConvertFrom-Json
if ("$($version.MajorVersion).$($version.MinorVersion).$($version.PatchVersion)" -ne '5.8.4') {
    throw 'Expected Unreal Engine 5.8.4'
}
$project = Join-Path $PSScriptRoot 'HeelLab.uproject'
$source = Join-Path $EngineRoot 'Templates/TemplateResources/High/Characters/Content/Mannequins'
$local = Join-Path $PSScriptRoot 'Content/Characters/Mannequins'
if (!(Test-Path -LiteralPath "$source/Meshes/SKM_Quinn_Simple.uasset")) { throw 'Install UE template content first.' }
if (!(Test-Path -LiteralPath $local)) {
    New-Item -ItemType Directory -Force -Path (Split-Path $local) | Out-Null
    Copy-Item -LiteralPath $source -Destination $local -Recurse
}
# Keep project-specific edits intact. Do not silently replace modified template files.
$manifest = foreach ($asset in Get-ChildItem -LiteralPath $source -Recurse -File -Filter '*.uasset') {
    $relative = [IO.Path]::GetRelativePath($source, $asset.FullName)
    $hash = (Get-FileHash -LiteralPath $asset.FullName).Hash
    if ((Get-FileHash -LiteralPath (Join-Path $local $relative)).Hash -ne $hash) { throw "Different template version: $relative" }
    [pscustomobject]@{ asset = $relative; sha256 = $hash }
}
if (!$SkipBuild) {
    & "$engine/Build/BatchFiles/Build.bat" HeelLabEditor Win64 Development "-Project=$project" -WaitMutex -NoHotReloadFromIDE -MaxParallelActions=5
    if ($LASTEXITCODE) { throw "UBT failed: $LASTEXITCODE" }
}
if ($PrepareOnly) { return }
$out = Join-Path $PSScriptRoot 'Saved/Baseline'
New-Item -ItemType Directory -Force -Path $out | Out-Null
$manifest | Sort-Object asset | Export-Csv "$out/assets.csv"
$editor = Join-Path $engine 'Binaries/Win64/UnrealEditor-Cmd.exe'
$flags = @(('"{0}"' -f $project),'/Engine/Maps/Entry','-game','-HeelBaseline','-NullRHI','-nosound',
    '-unattended','-NoSplash','-NoP4','-NoLiveCoding','-NoShaderCompile','-NoCrashDialog',
    '-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch','-UseFixedTimeStep')
foreach ($hz in 30,60,120) {
    $start = [datetime]::UtcNow
    Write-Output "HeelLab $hz Hz"
    $run = Start-Process -FilePath $editor -WindowStyle Hidden -ArgumentList ($flags + "-fps=$hz") -PassThru
    if (!$run.WaitForExit(300000)) { throw "UE timeout, see Saved/Logs/HeelLab.log (PID $($run.Id))" }
    if ($run.ExitCode -ne 0) { throw "UE failed: $($run.ExitCode). See Saved/Logs/HeelLab.log" }
    $log = "$PSScriptRoot/Saved/Logs/HeelLab.log"
    if (!(Select-String -Quiet -SimpleMatch 'HeelLab baseline OK' -Path $log)) {
        throw "No completion marker: $(Get-Content $log | Select-String 'HeelLab failed')"
    }
    foreach ($name in "frames-$hz.csv",'rig.csv','clips.csv') {
        if ((Get-Item -LiteralPath "$out/$name").LastWriteTimeUtc -lt $start) { throw "Stale file: $name" }
    }
}
& "$PSScriptRoot/Check.ps1" -Report $out
Write-Output "HeelLab UE 5.8.4 CL $($version.Changelist) / $out"
