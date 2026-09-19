#Requires -Version 5.1
<#
.SYNOPSIS
  GPU image regressions: cutout shadows, batch/bindless parity, CSM counts, TAA/Bloom exposure.
  Uses isolated tuning files and procedural fixtures; never modifies user-tuning.json.+#>
[CmdletBinding()]
param([string] $RepoRoot = '', [switch] $NoValidation)
$ErrorActionPreference = 'Stop'
if (!$RepoRoot) { $RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path }
$exe = Join-Path $RepoRoot 'x64/Debug/VulkanDesktop.exe'
$fixture = Join-Path $RepoRoot 'VulkanDesktop/TestFixtures/Gfx/Rendering'
$output = Join-Path $RepoRoot 'Logs/RendererQuality'
New-Item -ItemType Directory -Force $output | Out-Null
$baseScene = Get-Content (Join-Path $fixture 'scene.json') -Raw
$baseTuning = Get-Content (Join-Path $fixture 'tuning.json') -Raw
$utf8 = New-Object System.Text.UTF8Encoding($false)
$validationArg = if ($NoValidation) { '--no-validation' } else { '--validation' }

function Invoke-QualityCase([string] $Name, [string] $AlphaMode = 'mask', [bool] $Shadows = $true,
                            [int] $Cascades = 2, [bool] $Post = $false, [double] $Exposure = 1,
                            [bool] $GpuCull = $false) {
    $scene = $baseScene | ConvertFrom-Json
    $scene.materials[1].alphaMode = $AlphaMode
    $tuning = $baseTuning | ConvertFrom-Json
    $tuning.lighting.shadowsEnabled = $Shadows
    $tuning.lighting.cascadeCount = $Cascades
    $tuning.post.taaEnabled = $Post
    $tuning.post.bloomEnabled = $Post
    $tuning.post.exposure = $Exposure
    $tuning.post | Add-Member -NotePropertyName bloomThreshold -NotePropertyValue 0.1
    $tuning.post | Add-Member -NotePropertyName bloomSoftKnee -NotePropertyValue 0.5
    $scenePath = Join-Path $output "$Name.scene.json"
    $tuningPath = Join-Path $output "$Name.tuning.json"
    $png = Join-Path $output "$Name.png"
    [IO.File]::WriteAllText($scenePath, ($scene | ConvertTo-Json -Depth 20), $utf8)
    [IO.File]::WriteAllText($tuningPath, ($tuning | ConvertTo-Json -Depth 20), $utf8)
    if (Test-Path -LiteralPath $png) { Remove-Item -LiteralPath $png }
    $args = @('--asset-root', $RepoRoot, '--scene', $scenePath, '--tuning-file', $tuningPath,
              '--width', '800', '--height', '600', '--capture', $png, '--capture-frame', '32',
              '--smoke-frames', '34', '--no-demo-rotate', $validationArg)
    if ($GpuCull) { $args += '--gpu-cull' }
    # Windows PowerShell treats ordinary native stderr logging as ErrorRecords.
    $savedPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        & $exe @args *> (Join-Path $output "$Name.console.txt")
        $engineExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = $savedPreference }
    $runtime = Join-Path $RepoRoot 'Logs/engine_runtime_log.txt'
    Copy-Item -LiteralPath $runtime -Destination (Join-Path $output "$Name.runtime.txt")
    if ($engineExit -ne 0 -or !(Test-Path -LiteralPath $png)) { throw "$Name failed: exit $engineExit or missing capture" }
    if (Select-String -LiteralPath $runtime -Pattern '\[ERROR\]' -Quiet) { throw "$Name logged errors; see $output" }
    if (!$NoValidation -and !(Select-String -LiteralPath $runtime -Pattern 'Requested validation layer present: VK_LAYER_KHRONOS_validation' -Quiet)) {
        throw 'Validation layer was not available'
    }
    Write-Host "Rendered $Name" -ForegroundColor Cyan
}

Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
public static class RendererQualityPixels {
    public static double Difference(string a, string b) {
        using(var x = new Bitmap(a)) using(var y = new Bitmap(b)) {
            if(x.Size != y.Size) throw new Exception("Capture dimensions differ");
            double total = 0;
            for(int j=0;j<x.Height;j++) for(int i=0;i<x.Width;i++) {
                var p=x.GetPixel(i,j); var q=y.GetPixel(i,j);
                total += Math.Abs(p.R-q.R)+Math.Abs(p.G-q.G)+Math.Abs(p.B-q.B);
            }
            return total/(x.Width*x.Height*3.0);
        }
    }
    public static int ShadowPixels(string shadow, string unshadowed) {
        using(var x = new Bitmap(shadow)) using(var y = new Bitmap(unshadowed)) {
            int count=0;
            for(int j=0;j<x.Height;j++) for(int i=0;i<x.Width;i++) {
                var p=x.GetPixel(i,j); var q=y.GetPixel(i,j);
                if(q.R-p.R > 30 && q.G-p.G > 30 && q.B-p.B > 30) count++;
            }
            return count;
        }
    }
    public static int MaxRgb(string path) {
        using(var x=new Bitmap(path)) {
            int value=0;
            for(int j=0;j<x.Height;j++) for(int i=0;i<x.Width;i++) {
                var p=x.GetPixel(i,j); value=Math.Max(value, Math.Max(p.R,Math.Max(p.G,p.B)));
            }
            return value;
        }
    }
}
'@

