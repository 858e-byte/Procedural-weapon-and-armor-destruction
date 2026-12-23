@echo off
rem Builds rule_check.exe (the plugin's rule, src\Rule.h, outside the game) into plugin\work\rule_check.
setlocal
set OUT=%~dp0..\..\work\rule_check
if not exist "%OUT%" mkdir "%OUT%"
call "C:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d "%OUT%"
cl /nologo /std:c++latest /EHsc /O2 /W4 "%~dp0main.cpp" /Fe:rule_check.exe || exit /b 1
