@echo off
rem Builds and runs merge_test (out of the game). The pieces are read from the other project's work\lab, never written.
call C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat >nul
cd /d "%~dp0..\.."
set LAB=C:\skyrim-dev\procedural-armor-destruction\plugin\work\lab
cl /nologo /std:c++latest /EHsc /O2 /W3 /DUNICODE /D_CRT_SECURE_NO_WARNINGS tools\merge_test\main.cpp /Fo:work\merge\ /Fe:work\merge\merge_test.exe /link d3d11.lib dxguid.lib || exit /b 1
work\merge\merge_test.exe shaders\PAD work\merge %LAB%\jeu.padm %LAB%\shields30.padm %LAB%\weapons40.padm
