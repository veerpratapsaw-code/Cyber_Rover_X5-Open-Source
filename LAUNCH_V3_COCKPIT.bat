@echo off
title CYBERROVER X5 - VERSION 3.0 PC GROUND STATION COCKPIT
color 0A

echo ================================================================================
echo   CYBERROVER X5 - VERSION 3.0: HIGH-PRECISION 90 Hz PC COCKPIT LAUNCHER
echo   Lead Architect: Veer Pratap Saw - Katras / Ramgarh, Jharkhand
echo ================================================================================
echo.

set "PYTHON_EXE="
if exist "C:\Users\sanjay\AppData\Local\Programs\Python\Python310\python.exe" (
    set "PYTHON_EXE=C:\Users\sanjay\AppData\Local\Programs\Python\Python310\python.exe"
) else (
    where py >nul 2>nul
    if %errorlevel% equ 0 (
        set "PYTHON_EXE=py -3"
    ) else (
        where python >nul 2>nul
        if %errorlevel% equ 0 (
            set "PYTHON_EXE=python"
        )
    )
)

if "%PYTHON_EXE%"=="" (
    color 0C
    echo [ERROR] Python was not found on your system!
    echo Please install Python 3.10+ from python.org.
    echo.
    pause
    exit /b 1
)

echo [*] Detected Python Engine: %PYTHON_EXE%

echo [*] Checking PySerial library...
%PYTHON_EXE% -c "import serial" >nul 2>nul
if %errorlevel% neq 0 (
    echo [!] Installing pyserial...
    %PYTHON_EXE% -m pip install pyserial
)
echo [*] PySerial verified successfully.
echo.

echo --------------------------------------------------------------------------------
echo   IMPORTANT REMINDER:
echo   Close the Serial Monitor in Arduino IDE!
echo   If Arduino IDE holds COM3 open, Windows will block the cockpit with
echo   'Access is Denied'.
echo --------------------------------------------------------------------------------
echo.
echo Launching Cockpit now...
echo.

set "SCRIPT_PATH=%~dp0user\development\firmware\03_pc_cockpit\pc_ground_station_cockpit.py"
if not exist "%SCRIPT_PATH%" (
    set "SCRIPT_PATH=%~dp0user\stable_versions\v3_nrf24_ground_station_teleop\03_pc_cockpit\pc_ground_station_cockpit.py"
)
if not exist "%SCRIPT_PATH%" (
    set "SCRIPT_PATH=%~dp003_pc_cockpit\pc_ground_station_cockpit.py"
)

%PYTHON_EXE% "%SCRIPT_PATH%"

if %errorlevel% neq 0 (
    echo.
    echo [!] Cockpit session closed with exit code %errorlevel%.
    echo.
    echo Press any key to exit this window...
    pause >nul
)

exit /b 0
