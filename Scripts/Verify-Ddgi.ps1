#Requires -Version 5.1
param(
    [string] $OutputDirectory='Logs/DdgiRefactor/fixture',
    [string[]] $Cases=@(),
    [ValidateSet('Debug','Release')] [string] $Configuration='Release',
    [switch] $AnalyzeOnly
)
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output=[IO.Path]::GetFullPath((Join-Path $repo $OutputDirectory))
[IO.Directory]::CreateDirectory($output) | Out-Null
$utf8=[Text.UTF8Encoding]::new($false)
$all=@('off','red','green','black','zero','metal-off','metal','wall-off','wall-red','wall-green',
    'next','full-first','budget-first','staggered','offscreen-off','offscreen','sun-off','sun','sun-strength-off','sun-strength',
    'texture-off','texture','texture-green','camera-off','camera','batch','empty','grid-limit')
if($Cases.Count -eq 0){$Cases=$all}
$originalValidation=$env:VK_LAYER_ENABLES
$originalBatch=$env:FORCE_MATERIAL_BATCH
try {
    $env:VK_LAYER_ENABLES='VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT'
    if(-not $AnalyzeOnly){foreach($case in $Cases){
        $env:FORCE_MATERIAL_BATCH=if($case -eq "batch"){"1"}else{$null}
        $scene=Get-Content -Raw (Join-Path $repo 'VulkanDesktop/TestFixtures/Gfx/Rendering/reflection.scene.json') | ConvertFrom-Json
        $scene.materials[0].metallic=0
        $scene.materials[0].roughness=1
        # Keep geometry bounds identical for blocker and clear cases; MASK alpha=0 is an open wall.
        $scene.materials += [pscustomobject]@{id='wall';shader='lit';texture='white';metallic=0;roughness=1;
            baseColor=@(0,0,0,0);doubleSided=$true;alphaMode='mask';alphaCutoff=0.5}
        $scene.entities += [pscustomobject]@{logicalMesh='plane';material='wall';
            transform=@(12,0,0,0, 0,0,4,0, 0,-1,0,0, -6,0.3,0,1)}
        $lighting=@{shadowsEnabled=$false;iblEnabled=$false;ssrEnabled=$false;ddgiEnabled=$true;ddgiIntensity=1;
            ddgiHistoryBlend=0.9;ddgiStaggeredUpdate=$false;ddgiProbeCountX=10;ddgiProbeCountY=8;ddgiProbeCountZ=8;
            ddgiAutoFitVolume=$false;ddgiVolumeCenter=@(0,0,1);ddgiVolumeExtents=@(8,10,3)}
        $tuning=@{version=1;environment=@{ambientColor=@(0,0,0,1);sunlightColor=@(0,0,0,1);sunlightDirection=@(0,0,1,0)};
            lighting=$lighting;ao=@{enabled=$false;contactSoftEnabled=$false};
            post=@{taaEnabled=$false;bloomEnabled=$false;tonemapEnabled=$true;exposure=1};
            viewport=@{sunGizmo=$false;ddgiVolumeBounds=$false}}
        if($case -eq 'off' -or $case -like '*-off'){$lighting.ddgiEnabled=$false}
        if($case -like '*green*'){$scene.materials[1].emissiveFactor=@(0.01,4,0.01)}
        if($case -eq 'black'){$scene.materials[1].emissiveFactor=@(0,0,0)}
        if($case -eq 'zero'){$lighting.ddgiIntensity=0}
        if($case -like 'metal*'){$scene.materials[0].metallic=1}
        if($case -like 'wall*'){$scene.materials[2].baseColor=@(0,0,0,1)}
        if($case -like 'offscreen*'){$scene.entities[1].transform[13]=-8}
        if($case -like 'sun*'){
            $scene.materials[1].emissiveFactor=@(0,0,0)
            $scene.materials[1].baseColor=@(1,0.05,0.05,1)
            $tuning.environment.sunlightColor=@(4,4,4,1)
            $tuning.environment.sunlightDirection=@(0,-1,0,0)
            if($case -like 'sun-strength*'){$tuning.environment.sunlightColor=@(4,4,4,4)}
        }
        if($case -like 'texture*'){
            # HDR factors alone cannot pass this gate: the radiance comes from an emissive texture.
            $color=if($case -eq 'texture-green'){@(0,255,0)}else{@(255,0,0)}
            $tga=[byte[]](0,0,2,0,0,0,0,0,0,0,0,0,1,0,1,0,32,40,$color[2],$color[1],$color[0],255)
            $texturePath=Join-Path $output "$case.tga"
            [IO.File]::WriteAllBytes($texturePath,$tga)
            $scene.textures += [pscustomobject]@{id='emission';path=$texturePath;srgb=$true}
            $scene.materials[1].emissiveFactor=@(4,4,4)
            $scene.materials[1] | Add-Member emissiveTexture 'emission' -Force
        }
        $frame=120
        if($case -eq 'next'){$frame=121}
        if($case -like '*first'){$frame=1}
        if($case -eq 'budget-first'){$lighting.ddgiStaggeredUpdate=$true;$lighting.ddgiUpdateBudget=1}
        if($case -eq 'staggered'){$frame=480;$lighting.ddgiStaggeredUpdate=$true;$lighting.ddgiUpdateBudget=64}
        if($case -eq 'empty'){$scene.entities=@()}
        if($case -eq 'grid-limit'){
            $lighting.ddgiProbeCountX=99;$lighting.ddgiProbeCountY=99;$lighting.ddgiProbeCountZ=99
            $lighting.ddgiStaggeredUpdate=$true;$lighting.ddgiUpdateBudget=1;$frame=1
        }
        $config=Get-Content -Raw (Join-Path $repo 'Config/engine.json') | ConvertFrom-Json
        $runtime=Join-Path $output "$case.runtime.txt"
        $config | Add-Member logFile $runtime -Force
        foreach($item in @(@($scene,'scene'),@($tuning,'tuning'),@($config,'config'))){
            [IO.File]::WriteAllText((Join-Path $output "$case.$($item[1]).json"),($item[0] | ConvertTo-Json -Depth 40),$utf8)
        }
        $png=Join-Path $output "$case.png"
        $arguments=@('--lock-camera','--asset-root',$repo,'--config',(Join-Path $output "$case.config.json"),'--scene',(Join-Path $output "$case.scene.json"),
            '--tuning-file',(Join-Path $output "$case.tuning.json"),'--validation','--no-gpu-cull','--no-vsync','--width','800','--height','600',
            '--capture',$png,'--capture-frame',"$frame",'--smoke-frames',"$($frame+2)")
        if($case -like 'camera*'){$arguments+=@('--camera-pan-per-frame','0.003')}
        Write-Host "[DDGI] $case"
        $ErrorActionPreference='Continue'
        & (Join-Path $repo "x64/$Configuration/VulkanDesktop.exe") @arguments *> (Join-Path $output "$case.stdout.txt")
        $exitCode=$LASTEXITCODE
        $ErrorActionPreference='Stop'
        $log=[IO.File]::ReadAllText($runtime)
        if($exitCode -ne 0 -or $log -match '\[ERROR\]' -or -not (Test-Path $png)){throw "DDGI case failed: $case"}
        if($log -notmatch 'Debug utils messenger created' -or $log -notmatch 'Engine exited run loop normally'){throw "Missing validation/shutdown: $case"}
    }}
} finally {$env:VK_LAYER_ENABLES=$originalValidation;$env:FORCE_MATERIAL_BATCH=$originalBatch}
if(@($all | Where-Object {-not (Test-Path (Join-Path $output "$_.png"))}).Count -gt 0){return}
Add-Type -AssemblyName System.Drawing
if (-not ('DdgiImageMetrics' -as [type])) {
    Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
public static class DdgiImageMetrics {
    static byte[] Pixels(Bitmap b) {
        var d = b.LockBits(new Rectangle(0,0,b.Width,b.Height),ImageLockMode.ReadOnly,PixelFormat.Format32bppArgb);
        try {
            var p = new byte[b.Width*b.Height*4];
            for(int y=0;y<b.Height;y++) Marshal.Copy(IntPtr.Add(d.Scan0,y*d.Stride),p,y*b.Width*4,b.Width*4);
            return p;
        } finally { b.UnlockBits(d); }
    }
    public static double CompareMae(string baseline,string variant) {
        using(var a=new Bitmap(baseline)) using(var b=new Bitmap(variant)) {
            if(a.Width!=b.Width || a.Height!=b.Height) throw new Exception("Image sizes differ");
            var x=Pixels(a); var y=Pixels(b);
            double total=0;
            int count=a.Width*a.Height;
            for(int p=0;p<count;p++) { int i=p*4; for(int c=0;c<3;c++) total+=Math.Abs(x[i+c]-y[i+c]); }
            return total/(count*3);
        }
    }
    public static double IncrementalDifference(string offA,string onA,string offB,string onB,double topFraction) {
        using(var a=new Bitmap(offA)) using(var b=new Bitmap(onA))
        using(var c=new Bitmap(offB)) using(var d=new Bitmap(onB)) {
            if(a.Size!=b.Size || a.Size!=c.Size || a.Size!=d.Size) throw new Exception("Image sizes differ");
            var p=Pixels(a); var q=Pixels(b); var r=Pixels(c); var s=Pixels(d);
            double total=0;
            int top=(int)(a.Height*Math.Max(0,Math.Min(0.99,topFraction)));
            for(int i=top*a.Width*4;i<p.Length;i+=4) for(int channel=0;channel<3;channel++)
                total+=Math.Abs((q[i+channel]-p[i+channel])-(s[i+channel]-r[i+channel]));
            return total/(a.Width*(a.Height-top)*3);
        }
    }
}
'@
}
function MeasureImageMae($a,$b){[DdgiImageMetrics]::CompareMae((Join-Path $output "$a.png"),(Join-Path $output "$b.png"))}
function Receiver($a,$b,$c,$d){[DdgiImageMetrics]::IncrementalDifference((Join-Path $output "$a.png"),(Join-Path $output "$b.png"),
    (Join-Path $output "$c.png"),(Join-Path $output "$d.png"),0.65)}
