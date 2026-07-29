#Requires -Version 5.1
<#
.SYNOPSIS
  Build MeshImport.exe and convert Sponza OBJ parts  -  .smesh blobs (S10 / G3 parity path).
.DESCRIPTION
  Requires Data/Models/sponza/parts/*.obj from Generate-SponzaScene.ps1.
  Writes Data/Models/sponza/meshes/*.smesh (+ .meta.json) and Data/Scenes/sponza_imported.json
  (same materials/entities as sponza.json, mesh paths point at blobs).
#>
param(
    [string]$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$partsDir  = Join-Path $RepoRoot "Data\Models\sponza\parts"
$meshDir   = Join-Path $RepoRoot "Data\Models\sponza\meshes"
$srcScene  = Join-Path $RepoRoot "Data\Scenes\sponza.json"
$outScene  = Join-Path $RepoRoot "Data\Scenes\sponza_imported.json"
$buildBat  = Join-Path $RepoRoot "VulkanDesktop\Tools\MeshImport\BuildMeshImport.bat"
$exe       = Join-Path $RepoRoot "VulkanDesktop\Tools\MeshImport\bin\MeshImport.exe"

if ( -not ( Test-Path $partsDir ) ) {
    throw "Missing $partsDir  -  run Scripts/Fetch-SponzaMcGuire.ps1 first."
}
if ( -not ( Test-Path $srcScene ) ) {
    throw "Missing $srcScene  -  run Scripts/Generate-SponzaScene.ps1 first."
}

if ( -not $SkipBuild ) {
    & cmd /c "`"$buildBat`""
    if ( $LASTEXITCODE -ne 0 ) { throw "BuildMeshImport.bat failed ($LASTEXITCODE)" }
}
if ( -not ( Test-Path $exe ) ) {
    throw "Missing MeshImport.exe at $exe"
}

New-Item -ItemType Directory -Force -Path $meshDir | Out-Null
Write-Host "[IMPORT] Batch OBJ  -  smesh: $partsDir  -  $meshDir"
& $exe --batch-obj-dir $partsDir --out-dir $meshDir
if ( $LASTEXITCODE -ne 0 ) { throw "MeshImport batch failed ($LASTEXITCODE)" }

# Rewrite mesh paths to blobs while preserving the rest of the hand-authored JSON.
$text = [System.IO.File]::ReadAllText( $srcScene )
$text = $text -replace '"name"\s*:\s*"sponza"', '"name": "sponza_imported"'
$text = [regex]::Replace( $text, '"path"\s*:\s*"Data/Models/sponza/parts/([^"]+)\.obj"', '"path": "Data/Models/sponza/meshes/$1.smesh"' )
[System.IO.File]::WriteAllText( $outScene, $text )
Write-Host "[IMPORT] Wrote $outScene"

$sample = Get-ChildItem $meshDir -Filter *.smesh | Select-Object -First 3
foreach ( $f in $sample ) {
    & $exe --verify $f.FullName
    if ( $LASTEXITCODE -ne 0 ) { throw "verify failed: $($f.Name)" }
}
Write-Host "[IMPORT] Done. Load with --scene Data/Scenes/sponza_imported.json"
