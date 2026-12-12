@echo off
rem ntzsh Copyright (C) 2026, PC/OpenSystems LLC
rem Windows Batch build script for ntzsh (delegates incremental build to build.ps1)

setlocal
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0build.ps1" %*
exit /b %errorlevel%
