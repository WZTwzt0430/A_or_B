@echo off
setlocal
pushd "%~dp0.."
call "%~dp0version.bat"
if not defined AORB_VERSION goto version_error

rem ============================================================
rem  Build the installer: dist\A_or_B-<version>-setup.exe
rem
rem    bin\A_or_B.exe
rem    bin\aorb_core.dll
rem    installer\Readme.txt  -> payload\readme (game introduction)
rem        -> build\payload.zip -> embedded into the setup exe
rem
rem  Requires: the app already built (scripts\build.bat)
rem ============================================================

set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" set "CSC=%WINDIR%\Microsoft.NET\Framework\v4.0.30319\csc.exe"
if not exist "%CSC%" goto no_csc

if not exist "bin\A_or_B.exe" goto no_app
if not exist "bin\aorb_core.dll" goto no_app

if not exist "build\" mkdir "build"
if not exist "dist\"  mkdir "dist"

echo [package] packing payload ...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0make_payload.ps1"
if errorlevel 1 goto payload_error

set "OUT=dist\A_or_B-%AORB_VERSION%-setup.exe"
if exist "%OUT%" del /q "%OUT%"

echo [package] compiling installer ...
"%CSC%" /nologo /target:winexe /platform:anycpu /codepage:65001 ^
    /out:"%OUT%" ^
    /win32manifest:"installer\setup.manifest" ^
    /win32icon:"assets\app.ico" ^
    /reference:System.dll ^
    /reference:System.Drawing.dll ^
    /reference:System.IO.Compression.dll ^
    /reference:System.Windows.Forms.dll ^
    /resource:"build\payload.zip",payload.zip ^
    "generated\version.generated.cs" ^
    "installer\Setup.cs"
if errorlevel 1 goto compile_error

rem ============================================================
rem  Update installer: same embedded payload, runs asInvoker so
rem  the updater can install silently without UAC when permitted.
rem ============================================================
set "UPDATE=dist\A_or_B-%AORB_VERSION%-updatesetup.exe"
if exist "%UPDATE%" del /q "%UPDATE%"

echo [package] compiling update installer ...
"%CSC%" /nologo /target:winexe /platform:anycpu /codepage:65001 ^
    /out:"%UPDATE%" ^
    /win32manifest:"installer\update.manifest" ^
    /win32icon:"assets\app.ico" ^
    /reference:System.dll ^
    /reference:System.Drawing.dll ^
    /reference:System.IO.Compression.dll ^
    /reference:System.Windows.Forms.dll ^
    /resource:"build\payload.zip",payload.zip ^
    "generated\version.generated.cs" ^
    "installer\Setup.cs"
if errorlevel 1 goto compile_error

rem ============================================================
rem  Portable zip: the web installer downloads this from Release
rem  Content is the same as payload.zip (exe + dll + readme)
rem ============================================================
set "ZIP=dist\A_or_B-%AORB_VERSION%-win64.zip"
if exist "%ZIP%" del /q "%ZIP%"
copy /y "build\payload.zip" "%ZIP%" >nul
if errorlevel 1 goto payload_error
echo [package] portable zip: %ZIP%

rem ============================================================
rem  Web installer: tiny exe, downloads the zip at install time
rem ============================================================
set "WEB=dist\A_or_B-%AORB_VERSION%-websetup.exe"
if exist "%WEB%" del /q "%WEB%"

echo [package] compiling web installer ...
"%CSC%" /nologo /target:winexe /platform:anycpu /codepage:65001 ^
    /out:"%WEB%" ^
    /win32manifest:"installer\setup.manifest" ^
    /win32icon:"assets\app.ico" ^
    /reference:System.dll ^
    /reference:System.Drawing.dll ^
    /reference:System.IO.Compression.dll ^
    /reference:System.IO.Compression.FileSystem.dll ^
    /reference:System.Windows.Forms.dll ^
    "generated\version.generated.cs" ^
    "installer\WebSetup.cs"
if errorlevel 1 goto compile_error

echo [package] done: %CD%\%OUT%
echo [package]       %CD%\%UPDATE%
echo [package]       %CD%\%ZIP%
echo [package]       %CD%\%WEB%
popd
exit /b 0

:no_csc
echo [package] csc.exe not found. Install the .NET Framework 4.x.
popd
exit /b 1

:version_error
echo [package] version metadata is missing.
popd
exit /b 1

:no_app
echo [package] bin\A_or_B.exe or bin\aorb_core.dll missing.
echo [package] Run scripts\build.bat first.
popd
exit /b 1

:payload_error
echo [package] failed to build payload.zip
popd
exit /b 1

:compile_error
echo [package] compile failed.
popd
exit /b 1
