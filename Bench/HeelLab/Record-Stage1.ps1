#Requires -Version 7.0
param([Parameter(Mandatory)][string]$EngineRoot,[switch]$SkipCapture)
$ErrorActionPreference='Stop'
$out = Join-Path $PSScriptRoot 'Saved/Stage1'
$build = Get-Content -Raw "$EngineRoot/Engine/Build/Build.version" | ConvertFrom-Json
$inputs = @('HeelLab.uproject','Plugins/HHDEV/HHDEV.uplugin','Baseline/rig.csv',
    'Content/Characters/Mannequins/Meshes/SKM_Quinn_Simple.uasset')
foreach ($dir in 'Source','Config','Profiles','Plugins/HHDEV/Source','Tests') {
    foreach ($f in Get-ChildItem (Join-Path $PSScriptRoot $dir) -File -Recurse) {
        $inputs += [IO.Path]::GetRelativePath($PSScriptRoot,$f.FullName).Replace('\','/')
    }
}
$inputs += (Get-ChildItem "$PSScriptRoot/*.ps1").Name
$inputs | Sort-Object | ForEach-Object {
    [pscustomobject]@{input=$_;sha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $_)).Hash}
} | Export-Csv "$out/inputs.csv"
$os=Get-CimInstance Win32_OperatingSystem
$files='flat','pump','platform'
$assets=@([ordered]@{id='barefoot';revision=1;model='bare@1';rig='test.human@1'})
foreach ($file in $files) { $assets+=Get-Content -Raw "$PSScriptRoot/Profiles/$file.json" | ConvertFrom-Json }
$poses=Import-Csv "$out/calibration.csv"
$bare=foreach ($r in $poses.Where({$_.shoe -eq '0'})) {
    [ordered]@{bone=[int]$r.bone;p_mm=[double[]]@($r.x_mm,$r.y_mm,$r.z_mm);q_xyzw=[double[]]@($r.qx,$r.qy,$r.qz,$r.qw)}
}
$manifest=[ordered]@{
    scenario='Q65@1';protocol='0.1';engine='5.8.4';cl=$build.Changelist;target='HeelLabEditor Win64 Development'
    os="$($os.Caption) $($os.Version)";cpu=(Get-CimInstance Win32_Processor).Name
    gpu=@((Get-CimInstance Win32_VideoController).Name);ram_GiB=[math]::Round($os.TotalVisibleMemorySize/1MB,2)
    scene='/Engine/Maps/Entry';measurement='NullRHI';capture=$(if ($SkipCapture) {'none'} else {'D3D12 1600x800'})
    character='Q65';rig='test.human@1';level='L0';initialPose=$bare;clothing=@(32,20);style=0
    profiles=$assets;surface=@{id='plane';origin_mm=@(0,0,0);normal=@(0,0,1)}
    intervals_s=@{stand=@(0,0.5);flex=@(0.5,1)};required=@('H','B');weight=@{stand=1;flex=0}
    control='sin^2(2*pi*(t-0.5)) during flex';axis=@(0,1,0);chainAngles_deg=@(-32,65,-20,12)
    requests_s=@(0,1,2,3);remove='after last sample of each second, dt=0'
    corrupt='invalid-01.json through invalid-13.json after pump activation';probes=@()
    runs=@(foreach ($hz in 30,60,120) {
        [ordered]@{hz=$hz;dt_s=1./$hz;warmup_s=1;frames=(4*$hz+4);samples="samples-$hz.csv";reject="reject-$hz.tsv"}
    })
}
$manifest | ConvertTo-Json -Depth 10 | Set-Content -Encoding utf8 "$out/replay.json"
