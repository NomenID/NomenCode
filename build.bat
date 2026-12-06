@echo off
rem SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

set "VSINSTALL="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
)

if defined VSINSTALL if exist "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" call "%VSINSTALL%\VC\Auxiliary\Build\vcvars64.bat" >nul

where cl >nul 2>nul
if errorlevel 1 (
    echo Visual Studio C++ tools were not found.
    echo Install the "Desktop development with C++" workload, or run this from a Developer Command Prompt.
    exit /b 1
)

if not exist build mkdir build
rc /nologo /I assets\brand /fo build\nomencode.res src\nomencode.rc
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W4 /O2 /utf-8 /D_CRT_SECURE_NO_WARNINGS /Fo:build\ /Fe:build\nomencode.exe src\*.c build\nomencode.res /link ws2_32.lib user32.lib shell32.lib gdi32.lib
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W4 /O2 /utf-8 /D_CRT_SECURE_NO_WARNINGS /Fo:build\open_main.obj /Fe:build\nomencode-open.exe src\win\open_main.c build\nomencode.res /link user32.lib shell32.lib /SUBSYSTEM:WINDOWS
if errorlevel 1 exit /b 1
echo Built build\nomencode.exe and build\nomencode-open.exe
