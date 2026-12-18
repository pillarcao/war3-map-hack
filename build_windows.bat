@echo off
rem DisplayHelper one-click native Windows build (MSVC + CMake).
rem Usage: build_windows.bat [Win32| x64]   (default Win32)
setlocal
cd /d "%~dp0"
set "TARGET_ARCH=%~1"
if "%TARGET_ARCH%"=="" set "TARGET_ARCH=Win32"
if /i "%TARGET_ARCH%"=="x64" (
  set "TARGET_ARCH=x64"
  set "OUT_NAME=DisplayHelper_x64.exe"
) else (
  set "TARGET_ARCH=Win32"
  set "OUT_NAME=DisplayHelper.exe"
)
where cmake >nul 2>nul
if errorlevel 1 (
  echo [ERROR] cmake not found in PATH. Install CMake and Visual Studio 2019/2022 Build Tools ^(Desktop development with C++^).
  exit /b 1
)
if not exist dist mkdir dist
cmake -S . -B "build_%TARGET_ARCH%" -A %TARGET_ARCH%
if errorlevel 1 (
  echo [ERROR] CMake configure failed. Ensure MSVC x86/x64 toolchain is installed.
  exit /b 1
)
cmake --build "build_%TARGET_ARCH%" --config Release
if errorlevel 1 (
  echo [ERROR] Build failed.
  exit /b 1
)
copy /Y "build_%TARGET_ARCH%\Release\DisplayHelper.exe" "dist\%OUT_NAME%" >nul
if errorlevel 1 (
  echo [ERROR] Build output not found: build_%TARGET_ARCH%\Release\DisplayHelper.exe
  exit /b 1
)
echo [OK] Built dist\%OUT_NAME%
echo Note: native MSVC build links the Windows UCRT; for Windows 7 or a minimal VM use build.sh with Zig 0.11 (MSVCRT), or build_mingw.bat.
exit /b 0
