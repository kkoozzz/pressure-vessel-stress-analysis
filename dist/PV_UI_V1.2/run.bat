@echo off
setlocal
rem Use an ASCII, writable temp dir; CalculiX staging rejects non-ASCII paths.
if not defined LOCALAPPDATA set "LOCALAPPDATA=%USERPROFILE%\AppData\Local"
set "PV_TMP=%LOCALAPPDATA%\PVStress\tmp"
if not exist "%PV_TMP%" mkdir "%PV_TMP%"
set "TEMP=%PV_TMP%"
set "TMP=%PV_TMP%"
set "TMPDIR=%PV_TMP%"
if "%~1"=="" (
  start "" "%~dp0PVUI.exe"
) else (
  "%~dp0PVUI.exe" %*
)