#Requires -Version 5.1
<#
.SYNOPSIS
  Ensure the pinned local Vulkan SDK version is installed and exported via VULKAN_SDK.
.DESCRIPTION
  Reads the pinned version and SHA-256 from Config/vulkan-sdk-version.txt (unless -Version/-Sha256 are given).
  Used by local setup (setup.ps1), Verify-CI.ps1 (dot-sourced helpers), and GitHub Actions.
  Idempotent: skips download/install when the exact version is already present with required files.
#>
[CmdletBinding()]
param(
    [string]$RepoRoot = "",
    [string]$Version = "",
    [string]$Sha256 = "",
    [string]$InstallRoot = "C:\VulkanSDK",
    [switch]$Force,
    [switch]$CheckOnly,
    [switch]$VerifyEnvOnly,
    [switch]$NoPersistEnv
)

$ErrorActionPreference = "Stop"

function Get-PinnedVulkanSdkSpec {
    param([string]$Root)
    $versionFile = Join-Path $Root "Config\vulkan-sdk-version.txt"
    if (-not (Test-Path -LiteralPath $versionFile)) {
        throw "Missing pinned Vulkan SDK version file: $versionFile"
    }
    $lines = Get-Content -LiteralPath $versionFile | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith("#") }
    $entry = @($lines | Select-Object -First 1)
    if ($entry.Count -eq 0 -or [string]::IsNullOrWhiteSpace($entry[0])) {
        throw "Pinned Vulkan SDK version file is empty: $versionFile"
    }
    $parts = @($entry[0] -split '\s+')
    if ($parts.Count -lt 2) {
        throw "Invalid Config/vulkan-sdk-version.txt entry (expected '<version> <sha256>'): '$($entry[0])'"
    }
    if ($parts[0] -notmatch '^\d+\.\d+\.\d+\.\d+$') {
        throw "Invalid Vulkan SDK version in ${versionFile}: '$($parts[0])'"
    }
    if ($parts[1] -notmatch '^[0-9a-fA-F]{64}$') {
        throw "Invalid Vulkan SDK SHA-256 in ${versionFile}: '$($parts[1])'"
    }
    return @{
        Version = $parts[0]
        Sha256  = $parts[1].ToLowerInvariant()
    }
}

function Test-VulkanSdkComplete {
    param(
        [string]$SdkDir,
        [switch]$RequireRuntimeDll
    )
    if ([string]::IsNullOrWhiteSpace($SdkDir) -or -not (Test-Path -LiteralPath $SdkDir)) {
        return $false
    }
    $required = @(
        "Include\vulkan\vulkan.h",
        "Lib\vulkan-1.lib",
        "Bin\glslc.exe",
        "Source\SPIRV-Reflect\spirv_reflect.c"
    )
    foreach ($rel in $required) {
        if (-not (Test-Path -LiteralPath (Join-Path $SdkDir $rel))) {
            return $false
        }
    }
    if ($RequireRuntimeDll) {
        $inSdkBin = Test-Path -LiteralPath (Join-Path $SdkDir "Bin\vulkan-1.dll")
        $inSys32  = Test-Path -LiteralPath (Join-Path $env:SystemRoot "System32\vulkan-1.dll")
        if (-not $inSdkBin -and -not $inSys32) {
            return $false
        }
    }
    return $true
}

if ([string]::IsNullOrWhiteSpace($RepoRoot)) {
    $RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
} else {
    $RepoRoot = (Resolve-Path $RepoRoot).Path
}

if ([string]::IsNullOrWhiteSpace($Version)) {
    $spec = Get-PinnedVulkanSdkSpec -Root $RepoRoot
    $Version = $spec.Version
    if ([string]::IsNullOrWhiteSpace($Sha256)) {
        $Sha256 = $spec.Sha256
    }
}

if ($Version -notmatch '^\d+\.\d+\.\d+\.\d+$') {
    throw "Invalid Vulkan SDK version: '$Version' (expected N.N.N.N)."
}

