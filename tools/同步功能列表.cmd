@echo off
setlocal
chcp 65001 >nul
set "PYTHONUTF8=1"
pushd "%~dp0.." || exit /b 1
where uv >nul 2>nul
if not errorlevel 1 goto use_uv
where python >nul 2>nul
if not errorlevel 1 goto use_python
echo 未找到 uv 或 Python。请在配置了清单维护工具的电脑上同步。
set "result=1"
goto done

:use_uv
uv run tools/check_motion_features.py --sync
set "result=%errorlevel%"
goto done

:use_python
python -B tools/check_motion_features.py --sync
set "result=%errorlevel%"

:done
popd
if /i not "%~1"=="--no-pause" pause
exit /b %result%
