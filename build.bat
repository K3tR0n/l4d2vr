@echo off
setlocal
title L4D2VR build
cd /d "%~dp0"
if not exist "dxvk\src\d3d9\d3d9_device.cpp" git submodule update --init
rem The scope needs a small change in dxvk. Only applied once.
findstr /c:"Texture_Scope" "dxvk\src\d3d9\d3d9_device.cpp" >nul 2>&1
if errorlevel 1 git -C dxvk apply --ignore-whitespace ../patches/dxvk-scope.patch
findstr /c:"Texture_Scope" "dxvk\src\d3d9\d3d9_device.cpp" >nul 2>&1
if errorlevel 1 goto nopatch

set "MSB="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do if not defined MSB set "MSB=%%I"
if not defined MSB goto nomsbuild
"%MSB%" l4d2vr.sln /m /nologo /p:Configuration=Release /p:Platform=x86 /v:minimal
if errorlevel 1 goto failed

powershell -NoProfile -ExecutionPolicy Bypass -File installer\Package.ps1
if errorlevel 1 goto failed
echo.
echo Done. Install it with Release\package\Install.bat, or share Release\L4D2VR.zip.
pause
exit /b 0

:nopatch
echo dxvk is missing or patches\dxvk-scope.patch could not be applied.
goto failed
:nomsbuild
echo Visual Studio 2022 with "Desktop development with C++" is needed.
:failed
echo.
echo BUILD FAILED
pause
exit /b 1
