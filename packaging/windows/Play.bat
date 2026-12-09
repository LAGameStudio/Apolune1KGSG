@echo off
rem Starts Apolune 1K GSG in the GameStation Go simulator. Saves go to gsg-data beside this file.
cd /d "%~dp0"
start "" "%~dp0gsgsim.exe" --data "%~dp0gsg-data" "%~dp0apolune1k_gsg.dll"
