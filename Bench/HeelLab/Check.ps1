#Requires -Version 7.0
param([string]$Report = (Join-Path $PSScriptRoot 'Saved/Baseline'))
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$frames = @(foreach ($hz in 30,60,120) { Import-Csv "$Report/frames-$hz.csv" })
$bones = @(Import-Csv "$Report/rig.csv")
$clips = @(Import-Csv "$Report/clips.csv")
if ($frames.Count -ne 423 -or $bones.Count -ne 10 -or $clips.Count -ne 6) { throw 'Incomplete report' }
$walk = $clips | Where-Object clip -eq 'Walk/MF_Unarmed_Walk_Fwd'
if ($walk.root_motion_enabled -ne '1' -or [math]::Abs([double]$walk.net_root_mm / [double]$walk.length_s - 3000) -gt 0.1) {
    throw 'The reference clip speed has changed. Recalibrate the trajectory.'
}
$reference = @{}
$summary = foreach ($hz in 30,60,120) {
    $rows = @($frames | Where-Object { [int]$_.hz -eq $hz })
    if ($rows.Count -ne 2*$hz+1) { throw "Missing $hz samples" }
    $maxDiff = 0.0
    for ($i=0; $i -lt $rows.Count; $i++) {
        $r = $rows[$i]
        $t = $i / $hz
        if ([int]$r.frame -ne $i -or [math]::Abs([double]$r.time_s-$t) -gt 1e-7 -or
            [math]::Abs([double]$r.dt_s-1.0/$hz) -gt 1e-6 -or
            [math]::Abs([double]$r.origin_x_mm-3000*($t-1)) -gt 0.01 -or
            [math]::Abs([double]$r.root_x_mm-[double]$r.origin_x_mm) -gt 0.01 -or
            [math]::Abs([double]$r.hit_z_mm) -gt 0.1 -or $r.material -ne 'HeelLabPlate') {
            throw "Unexpected trajectory or surface at $hz Hz frame $i"
        }
        if ($hz -eq 30) { $reference[$i] = $r }
        if ($i % ($hz/30) -eq 0) {
            $base = $reference[[int]($i*30/$hz)]
            foreach ($bone in $bones.bone) {
                $d2 = 0.0
                foreach ($axis in 'x','y','z') {
                    $key = "$($bone)_$($axis)_mm"
                    $d2 += [math]::Pow(([double]$r.$key-[double]$base.$key),2)
                }
                $maxDiff = [math]::Max($maxDiff,[math]::Sqrt($d2))
            }
        }
    }
    if ($maxDiff -gt 0.1) { throw "Inconsistent trajectories: $maxDiff mm" }
    $z = $rows | ForEach-Object { [double]$_.foot_l_z_mm } | Measure-Object -Minimum -Maximum
    if ($z.Maximum-$z.Minimum -lt 10) { throw 'Static input pose' }
    $cost = @($rows.read_us | ForEach-Object { [double]$_ } | Sort-Object)
    [pscustomobject]@{
        hz=$hz; samples=$rows.Count; common_max_mm=$maxDiff
        min_left_z_mm=$z.Minimum; max_left_z_mm=$z.Maximum
        read_median_us=$cost[[int](($cost.Count-1)/2)]
        read_p95_us=$cost[[math]::Ceiling(0.95*$cost.Count)-1]
    }
}
$summary | ForEach-Object {
    $values = [ordered]@{}
    foreach ($field in $_.PSObject.Properties) {
        $values[$field.Name] = [Convert]::ToString($field.Value, [cultureinfo]::InvariantCulture)
    }
    [pscustomobject]$values
} | Export-Csv "$Report/summary.csv"
$summary | Format-Table -AutoSize
