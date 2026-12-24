#Requires -Version 5.1
<#
.SYNOPSIS
  First-machine asset + tool bootstrap for SiriusEngine / VulkanDesktop.
.DESCRIPTION
  Idempotent. From repo root:

    powershell -ExecutionPolicy Bypass -File .\setup.ps1

  Default path:
    1) Ensure pinned local Vulkan SDK (Config/vulkan-sdk-version.txt) is installed
    2) Bootstrap .tools (FBX2glTF + DirectXTex texconv) when missing
    3) Ensure Sponza source / scene / .smesh blobs (Fetch + Import)
    4) Optionally import Bistro when -BistroSourceZip is provided

  Vendored IBL under Data/Environments/default is already in git (source HDR cache is ignored).
  Build / smoke: Docs/bootstrap.md ; Scripts/Verify-CI.ps1 ; Scripts/Verify-Smoke.ps1

.PARAMETER BistroSourceZip
  Path to NVIDIA ORCA Bistro_v5_2.zip (manual download; no stable anonymous URL).
.PARAMETER SkipVulkanSdk
  Do not install or verify the pinned local Vulkan SDK.
.PARAMETER SkipTools
  Do not download FBX2glTF / texconv into .tools/.
.PARAMETER SkipSponza
  Skip McGuire Sponza fetch + MeshImport blob bake.
.PARAMETER SkipBistro
  Skip Bistro even if -BistroSourceZip is set.
.PARAMETER SkipVerifyHint
  Suppress the post-setup Verify-CI / dogfood hint.
#>
param(
    [string]$RepoRoot = $PSScriptRoot,
    [string]$BistroSourceZip = "",
    [string]$Fbx2GltfExe = "",
    [switch]$SkipVulkanSdk,
    [switch]$SkipTools,
    [switch]$SkipSponza,
    [switch]$SkipBistro,
    [switch]$SkipVerifyHint
)

$ErrorActionPreference = "Stop"
$RepoRoot = ( Resolve-Path $RepoRoot ).Path
Set-Location $RepoRoot

function Write-Step {
    param( [string]$Message )
    Write-Host ""
    Write-Host ("=== {0} ===" -f $Message) -ForegroundColor Cyan
}

function Ensure-Dir {
    param( [string]$Path )
    New-Item -ItemType Directory -Force -Path $Path | Out-Null
}

function Invoke-RepoScript {
    param( [string]$RelativePath, [hashtable]$Params = @{} )
    $script = Join-Path $RepoRoot $RelativePath
    if ( -not ( Test-Path $script ) ) { throw "Missing script: $script" }
    & $script @Params
    if ( $null -ne $LASTEXITCODE -and $LASTEXITCODE -ne 0 ) {
        throw ("{0} failed (exit {1})" -f $RelativePath, $LASTEXITCODE)
    }
}

function Test-IblReady {
    $envDir = Join-Path $RepoRoot "Data\Environments\default"
    $need = @(
        "manifest.json",
        "brdf_lut.png",
        "irradiance\posx.png",
        "sky\posx.png"
    )
    foreach ( $n in $need ) {
        if ( -not ( Test-Path ( Join-Path $envDir $n ) ) ) { return $false }
    }
    return $true
}

function Install-Fbx2Gltf {
    $toolsRoot = Join-Path $RepoRoot ".tools\FBX2glTF"
    $candidates = @(
        ( Join-Path $toolsRoot "FBX2glTF-windows-x86_64\FBX2glTF-windows-x86_64.exe" ),
        ( Join-Path $toolsRoot "FBX2glTF-windows-x86_64.exe" ),
        ( Join-Path $toolsRoot "FBX2glTF-windows-x64.exe" )
    )
    foreach ( $c in $candidates ) {
        if ( Test-Path $c ) { return ( Resolve-Path $c ).Path }
    }
    if ( $Fbx2GltfExe -and ( Test-Path $Fbx2GltfExe ) ) { return ( Resolve-Path $Fbx2GltfExe ).Path }

    Ensure-Dir $toolsRoot
    $zipUrl  = "https://github.com/godotengine/FBX2glTF/releases/download/v0.13.1/FBX2glTF-windows-x86_64.zip"
    $zipPath = Join-Path $env:TEMP "FBX2glTF-windows-x86_64.zip"
    Write-Host "SETUP: Downloading FBX2glTF v0.13.1..."
    Invoke-WebRequest -Uri $zipUrl -OutFile $zipPath -UseBasicParsing
    Expand-Archive -Path $zipPath -DestinationPath $toolsRoot -Force
    foreach ( $c in $candidates ) {
        if ( Test-Path $c ) { return ( Resolve-Path $c ).Path }
    }
    $found = Get-ChildItem -Path $toolsRoot -Recurse -Filter "FBX2glTF*.exe" -ErrorAction SilentlyContinue |
        Select-Object -First 1 -ExpandProperty FullName
    if ( $found ) { return $found }
    throw "FBX2glTF install failed under $toolsRoot"
}

