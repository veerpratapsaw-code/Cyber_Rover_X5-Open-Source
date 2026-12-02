@echo off
title CYBERROVER X5 - STABLE v5.0 (5G TAILSCALE + ESP-NOW + ASPHALT 9 HUD)
color 0B

echo ================================================================================
echo   CYBERROVER X5 - STABLE v5.0 HYBRID 5G / ESP-NOW COCKPIT + ASPHALT 9 HUD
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
    pause
    exit /b 1
)

%PYTHON_EXE% -c "import serial" >nul 2>nul
if %errorlevel% neq 0 (
    echo [!] Installing pyserial...
    %PYTHON_EXE% -m pip install pyserial
)

echo IMPORTANT: Close Arduino IDE Serial Monitor before selecting Mode [1]!
echo Launching CyberRover X5 v5.0 Cockpit (Asphalt 9 Web HUD opens automatically)...
echo.

set "SCRIPT_PATH=%~dp0pc_cockpit\pc_ground_station_cockpit.py"
%PYTHON_EXE% "%SCRIPT_PATH%"

if %errorlevel% neq 0 (
    echo.
    echo [!] Cockpit session closed with exit code %errorlevel%.
    echo.
    pause >nul
)