$fullInstallRoot = [IO.Path]::GetFullPath($InstallRoot).TrimEnd('\')
$targetDir       = [IO.Path]::GetFullPath((Join-Path $fullInstallRoot $Version)).TrimEnd('\')
if (-not $targetDir.StartsWith($fullInstallRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw "Resolved Vulkan SDK target path '$targetDir' escapes InstallRoot '$fullInstallRoot'."
}

$isCi = -not [string]::IsNullOrWhiteSpace($env:GITHUB_ENV)

if ($VerifyEnvOnly) {
    if (-not (Test-VulkanSdkComplete -SdkDir $env:VULKAN_SDK -RequireRuntimeDll:$isCi)) {
        throw "VULKAN_SDK is not set or incomplete ('$($env:VULKAN_SDK)'). Run: powershell -ExecutionPolicy Bypass -File Scripts/Ensure-VulkanSdk.ps1"
    }
    if ((Split-Path ($env:VULKAN_SDK.TrimEnd('\', '/')) -Leaf) -ne $Version) {
        Write-Warning ("VULKAN_SDK is '{0}', but repo pins '{1}' (Config/vulkan-sdk-version.txt). Run Scripts/Ensure-VulkanSdk.ps1 to align." -f $env:VULKAN_SDK, $Version)
    }
    exit 0
}

$resolvedSdk = ""

if (-not $Force) {
    if (Test-VulkanSdkComplete -SdkDir $targetDir -RequireRuntimeDll:$isCi) {
        $resolvedSdk = (Resolve-Path -LiteralPath $targetDir).Path
    } elseif ($env:VULKAN_SDK -and ((Split-Path ($env:VULKAN_SDK.TrimEnd('\', '/')) -Leaf) -eq $Version) -and (Test-VulkanSdkComplete -SdkDir $env:VULKAN_SDK -RequireRuntimeDll:$isCi)) {
        $resolvedSdk = (Resolve-Path -LiteralPath $env:VULKAN_SDK).Path
    }
}

if ([string]::IsNullOrWhiteSpace($resolvedSdk)) {
    if ($CheckOnly) {
        throw "Vulkan SDK $Version is not installed at '$targetDir'. Run: powershell -ExecutionPolicy Bypass -File Scripts/Ensure-VulkanSdk.ps1"
    }
    if ([string]::IsNullOrWhiteSpace($Sha256) -or ($Sha256 -notmatch '^[0-9a-fA-F]{64}$')) {
        throw "A valid 64-character SHA-256 checksum is required to download Vulkan SDK $Version (set in Config/vulkan-sdk-version.txt or pass -Sha256)."
    }

    [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
    $installerName = "vulkansdk-windows-X64-$Version.exe"
    $installerUrl  = "https://sdk.lunarg.com/sdk/download/$Version/windows/$installerName"
    $tempDir       = Join-Path ([IO.Path]::GetTempPath()) ("vulkan-sdk-" + [Guid]::NewGuid().ToString("N"))
    $installerPath = Join-Path $tempDir $installerName

    $prevProgress = $ProgressPreference
    try {
        New-Item -ItemType Directory -Force -Path $tempDir | Out-Null
        Write-Host ("VULKAN_SDK: Installing pinned version {0} into {1}..." -f $Version, $targetDir) -ForegroundColor Cyan
        Write-Host ("VULKAN_SDK: Downloading {0} ..." -f $installerUrl)
        $ProgressPreference = "SilentlyContinue"
        Invoke-WebRequest -Uri $installerUrl -OutFile $installerPath -UseBasicParsing
        $ProgressPreference = $prevProgress

        $actualHash = (Get-FileHash -LiteralPath $installerPath -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actualHash -ne $Sha256.ToLowerInvariant()) {
            throw ("Vulkan SDK installer SHA-256 mismatch for {0}. Expected: {1}, Actual: {2}" -f $installerName, $Sha256.ToLowerInvariant(), $actualHash)
        }
        $sig = Get-AuthenticodeSignature -LiteralPath $installerPath
        if ($sig.Status -ne "Valid") {
            throw ("Vulkan SDK installer Authenticode signature is not valid ({0}): {1}" -f $sig.Status, $sig.StatusMessage)
        }

        # Qt Installer Framework aborts non-interactive install if --root already exists and is non-empty.
        if (Test-Path -LiteralPath $targetDir) {
            Write-Host ("VULKAN_SDK: Removing existing incomplete/forced directory {0} before reinstall..." -f $targetDir)
            Remove-Item -LiteralPath $targetDir -Recurse -Force
        }

        $installArgs = @(
            "--root", ('"{0}"' -f $targetDir),
            "--accept-licenses",
            "--default-answer",
            "--confirm-command",
            "install"
        )
        $isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
            [Security.Principal.WindowsBuiltInRole]::Administrator
        )
        Write-Host ("VULKAN_SDK: Running verified silent installer ({0})..." -f $installerName)
        if ($isAdmin) {
            $proc = Start-Process -FilePath $installerPath -ArgumentList $installArgs -Wait -PassThru -NoNewWindow
        } else {
            Write-Host "VULKAN_SDK: Requesting UAC elevation for installer..." -ForegroundColor Yellow
            $proc = Start-Process -FilePath $installerPath -ArgumentList $installArgs -Wait -PassThru -Verb RunAs
        }
        if ($proc.ExitCode -ne 0) {
            throw ("Vulkan SDK installer exited with code {0} for version {1}." -f $proc.ExitCode, $Version)
        }
    } finally {
        $ProgressPreference = $prevProgress
        if (Test-Path -LiteralPath $tempDir) {
            Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue
        }
    }

    if ($isCi) {
        # Persist VulkanRT loader DLL inside the cached SDK Bin directory so CI cache hits on fresh VMs can run GfxTests.exe.
        $sysVulkanDll = Join-Path $env:SystemRoot "System32\vulkan-1.dll"
        $binVulkanDll = Join-Path $targetDir "Bin\vulkan-1.dll"
        if ((Test-Path -LiteralPath $sysVulkanDll) -and -not (Test-Path -LiteralPath $binVulkanDll)) {
            Copy-Item -LiteralPath $sysVulkanDll -Destination $binVulkanDll -Force
        }
    }

    if (-not (Test-VulkanSdkComplete -SdkDir $targetDir -RequireRuntimeDll:$isCi)) {
        throw "Vulkan SDK $Version install finished, but required files are missing under $targetDir"
    }
    $resolvedSdk = (Resolve-Path -LiteralPath $targetDir).Path
} else {
    Write-Host ("VULKAN_SDK: Pinned version {0} already present at {1}" -f $Version, $resolvedSdk)
}

$env:VULKAN_SDK = $resolvedSdk
$sdkBin = Join-Path $resolvedSdk "Bin"
if (($env:PATH -split ";") -notcontains $sdkBin) {
    $env:PATH = "$sdkBin;$env:PATH"
}

if ($isCi) {
    "VULKAN_SDK=$resolvedSdk" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
    "VK_LAYER_PATH=$sdkBin" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
    if ($env:GITHUB_PATH) {
        $sdkBin | Out-File -FilePath $env:GITHUB_PATH -Encoding utf8 -Append
    }
    Write-Host ("VULKAN_SDK: Exported VULKAN_SDK + VK_LAYER_PATH to GITHUB_ENV ({0})" -f $resolvedSdk)
} elseif (-not $NoPersistEnv -and -not $CheckOnly) {
    $userVal = [Environment]::GetEnvironmentVariable("VULKAN_SDK", "User")
    $machineVal = [Environment]::GetEnvironmentVariable("VULKAN_SDK", "Machine")
    $effectiveVal = if ([string]::IsNullOrWhiteSpace($userVal)) { $machineVal } else { $userVal }
    if (-not [string]::Equals($effectiveVal, $resolvedSdk, [StringComparison]::OrdinalIgnoreCase)) {
        [Environment]::SetEnvironmentVariable("VULKAN_SDK", $resolvedSdk, "User")
        Write-Host ("VULKAN_SDK: Updated User environment variable to {0} (restart open VS/terminals to pick up)." -f $resolvedSdk) -ForegroundColor Yellow
    }
}

exit 0
