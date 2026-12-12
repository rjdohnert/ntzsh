# ==============================================================================
#                      ntzsh 5.9 Windows Installer
#             Copyright (C) 2026, PC/OpenSystems LLC
# ==============================================================================
# Requires Administrator privileges to install into C:\Program Files\ntzsh
# and register in the system PATH.
# ==============================================================================

[CmdletBinding()]
param(
    [switch]$Uninstall,
    [switch]$NoTerminalProfile
)

$ErrorActionPreference = "Stop"

# 1. Elevate to Administrator if not already elevated
$isAdmin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $isAdmin) {
    Write-Host "[*] Requesting administrative elevation to install into Program Files..." -ForegroundColor Yellow
    try {
        $arguments = "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`""
        if ($Uninstall) { $arguments += " -Uninstall" }
        if ($NoTerminalProfile) { $arguments += " -NoTerminalProfile" }
        Start-Process -FilePath "powershell.exe" -ArgumentList $arguments -Verb RunAs
        exit 0
    } catch {
        Write-Error "Administrative elevation was denied. Please run this script as Administrator."
        exit 1
    }
}

# 2. Installation Directories
$InstallBase = "C:\Program Files\ntzsh"
$InstallBin  = "$InstallBase\bin"
$ScriptDir   = $PSScriptRoot

Write-Host ""
Write-Host "==================================================================" -ForegroundColor Cyan
Write-Host "                ntzsh 5.9 Windows System Installer                " -ForegroundColor Cyan
Write-Host "             Copyright (C) 2026, PC/OpenSystems LLC               " -ForegroundColor DarkCyan
Write-Host "==================================================================" -ForegroundColor Cyan
Write-Host ""

# 3. Source File Validation
$SourceExe = $null
$possibleExes = @(
    (Join-Path $ScriptDir "..\bin\zsh.exe"),
    (Join-Path $ScriptDir "zsh.exe"),
    (Join-Path (Get-Location) "bin\zsh.exe"),
    (Join-Path (Get-Location) "zsh.exe")
)
foreach ($cand in $possibleExes) {
    if (Test-Path $cand) {
        $SourceExe = (Resolve-Path $cand).Path
        break
    }
}

if (-not $SourceExe) {
    Write-Error "Could not locate bin\zsh.exe. Please ensure ntzsh is built prior to installation."
    exit 1
}

$SourcePng = Join-Path $ScriptDir "zsh.png"
if (-not (Test-Path $SourcePng)) {
    $altPng = Join-Path $ScriptDir "..\installer\zsh.png"
    if (Test-Path $altPng) { $SourcePng = (Resolve-Path $altPng).Path }
}

$SourceUserGuide = Join-Path $ScriptDir "USER_GUIDE.md"
if (-not (Test-Path $SourceUserGuide)) {
    $altUg = Join-Path $ScriptDir "..\USER_GUIDE.md"
    if (Test-Path $altUg) { $SourceUserGuide = (Resolve-Path $altUg).Path }
}

$SourceCmdRef = Join-Path $ScriptDir "command_reference.md"
if (-not (Test-Path $SourceCmdRef)) {
    $altCr = Join-Path $ScriptDir "..\command_reference.md"
    if (Test-Path $altCr) { $SourceCmdRef = (Resolve-Path $altCr).Path }
}

# 4. Create Destination Directories
Write-Host "[1/4] Preparing installation directories..." -ForegroundColor Yellow
if (-not (Test-Path $InstallBin)) {
    New-Item -ItemType Directory -Path $InstallBin -Force | Out-Null
}
Write-Host "      Target directory: $InstallBase" -ForegroundColor Gray

# 5. Copy Binary, Assets, and Documentation
Write-Host "[2/4] Deploying ntzsh binary and documentation..." -ForegroundColor Yellow

Copy-Item -Path $SourceExe -Destination "$InstallBin\zsh.exe" -Force
Write-Host "      Installed: $InstallBin\zsh.exe" -ForegroundColor Green

if (Test-Path $SourcePng) {
    Copy-Item -Path $SourcePng -Destination "$InstallBase\zsh.png" -Force
    Write-Host "      Installed: $InstallBase\zsh.png" -ForegroundColor Green
}

