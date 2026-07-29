#Requires -Version 5.1
<#
.SYNOPSIS
  Fetch/convert Amazon Lumberyard Bistro (ORCA) Interior + Exterior FBX to glTF.
.DESCRIPTION
  Expects Data/Models/bistro/source/ (from -SourceZip or prior extract).
  Converts BistroInterior.fbx and BistroExterior.fbx with FBX2glTF (Godot fork / v0.9.7).
  Output: Data/Models/bistro/gltf/interior/ and .../exterior/ (DDS textures kept).

  Next: powershell -File Scripts/Generate-BistroScene.ps1
#>
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path,
    [string]$SourceZip = "",
    [string]$Fbx2GltfExe = "",
    [ValidateSet( "Both", "Interior", "Exterior" )]
    [string]$Parts = "Both",
    [switch]$SkipConvert
)

$ErrorActionPreference = "Stop"

$sourceDir = Join-Path $RepoRoot "Data\Models\bistro\source"
$gltfRoot  = Join-Path $RepoRoot "Data\Models\bistro\gltf"
New-Item -ItemType Directory -Force -Path $sourceDir | Out-Null

function Find-Fbx {
    param( [string]$Root, [string[]]$Names )
    foreach ( $name in $Names ) {
        $hits = @(
            (Join-Path $Root $name),
            (Join-Path $Root "Bistro_v5_2\$name")
        )
        foreach ( $p in $hits ) {
            if ( Test-Path $p ) { return (Resolve-Path $p).Path }
        }
        $found = Get-ChildItem -Path $Root -Recurse -Filter $name -ErrorAction SilentlyContinue |
            Select-Object -First 1 -ExpandProperty FullName
        if ( $found ) { return $found }
    }
    return $null
}

function Resolve-Fbx2Gltf {
    param( [string]$RepoRoot, [string]$Override )
    if ( $Override -and ( Test-Path $Override ) ) { return (Resolve-Path $Override).Path }
    $candidates = @(
        (Join-Path $RepoRoot ".tools\FBX2glTF\FBX2glTF-windows-x64.exe"),
        (Join-Path $RepoRoot ".tools\FBX2glTF\FBX2glTF-windows-x86_64.exe"),
        (Join-Path $RepoRoot ".tools\FBX2glTF\FBX2glTF-windows-x86_64\FBX2glTF-windows-x86_64.exe")
    )
    foreach ( $c in $candidates ) {
        if ( Test-Path $c ) { return (Resolve-Path $c).Path }
    }
    return $null
}

function Convert-FbxToGltf {
    param(
        [string]$FbxPath,
        [string]$OutDir,
        [string]$Stem,
        [string]$Exe
    )
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    $outBase = Join-Path $OutDir $Stem
    Write-Host "[FETCH] FBX2glTF $FbxPath -> $outBase"
    & $Exe --input $FbxPath --output $outBase --pbr-metallic-roughness
    if ( $LASTEXITCODE -ne 0 ) { throw "FBX2glTF failed for $FbxPath ($LASTEXITCODE)" }

    # FBX2glTF may write Stem_out/Stem.gltf - normalize to OutDir/Stem.gltf + siblings.
    $direct = Join-Path $OutDir "$Stem.gltf"
    $nested = Join-Path $OutDir "${Stem}_out\$Stem.gltf"
    if ( ( Test-Path $nested ) -and -not ( Test-Path $direct ) ) {
        $nestedDir = Split-Path $nested -Parent
        Copy-Item -Path ( Join-Path $nestedDir "*" ) -Destination $OutDir -Force
        Write-Host "[FETCH] Normalized nested output $nestedDir -> $OutDir"
    }
    if ( -not ( Test-Path $direct ) ) {
        throw "Expected glTF missing: $direct"
    }
}

if ( $SourceZip -and ( Test-Path $SourceZip ) ) {
    Write-Host "[FETCH] Extracting $SourceZip -> $sourceDir"
    $extractTemp = Join-Path $env:TEMP "orca_bistro_extract"
    if ( Test-Path $extractTemp ) { Remove-Item -Recurse -Force $extractTemp }
    Expand-Archive -Path $SourceZip -DestinationPath $extractTemp -Force
    Copy-Item -Path ( Join-Path $extractTemp "*" ) -Destination $sourceDir -Recurse -Force
}

$interiorFbx = Find-Fbx -Root $sourceDir -Names @( "BistroInterior.fbx", "BistroInterior_Wine.fbx" )
$exteriorFbx = Find-Fbx -Root $sourceDir -Names @( "BistroExterior.fbx" )

$wantInterior = ( $Parts -eq "Both" ) -or ( $Parts -eq "Interior" )
$wantExterior = ( $Parts -eq "Both" ) -or ( $Parts -eq "Exterior" )

if ( $wantInterior -and -not $interiorFbx ) {
    throw "No BistroInterior*.fbx under $sourceDir - pass -SourceZip or extract ORCA first."
}
if ( $wantExterior -and -not $exteriorFbx ) {
    throw "No BistroExterior.fbx under $sourceDir - pass -SourceZip or extract ORCA first."
}

if ( $SkipConvert ) {
    Write-Host "[FETCH] SkipConvert - FBX present. Interior=$interiorFbx Exterior=$exteriorFbx"
    exit 0
}

$Fbx2GltfExe = Resolve-Fbx2Gltf -RepoRoot $RepoRoot -Override $Fbx2GltfExe
if ( -not $Fbx2GltfExe ) {
    throw "FBX2glTF not found under .tools/FBX2glTF/ (or pass -Fbx2GltfExe)."
}
Write-Host "[FETCH] Using $Fbx2GltfExe"

if ( $wantInterior ) {
    Convert-FbxToGltf -FbxPath $interiorFbx -OutDir (Join-Path $gltfRoot "interior") -Stem "BistroInterior" -Exe $Fbx2GltfExe
}
if ( $wantExterior ) {
    Convert-FbxToGltf -FbxPath $exteriorFbx -OutDir (Join-Path $gltfRoot "exterior") -Stem "BistroExterior" -Exe $Fbx2GltfExe
}

Write-Host "[FETCH] Done. Next: powershell -File Scripts/Generate-BistroScene.ps1"
