#Requires -Version 5.1
<#
.SYNOPSIS
  Reproducible Bistro feature captures and Release frame-time measurements.
.DESCRIPTION
  Requires locally imported Bistro assets. Captures use validation; performance runs do not
  capture and disable validation. Profiles and logs are isolated from personal tuning.
#>
param(
    [ValidateSet('Capture','Perf')] [string] $Mode = 'Capture',
    [string] $OutputDirectory = 'Logs/BistroAudit',
    [string[]] $Parts = @('interior','exterior','combined'),
    [string[]] $Cases = @(),
    [int] $Width = 1280,
    [int] $Height = 720,
    [int] $Frames = 720,
    [int] $WarmupFrames = 120,
    [int] $Repetitions = 1
)
$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$outRoot = [IO.Path]::GetFullPath((Join-Path $repoRoot $OutputDirectory))
[IO.Directory]::CreateDirectory($outRoot) | Out-Null
$exe = Join-Path $repoRoot 'x64/Release/VulkanDesktop.exe'
if (-not (Test-Path -LiteralPath $exe)) { throw 'Build Release x64 before running Bistro verification.' }
if ($Frames -le $WarmupFrames) { throw 'Frames must exceed WarmupFrames.' }

function Write-JsonFile($Value, [string] $Path) {
    [IO.File]::WriteAllText($Path, ($Value | ConvertTo-Json -Depth 60), [Text.UTF8Encoding]::new($false))
}
function Percentile($Sorted, [double] $Fraction) {
    return [double]$Sorted[[Math]::Max(0, [Math]::Ceiling($Sorted.Count * $Fraction) - 1)]
}
if ($Cases.Count -eq 0) {
    $Cases = if ($Mode -eq 'Capture') {
        @('baseline','no-shadow','no-ibl','no-ao','ssao','hbao','no-contact-soft','no-taa',
          'taa-next','no-bloom','ssr','ddgi','all','csm4','cascade-tint','gpu-cull','batch')
    } else { @('baseline','no-shadow','no-ao','no-taa','no-bloom','ssr','ddgi','all','csm4','gpu-cull','batch') }
}
$results = [Collections.Generic.List[object]]::new()
$originalBatch = $env:FORCE_MATERIAL_BATCH
try {
    foreach ($part in $Parts) {
        $sceneName = switch ($part) {
            'interior' { 'bistro_interior' }
            'exterior' { 'bistro_exterior' }
            'combined' { 'bistro' }
            default { throw "Unknown part: $part" }
        }
        $sourceScene = Join-Path $repoRoot "Data/Scenes/$sceneName.json"
        if (-not (Test-Path -LiteralPath $sourceScene)) { throw "Import Bistro first: missing $sourceScene" }
        $scene = Get-Content -Raw -LiteralPath $sourceScene | ConvertFrom-Json
        $scene.cameras = @($scene.cameras[0])
        if ($part -eq 'interior') {
            $scene.cameras[0].eye = @(3,0,1.7)
            $scene.cameras[0].center = @(6,5,1.5)
        } else {
            $scene.cameras[0].eye = @(-5,-12,2)
            $scene.cameras[0].center = @(8,-5,2.2)
        }
        $scene.cameras[0].fovDeg = 55
        $scenePath = Join-Path $outRoot "$part.scene.json"
        Write-JsonFile $scene $scenePath
        foreach ($case in $Cases) {
            $tuning = @{
                version = 1
                environment = @{ambientColor=@(0.12,0.12,0.12,1); sunlightColor=@(4,4,4,1); sunlightDirection=@(-0.4,-0.7,1,0)}
                lighting = @{shadowsEnabled=$true; iblEnabled=$true; iblIntensity=1; ssrEnabled=$false; ddgiEnabled=$false; cascadeCount=2; cascadeDebugTint=0}
                ao = @{enabled=$true; method='GTAO'; contactSoftEnabled=$true}
                post = @{taaEnabled=$true; bloomEnabled=$true; tonemapEnabled=$true; exposure=1.2; bloomThreshold=1; bloomSoftKnee=0.5; bloomIntensity=0.35}
                viewport = @{sunGizmo=$false; ddgiVolumeBounds=$false}
            }
            $caseScene = Get-Content -Raw -LiteralPath $scenePath | ConvertFrom-Json
            $extra = @('--no-gpu-cull')
            $captureFrame = 120
            $env:FORCE_MATERIAL_BATCH = $null
            switch ($case) {
                'baseline' {}
                'static-batch' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                }
                'static-batch-csm4' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $tuning.lighting.cascadeCount=4
                }
                'static-batch-no-shadow' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $tuning.lighting.shadowsEnabled=$false
                }
                'static-batch-gpu-cull' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $extra=@('--gpu-cull')
                }
                'static-batch-ssr' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $tuning.lighting.ssrEnabled=$true
                }
                'static-batch-ddgi' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $tuning.lighting.ddgiEnabled=$true
                }
                'static-batch-all' {
                    $caseScene = Get-Content -Raw -LiteralPath (Join-Path $repoRoot "Data/Scenes/${sceneName}_batched.json") | ConvertFrom-Json
                    $caseScene.cameras = $scene.cameras
                    $tuning.lighting.ssrEnabled=$true
                    $tuning.lighting.ddgiEnabled=$true
                }
                'no-normal' {foreach ($material in $caseScene.materials) { $material.PSObject.Properties.Remove('normalTexture') }}
                'no-orm' {foreach ($material in $caseScene.materials) { $material.PSObject.Properties.Remove('ormTexture'); $material.roughness=0.5; $material.metallic=0 }}
                'no-emission' {foreach ($material in $caseScene.materials) { $material.emissiveFactor=@(0,0,0) }}
                'no-material-ao' {foreach ($material in $caseScene.materials) { $material.occlusionStrength=0 }}
                'opaque-glass' {
                    $blendIds=@($caseScene.materials | Where-Object { $_.alphaMode -eq 'blend' -or $_.transparent } | ForEach-Object id)
                    foreach ($material in $caseScene.materials) { if ($material.id -in $blendIds) { $material.alphaMode='opaque'; $material.transparent=$false } }
                    foreach ($entity in $caseScene.entities) { if ($entity.material -in $blendIds) { $entity | Add-Member renderFlags 'opaque' -Force } }
                }
                'no-shadow' {$tuning.lighting.shadowsEnabled=$false}
                'no-ibl' {$tuning.lighting.iblEnabled=$false}
                'no-ao' {$tuning.ao.enabled=$false}
                'ssao' {$tuning.ao.method='Classic SSAO'}
                'hbao' {$tuning.ao.method='HBAO+'}
                'no-contact-soft' {$tuning.ao.contactSoftEnabled=$false}
                'no-taa' {$tuning.post.taaEnabled=$false}
                'no-taa-next' {$tuning.post.taaEnabled=$false; $captureFrame=121}
                'taa-next' {$captureFrame=121}
                'taa-motion' {$extra+=@('--camera-pan-per-frame','0.003')}
                'taa-motion-next' {$extra+=@('--camera-pan-per-frame','0.003'); $captureFrame=121}
                'no-taa-motion' {$extra+=@('--camera-pan-per-frame','0.003'); $tuning.post.taaEnabled=$false}
                'ssr-motion' {$extra+=@('--camera-pan-per-frame','0.003'); $tuning.lighting.ssrEnabled=$true}
                'all-motion' {$extra+=@('--camera-pan-per-frame','0.003'); $tuning.lighting.ssrEnabled=$true; $tuning.lighting.ddgiEnabled=$true}
                'no-bloom' {$tuning.post.bloomEnabled=$false}
                'ssr' {$tuning.lighting.ssrEnabled=$true}
                'ssr-wide-gate' {$tuning.lighting.ssrEnabled=$true; $tuning.lighting.ssrMaxRoughness=0.8}
                'bloom-low-threshold' {$tuning.post.bloomThreshold=0.1}
                'ddgi' {$tuning.lighting.ddgiEnabled=$true}
                'all' {$tuning.lighting.ssrEnabled=$true; $tuning.lighting.ddgiEnabled=$true}
                'csm4' {$tuning.lighting.cascadeCount=4}
                'cascade-tint' {$tuning.lighting.cascadeDebugTint=1}
                'gpu-cull' {$extra=@('--gpu-cull')}
                'batch' {$env:FORCE_MATERIAL_BATCH='1'}
                default {throw "Unknown case: $case"}
            }
            $caseScenePath = Join-Path $outRoot "$part-$case.scene.json"
            Write-JsonFile $caseScene $caseScenePath
            $tuningPath = Join-Path $outRoot "$part-$case.tuning.json"
            Write-JsonFile $tuning $tuningPath
            for ($rep=1; $rep -le $Repetitions; $rep++) {
                $name = "$part-$case-$($Mode.ToLower())-$rep"
                $runtime = Join-Path $outRoot "$name.runtime.txt"
                $config = Get-Content -Raw (Join-Path $repoRoot 'Config/engine.bistro.json') | ConvertFrom-Json
                $config | Add-Member -NotePropertyName logFile -NotePropertyValue $runtime -Force
                $configPath = Join-Path $outRoot "$name.config.json"
                Write-JsonFile $config $configPath
                $arguments = @('--lock-camera','--asset-root',$repoRoot,'--config',$configPath,'--scene',$caseScenePath,'--tuning-file',$tuningPath,
                    '--width',"$Width",'--height',"$Height",'--no-vsync') + $extra
                $perfPath = Join-Path $outRoot "$name.jsonl"
                $capture = Join-Path $outRoot "$name.png"
                if ($Mode -eq 'Capture') {
                    $arguments += @('--validation','--capture',$capture,'--capture-frame',"$captureFrame",'--smoke-frames',"$($captureFrame+2)")
                } else {
                    $arguments += @('--no-validation','--perf-log',$perfPath,'--smoke-frames',"$Frames")
                }
                Write-Host "[BISTRO] $name ${Width}x${Height}"
                $timer = [Diagnostics.Stopwatch]::StartNew()
                $nativePreference = $ErrorActionPreference
                $ErrorActionPreference = 'Continue'
                & $exe @arguments *> (Join-Path $outRoot "$name.stdout.txt")
                $exitCode = $LASTEXITCODE
                $ErrorActionPreference = $nativePreference
                $log = [IO.File]::ReadAllText($runtime)
                if ($exitCode -ne 0 -or $log -match '\[ERROR\]') { throw "Bistro case failed: $name (exit=$exitCode), see $runtime" }
                if ($log -notmatch 'Engine exited run loop normally') { throw "Missing normal shutdown: $name" }
                if ($Mode -eq 'Capture' -and (-not (Test-Path $capture) -or $log -notmatch 'Debug utils messenger created')) {
                    throw "Capture or validation was not active: $name"
                }
                $row = [ordered]@{name=$name; part=$part; case=$case; mode=$Mode; width=$Width; height=$Height; exitCode=$exitCode; seconds=$timer.Elapsed.TotalSeconds}
                if ($Mode -eq 'Perf') {
                    $samples = @(Get-Content $perfPath | ForEach-Object { $_ | ConvertFrom-Json } | Where-Object frameIndex -ge $WarmupFrames)
                    if ($samples.Count -lt ($Frames-$WarmupFrames-2)) { throw "Insufficient completed frame samples: $name" }
                    $sorted = @($samples.frameMs | Sort-Object)
                    $row.samples = $samples.Count
                    $row.meanMs = ($samples | Measure-Object frameMs -Average).Average
                    $row.p50Ms = Percentile $sorted 0.5
                    $row.p95Ms = Percentile $sorted 0.95
                    $row.p99Ms = Percentile $sorted 0.99
                    $row.meanFps = 1000 / $row.meanMs
                    $row.workMs = ($samples | Measure-Object workMs -Average).Average
                    $row.presentWaitMs = ($samples | Measure-Object presentWaitMs -Average).Average
                    $row.gpuFenceWaitMs = ($samples | Measure-Object gpuFenceWaitMs -Average).Average
                    $row.drawCalls = ($samples | Measure-Object drawCalls -Average).Average
                    $row.visibleDraws = ($samples | Measure-Object visibleDraws -Average).Average
                    $row.shadowDrawCalls = ($samples | Measure-Object shadowDrawCalls -Average).Average
                    $row.shadowRecordMs = ($samples | Measure-Object shadowRecordMs -Average).Average
                    $row.materialPath = $samples[0].materialPath
                    if ($row.drawCalls -le 0) { throw "Invalid draw-call telemetry: $name" }
                    Write-Host ("[BISTRO] p50={0:N2} ms p95={1:N2} ms FPS={2:N1}" -f $row.p50Ms,$row.p95Ms,$row.meanFps)
                }
                $results.Add([pscustomobject]$row)
                Write-JsonFile @($results.ToArray()) (Join-Path $outRoot "$($Mode.ToLower())-summary.json")
                Write-JsonFile @($results.ToArray()) (Join-Path $outRoot "$($Mode.ToLower())-$($Parts -join '-')-summary.json")
            }
        }
    }
} finally { $env:FORCE_MATERIAL_BATCH = $originalBatch }
Write-Host "[BISTRO] $Mode complete: $($results.Count) runs."
