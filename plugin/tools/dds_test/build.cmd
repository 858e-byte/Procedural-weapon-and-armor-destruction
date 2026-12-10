@echo off
rem Builds dds_test.exe (src\Dds.h outside the game) into plugin\work\dds.
setlocal
set OUT=%~dp0..\..\work\dds
if not exist "%OUT%" mkdir "%OUT%"
call "H:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d "%OUT%"
cl /nologo /std:c++latest /EHsc /O2 /W4 "%~dp0main.cpp" /Fe:dds_test.exe || exit /b 1
