@echo off
setlocal
rem keep runtime temporary files on D: (avoid writing under C:/Users)
if not exist "%~dp0_tmp" mkdir "%~dp0_tmp"
set "TEMP=%~dp0_tmp"
set "TMP=%~dp0_tmp"
set "TMPDIR=%~dp0_tmp"
if "%~1"=="" (
  start "" "%~dp0PVUI.exe"
) else (
  "%~dp0PVUI.exe" %*
)
