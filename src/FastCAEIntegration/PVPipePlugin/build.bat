@echo off
rem Build PVPipePlugin (Release) against local FastCAE/OpenFascae APPRadioss build.
setlocal
set "MSVC=D:\VS2026\VC\Tools\MSVC\14.52.37025"
set "SDK=C:\Program Files (x86)\Windows Kits\10"
set "SDKVER=10.0.26100.0"
set "QTDIR=D:\Qt\5.14.2\msvc2017_64"
set "PATH=%MSVC%\bin\Hostx64\x64;%QTDIR%\bin;%SDK%\bin\%SDKVER%\x64;%PATH%"
set "INCLUDE=%MSVC%\include;%MSVC%\atlmfc\include;%SDK%\Include\%SDKVER%\ucrt;%SDK%\Include\%SDKVER%\shared;%SDK%\Include\%SDKVER%\um;%SDK%\Include\%SDKVER%\winrt;%SDK%\Include\%SDKVER%\cppwinrt"
set "LIB=%MSVC%\lib\x64;%MSVC%\atlmfc\lib\x64;%SDK%\Lib\%SDKVER%\ucrt\x64;%SDK%\Lib\%SDKVER%\um\x64"

cd /d "%~dp0"
if not defined FASTCAE_APP_ROOT set "FASTCAE_APP_ROOT=D:/FastCAE/OpenFascae/FITK_Apps/APPRadioss"
"%QTDIR%\bin\qmake.exe" PVPipePlugin.pro "CONFIG+=release" "CONFIG-=debug"
if errorlevel 1 exit /b 1
nmake /NOLOGO
if errorlevel 1 exit /b 1
echo BUILD OK: %~dp0bin\PVPipePlugin.dll
exit /b 0