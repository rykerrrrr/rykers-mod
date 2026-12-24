@echo off
rem Builds RykersOutfits.asi in build\public. It goes in the mods folder, beside Kerosene.asi.
setlocal
cd /d "%~dp0"
if not defined VCINSTALLDIR call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set OUT=build\public
set ASI=RykersOutfits.asi
set CL=/DRYKERS_PUBLIC=1 %CL%
if not exist %OUT% mkdir %OUT%
lib /nologo /machine:x64 /def:kit\vicehook\ViceHook.def /out:%OUT%\ViceHook.lib >nul || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS /Ikit /Ikit\vicehook\inc outfits.cpp /Fo%OUT%\ /Fe%OUT%\%ASI% /link /NOLOGO %OUT%\ViceHook.lib user32.lib || exit /b 1
echo Built %OUT%\%ASI%
