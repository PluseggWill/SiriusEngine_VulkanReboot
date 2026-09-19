#Requires -Version 5.1
# Compile into a private directory, then publish complete SPIR-V files under a build lock.
$ErrorActionPreference = 'Stop'

function Invoke-ShaderFileRetry {
    param([scriptblock] $Action, [string] $Description, [int] $TimeoutSeconds = 10)
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $reported = $false
    while ($true) {
        try { return (& $Action) }
        catch {
            $cause = $_.Exception
            while ($cause.InnerException) { $cause = $cause.InnerException }
            $code = $cause.HResult -band 0xffff
            # ReplaceFile can report ERROR_UNABLE_TO_REMOVE_REPLACED for a locked destination.
            if ($code -notin @(5, 32, 33, 1175) -or $timer.Elapsed.TotalSeconds -ge $TimeoutSeconds) {
                throw "${Description}: $($cause.Message) (Windows error $code). Check file permissions, read-only attributes and programs holding this path."
            }
            if (-not $reported) {
                [Console]::Error.WriteLine("[SHADER_BUILD] Waiting for file access: $Description")
                $reported = $true
            }
            Start-Sleep -Milliseconds 200
        }
    }
}

function Publish-ShaderFile {
    param([string] $Source, [string] $Destination, [int] $TimeoutSeconds = 10)
    if ([IO.File]::Exists($Destination) -and
        (([IO.File]::GetAttributes($Destination) -band [IO.FileAttributes]::ReadOnly) -ne 0)) {
        throw "Shader output is read-only: $Destination"
    }
    Invoke-ShaderFileRetry -Description "publish $Destination" -TimeoutSeconds $TimeoutSeconds -Action {
        if ([IO.File]::Exists($Destination)) {
            # PS 5.1 converts $null to an empty string for .NET string parameters.
            [IO.File]::Replace($Source, $Destination, [System.Management.Automation.Language.NullString]::Value)
        } else {
            [IO.File]::Move($Source, $Destination)
        }
    }
}

function Invoke-ShaderBatch {
    param([string] $Batch, [string] $Arguments = '')
    # PS 5.1 treats redirected native stderr as ErrorRecord objects even for successful tools.
    $ErrorActionPreference = 'Continue'
    & $env:ComSpec /d /s /c ('""{0}" {1}"' -f $Batch, $Arguments) 2>&1 |
        ForEach-Object { [Console]::Error.WriteLine($_.ToString()) }
    if ($LASTEXITCODE -ne 0) { throw "Shader command failed (exit $LASTEXITCODE): $Batch" }
}

# Allow the file-access regression test to load the helpers without starting a build.
if ($MyInvocation.InvocationName -eq '.') { return }

$buildLock = $null
$stageDirectory = $null
try {
    $repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
    $outputDirectory = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../Shader_Generated'))
    $workDirectory = Join-Path $repoRoot 'Logs/ShaderBuild'
    [IO.Directory]::CreateDirectory($outputDirectory) | Out-Null
    [IO.Directory]::CreateDirectory($workDirectory) | Out-Null
    $lockPath = Join-Path $workDirectory 'build.lock'
    $buildLock = Invoke-ShaderFileRetry -Description "shader build lock $lockPath" -TimeoutSeconds 120 -Action {
        [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    }
    # The OS releases the file lock even if MSBuild is interrupted; no stale-lock cleanup is needed.
    $stageDirectory = Join-Path $workDirectory ([Guid]::NewGuid().ToString('N'))
    [IO.Directory]::CreateDirectory($stageDirectory) | Out-Null
    Invoke-ShaderBatch (Join-Path $PSScriptRoot 'CompileShader_Glslc.bat') ('--staged "{0}"' -f $stageDirectory)
    $outputs = @(Get-ChildItem -LiteralPath $stageDirectory -Filter '*.spv' -File)
    if ($outputs.Count -eq 0) { throw 'Shader compiler produced no SPIR-V files.' }
    foreach ($output in $outputs) {
        Publish-ShaderFile $output.FullName (Join-Path $outputDirectory $output.Name)
    }
    Invoke-ShaderBatch (Join-Path $PSScriptRoot 'ReflectShaders_Lit.bat')
    Invoke-ShaderBatch (Join-Path $PSScriptRoot 'ReflectShaders_LitBindless.bat')
    [Console]::Error.WriteLine('[SHADER_BUILD] Compile, publish and reflection succeeded.')
} catch {
    [Console]::Error.WriteLine("[SHADER_BUILD] ERROR: $($_.Exception.Message)")
    exit 1
} finally {
    if ($stageDirectory -and [IO.Directory]::Exists($stageDirectory)) {
        # Delete only this invocation's explicitly checked staging directory.
        $resolvedStage = [IO.Path]::GetFullPath($stageDirectory)
        $allowedRoot = [IO.Path]::GetFullPath($workDirectory) + [IO.Path]::DirectorySeparatorChar
        if ($resolvedStage.StartsWith($allowedRoot, [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $resolvedStage -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    if ($buildLock) { $buildLock.Dispose() }
}
exit 0
