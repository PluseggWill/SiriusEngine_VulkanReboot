#Requires -Version 5.1
<#
.SYNOPSIS
  Compile all shaders + run ShaderReflect contract verification, and assert every vcxproj output exists.
.DESCRIPTION
  VulkanDesktop/Shader_Generated/ is build-generated (gitignored), so this script verifies:
    1) CompileShader_Glslc.bat succeeds (GLSL -> SPIR-V + ShaderReflect vs DescriptorContract_*.json)
    2) Every output declared in VulkanDesktop.vcxproj CustomBuild <Outputs> exists and is non-empty
    3) With -WorkingTree: outputs are byte-identical across repeated regeneration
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

function Get-ExpectedOutputs {
    param([string] $Root)
    $projectDir = Join-Path $Root "VulkanDesktop\"
    $vcxproj = Join-Path $projectDir "VulkanDesktop.vcxproj"
    [xml]$xml = Get-Content -Path $vcxproj
    $ns = New-Object System.Xml.XmlNamespaceManager($xml.NameTable)
    $ns.AddNamespace("msb", "http://schemas.microsoft.com/developer/msbuild/2003")
    $node = $xml.SelectSingleNode("//msb:CustomBuild[@Include='Shader\TriangleVertex.vert']/msb:Outputs", $ns)
    if (-not $node -or [string]::IsNullOrWhiteSpace($node.InnerText)) {
        throw "Could not read CustomBuild <Outputs> from $vcxproj"
    }
    return @($node.InnerText -split ';' | ForEach-Object { $_.Trim() } | Where-Object { $_ } | ForEach-Object {
        $_.Replace('$(ProjectDir)', $projectDir)
    })
}

function Get-ArtifactHashes {
    param([string[]] $Files)
    $result = @{}
    foreach ($f in $Files) {
        if (Test-Path -LiteralPath $f) {
            $result[$f] = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash
        }
    }
    return $result
}

$expected = Get-ExpectedOutputs -Root $RepoRoot

Write-Host "Running CompileShader_Glslc.bat ..."
cmd /c "call `"$bat`""
if ($LASTEXITCODE -ne 0) {
    throw "CompileShader_Glslc.bat failed with exit $LASTEXITCODE"
}

$missing = @()
foreach ($path in $expected) {
    if (-not (Test-Path -LiteralPath $path) -or ((Get-Item -LiteralPath $path).Length -eq 0)) {
        $missing += $path
    }
}
if ($missing.Count -gt 0) {
    throw ("Missing or empty shader outputs ({0}): {1}" -f $missing.Count, ($missing -join ', '))
}

if ($WorkingTree) {
    $before = Get-ArtifactHashes -Files $expected
    Write-Host "Running CompileShader_Glslc.bat (determinism pass) ..."
    cmd /c "call `"$bat`""
    if ($LASTEXITCODE -ne 0) {
        throw "CompileShader_Glslc.bat (determinism pass) failed with exit $LASTEXITCODE"
    }
    $after = Get-ArtifactHashes -Files $expected
    $different = @(@($before.Keys) + @($after.Keys) | Select-Object -Unique | Where-Object { $before[$_] -ne $after[$_] })
    if ($different.Count -gt 0) {
        throw "Shader outputs changed across repeated regeneration: $($different -join ', ')"
    }
}

Write-Host ("Shader build + reflection contracts OK ({0} outputs verified)." -f $expected.Count) -ForegroundColor Green
exit 0
