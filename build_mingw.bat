@echo off
rem DisplayHelper one-click MinGW-w64 (i686) native build -> dist\DisplayHelper.exe
rem Requires i686-w64-mingw32-g++ in PATH (MSYS2 / MinGW-w64).
setlocal
cd /d "%~dp0"
where i686-w64-mingw32-g++ >nul 2>nul
if errorlevel 1 (
  echo [ERROR] i686-w64-mingw32-g++ not found in PATH. Install MSYS2/MinGW-w64 i686 toolchain.
  exit /b 1
)
if not exist dist mkdir dist
i686-w64-mingw32-g++ -std=c++17 -O2 -s -DKKR_WINMAIN_WRAPPER -static -Wl,--subsystem,windows -Wl,--entry=WinMainCRTStartup ^
  src\main.cpp -o dist\DisplayHelper.exe ^
  -lpsapi -lversion -luser32 -lgdi32 -lshell32 -ladvapi32
if errorlevel 1 (
  echo [ERROR] Build failed.
  exit /b 1
)
echo [OK] Built dist\DisplayHelper.exe with MinGW-w64.
exit /b 0
