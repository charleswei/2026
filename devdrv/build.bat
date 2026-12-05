@echo off
setlocal
cmake -S . -B build -A x64
if errorlevel 1 exit /b 1
cmake --build build --config Release
if errorlevel 1 exit /b 1
echo.
echo 可执行文件： build\Release\devdrv.exe
echo 先看说明：   build\Release\devdrv.exe --help
endlocal
