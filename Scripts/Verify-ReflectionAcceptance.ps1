#Requires -Version 5.1
param([string] $OutputDirectory = 'Logs/BistroCompletion/reflection', [switch] $RequireDdgi, [switch] $AnalyzeOnly)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = [IO.Path]::GetFullPath((Join-Path $repo $OutputDirectory))
[IO.Directory]::CreateDirectory($output) | Out-Null
$exe = Join-Path $repo 'x64/Release/VulkanDesktop.exe'
$source = [IO.File]::ReadAllText((Join-Path $repo 'VulkanDesktop/TestFixtures/Gfx/Rendering/reflection.scene.json'))
$utf8 = [Text.UTF8Encoding]::new($false)
$cases = @('baseline','ssr','ssr-green','green-baseline','ssr-matte','matte-baseline',
    'ssr-motion','motion-baseline','ddgi-baseline','ddgi-red','ddgi-green','ddgi-green-baseline','ddgi-next',
    'ddgi-first','ddgi-staggered-first','ddgi-staggered','ddgi-staggered-next',
    'ddgi-wall-baseline','ddgi-wall-red','ddgi-wall-green','ddgi-wall-green-baseline')
if (-not $AnalyzeOnly) { foreach ($case in $cases) {
    $scene = $source | ConvertFrom-Json
    $lighting = @{shadowsEnabled=$false; iblEnabled=$true; iblIntensity=0.15; ssrEnabled=$false; ddgiEnabled=$false;
        ssrMaxRoughness=0.6; ssrMaxDistance=20; ssrThickness=0.08; ssrMaxSteps=128; ddgiIntensity=1; ddgiStaggeredUpdate=$false}
    $tuning = @{version=1; environment=@{ambientColor=@(0.05,0.05,0.05,1); sunlightColor=@(0,0,0,1); sunlightDirection=@(0,0,1,0)};
        lighting=$lighting; ao=@{enabled=$false; contactSoftEnabled=$false};
        post=@{taaEnabled=$false; bloomEnabled=$false; tonemapEnabled=$true; exposure=1};
        viewport=@{sunGizmo=$false; ddgiVolumeBounds=$false}}
    if ($case -like 'ssr*') { $lighting.ssrEnabled=$true }
    if ($case -like '*green*') { $scene.materials[1].emissiveFactor=@(0.01,4,0.01) }
    if ($case -like '*matte*') { $scene.materials[0].roughness=1 }
    if ($case -like 'ddgi*') {
        $lighting.iblEnabled=$false
        $scene.materials[0].metallic=0
        $scene.materials[0].roughness=1
        if ($case -notlike '*baseline') { $lighting.ddgiEnabled=$true }
    }
    if ($case -like '*staggered*') { $lighting.ddgiStaggeredUpdate=$true; $lighting.ddgiUpdateBudget=1 }
    if ($case -like '*wall*') {
        $scene.materials += [pscustomobject]@{id='wall'; shader='lit'; texture='white'; metallic=0; roughness=1; baseColor=@(0.5,0.5,0.5,1); doubleSided=$true}
        # A vertical occluder between the emitter and the near receiver surface.
        $scene.entities += [pscustomobject]@{logicalMesh='plane'; material='wall'; transform=@(4,0,0,0, 0,0,2.8,0, 0,-1,0,0, -2,0.3,0,1)}
    }
    $scenePath = Join-Path $output "$case.scene.json"
    $tuningPath = Join-Path $output "$case.tuning.json"
    $png = Join-Path $output "$case.png"
    $runtime = Join-Path $output "$case.runtime.txt"
    $config = Get-Content -Raw (Join-Path $repo 'Config/engine.bistro.json') | ConvertFrom-Json
    $config | Add-Member logFile $runtime -Force
    $configPath = Join-Path $output "$case.config.json"
    [IO.File]::WriteAllText($scenePath, ($scene | ConvertTo-Json -Depth 30), $utf8)
    [IO.File]::WriteAllText($tuningPath, ($tuning | ConvertTo-Json -Depth 30), $utf8)
    [IO.File]::WriteAllText($configPath, ($config | ConvertTo-Json -Depth 30), $utf8)
    $frame = if ($case -like '*first') {1} elseif ($case -like '*next') {121} else {120}
    $arguments = @('--lock-camera','--asset-root',$repo,'--config',$configPath,'--scene',$scenePath,'--tuning-file',$tuningPath,
        '--no-gpu-cull','--no-vsync','--validation','--width','800','--height','600',
        '--capture',$png,'--capture-frame',"$frame",'--smoke-frames',"$($frame+2)")
    if ($case -like '*motion*') { $arguments+=@('--camera-pan-per-frame','0.003') }
    Write-Host "[REFLECTION] $case"
    $oldPreference=$ErrorActionPreference
    $ErrorActionPreference='Continue'
    & $exe @arguments *> (Join-Path $output "$case.stdout.txt")
    $exitCode=$LASTEXITCODE
    $ErrorActionPreference=$oldPreference
    $log=[IO.File]::ReadAllText($runtime)
    if ($exitCode -ne 0 -or $log -match '\[ERROR\]' -or -not (Test-Path -LiteralPath $png)) { throw "Failed: $case" }
    if ($log -notmatch 'Debug utils messenger created' -or $log -notmatch 'Engine exited run loop normally') { throw "Missing validation/normal shutdown: $case" }
} }
# Reuse the PNG metrics implementation; the empty Bistro part set only loads its C# type.
& (Join-Path $PSScriptRoot 'Compare-BistroCaptures.ps1') -Directory $output
$metrics = [ordered]@{}
foreach ($pair in @(@('baseline','ssr'),@('green-baseline','ssr-green'),@('matte-baseline','ssr-matte'),
    @('motion-baseline','ssr-motion'),@('ddgi-baseline','ddgi-red'),@('ddgi-green-baseline','ddgi-green'),@('ddgi-red','ddgi-next'),
    @('ddgi-first','ddgi-staggered-first'),@('ddgi-staggered','ddgi-staggered-next'))) {
    $value=[BistroImageMetrics]::Compare((Join-Path $output "$($pair[0]).png"),(Join-Path $output "$($pair[1]).png"))
    $metrics["$($pair[0])/$($pair[1])"] = @{mae=$value[0]; changedPercent=$value[1]}
}
# The lower receiver region excludes direct emitter pixels and their tonemap response.
$response=[BistroImageMetrics]::IncrementalDifference((Join-Path $output 'ddgi-baseline.png'),(Join-Path $output 'ddgi-red.png'),
    (Join-Path $output 'ddgi-green-baseline.png'),(Join-Path $output 'ddgi-green.png'),0.65)
