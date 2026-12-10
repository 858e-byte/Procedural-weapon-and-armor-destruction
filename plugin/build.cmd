@echo off
rem Builds ProceduralArmorDestruction.dll with the portable xmake; caches and packages under H:, nothing on C:.
setlocal
set TOOL=H:\sbx\CLAUDE\MODS-STUDY\toolchain
set XMAKE_GLOBALDIR=%TOOL%\xmake-home
set XMAKE_PKG_CACHEDIR=%TOOL%\xmake-home\cache
set XMAKE_PKG_INSTALLDIR=%TOOL%\xmake-home\packages
set XMAKE_TMPDIR=%TOOL%\xmake-home\tmp
set XMAKE_STATS=n
cd /d "%~dp0"
"%TOOL%\xmake\xmake.exe" f -m release -y || exit /b 1
"%TOOL%\xmake\xmake.exe" build -y || exit /b 1
