@echo off
REM Builds Tools/MeshImport/bin/MeshImport.exe (OBJ/glTF → .smesh).
setlocal EnableDelayedExpansion
cd /d "%~dp0"

set "OUT_DIR=%~dp0bin"
set "EXE=%OUT_DIR%\MeshImport.exe"
set "ROOT=%~dp0..\..\.."
set "JSON_INC=%ROOT%\lib"
set "GLM_INC=%ROOT%\lib\VulkanSDK\glm"
set "TINYOBJ=%ROOT%\lib\tinyobjloader"
set "SRC_MAIN=%~dp0main.cpp"
set "SRC_BLOB=%~dp0..\..\Gfx\Scene\Gfx_MeshBlob.cpp"
set "SRC_MESH=%~dp0..\..\Gfx\Scene\Gfx_MeshCpu.cpp"
set "SRC_OBJ=%~dp0..\..\Util\Util_ObjLoad.cpp"
set "SRC_LOG=%~dp0..\..\Util\Util_Logger.cpp"
set "SRC_DDS=%~dp0..\..\Util\Util_DdsDecode.cpp"

if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"

set "NEED_BUILD=0"
if not exist "%EXE%" (
    set "NEED_BUILD=1"
) else (
    for %%F in ("%EXE%") do set "EXE_TIME=%%~tF"
    for %%S in ("%SRC_MAIN%" "%SRC_BLOB%" "%SRC_MESH%" "%SRC_OBJ%" "%SRC_LOG%" "%SRC_DDS%") do (
        if "%%~tS" gtr "!EXE_TIME!" set "NEED_BUILD=1"
    )
)
if "!NEED_BUILD!"=="0" exit /b 0

for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -property installationPath`) do set "VSWDIR=%%i"
if not defined VSWDIR (
    echo [MESH-IMPORT] vswhere: Visual Studio not found 1>&2
    exit /b 1
)
call "%VSWDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if errorlevel 1 (
    echo [MESH-IMPORT] vcvars64 failed 1>&2
    exit /b 1
)

cl /utf-8 /nologo /EHsc /std:c++17 /W3 /O2 /D_CRT_SECURE_NO_WARNINGS ^
    /I"%JSON_INC%" /I"%GLM_INC%" /I"%TINYOBJ%" /I"%~dp0..\.." ^
    "%SRC_MAIN%" "%SRC_BLOB%" "%SRC_MESH%" "%SRC_OBJ%" "%SRC_LOG%" "%SRC_DDS%" ^
    /Fe:"%EXE%" /Fo:"%OUT_DIR%\\" ^
    1>&2
if errorlevel 1 exit /b 1
exit /b 0
