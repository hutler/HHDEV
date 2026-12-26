#Requires -Version 7.0
param([string]$Report=(Join-Path $PSScriptRoot 'Stage1'),[switch]$SkipCapture)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
$models='bare@1','shoe.flat@1','shoe.pump@2','shoe.platform@1'
$ids='barefoot','hhdev.flat.20','hhdev.pump.100','hhdev.platform.150'
$revisions=1,1,3,1
$height=65,85,145,195
$limits=[ordered]@{M1_mm=3;M2_mm=5;M3_pct=0.1;M5_mm=1;M6_mm=3;M7_frames=0
    pivot_error_mm=0.001;pin_error_mm=0.001;ankle_error_mm=1;pitch_error_deg=0.1;gap_error_mm=0.001}
$cal=Import-Csv "$Report/calibration.csv"
if ($cal.Count -ne 40) {throw 'Expected four ten-bone poses'}
$quinn=Import-Csv "$PSScriptRoot/Baseline/rig.csv"
foreach ($i in 0..3) {
    $offset=10*$i
    foreach ($j in 3,4,5,7,8,9) {
        $v=$cal[$offset+$j]
        $parent=$cal[$offset+$j-1]
        $squared=0.
        foreach ($axis in 'x_mm','y_mm','z_mm') {
            $squared+=[math]::Pow(([double]$v.$axis-[double]$parent.$axis),2)
        }
        if ($v.ue_parent -ne $parent.ue_index -or [math]::Abs([math]::Sqrt($squared)-[double]$quinn[$j].length_mm) -gt .001) {
            throw "Segment $j differs from Quinn"
        }
    }
}
foreach ($n in 1..13) {
    $bad=Get-Content -Raw (Join-Path $Report ('invalid-{0:D2}.json' -f $n)) | ConvertFrom-Json
    if ($bad.id -ne $ids[2]) {throw "Invalid T03 case $n"}
}
$summary=foreach ($hz in 30,60,120) {
    $rows=Import-Csv "$Report/samples-$hz.csv"
    $errors=Import-Csv "$Report/reject-$hz.tsv" -Delimiter ([char]9)
    if ($rows.Count -ne 8*($hz+1) -or $errors.Count -ne 13) {throw "Incomplete $hz Hz"}
    $paths='schemaVersion','frontStackMm','model','left.markers.B','rig','left.footPitchDeg','hide[0]','symmetric','right','postureWeight','horizontalRunMm','revision','left.markers.H'
    foreach ($e in $errors) {
        if ($e.active -ne $ids[2] -or $e.model -ne $models[2] -or $e.before_rev -ne 3 -or $e.after_rev -ne 3 -or
            [int]$e.frame -ne (2*$hz+3) -or !$e.message.Contains($paths[[int]$e.case-1]) -or !$e.message.Contains('expected')) {throw $e.message}
    }
    $maxima=@{}
    $n=0
    foreach ($r in $rows) {
        $seq=[math]::Floor($n/2)
        $block=[int][math]::Floor($seq/($hz+1))
        $step=$seq%($hz+1)
        $stand=$step -lt $hz/2
        $phase=if ($stand) {'stand'} elseif ($step -eq $hz) {'remove'} else {'flex'}
        $index=if ($phase -eq 'remove') {0} else {$block}
        $side=$n%2
        $clothing=(32,20)[$side]
        $mask=if ($index) {$clothing -bor 7} else {$clothing}
        $dt=if ($step -eq $hz) {0} else {1./$hz}
        $bend=if ($stand) {0} else {[math]::Pow([math]::Sin(2*[math]::PI*($step/$hz-.5)),2)}
        $label="$hz Hz / frame $($r.frame_id) / side $side"
        if ($r.status -ne 'PASS' -or [int]$r.hz -ne $hz -or [int]$r.side -ne $side -or [int]$r.frame_id -ne ($seq+1) -or
            $r.event -ne $phase -or [int]$r.shoe -ne $index -or $r.model -ne $models[$index] -or $r.profile -ne $ids[$index] -or
            [int]$r.revision -ne $revisions[$index] -or [int]$r.mask -ne $mask -or [int]$r.clothing -ne $clothing -or
            [int]$r.missed -or [int]$r.expected -ne [int]$stand -or [int]$r.contact -ne [int]$stand -or
            [math]::Abs([double]$r.flex-$bend) -gt 1e-6 -or [math]::Abs([double]$r.dt_s-$dt) -gt 1e-6) {throw "Invalid sample $label"}
        $pitch=if ($index -ge 2) {31} else {0}
        $extra=@{
            ankle_error_mm=[math]::Abs([double]$r.ankle_mm-$height[$index])
            pitch_error_deg=[math]::Abs([double]$r.pitch_deg-$pitch)
            gap_error_mm=[math]::Abs([double]$r.T_z_mm-7)
        }
        if ($stand -and [math]::Max([math]::Abs([double]$r.H_z_mm),[math]::Abs([double]$r.B_z_mm)) -gt 3) {throw "Contact $label"}
        foreach ($key in $limits.Keys) {
            if (!$stand -and ($key -in 'M1_mm','M2_mm' -or $extra.ContainsKey($key))) {continue}
            $raw=if ($extra.ContainsKey($key)) {$extra[$key]} else {$r.$key}
            if ([string]::IsNullOrWhiteSpace($raw) -or ![double]::IsFinite([double]$raw) -or [double]$raw -lt 0 -or
                [double]$raw -gt $limits[$key]) {throw "Threshold $key at $label"}
            if (!$maxima.ContainsKey($key) -or [double]$raw -gt $maxima[$key].peak) {
                $maxima[$key]=[pscustomobject]@{hz=$hz;metric=$key;limit=$limits[$key];peak=[math]::Round([double]$raw,9)
                    frame=[int]$r.frame_id;side=$side;status='PASS'}
            }
        }
        $n++
    }
    $maxima.Values | Sort-Object metric
    [pscustomobject]@{hz=$hz;metric='M4_mm';limit='';peak='';frame='';side='';status='NA'}
}
if (!$SkipCapture) {
    foreach ($i in 0..8) {
        $file=Get-Item "$Report/view-$i.png"
        if ($file.Length -lt 5000) {throw "Missing render $i"}
    }
}
$summary | ForEach-Object {
    foreach ($column in 'limit','peak') {
        if ($_.status -eq 'PASS') { $_.$column = ([double]$_.$column).ToString('0.#########',[cultureinfo]::InvariantCulture) }
    }
    $_
} | Export-Csv "$Report/summary.csv"
Write-Output 'T01-T03 data OK. Check the three rendered angles separately.'
