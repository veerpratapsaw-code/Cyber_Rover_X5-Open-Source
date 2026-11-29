@echo off
title CYBERROVER X5 - STABLE v4.4 ZERO-LATENCY PC COCKPIT
color 0A

echo ================================================================================
echo   CYBERROVER X5 - STABLE v4.4 DIRECT-PATH PC COCKPIT (921600 BAUD / 200+ Hz)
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

echo IMPORTANT: Close Arduino IDE Serial Monitor before continuing!
echo Launching V4.4 Stable Cockpit...
echo.

set "SCRIPT_PATH=%~dp0pc_cockpit\pc_ground_station_cockpit.py"
%PYTHON_EXE% "%SCRIPT_PATH%"

if %errorlevel% neq 0 (
    echo.
    echo [!] Cockpit session closed with exit code %errorlevel%.
)

echo.
pause >nul