$oldBatch = $env:FORCE_MATERIAL_BATCH
try {
    $env:FORCE_MATERIAL_BATCH = '0'
    Invoke-QualityCase -Name 'mask'
    Invoke-QualityCase -Name 'mask-no-shadow' -Shadows $false
    Invoke-QualityCase -Name 'opaque' -AlphaMode 'opaque'
    Invoke-QualityCase -Name 'opaque-no-shadow' -AlphaMode 'opaque' -Shadows $false
    Invoke-QualityCase -Name 'cascade1' -Cascades 1
    Invoke-QualityCase -Name 'cascade4' -Cascades 4
    Invoke-QualityCase -Name 'gpu-cull' -GpuCull $true
    Invoke-QualityCase -Name 'taa-bloom' -Post $true
    Invoke-QualityCase -Name 'zero-exposure' -Post $true -Exposure 0
    $env:FORCE_MATERIAL_BATCH = '1'
    Invoke-QualityCase -Name 'batch'
} finally { $env:FORCE_MATERIAL_BATCH = $oldBatch }

$mask = [RendererQualityPixels]::ShadowPixels("$output/mask.png", "$output/mask-no-shadow.png")
$opaque = [RendererQualityPixels]::ShadowPixels("$output/opaque.png", "$output/opaque-no-shadow.png")
$batchError = [RendererQualityPixels]::Difference("$output/mask.png", "$output/batch.png")
$cullError = [RendererQualityPixels]::Difference("$output/mask.png", "$output/gpu-cull.png")
if ($mask -lt 100) { throw "Missing cutout shadows: only $mask shadow pixels" }
if ($opaque -lt $mask * 1.3) { throw "MASK shadows do not show holes: mask=$mask opaque=$opaque" }
if ($batchError -gt 1.0 -or $cullError -gt 1.0) { throw "Render path mismatch: batch MAE=$batchError, cull MAE=$cullError" }
foreach ($name in @('cascade1', 'cascade4')) {
    $count = [RendererQualityPixels]::ShadowPixels("$output/$name.png", "$output/mask-no-shadow.png")
    if ($count -lt 100) { throw "$name lost the shadow" }
}
if ([RendererQualityPixels]::MaxRgb("$output/zero-exposure.png") -ne 0) { throw 'Bloom must also become black at zero exposure' }
if ([RendererQualityPixels]::MaxRgb("$output/taa-bloom.png") -lt 100) { throw 'TAA/Bloom output is unexpectedly dark' }
$summary = "PASS: mask shadow pixels=$mask; opaque=$opaque; batch MAE=$batchError; GPU cull MAE=$cullError; CSM 1/2/4 and TAA/Bloom exposure passed."
[IO.File]::WriteAllText((Join-Path $output 'summary.txt'), $summary, $utf8)
Write-Host $summary -ForegroundColor Green
