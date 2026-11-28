@echo off
rem A_or_B level table check (read-only). Double-click to run.
setlocal
pushd "%~dp0.."
powershell -NoProfile -ExecutionPolicy Bypass -File "scripts\check_levels.ps1"
set "RC=%ERRORLEVEL%"
popd
echo.
pause
exit /b %RC%