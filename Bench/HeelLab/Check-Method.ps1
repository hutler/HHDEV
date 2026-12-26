#Requires -Version 7.0
# Synthetic oracle for the transition between two profiles on a translating plane.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
function Measure-HeelTransition([array]$Samples) {
    $previousX = $null
    $previousVersion = $null
    $anchor = $null
    $maxSlip = $depth = 0.0
    $stale = 0
    foreach ($s in $Samples) {
        if ($s.model -ne $s.pose -or $s.model -ne $s.mask) { $stale++ }
        # The toe is always tested, even when it is not supporting any weight.
        $depth = [math]::Max($depth, -[double](($s.z | Measure-Object -Minimum).Minimum))
        if ($s.expected -and !$s.contact) { throw 'Required contact missing' }
        if (!$s.expected) {
            $anchor = $previousX = $null
            continue
        }
        $x = $s.worldX - $s.platformX
        if ($null -eq $anchor) {
            $anchor = $x
        } elseif ($previousVersion -ne $s.model) {
            $maxSlip = [math]::Max($maxSlip, [math]::Abs($x-$previousX))
            $anchor = $x
        }
        $maxSlip = [math]::Max($maxSlip, [math]::Abs($x-$anchor))
        $previousVersion = $s.model
        $previousX = $x
    }
    [pscustomobject]@{ M2_mm=$maxSlip; M6_mm=$depth; M7_frames=$stale }
}

$trace = @(
    @{worldX=100.0;platformX=0; model=1;pose=1;mask=1;z=@(0,0,7);expected=$true;contact=$true}
    @{worldX=114.0;platformX=10;model=1;pose=1;mask=1;z=@(0,0,7);expected=$true;contact=$true}
    @{worldX=129.0;platformX=20;model=2;pose=2;mask=2;z=@(0,0,-3);expected=$true;contact=$true}
    @{worldX=143.0;platformX=30;model=2;pose=2;mask=2;z=@(0,0,7);expected=$true;contact=$true}
    @{worldX=210.0;platformX=40;model=2;pose=2;mask=2;z=@(6,5,7);expected=$false;contact=$false}
)
$ok = Measure-HeelTransition $trace
if ($ok.M2_mm -ne 5 -or $ok.M6_mm -ne 3 -or $ok.M7_frames -ne 0) { throw 'Boundary case' }
$trace[2].worldX = 130.0
$trace[2].pose = 1
$trace[4].z = @(6,5,-4)
$bad = Measure-HeelTransition $trace
if ($bad.M2_mm -ne 6 -or $bad.M6_mm -ne 4 -or $bad.M7_frames -ne 1) { throw 'Undetected transition error' }
$trace[3].contact = $false
try {
    Measure-HeelTransition $trace
    throw 'Missed required contact was accepted'
} catch {
    if ($_.Exception.Message -ne 'Required contact missing') { throw }
}
$ok, $bad | Format-Table
Write-Output 'Three synthetic cases OK. No HHDEV implementation verdict.'