$response=Receiver 'off' 'red' 'off' 'green'
$occluded=Receiver 'wall-off' 'wall-red' 'wall-off' 'wall-green'
$metrics=[ordered]@{emitterColorResponseMae=$response;occludedResponseMae=$occluded;occludedRatio=$occluded/[Math]::Max($response,1e-6);
    textureColorResponseMae=(Receiver 'texture-off' 'texture' 'texture-off' 'texture-green');
    offscreenResponseMae=(Receiver 'offscreen-off' 'offscreen' 'offscreen-off' 'offscreen-off');
    sunBounceResponseMae=(Receiver 'sun-off' 'sun' 'sun-off' 'sun-off');
    sunIntensityResponseMae=(Receiver 'sun-strength-off' 'sun-strength' 'sun-strength-off' 'sun-strength-off');
    movingCameraResponseMae=(Receiver 'camera-off' 'camera' 'camera-off' 'camera-off');
    noInventedRadianceMae=(Receiver 'off' 'black' 'off' 'off');zeroIntensityMae=(MeasureImageMae 'off' 'zero');metalMae=(MeasureImageMae 'metal-off' 'metal');
    materialBatchMae=(MeasureImageMae 'red' 'batch');stationaryTemporalMae=(MeasureImageMae 'red' 'next');budgetFirstVsFullMae=(MeasureImageMae 'full-first' 'budget-first');
    budgetConvergenceMae=(MeasureImageMae 'red' 'staggered')}
