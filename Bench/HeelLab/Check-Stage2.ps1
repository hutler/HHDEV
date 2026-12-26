#Requires -Version 7.0
param([string]$Report=(Join-Path $PSScriptRoot 'Stage2'),[switch]$SkipCapture)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$duration=[ordered]@{T04=15;T05_root=30;T05_locked=30;T05_baked=30;T06_bare=5;T06_flat=5;T06_pump=5;T06_platform=5;T07=2}
$limits=[ordered]@{M1_mm=3;M2_mm=5;M3_pct=.1;M6_mm=3;M7_frames=0;path_error_mm=1;residual_mm=.001}
$truth=Import-Csv "$PSScriptRoot/Profiles/Motion/Walk-GroundTruth.csv"
$contact=@{Full=3;Heel=1;B=2;T=4;Swing=0}
$reference=[int[,]]::new(180,2)
foreach($interval in $truth) {
    for ($tick=[int]$interval.start_120;$tick -lt [int]$interval.end_exclusive_120;$tick++){
        $reference[$tick,0]=$contact[$interval.left]
        $reference[$tick,1]=$contact[$interval.right]
    }
}
$static=Import-Csv "$Report/static.csv"
if ($static.Count -ne 36 -or $static.Where({$_.status -notin 'PASS','NA'}).Count) {throw 'Static regression'}
if ((Import-Csv "$Report/baseline.csv").Count -ne 3){throw 'Missing baseline'}
if (!$SkipCapture) {
    foreach ($n in 28,44,62,84,108,140) {
        if ((Get-Item (Join-Path $Report ('walk-{0:D3}.png' -f $n))).Length -lt 5000) {throw "No view $n"}
    }
}
$summary=foreach($hz in 30,60,120) {
    $text=Get-Content "$Report/checks-$hz.txt" -Raw
    foreach($part in 'UnknownSource Invalid','Floor PASS','IdleEstimate PASS','T08 PASS 10','T04 PASS actual','applied=100','Replay OK') {
        if(!$text.Contains($part)){throw "Missing check $part"}
    }
    if ($text -notmatch 'Replay OK ([0-9.]+) mm' -or [double]$Matches[1] -gt .1){throw "Replay $hz failed"}
    $json=Get-Content -Raw "$Report/replay-$hz.json" | ConvertFrom-Json
    if($json.rig -ne 'test.human@1' -or $json.frames.Count -ne (2*$hz+1) -or $json.profiles.Count -ne 4){throw 'Bad replay'}
    $rows=Import-Csv "$Report/motion-$hz.csv"
    $offset=0
    $walkStart=0
    foreach($test in $duration.Keys) {
        if($test -eq 'T05_root'){$walkStart=$offset}
        $frames=1+$duration[$test]*$hz
        $events=0
        $peak=@{}
        $anchor=@{}
        $boundary=0.
        $edges=0
        $last=@{}
        for($n=0;$n -lt 2*$frames;++$n) {
            $r=$rows[$offset+$n]
            $side=$n%2
            $i=[int][math]::Floor($n/2)
            $t=$i/$hz
            $id="$test $hz Hz frame $i side $side"
            $idx=[int]$r.shoe
            $probes=if($idx -eq 1){10}else{6}
            if($r.status -ne 'PASS' -or $r.test -ne $test -or [int]$r.hz -ne $hz -or [int]$r.side -ne $side -or
                [int]$r.frame -ne ($i+1) -or [math]::Abs([double]$r.time_s-$t) -gt .000001 -or
                $idx -notin 0,1,2,3 -or [int]$r.revision -ne (1,1,3,1)[$idx] -or [int]$r.probes -ne $probes -or
                [int]$r.mask -ne (32,39,39,39)[$idx]) {throw "Bad sample $id"}
            if($side -eq 0 -and $r.event -eq '1') {++$events}
            if($test -eq 'T04') {
                $version=[math]::Min(100,[int][math]::Floor(100*$i/(15*$hz))+1)
                if($events -ne $version -or [int]$r.ticket -ne $version -or $idx -ne $version%4) {
                    throw "Late or incomplete equipment publication $id"
                }
            }
            if($test -eq 'T05_baked') {
                $plain=$rows[$walkStart+$n]
                foreach($field in 'H_x_mm','H_y_mm','H_z_mm','B_x_mm','B_y_mm','B_z_mm','T_x_mm','T_y_mm','T_z_mm','pelvis_mm') {
                    if([math]::Abs([double]$r.$field-[double]$plain.$field) -gt .001){throw "Duplicate correction $field $id"}
                }
            }
            $tick=[int](($i*(120/$hz))%180)
            $expect=$reference[$tick,$side]
            if($test.StartsWith('T06') -and $t -ge 1.5) {
                $expect=3
                if(($side -eq 1 -and $t -lt 1.7) -or ($t -ge 2+.5*$side -and $t -lt 2.5+.5*$side) -or
                    ($t -ge 3.5+.5*$side -and $t -lt 4+.5*$side)) {$expect=0}
                $yaw=90*([math]::Clamp(($t-2),0.,1.)+[math]::Clamp(($t-3.5),0.,1.))
                if([math]::Abs([double]$r.heading_deg-$yaw) -gt .001 -or
                    ($t -ge 4.5 -and [math]::Abs([double]$r.T_z_mm-7) -gt .001)){throw "Turn $id"}
            }
            if([int]$r.actual -ne $expect -or [int]$r.required -ne $expect){throw "Contact $id"}
            if($test.StartsWith('T05') -and ([double]$r.style -ne 0 -or [math]::Abs([double]$r.root_mm-3000*$t) -gt 1)){throw "Motion $id"}
            foreach($key in $limits.Keys) {
                if([string]::IsNullOrWhiteSpace($r.$key)){throw "Missing $key $id"}
                $v=[double]$r.$key
                if(![double]::IsFinite($v) -or $v -lt 0 -or $v -gt $limits[$key]){throw "$key $id"}
                if(!$peak.ContainsKey($key) -or $v -gt $peak[$key].value) {
                    $peak[$key]=@{value=$v;frame=($i+1);side=$side}
                }
            }
            $handoff=$false
            foreach($j in 0..2) {
                $m=('H','B','T')[$j]
                $key="$side$m"
                if(!($expect -band (1 -shl $j))) {$anchor.Remove($key);continue}
                $x=[double]$r."$($m)_x_mm"; $y=[double]$r."$($m)_y_mm"
                if([math]::Abs([double]$r."$($m)_z_mm") -gt 3){throw "Height $id"}
                if($anchor.ContainsKey($key) -and $last[$key][2] -ne $idx) {
                    $d=[math]::Sqrt([math]::Pow($x-$last[$key][0],2)+[math]::Pow($y-$last[$key][1],2))
                    $boundary=[math]::Max($boundary,$d)
                    $handoff=$true
                    $anchor.Remove($key)
                }
                if(!$anchor.ContainsKey($key)) {$anchor[$key]=@($x,$y)}
                $drift=[math]::Sqrt([math]::Pow($x-$anchor[$key][0],2)+[math]::Pow($y-$anchor[$key][1],2))
                if($drift -gt 5 -or $boundary -gt 5){throw "Sliding $id"}
                $last[$key]=@($x,$y,$idx)
            }
            if($handoff){++$edges}
        }
        if($test -eq 'T04' -and ($events -ne 100 -or !$edges)){throw 'Invalid switch count'}
        if($test -eq 'T07' -and $events -ne 2){throw 'Replay must contain two equipment commits'}
        $entry=[ordered]@{test=$test;hz=$hz;frames=$frames;events=$events;boundaries=$edges;boundary_mm=$boundary.ToString('0.#######',[cultureinfo]::InvariantCulture)}
        foreach($key in $limits.Keys) {
            $entry[$key]=$peak[$key].value.ToString('0.#######',[cultureinfo]::InvariantCulture)
            $entry["$($key)_frame"]=$peak[$key].frame
            $entry["$($key)_side"]=$peak[$key].side
        }
        $entry['status']='PASS'
        [pscustomobject]$entry
        $offset+=2*$frames
    }
    if($rows.Count -ne $offset){throw 'Unexpected row count'}
}
$summary | Export-Csv "$Report/summary.csv"
Write-Output "HeelLab T01-T08 data OK. Check the rendered views in $Report."
