@echo off
setlocal
title ntzsh 5.9 Windows Uninstaller
echo ==================================================================
echo                 ntzsh 5.9 Windows Uninstaller
echo             Copyright (C) 2026, PC/OpenSystems LLC
echo ==================================================================
echo.

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [*] Administrative privileges required. Requesting elevation...
    powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Start-Process cmd.exe -ArgumentList '/c \"\"%~f0\"\"' -Verb RunAs"
    exit /b
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0uninstall.ps1"
if %errorlevel% neq 0 (
    echo [!] Uninstallation failed with error code %errorlevel%.
    pause
    exit /b %errorlevel%
)

echo.
pause
