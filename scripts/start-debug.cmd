@echo off
setlocal
set "NEBULAVISION_CMAKE_DEBUG=1"
set "mode="
if /i "%~1"=="--stop" set "mode=--stop"
if defined mode goto runtime
if /i "%~1"=="--services-only" set "mode=--services-only"
for %%P in (class15 nebulavision_server) do (
    if not exist "%~dp0..\bin-qt6\%%P_cmake_debug.exe" (
        echo Missing %%P. Build both CMake Debug targets with Qt 6 MinGW first.
        exit /b 1
    )
)
:runtime
if not defined NEBULAVISION_RESOURCES_ROOT set "NEBULAVISION_RESOURCES_ROOT=%~dp0..\..\x"
if not defined NEBULAVISION_AGENT_PYTHON set "NEBULAVISION_AGENT_PYTHON=%USERPROFILE%\.cache\codex-runtimes\codex-primary-runtime\dependencies\python\python.exe"
if not exist "%NEBULAVISION_RESOURCES_ROOT%\runtime-python" (
    echo Missing resources. Check NEBULAVISION_RESOURCES_ROOT.
    exit /b 1
)
if not exist "%NEBULAVISION_AGENT_PYTHON%" (
    echo Missing Python. Check NEBULAVISION_AGENT_PYTHON.
    exit /b 1
)
"%NEBULAVISION_AGENT_PYTHON%" -B "%~dp0demo_launcher.py" "%NEBULAVISION_RESOURCES_ROOT%" %mode%
exit /b %errorlevel%
