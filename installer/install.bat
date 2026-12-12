@echo off
setlocal
title ntzsh 5.9 Windows Installer
echo ==================================================================
echo                  ntzsh 5.9 Windows Installer
echo             Copyright (C) 2026, PC/OpenSystems LLC
echo ==================================================================
echo.

:: Check for Administrator permissions
net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [*] Administrative privileges required. Requesting elevation...
    powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Start-Process cmd.exe -ArgumentList '/c \"\"%~f0\"\"' -Verb RunAs"
    exit /b
)

:: Run PowerShell installer
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1"
if %errorlevel% neq 0 (
    echo [!] Installation failed with error code %errorlevel%.
    pause
    exit /b %errorlevel%
)

echo.
pause
