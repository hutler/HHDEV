#Requires -Version 7.0
param([string]$Report=(Join-Path $PSScriptRoot 'Stage3'),[switch]$SkipCapture)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$reg=Import-Csv "$Report/regression.csv"
if ($reg.Count -ne 27 -or $reg.Where({$_.status -ne 'PASS'}).Count) {throw 'Regression T04-T08'}
$passport=Get-Content -Raw "$Report/passport.json" | ConvertFrom-Json
if ($passport.engine -ne '5.8.4' -or $passport.character -ne 'Q65') {throw 'Build'}
if (!$SkipCapture) {
    $views=foreach ($n in 0..2) {
        $file=Get-Item "$Report/edge-$n.png"
        if ($file.Length -lt 5000) {throw "Missing view $n"}
        (Get-FileHash $file).Hash
    }
    if (($views | Sort-Object -Unique).Count -ne 3) {throw 'Duplicate views'}
}
$seconds=[ordered]@{up=2;down=2;cross=2;stairs=3;edge=1;deck=12;jump=3;interact=8;clearance=3;materials=4;sequence=7}
$summary=foreach($hz in 30,60,120) {
    $repeat=Get-Content "$Report/repeat-$hz.txt" -Raw
    if($repeat -notmatch '^25 runs replay max ([0-9.]+) mm' -or [double]$Matches[1] -gt .1){throw "Replay $hz"}
    $zip=[IO.Compression.ZipFile]::OpenRead("$Report/inputs-$hz.zip")
    try {
        if ($zip.Entries.Count -ne 25 -or !$zip.GetEntry("course-$hz-sequence-24.json")){throw "Archive $hz"}
    } finally { $zip.Dispose() }
    $rows=Import-Csv "$Report/frames-$hz.csv"
    $events=Import-Csv "$Report/events-$hz.csv"
    $volumes=Import-Csv "$Report/volumes-$hz.csv"
    if ($volumes.Count -ne 3*$hz -or $volumes.Where({
        $_.capsuleZ -ne '900.000' -or $_.radius -ne '340.000' -or $_.halfHeight -ne '900.000' -or
        $_.cameraZ -ne '1600.000' -or $_.boxCount -ne 3 -or [double]$_.boxErrorMm -gt .001 -or
        $_.speed -ne '600.000' -or $_.stamina -ne '100.000' -or $_.hearingRadius -ne '1600.000'
    }).Count) {throw "Body $hz"}
    $save=Get-Content -Raw "$Report/save-$hz.json" | ConvertFrom-Json -AsHashtable
    if ($save.Count -ne 4 -or $save.profile -ne 'hhdev.flat.20' -or $save.revision -ne 1 -or
        $save.rig -ne $passport.rig -or $save.style -ne .75) {throw "Save $hz"}
    $steps=$events.Where({$_.trial -eq 'materials'})
    if (($steps.surfaceMaterial -join ',') -ne 'Tile,Tile,Tile,Tile,Soil,Soil' -or
        ($steps | Group-Object characterId,side,cycleId).Count -ne 6 -or
        $steps.Where({$_.sound -ne $_.surfaceMaterial -or [int]$_.frame -gt 2*$hz}).Count) {throw "FootContact $hz"}
    if (($rows | Measure-Object events -Sum).Sum -ne $events.Count) {throw "Missing event $hz"}
    $offset=0
    foreach($name in $seconds.Keys) {
        $models=switch ($name) {
            'clearance' {0}
            'sequence' {0}
            'interact' {2}
            'materials' {2}
            default {1,2,3}
        }
        foreach($model in $models) {
            $count=$hz*$seconds[$name]
            $group=$rows[$offset..($offset+$count-1)]
            $offset+=$count
            $peak=@{}
            $terrain=$name -in 'up','down','cross','stairs','edge','sequence'
            $floor=if($terrain){5}else{3}
            $limits=@{M1=$floor;M2=5;M3=.1;M4=10;M6=$floor;M7=0;binding_mm=.1}
            foreach($metric in $limits.Keys) {
                $values=[double[]]$group.$metric
                $max=($values | Measure-Object -Maximum).Maximum
                if ($null -eq $max -or ![double]::IsFinite($max) -or $max -gt $limits[$metric]) {throw "$name $hz $metric"}
                $peak[$metric]=$max.ToString('0.########',[cultureinfo]::InvariantCulture)
                $peak[$metric+'Frame']=[array]::IndexOf($values,[double]$max)
            }
            for($i=0;$i -lt $count;$i++) {
                $r=$group[$i]
                if(!$r.binding_mm -or ![double]::IsFinite([double]$r.binding_mm) -or [double]$r.binding_mm -lt 0){throw "Missing or invalid binding measurement $name $hz $i"}
                $time=$i/$hz
                if ($r.trial -ne $name -or [int]$r.start -ne $model -or [int]$r.frame -ne $i -or [int]$r.hz -ne $hz -or
                    [int]$r.probes -gt 10 -or ($r.phase -in 'key','pedal' -and [double]$r.M4 -gt 5)) {throw "Frame $name $hz $model $i"}
                $reason=''
                if ($name -eq 'clearance' -and $time -in 1.5,2.5) {$reason='ClearanceDenied'}
                if ($name -eq 'materials' -and $time -eq 3.5) {$reason='MissingProfile'}
                if ($name -eq 'interact' -and $time -ge 7) {$reason='InteractionUnreachable'}
                if ($r.error -ne $reason) {throw "Reason $name $hz $i"}
                if ($r.phase -in 'air','pedal','removed','dangle' -and ($r.lockL -ne -1 -or $r.lockR -ne -1)) {throw "Stale target $i"}
                if ($r.phase -in 'air','pedal' -and ($r.probes -ne 0 -or $r.events -ne 0)) {throw "Air or pedal $i"}
                if ($name -eq 'edge' -and ($r.lockL -ne 1 -or $r.lockR -ne 1)) {throw "Edge $i"}
                if ($r.phase -eq 'far' -and ($r.goalId -ne 'key' -or [double]$r.residual -lt 100)) {throw 'Reach'}
                if ($r.phase -eq 'missing' -and ($r.shoe -ne 0 -or $r.maskL -ne 32 -or $r.maskR -ne 32)) {throw 'Barefoot'}
            }
            if ($name -eq 'sequence') {
                $phases=($group.phase | Get-Unique) -join ','
                if ($phases -ne 'bare,equip,key,climb,sit' -or $group[$hz].applied -ne 1 -or
                    $group[-1].weight -ne '1.0000' -or $group[-1].shoe -ne 2) {throw 'Sequence'}
            }
            if ($name -eq 'interact' -and ($group[6*$hz].deferred -ne 1 -or $group[6.5*$hz].shoe -ne 3 -or
                $group[6.5*$hz].applied -ne 1)) {throw 'Pair'}
            $entry=[ordered]@{test=$group[0].test;trial=$name;hz=$hz;start=$model;frames=$count}
            foreach($key in 'M1','M2','M3','M4','M6','M7','binding_mm') {
                $entry[$key]=$peak[$key]
                $entry[$key+'Frame']=$peak[$key+'Frame']
            }
            $entry.status='PASS'
            [pscustomobject]$entry
        }
    }
    if($offset -ne $rows.Count){throw 'Unexpected frames'}
}
$summary | Export-Csv "$Report/summary.csv"
Write-Output "HeelLab T09-T14 and sequence OK. $($summary.Count) runs, $(($summary | Measure-Object frames -Sum).Sum) frames."