$wallResponse=[BistroImageMetrics]::IncrementalDifference((Join-Path $output 'ddgi-wall-baseline.png'),(Join-Path $output 'ddgi-wall-red.png'),
    (Join-Path $output 'ddgi-wall-green-baseline.png'),(Join-Path $output 'ddgi-wall-green.png'),0.65)
$ssrColorResponse=[BistroImageMetrics]::IncrementalDifference((Join-Path $output 'baseline.png'),(Join-Path $output 'ssr.png'),
    (Join-Path $output 'green-baseline.png'),(Join-Path $output 'ssr-green.png'),0.65)
$ddgiPassed=$response -gt 0.05
$ssrPassed=$metrics['baseline/ssr'].mae -ge 0.5 -and $metrics['green-baseline/ssr-green'].mae -ge 0.5 -and
    $metrics['matte-baseline/ssr-matte'].mae -le 0.01 -and $metrics['motion-baseline/ssr-motion'].mae -ge 0.5 -and $ssrColorResponse -ge 0.5
$report=@{comparisons=$metrics; ssrStatus=$(if ($ssrPassed) {'passed'} else {'failed'}); ssrEmitterColorResponseMae=$ssrColorResponse;
    ddgi=@{status=$(if ($ddgiPassed) {'radiance-passed-see-independent-visibility-acceptance'} else {'failed'});
        emitterColorResponseMae=$response; occludedEmitterColorResponseMae=$wallResponse; receiverTopFraction=0.65;
        radianceGate=$ddgiPassed; visibilityGate='covered by Scripts/Verify-Ddgi.ps1 (full-width blocker with identical volume)';
        bootstrapGate=($metrics['ddgi-first/ddgi-staggered-first'].mae -gt 0.05);
        reason='World-space BVH ray transport; strict first-frame budget leaves untouched probes invalid until updated.'}}
[IO.File]::WriteAllText((Join-Path $output 'acceptance-metrics.json'), ($report | ConvertTo-Json -Depth 10), $utf8)
if ($metrics['baseline/ssr'].mae -lt 0.5 -or $metrics['green-baseline/ssr-green'].mae -lt 0.5) {throw 'Mirror SSR does not respond to visible emitter radiance'}
if ($metrics['matte-baseline/ssr-matte'].mae -gt 0.01) {throw 'Matte surfaces incorrectly receive SSR'}
if ($metrics['motion-baseline/ssr-motion'].mae -lt 0.5) {throw 'Moving-camera SSR loses reflections'}
if ($ssrColorResponse -lt 0.5) {throw 'SSR receiver does not respond to reflected emitter color'}
if (-not $report.ddgi.bootstrapGate) {throw 'DDGI first-frame staggered budget is not observable'}
Write-Host "[REFLECTION] SSR gates passed. DDGI radiance gate=$ddgiPassed; response MAE=$response."
if ($RequireDdgi) {
    & (Join-Path $PSScriptRoot 'Verify-Ddgi.ps1') -OutputDirectory (Join-Path $OutputDirectory 'physical-ddgi')
}
