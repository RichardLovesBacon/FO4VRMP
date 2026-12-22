@echo off
rem Downloads and installs the mods FO4VR Multiplayer needs or recommends. Options: see install-mods.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install-mods.ps1" %*
pause
