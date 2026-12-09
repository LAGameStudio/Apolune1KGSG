@echo off
rem Installs Apolune 1K GSG on a GameStation Go. Runs install-windows.ps1 with script
rem execution allowed for this one process only; arguments pass through.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0install-windows.ps1" %*
set rc=%errorlevel%
pause
exit /b %rc%
