@echo off
rem Build ReelCut on Windows with Visual Studio 2022 and Qt 6 (MSVC 2022 64-bit,
rem with the Qt Multimedia module). Set QTDIR to your Qt folder if it is not the one below.

rem Always build next to this script, wherever it is started from.
cd /d "%~dp0"

if "%QTDIR%"=="" set QTDIR=C:\Qt\6.12.1\msvc2022_64

cmake -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH="%QTDIR%" || goto :fail
cmake --build build --config Release || goto :fail
cmake --install build --config Release --prefix dist\ReelCut || goto :fail

echo.
echo Done. Run dist\ReelCut\bin\reelcut.exe
exit /b 0

:fail
echo.
echo Build failed. Check that QTDIR points to your Qt folder: %QTDIR%
exit /b 1
