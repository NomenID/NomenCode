@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
cl /nologo /std:c11 /W3 /O2 /D_CRT_SECURE_NO_WARNINGS /Fo:build\ /Fe:build\nomencode.exe src\*.c /link ws2_32.lib
if errorlevel 1 exit /b 1
echo Built build\nomencode.exe
