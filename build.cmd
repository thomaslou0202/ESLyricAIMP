@echo off
rem build.cmd = plugin DLL + self-test, 32-bit (AIMP 5.40 here is 32-bit)
setlocal
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul || exit /b 1
if not exist build mkdir build
set F=/nologo /std:c++20 /utf-8 /EHsc /O2 /MT /W3 /DUNICODE /D_UNICODE /DNOMINMAX /Isdk /Fobuild\ /Febuild\
for %%f in (quickjs libregexp libunicode dtoa) do if not exist build\%%f.obj cl /nologo /std:c11 /experimental:c11atomics /O2 /MT /W0 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /c /Fobuild\ third_party\quickjs\%%f.c || exit /b 1
set Q=build\quickjs.obj build\libregexp.obj build\libunicode.obj build\dtoa.obj
set L=/link /NOLOGO WindowsApp.lib user32.lib gdi32.lib shell32.lib ole32.lib normaliz.lib icu.lib
if not "%1"=="test" cl %F% /LD src\aimp_eslyric.cpp %Q% %L% d2d1.lib dwrite.lib /DLL /OUT:build\aimp_eslyric.dll || exit /b 1
if not "%1"=="dll" cl %F% src\selftest.cpp %Q% %L% /OUT:build\selftest.exe && build\selftest.exe
