@echo off
rem Builds the VR edition with the portable xmake. Packages, caches and objects stay in this folder (.home, build); nothing on C:.
rem "build.cmd all": one DLL for SE, AE and VR, in build_all (a check only).
setlocal
set TOOL=C:\skyrim-dev\toolchain
set HERE=%~dp0
set XMAKE_GLOBALDIR=%HERE%.home
set XMAKE_PKG_CACHEDIR=%HERE%.home\cache
set XMAKE_PKG_INSTALLDIR=%HERE%.home\packages
set XMAKE_TMPDIR=%HERE%.home\tmp
set XMAKE_CONFIGDIR=%HERE%.xmake
set XMAKE_STATS=n
set OUT=build
if "%JOBS%"=="" set JOBS=6
if "%1"=="all" set PAD_RUNTIMES=all
if "%1"=="all" set OUT=build_all
if "%1"=="all" set XMAKE_CONFIGDIR=%HERE%.xmake_all
cd /d "%HERE%"
"%TOOL%\xmake\xmake.exe" f -p windows -a x64 -m release -o %OUT% -y || exit /b 1
"%TOOL%\xmake\xmake.exe" build -j %JOBS% -y || exit /b 1
