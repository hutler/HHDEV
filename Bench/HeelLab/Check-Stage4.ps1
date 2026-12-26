#Requires -Version 7.0
param([string]$Report=(Join-Path $PSScriptRoot 'Stage4'),[switch]$SkipCapture)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$ci=[cultureinfo]::InvariantCulture
[System.Threading.Thread]::CurrentThread.CurrentCulture=$ci
if(Compare-Object (Get-Content "$Report/core-before.csv") (Get-Content "$Report/core-after-adapter.csv")){throw 'Core changed during rig import'}
if((Get-FileHash "$PSScriptRoot/Plugins/HHDEV/Source/HHDEVRuntime/Public/HHFit.h").Hash -ne
    (Import-Csv "$Report/core-before.csv" | Where-Object header -eq HHFit.h).Hash){throw 'Calibration changed'}
$refs=Import-Csv "$Report/references.csv"
$limits=Import-Csv "$Report/limits.csv"
$catalog=Import-Csv "$Report/catalog.tsv" -Delimiter ([char]9)
$mixed=Import-Csv "$Report/reject.tsv" -Delimiter ([char]9)
$legacy=Import-Csv "$Report/game-errors.tsv" -Delimiter ([char]9)
if($refs.Count -ne 90 -or $limits.Count -ne 9 -or $catalog.Count -ne 72 -or
   $catalog.Where({$_.status -ne 'PASS'}).Count -or $mixed.Count -ne 15 -or
   $mixed.Where({$_.status -eq 'FAIL'}).Count -ne 14 -or $mixed[-1].status -ne 'PASS' -or
   $mixed[-2].detail -notmatch 'INCOMPATIBLE_RIG'){throw 'Calibration/catalog'}
