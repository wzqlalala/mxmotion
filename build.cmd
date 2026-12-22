@echo off
setlocal EnableExtensions EnableDelayedExpansion
pushd "%~dp0" || exit /b 1
set "REPO_ROOT=%CD%\"

if not defined MX_BUILD_DIR set "MX_BUILD_DIR=build-next"
if not defined MX_BUILD_JOBS set "MX_BUILD_JOBS=8"
set "MX_ENGINE_MODE=AUTO"
set "DO_CLEAN=0"
set "DO_TEST=0"
set "DO_DIST=0"
set "INIT_SUBMODULE=0"
set "FETCH_BGFX=0"

:parse_args
if "%~1"=="" goto :args_done
if /I "%~1"=="--build-dir" (
    set "MX_BUILD_DIR=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="--jobs" (
    set "MX_BUILD_JOBS=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="--sdk-zip" (
    set "MX_SDK_ZIP=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="--sdk-url" (
    set "MX_SDK_URL=%~2"
    shift
    shift
    goto :parse_args
)
if /I "%~1"=="--build-engine" (
    set "MX_ENGINE_MODE=SUBMODULE"
    set "INIT_SUBMODULE=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--prebuilt-engine" (
    set "MX_ENGINE_MODE=PREBUILT"
    shift
    goto :parse_args
)
if /I "%~1"=="--fetch-bgfx" (
    set "FETCH_BGFX=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--clean" (
    set "DO_CLEAN=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--test" (
    set "DO_TEST=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--dist" (
    set "DO_DIST=1"
    shift
    goto :parse_args
)
if /I "%~1"=="--help" goto :show_help
if /I "%~1"=="-h" goto :show_help
echo [WARN] Unknown option: %~1
shift
goto :parse_args

:show_help
echo Usage: build.cmd [options]
echo   --build-dir ^<dir^>    Output build directory (default: build-next)
echo   --jobs ^<N^>           Parallel Ninja jobs (default: 8)
echo   --sdk-zip ^<path^>     Path to portable SDK zip (mxmotion-next-sdk-win64.zip)
echo   --sdk-url ^<url^>      Download URL for portable SDK zip
echo   --build-engine       Force building MotionEngine from git submodule
echo   --prebuilt-engine    Force linking prebuilt MotionEngine SDK
echo   --fetch-bgfx         Fetch pinned bx/bimg/bgfx repos via git
echo   --clean              Remove build directory before configuring
echo   --test               Run smoke tests (m0_next_arch_smoke, cable_next_smoke)
echo   --dist               Build Win7/10/11 release package into dist/
popd
exit /b 0

:args_done

set "VS_INST="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -all -products * -property installationPath`) do (
        if not defined VS_INST if exist "%%~I\VC\Auxiliary\Build\vcvars64.bat" set "VS_INST=%%~I"
    )
)
if not defined VS_INST (
    for %%Y in (2022 2019) do (
        for %%E in (Enterprise Professional Community BuildTools) do (
            if not defined VS_INST if exist "C:\Program Files\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" (
                set "VS_INST=C:\Program Files\Microsoft Visual Studio\%%Y\%%E"
            )
        )
    )
)

where cl.exe >nul 2>&1
if errorlevel 1 (
    set "VCVARS_TO_CALL="
    if defined MX_VCVARS64 if exist "%MX_VCVARS64%" set "VCVARS_TO_CALL=%MX_VCVARS64%"
    if not defined VCVARS_TO_CALL if defined VS_INST set "VCVARS_TO_CALL=%VS_INST%\VC\Auxiliary\Build\vcvars64.bat"
    if not defined VCVARS_TO_CALL (
        >&2 echo [ERROR] MSVC x64 compiler not found. Install VS 2022 C++ Build Tools or set MX_VCVARS64.
        goto :failed
    )
    echo [BUILD] Activating MSVC x64: "!VCVARS_TO_CALL!"
    call "!VCVARS_TO_CALL!" >nul || goto :failed
)

where cmake.exe >nul 2>&1
if errorlevel 1 if defined VS_INST if exist "%VS_INST%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe" (
    set "PATH=%VS_INST%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%PATH%"
)
where ninja.exe >nul 2>&1
if errorlevel 1 if defined VS_INST if exist "%VS_INST%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" (
    set "PATH=%VS_INST%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
)

where cmake.exe >nul 2>&1 || ( >&2 echo [ERROR] cmake.exe not found & goto :failed )
where ninja.exe >nul 2>&1 || ( >&2 echo [ERROR] ninja.exe not found & goto :failed )

set "PS_ARGS="
if "%INIT_SUBMODULE%"=="1" set "PS_ARGS=!PS_ARGS! -InitSubmodule"
if "%FETCH_BGFX%"=="1" set "PS_ARGS=!PS_ARGS! -FetchBgfx"
powershell -NoProfile -ExecutionPolicy Bypass -File "%REPO_ROOT%tools\setup_sdk.ps1" !PS_ARGS!
if errorlevel 1 goto :failed

if "%DO_CLEAN%"=="1" if exist "%MX_BUILD_DIR%" rmdir /s /q "%MX_BUILD_DIR%"

echo [BUILD] Configuring CMake (Dir=%MX_BUILD_DIR%, EngineMode=%MX_ENGINE_MODE%)...
cmake -S . -B "%MX_BUILD_DIR%" -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    "-DMX_MOTIONENGINE_MODE=%MX_ENGINE_MODE%" ^
    "-DMX_ENGINE_BUILD_JOBS=%MX_BUILD_JOBS%"
if errorlevel 1 goto :failed

echo [BUILD] Building MxMotion and MotionLauncher (Jobs=%MX_BUILD_JOBS%)...
cmake --build "%MX_BUILD_DIR%" --target MxStudio --parallel %MX_BUILD_JOBS%
if errorlevel 1 goto :failed

if "%DO_TEST%"=="1" (
    echo [TEST] Running smoke tests...
    ctest --test-dir "%MX_BUILD_DIR%" -R "m0_next_arch_smoke|cable_next_smoke" --output-on-failure
    if errorlevel 1 goto :failed
)

if "%DO_DIST%"=="1" (
    echo [DIST] Packaging Win7/10/11 release into dist/ ...
    where uv >nul 2>&1
    if not errorlevel 1 (
        uv run python tools\package_win7_dist.py --build-dir "%MX_BUILD_DIR%"
    ) else (
        python tools\package_win7_dist.py --build-dir "%MX_BUILD_DIR%"
    )
    if errorlevel 1 goto :failed
)

for %%I in ("%MX_BUILD_DIR%\bin\MxMotion.exe") do echo [DONE] MxMotion: %%~fI
popd
exit /b 0

:failed
>&2 echo [FAILED] Build failed. See errors above.
popd
exit /b 1