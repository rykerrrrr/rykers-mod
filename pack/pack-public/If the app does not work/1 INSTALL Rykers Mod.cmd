@echo off
if not exist "%~dp0..\files\install.ps1" (echo This was started inside the zip. Right-click the zip, Extract All, then start it from the new folder.& pause& exit /b 1)
if not "%~1"=="" (powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\files\install.ps1" -Mods "%~1") else powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\files\install.ps1"
echo Press any key to close this window.& pause >nul
