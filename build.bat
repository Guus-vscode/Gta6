@echo off
rem ======================================================================
rem  NEON PALMS - Windows build script
rem
rem  You do NOT need to install anything. The first time you run this,
rem  it downloads a portable C/C++ compiler (Zig, ~95 MB) into the
rem  "tools" folder. After that it compiles the game in a few seconds.
rem
rem  Usage:  double-click build.bat      (builds and starts the game)
rem          build.bat norun             (only builds)
rem ======================================================================
setlocal
cd /d "%~dp0"
set "ZIG_VERSION=0.16.0"
set "ZIG_NAME=zig-x86_64-windows-%ZIG_VERSION%"
set "ZIG=%~dp0tools\%ZIG_NAME%\zig.exe"

if exist "%ZIG%" goto build

echo.
echo  [1/2] Downloading the portable Zig compiler %ZIG_VERSION% (one time only, ~95 MB)...
if not exist tools mkdir tools
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -Uri 'https://ziglang.org/download/%ZIG_VERSION%/%ZIG_NAME%.zip' -OutFile 'tools\zig.zip'; Expand-Archive -Path 'tools\zig.zip' -DestinationPath 'tools' -Force; Remove-Item 'tools\zig.zip'"
if errorlevel 1 goto dlfail
if not exist "%ZIG%" goto dlfail

:build
echo.
echo  [2/2] Compiling NEON PALMS (C++, optimized)...
echo        The very first build also prepares the C runtime and can take a minute.
"%ZIG%" cc -x c++ -std=c++17 -O2 -fno-exceptions -fno-rtti -fno-threadsafe-statics -target x86_64-windows-gnu -Wl,--subsystem,windows src\main.cpp -x none res\neonpalms.rc -o NeonPalms.exe -lgdi32 -luser32 -lwinmm
if errorlevel 1 goto buildfail
echo.
echo  Done! NeonPalms.exe is ready.
if /i "%~1"=="norun" goto end
start "" "%~dp0NeonPalms.exe"
goto end

:dlfail
echo.
echo  Could not download the compiler. Check your internet connection,
echo  or download %ZIG_NAME%.zip from https://ziglang.org/download/
echo  and unzip it into the "tools" folder next to this script.
pause
exit /b 1

:buildfail
echo.
echo  Build failed - see the messages above.
pause
exit /b 1

:end
endlocal
