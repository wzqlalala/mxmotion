@echo off
setlocal EnableExtensions
cd /d "%~dp0"

rem ---------------------------------------------------------------
rem MxGeoMeshRender one-click build (Windows x64, MSVC 2019/2022)
rem ---------------------------------------------------------------

rem 1. Third-party SDK: third_party\sdk, MX_THIRDPARTY_ROOT, or auto-extract zip
if defined MX_THIRDPARTY_ROOT goto sdk_ready
if exist "third_party\sdk\Qt\lib\cmake\Qt5\Qt5Config.cmake" goto sdk_ready
set "SDKZIP="
if exist "%~dp0MxGeoMeshRender_ThirdParty_SDK_win64.zip" set "SDKZIP=%~dp0MxGeoMeshRender_ThirdParty_SDK_win64.zip"
if not defined SDKZIP if exist "%~dp0..\MxGeoMeshRender_ThirdParty_SDK_win64.zip" set "SDKZIP=%~dp0..\MxGeoMeshRender_ThirdParty_SDK_win64.zip"
if not defined SDKZIP (
    echo [build] Third-party SDK not found.
    echo [build] Put MxGeoMeshRender_ThirdParty_SDK_win64.zip next to build.cmd,
    echo [build] or set MX_THIRDPARTY_ROOT to an existing SDK folder. See README.md.
    exit /b 1
)
echo [build] Extracting %SDKZIP% ...
tar -xf "%SDKZIP%" -C "%~dp0."
if errorlevel 1 exit /b 1
:sdk_ready

rem 2. MSVC x64 toolchain
where cl >nul 2>nul
if not errorlevel 1 goto have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [build] Visual Studio not found. Run this script from "x64 Native Tools Command Prompt".
    exit /b 1
)
set "VSINSTALL="
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%I"
if not defined VSINSTALL (
    echo [build] No Visual Studio with C++ x64 tools found.
    exit /b 1
)
call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul
:have_cl

rem 3. Configure and build
set "GEN=Ninja"
where ninja >nul 2>nul
if errorlevel 1 set "GEN=NMake Makefiles"
if not exist "build\CMakeCache.txt" (
    cmake -S . -B build -G "%GEN%" -DCMAKE_BUILD_TYPE=Release
    if errorlevel 1 exit /b 1
)
cmake --build build --config Release
if errorlevel 1 exit /b 1

echo.
echo [build] Done: build\bin\MxGeoMeshViewer.exe
echo [build] Self test: build\bin\MxGeoMeshViewer.exe --self-test build\self_test
endlocal