foreach($j in 0..12){
    if($mixed[$j].detail.Split('|').Trim() -notcontains $legacy[$j].message.Split('|')[1].Trim()){throw "Validation field $j"}
}
$fit=Import-Csv "$Report/fit.csv"
$bands=Import-Csv "$Report/straps.csv"
if($fit.Count -ne 864 -or $bands.Count -ne 54 -or $bands.Where({
    $_.bands -ne 3 -or [double]$_.minGap_mm -lt 1 -or [double]$_.maxRigidError_mm -gt 1 -or
    $_.mask -ne 0 -or [int]$_.probes -ne @(6,4,0)[[int]$_.level]
}).Count){throw 'Open straps'}
foreach($v in 0..8){
    $id=$limits[$v].rig
    if($refs.Where({$_.rig -eq $id}).Count -ne 10 -or
       $catalog.Where({$_.rig -eq $id -and $_.file.StartsWith("$v-")}).Count -ne 8 -or
       [double]$limits[$v].reject_deg -ne 1+[double]$limits[$v].pass_deg -or
       $limits[$v].reason -ne 'left.footPitchDeg'){throw "Rig $v"}
    foreach($type in 'flat','pump','platform','ankleboot','boot','wedge','open','extreme'){
        $group=$fit.Where({[int]$_.variant -eq $v -and $_.style -eq $type})
        if($group.Count -ne 12 -or ($group | Group-Object hz,phase).Count -ne 12 -or $group.Where({
            $_.frames -ne $_.hz -or [double]$_.M1_mm -gt 3 -or [double]$_.M2_mm -gt 5 -or
            [double]$_.M3_pct -gt .1 -or [double]$_.M5_mm -gt 1 -or [double]$_.M6_mm -gt 3 -or
            [int]$_.M7_frames -ne 0 -or [double]$_.ankleError_mm -gt 1
        }).Count){throw "Fit $v $type"}
    }
}
if(!$SkipCapture){
    $shots=foreach($n in 0..11){
        $shot=Get-Item "$Report/range-$n.png"
        if($shot.Length -lt 5000){throw "View $n"}
        (Get-FileHash $shot).Hash
    }
    if(($shots|Sort-Object -Unique).Count -ne 12){throw 'Duplicate captures'}
}
$lod=Import-Csv "$Report/lod.csv"
if($lod.Count -ne 240 -or ($lod|Measure-Object -Property events -Sum).Sum -ne 8){throw 'LOD events'}
for($i=0;$i -lt 240;$i++){
    $r=$lod[$i]
    $level=if($i -lt 40 -or $i -ge 200 -or ($i -ge 120 -and $i -lt 130)){0}elseif($i -lt 80 -or $i -ge 160){1}else{2}
    $rays=if(!$level){10}elseif($level -eq 1 -and $i%2 -eq 0){4}else{0}
    if([int]$r.actual -ne $level -or [int]$r.rays -ne $rays -or [int]$r.ticket -ne 1 -or
       ($level -eq 2 -and [int]$r.anchor -ge 0) -or [int]$r.events -ne $(if($i%60){0}else{2})){throw "LOD frame $i"}
}
foreach($start in 40,80,130,160,200){
    for($i=0;$i -lt 9;$i++){
        if([math]::Abs([double]$lod[$start+$i].alpha-($i+1)/9) -gt .00001){throw 'LOD blend'}
    }
}
$cpu=Import-Csv "$Report/cpu.csv"
if ($cpu.Count -ne 43200){throw "Missing CPU samples"}
$groups='off1','L0','off50','L0+9L1+40L2'
$timings=foreach($g in 0..3) {
    foreach ($run in 0..2) {
        $frames=$cpu.Where({[int]$_.group -eq $g -and [int]$_.run -eq $run})
        if($frames.Count -ne 3600){throw "Invalid run size $g $run"}
        for($i=0;$i -lt 3600;$i++) {
            $r=$frames[$i]
            $expected=if($g -eq 1){10}elseif($g -eq 3){if($i%2){10}else{46}}else{0}
            if([int]$r.frame -ne $i -or [int]$r.probes -ne $expected -or !([double]$r.us -gt 0)){throw "CPU sample $i $g $run"}
        }
        $us=[double[]]$frames.us
        [array]::Sort($us)
        $alloc=($frames|Measure-Object -Property allocs -Sum).Sum
        $total=($frames|Measure-Object -Property probes -Sum).Sum
        [pscustomobject]@{group=$groups[$g];run=$run;median_us=($us[1799]+$us[1800])/2;p95_us=$us[3419];max_us=$us[-1];rays=$total;allocations=$alloc}
    }
}
$timings | Export-Csv "$Report/performance.csv"
$timings|Format-Table
foreach($t in $timings){
    if($t.allocations -or ($t.group -eq 'L0' -and $t.p95_us -gt 300) -or
       ($t.group -eq 'L0+9L1+40L2' -and $t.p95_us -gt 2000)){throw "Budget $($t.group)"}
}
$matrix=Import-Csv "$Report/compatibility.csv"
if($matrix.Count -ne 243 -or ($matrix|Group-Object rig,hz,test,shoe).Count -ne 243 -or
   $matrix.Where({$_.status -ne 'PASS' -or [double]$_.M1 -gt 5 -or [double]$_.M2 -gt 5 -or
    [double]$_.M3 -gt .1 -or [double]$_.M6 -gt 5 -or [int]$_.M7 -ne 0}).Count){throw 'Matrix'}
$regression=Import-Csv "$Report/regression.csv"
if($regression.Count -ne 75 -or $regression.Where({$_.status -ne 'PASS'}).Count){throw 'Stage 3 regression'}
foreach($row in @($regression)+@($matrix)){
    if(!$row.binding_mm -or ![double]::IsFinite([double]$row.binding_mm) -or
        [double]$row.binding_mm -lt 0 -or [double]$row.binding_mm -gt .1){throw "Leg binding $($row.test) $($row.hz)"}
}
Write-Output 'HHDEV T15/T16 and matrix OK'

