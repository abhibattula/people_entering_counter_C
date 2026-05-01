@echo off
rem Launch doorway-counter with MSYS2 MinGW DLLs in PATH.
rem OpenCV, SQLite3, and other MSYS2 libraries live in C:\msys64\mingw64\bin.

set "MSYS2_BIN=C:\msys64\mingw64\bin"
set "PATH=%MSYS2_BIN%;%PATH%"

rem Determine which build to use: release if available, else debug.
set "EXE=%~dp0build-release\doorway-counter.exe"
if not exist "%EXE%" set "EXE=%~dp0build\doorway-counter.exe"

if not exist "%EXE%" (
    echo ERROR: doorway-counter.exe not found. Run cmake --build build first.
    pause
    exit /b 1
)

echo Starting Doorway Counter...
echo Binary: %EXE%
echo.
"%EXE%" %*
