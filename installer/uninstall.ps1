# ==============================================================================
#                      ntzsh 5.9 Windows Uninstaller
#             Copyright (C) 2026, PC/OpenSystems LLC
# ==============================================================================

[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"

# Elevate if not admin
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "[*] Requesting administrative elevation to uninstall from Program Files..." -ForegroundColor Yellow
    try {
        Start-Process -FilePath "powershell.exe" -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`"" -Verb RunAs
        exit 0
    } catch {
        Write-Error "Elevation denied. Please run as Administrator."
        exit 1
    }
}

$InstallBase = "C:\Program Files\ntzsh"
$InstallBin  = "$InstallBase\bin"

Write-Host ""
Write-Host "==================================================================" -ForegroundColor Cyan
Write-Host "               ntzsh 5.9 Windows Uninstaller                     " -ForegroundColor Cyan
Write-Host "             Copyright (C) 2026, PC/OpenSystems LLC               " -ForegroundColor DarkCyan
Write-Host "==================================================================" -ForegroundColor Cyan
Write-Host ""

# 1. Remove from System PATH
Write-Host "[1/3] Removing from System PATH..." -ForegroundColor Yellow
try {
    $machinePath = [Environment]::GetEnvironmentVariable("PATH", [EnvironmentVariableTarget]::Machine)
    $pathParts = $machinePath -split ';' | Where-Object { $_ -ne "" -and ($_.TrimEnd('\') -ine $InstallBin.TrimEnd('\')) }
    $newMachinePath = $pathParts -join ';'
    [Environment]::SetEnvironmentVariable("PATH", $newMachinePath, [EnvironmentVariableTarget]::Machine)
    Write-Host "      Removed '$InstallBin' from System PATH." -ForegroundColor Green
} catch {
    Write-Warning "Could not update System PATH: $($_.Exception.Message)"
}

# 2. Remove Windows Terminal Profile
Write-Host "[2/3] Removing Windows Terminal profile..." -ForegroundColor Yellow
$ntzshProfileGuid = "{b143763c-7434-4b55-a13f-a36c968bc5c6}"

$usersDir = "C:\Users"
$userProfiles = Get-ChildItem -Path $usersDir -Directory -ErrorAction SilentlyContinue
$targetSettingsPaths = @(
    "$env:LOCALAPPDATA\Packages\Microsoft.WindowsTerminal_8wekyb3d8bbwe\LocalState\settings.json",
    "$env:LOCALAPPDATA\Packages\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\LocalState\settings.json",
    "$env:LOCALAPPDATA\Microsoft\Windows Terminal\settings.json"
)
foreach ($u in $userProfiles) {
    $targetSettingsPaths += "$($u.FullName)\AppData\Local\Packages\Microsoft.WindowsTerminal_8wekyb3d8bbwe\LocalState\settings.json"
    $targetSettingsPaths += "$($u.FullName)\AppData\Local\Packages\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\LocalState\settings.json"
    $targetSettingsPaths += "$($u.FullName)\AppData\Local\Microsoft\Windows Terminal\settings.json"
}

$uniqueSettings = $targetSettingsPaths | Select-Object -Unique

foreach ($settingsPath in $uniqueSettings) {
    if (Test-Path $settingsPath) {
        try {
            $rawJson = Get-Content -Path $settingsPath -Raw -Encoding UTF8
            $cleanJson = $rawJson -replace '(?m)^\s*//.*$', ''
            $parsed = $cleanJson | ConvertFrom-Json
            if ($parsed) {
                if ($parsed.profiles -is [PSCustomObject] -and $parsed.profiles.list) {
                    $filtered = $parsed.profiles.list | Where-Object { $_.guid -ne $ntzshProfileGuid -and $_.name -ne "ntzsh" }
                    $parsed.profiles.list = @($filtered)
                } elseif ($parsed.profiles -is [System.Collections.IEnumerable]) {
                    $filtered = $parsed.profiles | Where-Object { $_.guid -ne $ntzshProfileGuid -and $_.name -ne "ntzsh" }
                    $parsed.profiles = @($filtered)
                }
                $updatedJson = $parsed | ConvertTo-Json -Depth 32
                [System.IO.File]::WriteAllText($settingsPath, $updatedJson, [System.Text.Encoding]::UTF8)
                Write-Host "      Removed ntzsh profile from $settingsPath" -ForegroundColor Green
            }
        } catch {
            Write-Warning "Could not update $($settingsPath): $($_.Exception.Message)"
        }
    }
}

# 3. Delete Installation Directory
Write-Host "[3/3] Removing installation files..." -ForegroundColor Yellow
if (Test-Path $InstallBase) {
    try {
        Remove-Item -Path $InstallBase -Recurse -Force
        Write-Host "      Removed $InstallBase" -ForegroundColor Green
    } catch {
        Write-Warning "Could not completely remove $($InstallBase): $($_.Exception.Message)"
    }
} else {
    Write-Host "      Directory $InstallBase not found." -ForegroundColor Gray
}

Write-Host ""
Write-Host "ntzsh has been successfully uninstalled." -ForegroundColor Green
Write-Host ""