if (Test-Path $SourceUserGuide) {
    Copy-Item -Path $SourceUserGuide -Destination "$InstallBase\USER_GUIDE.md" -Force
    Write-Host "      Installed: $InstallBase\USER_GUIDE.md" -ForegroundColor Green
}

if (Test-Path $SourceCmdRef) {
    Copy-Item -Path $SourceCmdRef -Destination "$InstallBase\command_reference.md" -Force
    Write-Host "      Installed: $InstallBase\command_reference.md" -ForegroundColor Green
}

# 6. Add to System PATH
Write-Host "[3/4] Registering in System PATH..." -ForegroundColor Yellow
try {
    $machinePath = [Environment]::GetEnvironmentVariable("PATH", [EnvironmentVariableTarget]::Machine)
    $pathParts = $machinePath -split ';' | Where-Object { $_ -ne "" }
    $alreadyInPath = $false

    foreach ($p in $pathParts) {
        if ($p.TrimEnd('\') -ieq $InstallBin.TrimEnd('\')) {
            $alreadyInPath = $true
            break
        }
    }

    if (-not $alreadyInPath) {
        $newMachinePath = ($pathParts + $InstallBin) -join ';'
        [Environment]::SetEnvironmentVariable("PATH", $newMachinePath, [EnvironmentVariableTarget]::Machine)
        Write-Host "      Appended '$InstallBin' to System PATH." -ForegroundColor Green
    } else {
        Write-Host "      '$InstallBin' is already in System PATH." -ForegroundColor Gray
    }

    # Broadcast WM_SETTINGCHANGE so running shells and Explorer reload environment
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
public class Win32Native {
    [DllImport("user32.dll", SetLastError = true, CharSet = CharSet.Auto)]
    public static extern IntPtr SendMessageTimeout(
        IntPtr hWnd, uint Msg, UIntPtr wParam, string lParam,
        uint fuFlags, uint uTimeout, out UIntPtr lpdwResult);
}
"@ -ErrorAction SilentlyContinue

    [UIntPtr]$result = [UIntPtr]::Zero
    [Win32Native]::SendMessageTimeout(
        [IntPtr]0xffff, # HWND_BROADCAST
        0x001A,         # WM_SETTINGCHANGE
        [UIntPtr]::Zero,
        "Environment",
        2,              # SMTO_ABORTIFHUNG
        2000,
        [ref]$result
    ) | Out-Null

} catch {
    Write-Warning "Failed to set System PATH: $($_.Exception.Message)"
}

# 7. Add Windows Terminal Profile
if (-not $NoTerminalProfile) {
    Write-Host "[4/4] Configuring Windows Terminal profile..." -ForegroundColor Yellow

    # Target settings.json files across user AppData
    $terminalSettingsFound = 0
    $usersDir = "C:\Users"
    $userProfiles = Get-ChildItem -Path $usersDir -Directory -ErrorAction SilentlyContinue

    $targetSettingsPaths = @()
    # Check current user local appdata
    $targetSettingsPaths += "$env:LOCALAPPDATA\Packages\Microsoft.WindowsTerminal_8wekyb3d8bbwe\LocalState\settings.json"
    $targetSettingsPaths += "$env:LOCALAPPDATA\Packages\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\LocalState\settings.json"
    $targetSettingsPaths += "$env:LOCALAPPDATA\Microsoft\Windows Terminal\settings.json"

    # Also scan other user profiles in case script is running in elevated context
    foreach ($u in $userProfiles) {
        $uPath1 = "$($u.FullName)\AppData\Local\Packages\Microsoft.WindowsTerminal_8wekyb3d8bbwe\LocalState\settings.json"
        $uPath2 = "$($u.FullName)\AppData\Local\Packages\Microsoft.WindowsTerminalPreview_8wekyb3d8bbwe\LocalState\settings.json"
        $uPath3 = "$($u.FullName)\AppData\Local\Microsoft\Windows Terminal\settings.json"
        if (Test-Path $uPath1) { $targetSettingsPaths += $uPath1 }
        if (Test-Path $uPath2) { $targetSettingsPaths += $uPath2 }
        if (Test-Path $uPath3) { $targetSettingsPaths += $uPath3 }
    }

    $uniqueSettings = $targetSettingsPaths | Select-Object -Unique

    $ntzshProfileGuid = "{b143763c-7434-4b55-a13f-a36c968bc5c6}"
    $ntzshProfileObject = [PSCustomObject]@{
        guid              = $ntzshProfileGuid
        name              = "ntzsh"
        commandline       = "$InstallBin\zsh.exe"
        startingDirectory = "%USERPROFILE%"
        icon              = "$InstallBase\zsh.png"
        cursorShape       = "bar"
        font              = [PSCustomObject]@{
            face = "Cascadia Code"
            size = 11
        }
    }

    foreach ($settingsPath in $uniqueSettings) {
        if (Test-Path $settingsPath) {
            try {
                $rawJson = Get-Content -Path $settingsPath -Raw -Encoding UTF8
                # Remove comment blocks if simple JSON parsing fails
                $parsed = $null
                try {
                    $parsed = $rawJson | ConvertFrom-Json
                } catch {
                    # Strip single-line comments in case user settings has comments
                    $cleanJson = $rawJson -replace '(?m)^\s*//.*$', ''
                    $parsed = $cleanJson | ConvertFrom-Json
                }

                if ($parsed) {
                    $profileList = $null
                    if ($parsed.profiles -is [PSCustomObject] -and $parsed.profiles.list) {
                        $profileList = $parsed.profiles.list
                    } elseif ($parsed.profiles -is [System.Collections.IEnumerable]) {
                        $profileList = $parsed.profiles
                    }

                    if ($profileList) {
                        # Check if ntzsh profile already exists
                        $existing = $profileList | Where-Object { $_.guid -eq $ntzshProfileGuid -or $_.name -eq "ntzsh" }
                        if ($existing) {
                            $existing.commandline       = "$InstallBin\zsh.exe"
                            $existing.icon              = "$InstallBase\zsh.png"
                            $existing.startingDirectory = "%USERPROFILE%"
                            Write-Host "      Updated existing ntzsh profile in $settingsPath" -ForegroundColor Green
                        } else {
                            if ($parsed.profiles -is [PSCustomObject] -and $parsed.profiles.list) {
                                $parsed.profiles.list += $ntzshProfileObject
                            } else {
                                $parsed.profiles += $ntzshProfileObject
                            }
                            Write-Host "      Added ntzsh profile to $settingsPath" -ForegroundColor Green
                        }

                        $updatedJson = $parsed | ConvertTo-Json -Depth 32
                        [System.IO.File]::WriteAllText($settingsPath, $updatedJson, [System.Text.Encoding]::UTF8)
                        $terminalSettingsFound++
                    }
                }
            } catch {
                Write-Warning "Could not update terminal settings at $($settingsPath): $($_.Exception.Message)"
            }
        }
    }

    if ($terminalSettingsFound -eq 0) {
        Write-Host "      No active Windows Terminal settings.json detected (or installed via Store later)." -ForegroundColor Gray
        Write-Host "      Manual Windows Terminal profile snippet:" -ForegroundColor DarkGray
        Write-Host @"
{
  "guid": "$ntzshProfileGuid",
  "name": "ntzsh",
  "commandline": "$($InstallBin -replace '\\', '\\')\\zsh.exe",
  "startingDirectory": "%USERPROFILE%",
  "icon": "$($InstallBase -replace '\\', '\\')\\zsh.png",
  "cursorShape": "bar"
}
"@ -ForegroundColor DarkGray
    }
} else {
    Write-Host "[4/4] Skipping Windows Terminal profile creation (-NoTerminalProfile)." -ForegroundColor Gray
}

Write-Host ""
Write-Host "==================================================================" -ForegroundColor Green
Write-Host "                 ntzsh Installation Complete!                     " -ForegroundColor Green
Write-Host "==================================================================" -ForegroundColor Green
Write-Host ""
Write-Host "  Executable:  $InstallBin\zsh.exe" -ForegroundColor White
Write-Host "  Icon:        $InstallBase\zsh.png" -ForegroundColor White
Write-Host "  User Guide:  $InstallBase\USER_GUIDE.md" -ForegroundColor White
Write-Host "  Ref Manual:  $InstallBase\command_reference.md" -ForegroundColor White
Write-Host ""
Write-Host "Launch by typing 'zsh' in any Command Prompt or PowerShell," -ForegroundColor Cyan
Write-Host "or select 'ntzsh' directly from the Windows Terminal profile menu." -ForegroundColor Cyan
Write-Host ""
