@echo off
rem Builds the desk tools of the local damage (material, damage, worn, weapon) into plugin\work\lab.
setlocal
set OUT=%~dp0..\..\work\lab
if not exist "%OUT%" mkdir "%OUT%"
call "H:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 || exit /b 1
cd /d "%OUT%"
for %%T in (material damage worn weapon hang element) do if exist "%~dp0%%T.cpp" cl /nologo /std:c++latest /EHsc /O2 /W4 "%~dp0%%T.cpp" /Fe:%%T.exe || exit /b 1
