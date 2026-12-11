@echo off
setlocal
pushd "%~dp0"
wsl.exe --distribution Ubuntu-22.04 -- bash ./run-orca-chat.sh
set "exit_code=%ERRORLEVEL%"
popd
if not "%exit_code%"=="0" (
    echo.
    echo See README.md for Ubuntu and WSL setup.
    pause
)
exit /b %exit_code%
