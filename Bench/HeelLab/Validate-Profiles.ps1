#Requires -Version 7.0
param(
    [string]$EngineRoot=(Get-ItemPropertyValue 'HKCU:\SOFTWARE\Epic Games\Unreal Engine\Builds' '5.8' -ErrorAction SilentlyContinue),
    [string]$Catalog="$PSScriptRoot/Profiles/Variants",
    [string]$Report="$PSScriptRoot/Saved/Stage4/catalog.tsv"
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath $Catalog).Path
$reportFile=[IO.Path]::GetFullPath($Report)
New-Item -ItemType Directory -Force -Path (Split-Path $reportFile) | Out-Null
$start=[datetime]::UtcNow
$argsUE=@(('"{0}\HeelLab.uproject"' -f $PSScriptRoot),'-run=HeelCatalog',('-Catalog="{0}"' -f $root),
    ('-Report="{0}"' -f $reportFile),'-NullRHI','-NoShaderCompile','-NoP4','-unattended','-NoSplash',
    '-nosound','-NoCrashDialog','-NoLiveCoding','-ddc=InstalledNoZenLocalFallback','-NoZenAutoLaunch')
$run=Start-Process -FilePath "$EngineRoot/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" -WindowStyle Hidden -ArgumentList $argsUE -PassThru
if(!$run.WaitForExit(300000)){throw 'Catalog timeout'}
if(!(Test-Path -LiteralPath $reportFile) -or (Get-Item $reportFile).LastWriteTimeUtc -lt $start){exit 2}
$entries=Import-Csv $reportFile -Delimiter ([char]9)
Write-Output "$($entries.Count) entries, $(@($entries | Where-Object status -eq FAIL).Count) rejected. $reportFile"
if($run.ExitCode -ne 0){exit $run.ExitCode}
if(@($entries | Where-Object status -eq FAIL).Count){exit 1}
exit 0
