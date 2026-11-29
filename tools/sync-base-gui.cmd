@echo off
chcp 65001 >nul
setlocal

if "%~1"=="" (
    echo 用法: tools\sync-base-gui.cmd ^<新版RebuildGUI源码目录^>
    echo 示例: tools\sync-base-gui.cmd "E:\new_pkg\RebuildGUI"
    exit /b 1
)

set "SRC_DIR=%~f1"
set "REPO_DIR=%~dp0.."

if not exist "%SRC_DIR%\CMakeLists.txt" (
    echo [错误] 未在 "%SRC_DIR%" 下找到 CMakeLists.txt，请确认指向 RebuildGUI 根目录。
    exit /b 1
)

pushd "%REPO_DIR%"
for /f "delims=" %%b in ('git rev-parse --abbrev-ref HEAD') do set "CUR_BRANCH=%%b"
if /i not "%CUR_BRANCH%"=="base" (
    echo [错误] 当前分支为 %CUR_BRANCH%，请先执行 git checkout base 切换到 base 分支后再同步。
    popd
    exit /b 1
)

echo [1/3] 正在将 "%SRC_DIR%" 镜像同步至 GUI\（自动跳过残留 .git 与构建目录）...
robocopy "%SRC_DIR%" "%REPO_DIR%\GUI" /MIR /XF .git mLicense.cpp mLicenseNew.h LicenseShenSi.cpp LicenseShenSi.h mLoginDialog.cpp /XD .git bin install build conan_install /NFL /NDL /NJH /NJS /NC /NS >nul
if %ERRORLEVEL% GEQ 8 (
    echo [错误] robocopy 同步失败，退出码 %ERRORLEVEL%。
    popd
    exit /b %ERRORLEVEL%
)
for %%f in ("src\Common\mLicense.cpp" "src\Common\mLicenseNew.h" "src\Common\LicenseShenSi.cpp" "src\Common\LicenseShenSi.h" "src\MxMech\mLoginDialog.cpp") do (
    if exist "%SRC_DIR%\%%~f" copy /Y "%SRC_DIR%\%%~f" "%REPO_DIR%\GUI\%%~f" >nul
)
if exist "%REPO_DIR%\GUI\.git" del /F /Q "%REPO_DIR%\GUI\.git"

echo [2/3] 正在暂存 GUI\ 变更...
git add GUI

echo [3/3] 同步完成！当前暂存状态概览：
git status --short -- GUI
echo.
echo 下一步可执行:
echo   git commit -m "chore(base): 同步内网最新 RebuildGUI 基座源码"
echo   git checkout lite-occ
echo   git merge base
popd
endlocal
