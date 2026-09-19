#Requires -Version 5.1
<#
.SYNOPSIS
  MeshImport Bistro glTF (DDS textures) -> .smesh + scene JSON.
.DESCRIPTION
  Expects Data/Models/bistro/gltf/interior|exterior from Fetch-BistroOrca.ps1.
  Keeps BC DDS (engine Util_DdsDecode / Vk_TextureLoader). Optional --tex-max via texconv.
  Writes:
    Data/Scenes/bistro_interior.json
    Data/Scenes/bistro_exterior.json
    Data/Scenes/bistro.json          (combined, default dogfood)
    Config/engine.bistro.json        -> bistro.json
#>
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path,
    [int]$TexMax = 1024,
    [ValidateSet( "Both", "Interior", "Exterior" )]
    [string]$Parts = "Both",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$buildBat = Join-Path $RepoRoot "VulkanDesktop\Tools\MeshImport\BuildMeshImport.bat"
$exe      = Join-Path $RepoRoot "VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe"
$texconv  = Join-Path $RepoRoot ".tools\DirectXTex\texconv.exe"
$credits  = Join-Path $RepoRoot "Data\Models\bistro\CREDITS.md"
$outConfig = Join-Path $RepoRoot "Config\engine.bistro.json"

if ( -not $SkipBuild ) {
    # Force rebuild when sources change
    & cmd /c "`"$buildBat`""
    if ( $LASTEXITCODE -ne 0 ) { throw "BuildMeshImport.bat failed ($LASTEXITCODE)" }
}
if ( -not ( Test-Path $exe ) ) { throw "Missing MeshImport.exe at $exe" }

function To-RepoRel([string]$AbsPath) {
    $full = [System.IO.Path]::GetFullPath( $AbsPath )
    $root = [System.IO.Path]::GetFullPath( $RepoRoot ).TrimEnd( '\', '/' )
    if ( $full.StartsWith( $root, [System.StringComparison]::OrdinalIgnoreCase ) ) {
        return ( $full.Substring( $root.Length ).TrimStart( '\', '/' ) -replace '\\', '/' )
    }
    return ( $AbsPath -replace '\\', '/' )
}

function Find-Gltf {
    param( [string]$Part )
    $cands = @(
        (Join-Path $RepoRoot "Data\Models\bistro\gltf\$Part\Bistro$Part.gltf"),
        (Join-Path $RepoRoot "Data\Models\bistro\gltf\$Part\Bistro$($Part)_out\Bistro$Part.gltf")
    )
    if ( $Part -eq "Interior" ) {
        $cands += @(
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\interior\BistroInterior.gltf"),
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\BistroInterior.gltf"),
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\BistroInterior_out\BistroInterior.gltf")
        )
    }
    if ( $Part -eq "Exterior" ) {
        $cands += @(
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\exterior\BistroExterior.gltf"),
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\BistroExterior.gltf"),
            (Join-Path $RepoRoot "Data\Models\bistro\gltf\BistroExterior_out\BistroExterior.gltf")
        )
    }
    foreach ( $p in $cands ) {
        if ( Test-Path $p ) { return (Resolve-Path $p).Path }
    }
    return $null
}

function Ensure-GltfUsesDds {
    param( [string]$GltfPath )
    $dir  = Split-Path $GltfPath -Parent
    $text = [IO.File]::ReadAllText( $GltfPath )
    if ( $text -notmatch '\.png"' ) { return }
    $missing = @()
    [regex]::Matches( $text, '"([^"]+)\.png"' ) | ForEach-Object {
        $leaf = [IO.Path]::GetFileName( $_.Groups[1].Value ) + ".dds"
        if ( -not ( Test-Path ( Join-Path $dir $leaf ) ) ) { $missing += $leaf }
    }
    if ( $missing.Count -gt 0 ) {
        throw "glTF references PNG but sibling DDS missing (first: $($missing[0])). Re-run Fetch-BistroOrca.ps1."
    }
    $new = $text -replace '\.png"', '.dds"'
    [IO.File]::WriteAllText( $GltfPath, $new )
    Write-Host "[BISTRO] Rewrote texture URIs to .dds in $GltfPath"
}

function Prefix-Ids {
    param( $Frag, [string]$Prefix )
    foreach ( $m in $Frag.meshes ) { $m.id = "$Prefix$($m.id)" }
    foreach ( $t in $Frag.textures ) { $t.id = "$Prefix$($t.id)" }
    foreach ( $mat in $Frag.materials ) {
        $mat.id = "$Prefix$($mat.id)"
        if ( $mat.texture ) { $mat.texture = "$Prefix$($mat.texture)" }
        foreach ($channel in @('normalTexture','ormTexture','emissiveTexture','occlusionTexture')) {
            if ($mat.PSObject.Properties[$channel] -and $mat.$channel) { $mat.$channel = "$Prefix$($mat.$channel)" }
        }
    }
    foreach ( $lm in $Frag.logicalMeshes ) {
        $lm.id = "$Prefix$($lm.id)"
        $lm.lodMeshes = @( $lm.lodMeshes | ForEach-Object { "$Prefix$_" } )
    }
    foreach ( $e in $Frag.entities ) {
        $e.logicalMesh = "$Prefix$($e.logicalMesh)"
        $e.material = "$Prefix$($e.material)"
    }
}

function Import-Part {
    param(
        [string]$PartName,   # Interior | Exterior
        [string]$GltfPath,
        [string]$ImportedSubdir,
        [string]$IdPrefix
    )
    Ensure-GltfUsesDds -GltfPath $GltfPath
    & python (Join-Path $PSScriptRoot 'Restore-BistroMaterials.py') --fbx (Join-Path $RepoRoot "Data/Models/bistro/source/Bistro_v5_2/Bistro$PartName.fbx") --target $GltfPath | ForEach-Object { Write-Host $_ }
    if ($LASTEXITCODE -ne 0) { throw 'FBX material metadata restoration failed' }
    # FBX2glTF drops the ORCA packed specular maps; restore the referenced companions
    # from the original archive before MeshImport applies the documented ORM contract.
    $sourceTextures = Join-Path $RepoRoot 'Data/Models/bistro/source/Bistro_v5_2/Textures'
    $gltf = Get-Content -Raw -LiteralPath $GltfPath | ConvertFrom-Json
    foreach ($image in $gltf.images) {
        if ($image.uri -match '^(.*)_BaseColor\.dds$') {
            $stem = $Matches[1]
            foreach ($suffix in @('_Specular.dds','_Emissive.dds')) {
                $source = Join-Path $sourceTextures ($stem + $suffix)
                if (Test-Path -LiteralPath $source) {
                    Copy-Item -LiteralPath $source -Destination (Join-Path (Split-Path $GltfPath) ($stem + $suffix)) -Force
                }
            }
        }
    }
    $outDir = Join-Path $RepoRoot "Data\Models\bistro\imported\$ImportedSubdir"
    $importRoot = [IO.Path]::GetFullPath((Join-Path $RepoRoot 'Data/Models/bistro/imported')) + [IO.Path]::DirectorySeparatorChar
    $resolvedOutDir = [IO.Path]::GetFullPath($outDir)
    if (-not $resolvedOutDir.StartsWith($importRoot, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Import output escaped Bistro imported directory: $resolvedOutDir"
    }
    if ( Test-Path -LiteralPath $resolvedOutDir ) { Remove-Item -LiteralPath $resolvedOutDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $outDir | Out-Null
    $fragment = Join-Path $env:TEMP "bistro_${ImportedSubdir}_fragment.json"

    $args = @(
        "--input", $GltfPath,
        "--out-dir", $outDir,
        "--tex-max", "$TexMax",
        "--axis-y-up-to-z-up",
        "--orca-bistro",
        "--scene-out", $fragment
    )
    if ( Test-Path $texconv ) {
        $args += @( "--texconv", $texconv )
    }
    Write-Host "[BISTRO] MeshImport $PartName (DDS) tex-max=$TexMax"
    # Keep native progress output out of the function's scene-fragment return value.
    & $exe @args | ForEach-Object { Write-Host $_ }
    if ( $LASTEXITCODE -ne 0 ) { throw "MeshImport failed for $PartName ($LASTEXITCODE)" }

    $frag = Get-Content -Raw -Path $fragment | ConvertFrom-Json
    foreach ( $m in $frag.meshes ) { $m.path = To-RepoRel $m.path }
    foreach ( $t in $frag.textures ) { $t.path = To-RepoRel $t.path }
    if ( $IdPrefix ) { Prefix-Ids -Frag $frag -Prefix $IdPrefix }
    Write-Host "[BISTRO] $PartName meshes=$($frag.meshes.Count) materials=$($frag.materials.Count) textures=$($frag.textures.Count)"
    return $frag
}

function Write-Scene {
    param(
        [string]$Name,
        [string]$OutPath,
        $Meshes,
        $LogicalMeshes,
        $Textures,
        $Materials,
        $Entities,
        $Cameras
    )
    $shaders = [ordered]@{
        lit = [ordered]@{
            vert = "VulkanDesktop/Shader_Generated/TriangleVert.spv"
            frag = "VulkanDesktop/Shader_Generated/TrianglePix.spv"
        }
    }
    $scene = [ordered]@{
        version = 1
        name = $Name
        shaders = $shaders
        meshes = @($Meshes)
        logicalMeshes = @($LogicalMeshes)
        textures = @($Textures)
        materials = @($Materials)
        entities = @($Entities)
        cameras = @($Cameras)
    }
    [IO.File]::WriteAllText( $OutPath, ( $scene | ConvertTo-Json -Depth 60 ) )
    Write-Host "[BISTRO] Wrote $OutPath (meshes=$($Meshes.Count) materials=$($Materials.Count) entities=$($Entities.Count) textures=$($Textures.Count))"
}

$camerasInterior = @(
    [ordered]@{ id = "spawn_main"; eye = @(3.0,0.0,1.7); center = @(6.0,5.0,1.5); up = @(0.0,0.0,1.0); fovDeg = 55.0; viewport = @(0.0,0.0,1.0,1.0) }
    [ordered]@{ id = "spawn_bar";  eye = @(3.0,-2.0,1.5); center = @(0.0,2.0,1.2); up = @(0.0,0.0,1.0); fovDeg = 50.0; viewport = @(0.0,0.0,1.0,1.0) }
)
$camerasExterior = @(
    [ordered]@{ id = "spawn_street"; eye = @(-5.0,-12.0,2.0); center = @(8.0,-5.0,2.2); up = @(0.0,0.0,1.0); fovDeg = 55.0; viewport = @(0.0,0.0,1.0,1.0) }
    [ordered]@{ id = "spawn_courtyard"; eye = @(8.0,-12.0,2.5); center = @(0.0,0.0,1.5); up = @(0.0,0.0,1.0); fovDeg = 50.0; viewport = @(0.0,0.0,1.0,1.0) }
)
$camerasCombined = $camerasInterior + $camerasExterior

$wantInterior = ( $Parts -eq "Both" ) -or ( $Parts -eq "Interior" )
$wantExterior = ( $Parts -eq "Both" ) -or ( $Parts -eq "Exterior" )

$fragI = $null
$fragE = $null

if ( $wantInterior ) {
    $gltfI = Find-Gltf -Part "Interior"
    if ( -not $gltfI ) { throw "Missing interior glTF - run Fetch-BistroOrca.ps1 -Parts Interior|Both" }
    $fragI = Import-Part -PartName "Interior" -GltfPath $gltfI -ImportedSubdir "interior" -IdPrefix "int_"
    Write-Scene -Name "bistro_interior" `
        -OutPath (Join-Path $RepoRoot "Data\Scenes\bistro_interior.json") `
        -Meshes $fragI.meshes -LogicalMeshes $fragI.logicalMeshes `
        -Textures $fragI.textures -Materials $fragI.materials -Entities $fragI.entities `
        -Cameras $camerasInterior
}

if ( $wantExterior ) {
    $gltfE = Find-Gltf -Part "Exterior"
    if ( -not $gltfE ) { throw "Missing exterior glTF - run Fetch-BistroOrca.ps1 -Parts Exterior|Both" }
    $fragE = Import-Part -PartName "Exterior" -GltfPath $gltfE -ImportedSubdir "exterior" -IdPrefix "ext_"
    Write-Scene -Name "bistro_exterior" `
        -OutPath (Join-Path $RepoRoot "Data\Scenes\bistro_exterior.json") `
        -Meshes $fragE.meshes -LogicalMeshes $fragE.logicalMeshes `
        -Textures $fragE.textures -Materials $fragE.materials -Entities $fragE.entities `
        -Cameras $camerasExterior
}

if ( $wantInterior -and $wantExterior ) {
    Write-Scene -Name "bistro" `
        -OutPath (Join-Path $RepoRoot "Data\Scenes\bistro.json") `
        -Meshes ( @($fragI.meshes) + @($fragE.meshes) ) `
        -LogicalMeshes ( @($fragI.logicalMeshes) + @($fragE.logicalMeshes) ) `
        -Textures ( @($fragI.textures) + @($fragE.textures) ) `
        -Materials ( @($fragI.materials) + @($fragE.materials) ) `
        -Entities ( @($fragI.entities) + @($fragE.entities) ) `
        -Cameras $camerasCombined

    $config = [ordered]@{
        assetRoot = ""
        scene = "Data/Scenes/bistro.json"
        window = [ordered]@{ width = 1600; height = 1200 }
        vsync = $false
        logLevel = "info"
        assetVerify = "strict"
        enableValidationLayers = $true
        renderPreset = "HybridDeferred"
        features = [ordered]@{
            demoRotate = $false
            lodEnabled = $false
            runtimeMipmap = $true
        }
        lighting = [ordered]@{
            shadowsEnabled = $true
            iblEnabled = $true
            iblIntensity = 1.0
            environment = "Data/Environments/default"
        }
    }
    [IO.File]::WriteAllText( $outConfig, ( $config | ConvertTo-Json -Depth 20 ) )
    Write-Host "[BISTRO] Wrote $outConfig (scene=bistro.json combined)"
}
elseif ( $wantInterior ) {
    $config = Get-Content -Raw (Join-Path $RepoRoot "Config\engine.bistro.json") -ErrorAction SilentlyContinue | ConvertFrom-Json
    if ( -not $config ) { $config = [pscustomobject]@{} }
}

