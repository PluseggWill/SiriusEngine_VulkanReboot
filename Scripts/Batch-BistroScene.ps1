#Requires -Version 5.1
param(
    [ValidateSet('Both','Interior','Exterior','Combined')] [string] $Parts = 'Both',
    [ValidateRange(1,32)] [float] $CellSize = 8,
    [switch] $SkipBuild
)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$exe = Join-Path $repo 'VulkanDesktop/Tools/MeshImport/bin/MeshImport.exe'
if (-not $SkipBuild) {
    & cmd /c (Join-Path $repo 'VulkanDesktop/Tools/MeshImport/BuildMeshImport.bat')
    if ($LASTEXITCODE -ne 0) { throw 'MeshImport build failed' }
}
$partsToBuild = if ($Parts -eq 'Both') { @('interior','exterior','combined') } else { @($Parts.ToLower()) }
foreach ($part in $partsToBuild) {
    $name = if ($part -eq 'combined') { 'bistro' } else { "bistro_$part" }
    $inputScene = Join-Path $repo "Data/Scenes/$name.json"
    $outputScene = Join-Path $repo "Data/Scenes/${name}_batched.json"
    $outputMeshes = Join-Path $repo "Data/Models/bistro/batched/$part"
    Push-Location $repo
    try {
        & $exe --input $inputScene --out-dir $outputMeshes --batch-cell $CellSize --scene-out $outputScene
        if ($LASTEXITCODE -ne 0) { throw "Static batching failed: $part" }
    } finally { Pop-Location }
    $scene = Get-Content -Raw -LiteralPath $outputScene | ConvertFrom-Json
    foreach ($mesh in $scene.meshes) {
        # Preserved transparent/LOD meshes retain asset-root-relative paths.
        # Resolve them against the repository, even when invoked from another cwd.
        $resourcePath = if ([IO.Path]::IsPathRooted($mesh.path)) { $mesh.path } else { Join-Path $repo $mesh.path }
        $full = [IO.Path]::GetFullPath($resourcePath)
        if ($full.StartsWith($repo + '\', [StringComparison]::OrdinalIgnoreCase)) {
            $mesh.path = $full.Substring($repo.Length + 1).Replace('\','/')
        }
    }
    foreach ($resource in @($scene.meshes) + @($scene.textures)) {
        $resourcePath = if ([IO.Path]::IsPathRooted($resource.path)) { $resource.path } else { Join-Path $repo $resource.path }
        if (-not (Test-Path -LiteralPath $resourcePath -PathType Leaf)) {
            throw "Missing batched scene resource: $($resource.id) -> $resourcePath"
        }
    }
    [IO.File]::WriteAllText($outputScene, ($scene | ConvertTo-Json -Depth 60), [Text.UTF8Encoding]::new($false))
    if ($part -eq 'combined') {
        $config = Get-Content -Raw -LiteralPath (Join-Path $repo 'Config/engine.bistro.json') | ConvertFrom-Json
        $config.scene = 'Data/Scenes/bistro_batched.json'
        $configPath = Join-Path $repo 'Config/engine.bistro.batched.json'
        [IO.File]::WriteAllText($configPath, ($config | ConvertTo-Json -Depth 30), [Text.UTF8Encoding]::new($false))
        Write-Host '[BISTRO] Run: x64/Release/VulkanDesktop.exe --config Config/engine.bistro.batched.json'
    }
}
