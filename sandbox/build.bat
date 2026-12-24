@echo off
rem Builds SandboxSaves.dll, SandboxInput.dll and Sandbox.asi in build\public. They go in the mods folder.
setlocal
cd /d "%~dp0"
if not defined VCINSTALLDIR call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set OUT=build\public
set CL=/DRYKERS_PUBLIC=1 %CL%
if not exist %OUT% mkdir %OUT%
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /wd4996 saves.cpp /Fo%OUT%\ /Fe%OUT%\SandboxSaves.dll /link /NOLOGO shell32.lib ole32.lib || exit /b 1
cl /nologo /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /wd4996 input.cpp /Fo%OUT%\ /Fe%OUT%\SandboxInput.dll /link /NOLOGO user32.lib || exit /b 1
lib /nologo /machine:x64 /def:..\addon\kit\vicehook\ViceHook.def /out:%OUT%\ViceHook.lib >nul || exit /b 1
cl /nologo /bigobj /std:c++17 /O2 /EHsc /MT /LD /utf-8 /W3 /wd4996 /I..\addon\kit /I..\addon\kit\vicehook\inc sandbox.cpp /Fo%OUT%\ /Fe%OUT%\Sandbox.asi /link /NOLOGO %OUT%\ViceHook.lib user32.lib winmm.lib || exit /b 1
echo Built %OUT%