$bt = [char]96
$creditsFence = $bt + $bt + $bt
$creditsText = @"
# Amazon Lumberyard Bistro

**License:** Creative Commons Attribution 4.0 International (CC-BY 4.0)
**Source:** NVIDIA Open Research Content Archive (ORCA)
**URL:** https://developer.nvidia.com/orca/amazon-lumberyard-bistro

## Citation

$creditsFence
@misc{ORCAAmazonBistro,
  title = {Amazon Lumberyard Bistro, Open Research Content Archive (ORCA)},
  author = {Amazon Lumberyard},
  year = {2017},
  month = {July},
  note = {\texttt{http://developer.nvidia.com/orca/amazon-lumberyard-bistro}},
  url = {http://developer.nvidia.com/orca/amazon-lumberyard-bistro}
}
$creditsFence

Scenes: ${bt}bistro_interior.json${bt}, ${bt}bistro_exterior.json${bt}, ${bt}bistro.json${bt} (combined).
Textures kept as BC DDS (engine DDS path). Raw ORCA zip / gltf / imported blobs are gitignored - regenerate via setup.ps1 or Scripts/*Bistro*.
"@
[IO.File]::WriteAllText( $credits, $creditsText )
Write-Host "[BISTRO] Wrote $credits"
Write-Host "[BISTRO] Dogfood: x64\Debug\VulkanDesktop.exe --asset-root <repo> --config Config/engine.bistro.json"
