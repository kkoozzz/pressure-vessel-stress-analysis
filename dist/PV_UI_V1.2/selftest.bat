@echo off
setlocal
set "QT_QPA_PLATFORM=offscreen"
set "PV_SELFTEST_SHOT=%~dp0selftest_ui.png"
call "%~dp0run_v10.bat" --selftest
exit /b %errorlevel%
