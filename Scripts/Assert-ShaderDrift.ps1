#Requires -Version 5.1
<#
.SYNOPSIS
  Regenerate shaders via CompileShader_Glslc.bat and fail if committed outputs drift.
#>
[CmdletBinding()]
param(
    [string] $RepoRoot = "",
    [switch] $WorkingTree
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($RepoRoot)) {
    $RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
} else {
    $RepoRoot = (Resolve-Path $RepoRoot).Path
}

$bat = Join-Path $RepoRoot "VulkanDesktop\Shader\CompileShader_Glslc.bat"
if (-not (Test-Path $bat)) {
    throw "Shader compile script not found: $bat"
}

function Get-ArtifactHashes {
    $result = @{}
    $artifacts = @(Get-ChildItem (Join-Path $RepoRoot "VulkanDesktop/Shader_Generated") -File | Where-Object { $_.Extension -eq '.spv' -or $_.Name -like 'reflection_*.json' })
    $artifacts += Get-ChildItem (Join-Path $RepoRoot "VulkanDesktop/Shader") -Filter 'DescriptorContract_*.json' -File
    foreach ($artifact in $artifacts) { $result[$artifact.FullName] = (Get-FileHash $artifact.FullName -Algorithm SHA256).Hash }
    return $result
}

if ($WorkingTree) { $before = Get-ArtifactHashes }
Write-Host "Running CompileShader_Glslc.bat ..."
cmd /c "call `"$bat`""
if ($LASTEXITCODE -ne 0) {
    throw "CompileShader_Glslc.bat failed with exit $LASTEXITCODE"
}

if ($WorkingTree) {
    $after = Get-ArtifactHashes
    $different = @(@($before.Keys) + @($after.Keys) | Select-Object -Unique | Where-Object { $before[$_] -ne $after[$_] })
    if ($different.Count -gt 0) {
        throw "Working-tree shader outputs changed during regeneration: $($different -join ', ')"
    }
    Write-Host "Shader regeneration matches the working-tree snapshot." -ForegroundColor Green
    exit 0
}

$gen = Join-Path $RepoRoot "VulkanDesktop\Shader_Generated"
$patterns = @(
    "*.spv",
    "reflection_*.json",
    "DescriptorContract_LitBatch.json",
    "DescriptorContract_LitBindless.json"
)

$paths = @()
foreach ($pat in $patterns) {
    $paths += Get-ChildItem -Path $gen -Filter $pat -File -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
}

if ($paths.Count -eq 0) {
    throw "No shader generated artifacts under $gen"
}

Push-Location $RepoRoot
try {
    & git diff --exit-code -- $paths
    $exit = $LASTEXITCODE
} finally {
    Pop-Location
}

if ($exit -ne 0) {
    Write-Host "Shader drift detected. Regenerate locally and commit, or fix GLSL:" -ForegroundColor Red
    & git diff --stat -- $paths
    exit 1
}

Write-Host "Shader outputs match committed tree." -ForegroundColor Green
exit 0