function Install-Texconv {
    $dst = Join-Path $RepoRoot ".tools\DirectXTex\texconv.exe"
    if ( Test-Path $dst ) { return ( Resolve-Path $dst ).Path }

    Ensure-Dir ( Split-Path $dst -Parent )
    $url = "https://github.com/microsoft/DirectXTex/releases/download/may2026/texconv.exe"
    Write-Host "SETUP: Downloading DirectXTex texconv (may2026)..."
    Invoke-WebRequest -Uri $url -OutFile $dst -UseBasicParsing
    if ( -not ( Test-Path $dst ) ) { throw "texconv download failed: $dst" }
    return ( Resolve-Path $dst ).Path
}

Write-Host ("SiriusEngine setup - repo: {0}" -f $RepoRoot)

if ( -not ( Test-Path ( Join-Path $RepoRoot "VulkanDesktop.sln" ) ) ) {
    throw "Run setup.ps1 from the repository root (VulkanDesktop.sln missing)."
}

# --- Vulkan SDK (local install pinned by Config/vulkan-sdk-version.txt) ---
if ( -not $SkipVulkanSdk ) {
    Write-Step "Ensure local Vulkan SDK"
    Invoke-RepoScript "Scripts\Ensure-VulkanSdk.ps1" @{ RepoRoot = $RepoRoot }
}
else {
    Write-Host "SETUP: SkipVulkanSdk - expecting existing VULKAN_SDK environment variable"
}

# --- Tools (.tools is gitignored) ---
if ( -not $SkipTools ) {
    Write-Step "Bootstrap offline tools (.tools)"
    $fbx = Install-Fbx2Gltf
    $tex = Install-Texconv
    Write-Host ("SETUP: FBX2glTF: {0}" -f $fbx)
    Write-Host ("SETUP: texconv:  {0}" -f $tex)
}
else {
    Write-Host "SETUP: SkipTools - expecting existing .tools/FBX2glTF and .tools/DirectXTex/texconv.exe"
}

# --- IBL (committed baked maps; source HDR is gitignored) ---
Write-Step "Check default IBL"
if ( Test-IblReady ) {
    Write-Host "SETUP: Data/Environments/default looks ready."
}
else {
    Write-Host "SETUP: WARN - baked IBL maps missing under Data/Environments/default." -ForegroundColor Yellow
    Write-Host "         Rebuild with: powershell -File Scripts/Generate-DefaultIblAssets.ps1 (needs Python + numpy)."
}

# --- Sponza ---
if ( -not $SkipSponza ) {
    Write-Step "Sponza (McGuire)"
    Invoke-RepoScript "Scripts\Fetch-SponzaMcGuire.ps1"
}
else {
    Write-Host "SETUP: SkipSponza"
}

# --- Bistro (optional; ORCA zip is manual) ---
$wantBistro = ( -not $SkipBistro ) -and $BistroSourceZip -and ( Test-Path $BistroSourceZip )
if ( $wantBistro ) {
    Write-Step "Bistro ORCA (Interior + Exterior, DDS)"
    $fbxExe = if ( $Fbx2GltfExe ) { $Fbx2GltfExe } else { Install-Fbx2Gltf }
    Invoke-RepoScript "Scripts\Fetch-BistroOrca.ps1" @{
        SourceZip   = $BistroSourceZip
        Fbx2GltfExe = $fbxExe
        Parts       = "Both"
    }
    Invoke-RepoScript "Scripts\Generate-BistroScene.ps1" @{ Parts = "Both" }
}
elseif ( -not $SkipBistro ) {
    Write-Step "Bistro (optional)"
    Write-Host "SETUP: Skipped - pass -BistroSourceZip path\to\Bistro_v5_2.zip after downloading from"
    Write-Host "         https://developer.nvidia.com/orca/amazon-lumberyard-bistro (CC-BY 4.0)."
    if ( Test-Path ( Join-Path $RepoRoot "Data\Scenes\bistro.json" ) ) {
        Write-Host "SETUP: Local Data/Scenes/bistro.json already exists."
    }
}

Write-Step "Setup complete"
Write-Host "Next:"
Write-Host "  1. Build Debug|x64 (Docs/bootstrap.md) or: powershell -File Scripts/Verify-CI.ps1"
Write-Host "  2. Smoke: powershell -File Scripts/Verify-Smoke.ps1"
Write-Host "  3. Quality regression: powershell -File Scripts/Verify-RendererQuality.ps1"
if ( Test-Path ( Join-Path $RepoRoot "Data\Scenes\bistro.json" ) ) {
    Write-Host "  4. Dogfood Bistro:"
    Write-Host ("       .\x64\Debug\VulkanDesktop.exe --asset-root `"{0}`" --config Config/engine.bistro.json" -f $RepoRoot)
}

if ( -not $SkipVerifyHint ) {
    Write-Host ""
    Write-Host "Toolchain / logs: Docs/bootstrap.md ; CLI: Docs/CLI.md" -ForegroundColor DarkGray
}

exit 0
