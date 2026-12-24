@echo off
REM Builds Tools/ShaderReflect/bin/ShaderReflect.exe (SPIRV-Reflect + nlohmann).
REM Rebuilds when VULKAN_SDK changes or main.cpp / spirv_reflect.{c,h} / this script is newer than the exe.
setlocal EnableDelayedExpansion
cd /d "%~dp0"

if not defined VULKAN_SDK (
    echo [SHADER-REFLECT] VULKAN_SDK is not set. Run setup.ps1 or Scripts\Ensure-VulkanSdk.ps1. 1>&2
    exit /b 1
)
set "OUT_DIR=%~dp0bin"
set "EXE=%OUT_DIR%\ShaderReflect.exe"
set "STAMP=%OUT_DIR%\sdk.stamp"
set "SDK=%VULKAN_SDK%\Source\SPIRV-Reflect"
set "JSON_INC=%~dp0..\..\..\lib"
set "SRC_CPP=%~dp0main.cpp"
set "SRC_C=%SDK%\spirv_reflect.c"
set "SRC_H=%SDK%\spirv_reflect.h"
if not exist "%SRC_C%" (
    echo [SHADER-REFLECT] Missing SPIRV-Reflect source: %SRC_C% 1>&2
    exit /b 1
)

if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

set "NEED_BUILD=0"
if not exist "%EXE%" (
    set "NEED_BUILD=1"
) else if not exist "%STAMP%" (
    set "NEED_BUILD=1"
) else (
    set /p "SAVED_SDK="<"%STAMP%"
    if /I not "!SAVED_SDK!"=="%VULKAN_SDK%" set "NEED_BUILD=1"
)
if "!NEED_BUILD!"=="0" (
    powershell -NoProfile -Command "$e=(Get-Item -LiteralPath '%EXE%').LastWriteTimeUtc; if (@('%SRC_CPP%','%SRC_C%','%SRC_H%','%~f0') | Where-Object { (Get-Item -LiteralPath $_).LastWriteTimeUtc -gt $e }) { exit 1 }"
    if errorlevel 1 set "NEED_BUILD=1"
)
if "!NEED_BUILD!"=="0" exit /b 0

for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set "VSWDIR=%%i"
if not defined VSWDIR (
    echo [SHADER-REFLECT] vswhere: Visual Studio not found 1>&2
    exit /b 1
)
call "%VSWDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [SHADER-REFLECT] vcvars64 failed 1>&2
    exit /b 1
)

cl /nologo /EHsc /std:c++17 /W4 /O2 ^
    /I"%SDK%" /I"%JSON_INC%" ^
    "%SRC_CPP%" "%SRC_C%" ^
    /Fe:"%EXE%" /Fo:"%OUT_DIR%\\" ^
    1>&2
if errorlevel 1 exit /b 1
>"%STAMP%" echo %VULKAN_SDK%
exit /b 0
