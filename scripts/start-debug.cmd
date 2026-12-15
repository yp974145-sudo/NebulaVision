@echo off
setlocal
set "NEBULAVISION_CMAKE_DEBUG=1"
for %%P in (class15 nebulavision_server) do (
    if not exist "%~dp0..\bin-qt6\%%P_cmake_debug.exe" (
        echo Missing %%P. Build both CMake Debug targets with Qt 6 MinGW first.
        exit /b 1
    )
)
if not exist "%~dp0..\..\x\start-demo.ps1" (
    echo Missing local runtime in sibling folder x.
    exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\..\x\start-demo.ps1"
exit /b %errorlevel%
