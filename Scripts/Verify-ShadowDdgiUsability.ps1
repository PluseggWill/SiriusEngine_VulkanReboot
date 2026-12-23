#Requires -Version 5.1
[CmdletBinding()]
param(
    [ValidateSet('before', 'after')] [string] $Stage = 'after',
    [string[]] $Cases = @('bistro-off', 'bistro-on', 'bistro-gi', 'shadow-floor', 'shadow-street'),
    [int[]] $Frames = @(240)
)

$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$output = Join-Path $repo "Logs/ShadowDdgiUsability/$Stage"
[IO.Directory]::CreateDirectory($output) | Out-Null
$encoding = New-Object Text.UTF8Encoding($false)
$previousValidation = $env:VK_LAYER_ENABLES
$env:VK_LAYER_ENABLES = 'VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT'

function New-ConstantEnvironment {
    # Match a linear irradiance/prefilter cube to an sRGB sky cube. This makes
    # doubled/missing sky energy observable without depending on the HDRI bake.
    Add-Type -AssemblyName System.Drawing
    $directory = Join-Path $output 'constant-environment'
    foreach ($cube in @('sky', 'irradiance', 'prefilter')) {
        $cubeDirectory = Join-Path $directory $cube
        [IO.Directory]::CreateDirectory($cubeDirectory) | Out-Null
        $value = if ($cube -eq 'sky') { 128 } else { 55 }
        $image = New-Object Drawing.Bitmap(8, 8)
        $graphics = [Drawing.Graphics]::FromImage($image)
        try {
            $graphics.Clear([Drawing.Color]::FromArgb(255, $value, $value, $value))
            foreach ($face in @('posx', 'negx', 'posy', 'negy', 'posz', 'negz')) {
                $image.Save((Join-Path $cubeDirectory "$face.png"), [Drawing.Imaging.ImageFormat]::Png)
            }
        } finally {
            $graphics.Dispose()
            $image.Dispose()
        }
    }

    # A zero BRDF LUT removes specular IBL from this diffuse transport fixture.
    $lut = New-Object Drawing.Bitmap(8, 8)
    try { $lut.Save((Join-Path $directory 'brdf.png'), [Drawing.Imaging.ImageFormat]::Png) }
    finally { $lut.Dispose() }
    $manifest = @{ irradiance = 'irradiance'; prefilter = 'prefilter'; sky = 'sky'; brdfLut = 'brdf.png' }
    [IO.File]::WriteAllText((Join-Path $directory 'manifest.json'), ($manifest | ConvertTo-Json), $encoding)
    return $directory
}