$gates=[ordered]@{radiance=($response -gt 1);occlusion=($metrics.occludedRatio -lt 0.3);
    emissionTexture=($metrics.textureColorResponseMae -gt 1);offscreen=($metrics.offscreenResponseMae -gt 0.1);
    sunBounce=($metrics.sunBounceResponseMae -gt 0.1);movingCamera=($metrics.movingCameraResponseMae -gt 1);
    noInventedRadiance=($metrics.noInventedRadianceMae -lt 0.01);zeroIntensity=($metrics.zeroIntensityMae -lt 0.01);metal=($metrics.metalMae -lt 0.01);
    stable=($metrics.stationaryTemporalMae -lt 1);strictBudget=($metrics.budgetFirstVsFullMae -gt 0.05 -and ([IO.File]::ReadAllText((Join-Path $output "budget-first.runtime.txt")) -match "Reset: updated probes=1 total=640 rays=64"));
    converged=($metrics.budgetConvergenceMae -lt 3);materialBatch=($metrics.materialBatchMae -lt 0.01);
    cameraDoesNotReset=([regex]::Matches([IO.File]::ReadAllText((Join-Path $output 'camera.runtime.txt')),'\[DDGI\] Reset:').Count -eq 1);
    manualVolume=([IO.File]::ReadAllText((Join-Path $output 'red.runtime.txt')) -notmatch 'Auto-fit probe volume');
    gridClamped=([IO.File]::ReadAllText((Join-Path $output 'grid-limit.runtime.txt')) -match 'Reset: updated probes=1 total=8192 rays=64')}
$passed=@($gates.Values | Where-Object {-not $_}).Count -eq 0
[IO.File]::WriteAllText((Join-Path $output 'acceptance-metrics.json'),(@{status=$(if($passed){'passed'}else{'failed'});metrics=$metrics;gates=$gates}|ConvertTo-Json -Depth 10),$utf8)
$metrics | Format-Table -AutoSize
$gates | Format-Table -AutoSize
if(-not $passed){throw 'DDGI physical acceptance failed; see acceptance-metrics.json'}
Write-Host '[DDGI] All physical acceptance gates passed.'
