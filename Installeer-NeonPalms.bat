@echo off
setlocal EnableExtensions EnableDelayedExpansion
title NEON PALMS - installeren en bijwerken
rem =====================================================================
rem  NEON PALMS installer / updater
rem  - installeert het spel in %LOCALAPPDATA%\NeonPalms (geen admin nodig)
rem  - kijkt op GitHub of er een nieuwere versie is en haalt die op
rem  - controleert de download met een SHA-256 vingerafdruk
rem  - maakt een snelkoppeling op het bureaublad en start het spel
rem =====================================================================

set "INSTALL=%LOCALAPPDATA%\NeonPalms"
set "BASE=https://raw.githubusercontent.com/Guus-vscode/Gta6/HEAD/bin"
set "EXE=%INSTALL%\NeonPalms.exe"
set "VERFILE=%INSTALL%\version.txt"
set "TMPVER=%TEMP%\neonpalms_version.txt"
set "TMPEXE=%INSTALL%\NeonPalms.exe.download"

echo.
echo   =============================================
echo      NEON PALMS  -  installeren / bijwerken
echo   =============================================
echo.
echo   Map: %INSTALL%
echo.

if not exist "%INSTALL%" mkdir "%INSTALL%"
del /f /q "%INSTALL%\NeonPalms.exe.old" "%INSTALL%\NeonPalms.exe.new" "%TMPEXE%" >nul 2>&1

rem ----- versie-informatie van GitHub ophalen -----
call :download "%BASE%/version.txt?nocache=%RANDOM%%RANDOM%" "%TMPVER%"
if errorlevel 1 (
    echo   Kon GitHub niet bereiken. Controleer je internetverbinding.
    goto fail
)

set "REMOTE_BUILD=0"
set "REMOTE_SHA="
for /f "usebackq tokens=1,* delims==" %%a in ("%TMPVER%") do (
    if /i "%%a"=="build" set "REMOTE_BUILD=%%b"
    if /i "%%a"=="windows_sha256" set "REMOTE_SHA=%%b"
)
if not defined REMOTE_SHA (
    echo   De versie-informatie op GitHub is onleesbaar.
    goto fail
)

rem ----- staat de nieuwste versie al op deze pc? -----
set "LOCAL_SHA="
if exist "%EXE%" call :hash "%EXE%" LOCAL_SHA
if /i "!LOCAL_SHA!"=="!REMOTE_SHA!" (
    echo   Je hebt de nieuwste versie al ^(build !REMOTE_BUILD!^).
    copy /y "%TMPVER%" "%VERFILE%" >nul
    goto shortcut
)

if exist "%EXE%" (
    echo   Er is een nieuwe versie: build !REMOTE_BUILD!. Bijwerken...
) else (
    echo   NEON PALMS staat nog niet op deze pc. Installeren ^(build !REMOTE_BUILD!^)...
)
echo.

call :download "%BASE%/NeonPalms.exe?build=!REMOTE_BUILD!" "%TMPEXE%"
if errorlevel 1 (
    echo   Download mislukt.
    goto fail
)

rem ----- download controleren -----
set "NEW_SHA="
call :hash "%TMPEXE%" NEW_SHA
if /i not "!NEW_SHA!"=="!REMOTE_SHA!" (
    echo   Het gedownloade bestand klopt niet. GitHub is misschien nog aan het bijwerken:
    echo   probeer het over een paar minuten opnieuw.
    del /f /q "%TMPEXE%" >nul 2>&1
    goto fail
)

rem ----- oude versie vervangen -----
tasklist /fi "imagename eq NeonPalms.exe" 2>nul | find /i "NeonPalms.exe" >nul
if not errorlevel 1 (
    echo   Het spel draait nog. Sluit NEON PALMS en druk dan op een toets.
    pause >nul
)
if exist "%EXE%" del /f /q "%EXE%" >nul 2>&1
if exist "%EXE%" (
    echo   Kon de oude versie niet vervangen. Is het spel nog open?
    del /f /q "%TMPEXE%" >nul 2>&1
    goto fail
)
move /y "%TMPEXE%" "%EXE%" >nul
copy /y "%TMPVER%" "%VERFILE%" >nul
echo.
echo   Klaar: build !REMOTE_BUILD! staat erop.

:shortcut
rem ----- snelkoppeling op het bureaublad -----
powershell -NoProfile -ExecutionPolicy Bypass -Command "$s=(New-Object -ComObject WScript.Shell).CreateShortcut([Environment]::GetFolderPath('Desktop')+'\NEON PALMS.lnk'); $s.TargetPath='%EXE%'; $s.WorkingDirectory='%INSTALL%'; $s.Description='NEON PALMS'; $s.Save()" >nul 2>&1

:start
echo.
echo   NEON PALMS wordt gestart. Veel plezier!
start "" /d "%INSTALL%" "%EXE%"
timeout /t 3 >nul
exit /b 0

:fail
echo.
if exist "%EXE%" (
    echo   Ik start de versie die al op je pc staat.
    goto start
)
echo   Druk op een toets om te sluiten.
pause >nul
exit /b 1

rem ---------------------------------------------------------------------
rem  :download url bestand   (curl.exe zit in Windows 10/11, anders PowerShell)
rem ---------------------------------------------------------------------
:download
del /f /q "%~2" >nul 2>&1
where curl >nul 2>&1
if not errorlevel 1 (
    curl -fL --retry 2 --progress-bar -o "%~2" "%~1"
    if not errorlevel 1 if exist "%~2" exit /b 0
)
powershell -NoProfile -ExecutionPolicy Bypass -Command "try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12; $ProgressPreference='SilentlyContinue'; Invoke-WebRequest -UseBasicParsing -Uri '%~1' -OutFile '%~2'; exit 0 } catch { exit 1 }"
if errorlevel 1 exit /b 1
if not exist "%~2" exit /b 1
exit /b 0

rem ---------------------------------------------------------------------
rem  :hash bestand variabele   (SHA-256 met certutil, zit in elke Windows)
rem ---------------------------------------------------------------------
:hash
set "_H="
for /f "skip=1 delims=" %%h in ('certutil -hashfile "%~1" SHA256') do if not defined _H set "_H=%%h"
if defined _H set "_H=!_H: =!"
set "%~2=!_H!"
exit /b 0