try {
    foreach ($case in $Cases) {
        # Start from the user's actual settings, with separate test files and logs.
        $tuning = Get-Content -Raw (Join-Path $repo 'Config/user-tuning.json') | ConvertFrom-Json
        $tuning.viewport.sunGizmo = $false
        $tuning.viewport.ddgiVolumeBounds = $false
        $tuning.lighting.ddgiEnabled = ($case -like '*-on' -or $case -like '*-gi')
        $tuning.lighting.ddgiDebugOverlay = if ($case -like '*-gi') { 1 } else { 0 }

        $environment = $null
        if ($case -like 'sky-*') {
            $environment = New-ConstantEnvironment
            $scene = Get-Content -Raw (Join-Path $repo 'VulkanDesktop/TestFixtures/Gfx/Rendering/scene.json') | ConvertFrom-Json
            $scene.entities = @($scene.entities[0])
            $scene.cameras[0].eye = @(0, -2, 1.6)
            $scene.cameras[0].center = @(0, 1, 0)
            $scene.materials += [pscustomobject]@{
                id = 'absorber'; shader = 'lit'; texture = 'white'; roughness = 1
                baseColor = @(0, 0, 0, 1); doubleSided = $true
            }
            if ($case -like 'sky-box*') {
                # A fully closed, absorbing room must receive no sky diffuse GI.
                $walls = @(
                    @(12,0,0,0, 0,0,3,0, 0,-1,0,0, -6,6,0,1),
                    @(12,0,0,0, 0,0,3,0, 0,-1,0,0, -6,-6,0,1),
                    @(0,12,0,0, 0,0,3,0, 1,0,0,0, 6,-6,0,1),
                    @(0,12,0,0, 0,0,3,0, 1,0,0,0, -6,-6,0,1),
                    @(12,0,0,0, 0,12,0,0, 0,0,-1,0, -6,-6,3,1)
                )
                foreach ($transform in $walls) {
                    $scene.entities += [pscustomobject]@{ logicalMesh = 'plane'; material = 'absorber'; transform = $transform }
                }
            }
            $tuning.lighting = [pscustomobject]@{
                ddgiEnabled = !($case -like '*-off'); ddgiIntensity = 1; ddgiAutoFitVolume = $false
                ddgiHistoryBlend = 0.9; ddgiStaggeredUpdate = $false; ddgiUpdateBudget = 64
                ddgiProbeCountX = 4; ddgiProbeCountY = 4; ddgiProbeCountZ = 4
                ddgiVolumeCenter = @(0, 0, 1.5); ddgiVolumeExtents = @(4, 4, 1.2)
                ddgiDebugOverlay = 0; iblEnabled = $true; iblIntensity = 1; shadowsEnabled = $false; ssrEnabled = $false
            }
            if ($case -eq 'sky-zero') { $tuning.lighting.ddgiIntensity = 0 }
            $tuning.environment.ambientColor = @(0, 0, 0, 1)
            $tuning.environment.sunlightColor = @(0, 0, 0, 1)
            $tuning.ao.enabled = $false
            $tuning.ao.contactSoftEnabled = $false
            $tuning.post.taaEnabled = $false
            $tuning.post.bloomEnabled = $false
        } elseif ($case -like 'shadow-floor*') {
            $scene = Get-Content -Raw (Join-Path $repo 'VulkanDesktop/TestFixtures/Gfx/Rendering/scene.json') | ConvertFrom-Json
            # A sloping, unoccluded receiver at large coordinates exposes half-float acne.
            $scene.entities = @($scene.entities[0])
            $scene.entities[0].transform[2] = 1.5
            $scene.entities[0].transform[12] += 100
            $scene.entities[0].transform[13] += 100
            $scene.cameras[0].eye = @(107, 90, 8)
            $scene.cameras[0].center = @(100, 100, 0.75)
            $tuning.ao.enabled = $false
            $tuning.ao.contactSoftEnabled = $false
            $tuning.post.taaEnabled = $false
            $tuning.post.bloomEnabled = $false
            $tuning.post.exposure = 0.5
            $tuning.lighting.iblEnabled = $false
            $tuning.environment.ambientColor = @(0, 0, 0, 1)
        } else {
            $scene = Get-Content -Raw (Join-Path $repo 'Data/Scenes/bistro_batched.json') | ConvertFrom-Json
            if ($case -like '*street*') {
                $scene.cameras = @($scene.cameras[2])
            }
            if ($case -like 'shadow-street*') {
                $tuning.post.taaEnabled = $false
                $tuning.post.bloomEnabled = $false
                $tuning.ao.enabled = $false
                $tuning.ao.contactSoftEnabled = $false
            }
        }

        if ($case -like '*-clear') {
            $tuning.lighting.shadowsEnabled = $false
        }


        $scenePath = Join-Path $output "$case.scene.json"
        $tuningPath = Join-Path $output "$case.tuning.json"
        [IO.File]::WriteAllText($scenePath, ($scene | ConvertTo-Json -Depth 40), $encoding)
        [IO.File]::WriteAllText($tuningPath, ($tuning | ConvertTo-Json -Depth 40), $encoding)

        foreach ($frame in $Frames) {
            $name = "$case-$frame"
            $runtime = Join-Path $output "$name.runtime.txt"
            $config = Get-Content -Raw (Join-Path $repo 'Config/engine.bistro.json') | ConvertFrom-Json
            if ($environment) { $config.lighting.environment = $environment }
            $config | Add-Member logFile $runtime -Force
            $configPath = Join-Path $output "$name.config.json"
            [IO.File]::WriteAllText($configPath, ($config | ConvertTo-Json -Depth 20), $encoding)

            $arguments = @('--lock-camera', '--asset-root', $repo, '--config', $configPath,
                '--scene', $scenePath, '--tuning-file', $tuningPath, '--validation', '--no-vsync',
                '--width', '1280', '--height', '720', '--no-demo-rotate',
                '--capture', (Join-Path $output "$name.png"), '--capture-frame', "$frame",
                '--smoke-frames', "$($frame + 2)", '--perf-log', (Join-Path $output "$name.perf.jsonl"))
            if ($Frames.Count -gt 1) { $arguments += @('--camera-pan-per-frame', '0.001') }

            Write-Host "[Shadow/DDGI usability] $Stage/$name"
            $ErrorActionPreference = 'Continue'
            & (Join-Path $repo 'x64/Release/VulkanDesktop.exe') @arguments *> (Join-Path $output "$name.console.txt")
            $engineExit = $LASTEXITCODE
            $ErrorActionPreference = 'Stop'

            if ($engineExit -ne 0 -or !(Test-Path (Join-Path $output "$name.png"))) {
                throw "$name failed with exit $engineExit / missing capture"
            }
            if (Select-String -LiteralPath $runtime -Pattern '\[ERROR\]' -Quiet) {
                throw "$name logged a runtime/validation error"
            }
        }
    }
} finally {
    $env:VK_LAYER_ENABLES = $previousValidation
}
