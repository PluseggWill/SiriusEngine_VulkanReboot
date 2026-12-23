#Requires -Version 5.1
# Exercise Windows file sharing and PS 5.1 .NET interop without modifying renderer binaries.
$ErrorActionPreference = 'Stop'
$repoRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
. (Join-Path $repoRoot 'VulkanDesktop/Shader/CompileShader_Staged.ps1')
$testRoot = Join-Path $repoRoot ('Logs/ShaderBuild/io test ' + [Guid]::NewGuid().ToString('N'))
[IO.Directory]::CreateDirectory($testRoot) | Out-Null
$source = Join-Path $testRoot 'source.spv'
$destination = Join-Path $testRoot 'output.spv'
$oldBytes = [byte[]](3,2,35,7,1,0,0,0)
$newBytes = [byte[]](3,2,35,7,2,0,0,0)

function Assert-Bytes {
    param([string] $Path, [byte[]] $Expected)
    if ([BitConverter]::ToString([IO.File]::ReadAllBytes($Path)) -ne [BitConverter]::ToString($Expected)) {
        throw "Unexpected file content: $Path"
    }
}

if (-not ('ShaderBuildTestLock' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.IO;
using System.Threading;
public static class ShaderBuildTestLock {
    public static Thread Hold(string path, int milliseconds) {
        var stream = File.Open(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        var thread = new Thread(() => { Thread.Sleep(milliseconds); stream.Dispose(); });
        thread.IsBackground = true;
        thread.Start();
        return thread;
    }
}
'@
}

try {
    [IO.File]::WriteAllBytes($source, $oldBytes)
    Publish-ShaderFile $source $destination
    Assert-Bytes $destination $oldBytes
    [IO.File]::WriteAllBytes($source, $newBytes)
    Publish-ShaderFile $source $destination
    Assert-Bytes $destination $newBytes
    [Console]::WriteLine('PASS: create and replace output in a path containing spaces (PS 5.1 null backup).')

    [IO.File]::WriteAllBytes($source, $oldBytes)
    $heldFile = [IO.File]::Open($destination, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    $failed = $false
    try { Publish-ShaderFile $source $destination -TimeoutSeconds 0 }
    catch {
        if ($_.Exception.Message -notmatch 'Windows error (5|32|33|1175)') { throw }
        $failed = $true
    } finally { $heldFile.Dispose() }
    if (-not $failed) { throw 'Publishing a locked output should fail.' }
    Assert-Bytes $destination $newBytes
    Assert-Bytes $source $oldBytes
    [Console]::WriteLine('PASS: persistent lock reports failure and preserves old output and pending replacement.')

    $releaseThread = [ShaderBuildTestLock]::Hold($destination, 650)
    try { Publish-ShaderFile $source $destination -TimeoutSeconds 3 }
    finally { $releaseThread.Join() }
    Assert-Bytes $destination $oldBytes
    [Console]::WriteLine('PASS: transient read lock recovers through bounded retry.')

    [IO.File]::WriteAllBytes($source, $newBytes)
    [IO.File]::SetAttributes($destination, [IO.FileAttributes]::ReadOnly)
    $failed = $false
    try { Publish-ShaderFile $source $destination }
    catch {
        if ($_.Exception.Message -notlike '*read-only*') { throw }
        $failed = $true
    } finally { [IO.File]::SetAttributes($destination, [IO.FileAttributes]::Normal) }
    if (-not $failed) { throw 'Read-only output should fail without changing permissions.' }
    Assert-Bytes $destination $oldBytes
    [Console]::WriteLine('PASS: read-only output is diagnosed and preserved.')

    $lockPath = Join-Path $testRoot 'build.lock'
    $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    $failed = $false
    try {
        $unexpectedLock = Invoke-ShaderFileRetry -Description 'test build lock' -TimeoutSeconds 0 -Action {
            [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
        }
        $unexpectedLock.Dispose()
    } catch { $failed = $true }
    finally { $lock.Dispose() }
    if (-not $failed) { throw 'Overlapping builds must not share the lock.' }
    $nextLock = Invoke-ShaderFileRetry -Description 'released build lock' -TimeoutSeconds 0 -Action {
        [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    }
    $nextLock.Dispose()
    [Console]::WriteLine('PASS: build lock excludes concurrent writers and can be reacquired after release.')
} finally {
    $resolvedTestRoot = [IO.Path]::GetFullPath($testRoot)
    $allowedRoot = [IO.Path]::GetFullPath((Join-Path $repoRoot 'Logs/ShaderBuild')) + [IO.Path]::DirectorySeparatorChar
    if ($resolvedTestRoot.StartsWith($allowedRoot, [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $resolvedTestRoot -Recurse -Force
    }
}
