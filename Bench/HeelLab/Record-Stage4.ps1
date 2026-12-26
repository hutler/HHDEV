#Requires -Version 7.0
param([string]$Report=(Join-Path $PSScriptRoot 'Saved/Stage4'),[switch]$SkipCapture)
$ErrorActionPreference='Stop'
Set-StrictMode -Version Latest
[System.Threading.Thread]::CurrentThread.CurrentCulture=[cultureinfo]::InvariantCulture
$limit=Import-Csv "$Report/limits.csv"
$length=[ordered]@{up=2;down=2;cross=2;stairs=3;edge=1;deck=12;jump=3}
$matrix=foreach($v in 0..8){
    foreach($rate in 30,60,120){
        $log=Import-Csv "$Report/matrix-$v-$rate.csv"
        if($log.Count -ne 75*$rate){throw "Matrix sample count $v $rate"}
        $offset=0
        foreach($trial in $length.Keys){
            foreach($shoe in 1..3){
                $n=$length[$trial]*$rate
                for($i=0;$i -lt $n;$i++){
                    $r=$log[$offset+$i]
                    if($r.trial -ne $trial -or [int]$r.start -ne $shoe -or [int]$r.frame -ne $i -or [int]$r.hz -ne $rate -or
                        $r.error -or [int]$r.probes -gt 10 -or !$r.binding_mm -or ![double]::IsFinite([double]$r.binding_mm) -or
                        [double]$r.binding_mm -lt 0 -or [double]$r.binding_mm -gt .1 -or
                        ($trial -eq 'edge' -and ($r.lockL -ne 1 -or $r.lockR -ne 1)) -or
                        ($r.phase -eq 'air' -and ($r.probes -ne 0 -or $r.events -ne 0))){throw "Matrix $v $trial $shoe $i"}
                }
                $offset+=$n
            }
        }
        foreach($id in 'T09','T10','T11'){
            foreach($shoe in 1..3){
                $subset=$log.Where({$_.test -eq $id -and [int]$_.start -eq $shoe})
                $expected=@{T09=10;T10=12;T11=3}
                if($subset.Count -ne $expected[$id]*$rate){throw "Incomplete $v $rate $id $shoe"}
                $item=[ordered]@{variant=$v;rig=$limit[$v].rig;hz=$rate;test=$id;shoe=@('bare','flat','pump','platform')[$shoe];frames=$subset.Count}
                foreach($key in 'M1','M2','M3','M6','M7','binding_mm'){
                    $values=[double[]]$subset.$key
                    $max=($values|Measure-Object -Maximum).Maximum
                    $row=$subset[[array]::IndexOf($values,[double]$max)]
                    $item[$key]=$max.ToString('0.########',[cultureinfo]::InvariantCulture)
                    $item[$key+'At']=$row.trial+'@'+$row.frame
                }
                if([double]$item.M6 -gt $(if($id -eq 'T09'){5}else{3})){throw "M6 $id"}
                $item.status='PASS'
                [pscustomobject]$item
            }
        }
    }
}
$matrix|Export-Csv "$Report/compatibility.csv"
Copy-Item "$PSScriptRoot/Saved/Stage1/reject-30.tsv" "$Report/game-errors.tsv"
Copy-Item "$PSScriptRoot/Saved/Stage3/summary.csv" "$Report/regression.csv"
Copy-Item "$PSScriptRoot/Stage4/core-*.csv" -Destination $Report
$meta=Get-Content "$PSScriptRoot/Saved/Stage3/passport.json" -Raw|ConvertFrom-Json
$session=$meta|Select-Object protocol,engine,cl,target,os,cpu,gpu,ram_GiB,scene,measurement,capture
$session|Add-Member -NotePropertyMembers @{
  rigRevision='limits.csv';catalog='catalog.tsv';source='inputs.csv';test='T01-T16';quality='L0/L1/L2'
  timing='UE game thread, 60 Hz, 600 warmup, 3 x 3600 samples per group, interleaved'
  sceneRevision='HeelLab.Course.4';clock='FPlatformTime::Seconds';counter='GGameThreadMallocHook 0/1'
}
$session|ConvertTo-Json -Depth 6|Set-Content "$Report/passport.json"
$inputs=@('HeelLab.uproject','Plugins/HHDEV/HHDEV.uplugin','Baseline/rig.csv')
foreach($dir in 'Source','Tests','Profiles','Editor','Config','Plugins/HHDEV/Source'){
    $inputs+=@(Get-ChildItem "$PSScriptRoot/$dir" -File -Recurse|ForEach-Object {[IO.Path]::GetRelativePath($PSScriptRoot,$_.FullName).Replace('\','/')})
}
$inputs+=(Get-ChildItem "$PSScriptRoot/*.ps1").Name
$inputs|Sort-Object|ForEach-Object {[pscustomobject]@{input=$_;sha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $_)).Hash}}|Export-Csv "$Report/inputs.csv"
& "$PSScriptRoot/Check-Stage4.ps1" -Report $Report -SkipCapture:$SkipCapture
