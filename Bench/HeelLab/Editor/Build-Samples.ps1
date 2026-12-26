#Requires -Version 7.0
param([string]$Geometry="$PSScriptRoot/../Saved/Stage4/geometry.json")
$ErrorActionPreference='Stop'
$profiles=[ordered]@{}
foreach($file in Get-ChildItem "$PSScriptRoot/../Profiles/Variants/*.json"| Sort-Object Name){
    $profiles[$file.BaseName]=Get-Content $file.FullName -Raw | ConvertFrom-Json
}
$mesh=Get-Content -Raw $Geometry
$parsed=$mesh | ConvertFrom-Json -AsHashtable
if($profiles.Count -ne 72 -or $parsed.Count -ne $profiles.Count){throw 'Missing geometry'}
foreach($id in $profiles.Keys) {if(!$parsed[$id]){throw $id}}
"const samples=$($profiles | ConvertTo-Json -Depth 10 -Compress);const sections=$mesh;" | Set-Content "$PSScriptRoot/samples.js" -Encoding utf8NoBOM
