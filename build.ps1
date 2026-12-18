# ntzsh Copyright (C) 2026, PC/OpenSystems LLC
# Incremental PowerShell build script for ntzsh

param(
    [string]$OutFile = "bin/zsh.exe",
    [switch]$Clean,
    [switch]$Sanitize
)

$ErrorActionPreference = "Stop"

$objDir = if ($Sanitize) { "bin/.obj_ubsan" } else { "bin/.obj" }
if ($Clean -and (Test-Path $objDir)) {
    Remove-Item -Recurse -Force $objDir
}
if (!(Test-Path "bin")) { New-Item -ItemType Directory -Path "bin" | Out-Null }
if (!(Test-Path $objDir)) { New-Item -ItemType Directory -Path $objDir | Out-Null }

if (-not $env:INCLUDE) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vcvars = $null
    if (Test-Path $vswhere) {
        $vsPath = & $vswhere -latest -products * -property installationPath 2>$null
        if ($vsPath) {
            $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $candidate) { $vcvars = $candidate }
        }
    }
    if (-not $vcvars) {
        $vcvars = Get-ChildItem "C:\Program Files (x86)\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat",
                                "C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat" -ErrorAction SilentlyContinue |
                  Select-Object -First 1 -ExpandProperty FullName
    }
    if ($vcvars) {
        cmd /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
            if ($_ -match "^([^=]+)=(.*)$") {
                Set-Item -Path "Env:$($matches[1])" -Value $matches[2]
            }
        }
    }
}

$compiler = "clang"
if (Get-Command "clang.exe" -ErrorAction SilentlyContinue) {
    $compiler = "clang.exe"
} elseif (Test-Path "C:\Program Files\LLVM\bin\clang.exe") {
    $compiler = "C:\Program Files\LLVM\bin\clang.exe"
}

$sources = Get-Content "sources.txt" | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith("#") }

$cflags = @("-Wall", "-Wextra", "-Wno-unused-parameter", "-Isrc")
if ($Sanitize) {
    $cflags += @("-O1", "-g", "-fsanitize=undefined", "-fsanitize-trap=undefined", "-fno-omit-frame-pointer")
} else {
    $cflags += "-O2"
}
$ldflags = @(
    "-ladvapi32", "-luser32", "-lpsapi", "-lrstrtmgr",
    "-lws2_32", "-lwininet", "-liphlpapi", "-ldnsapi", "-lshell32",
    "-Wl,/STACK:8388608"
)

function Test-ObjNeedsRebuild([string]$src, [string]$obj, [string]$dep) {
    if (!(Test-Path $obj)) { return $true }
    $objTime = (Get-Item $obj).LastWriteTimeUtc
    if ((Get-Item $src).LastWriteTimeUtc -gt $objTime) { return $true }
    if (Test-Path $dep) {
        $depText = (Get-Content $dep -Raw) -replace "\\\r?\n", " "
        $colon = $depText.IndexOf(":")
        if ($colon -ge 0) {
            $deps = $depText.Substring($colon + 1) -split "\s+" | Where-Object { $_ }
            foreach ($d in $deps) {
                if ((Test-Path $d) -and ((Get-Item $d).LastWriteTimeUtc -gt $objTime)) {
                    return $true
                }
            }
        }
    }
    return $false
}

Write-Host "Building ntzsh using $compiler..." -ForegroundColor Cyan

$objs = @()
$rebuilt = 0
foreach ($src in $sources) {
    $base = $src -replace '[\\/]', '_'
    $obj = Join-Path $objDir "$base.o"
    $dep = Join-Path $objDir "$base.d"
    $objs += $obj
    if (Test-ObjNeedsRebuild $src $obj $dep) {
        & $compiler -c -MMD -MF $dep @cflags $src -o $obj
        if ($LASTEXITCODE -ne 0) {
            Write-Host "Compile failed: $src (exit code $LASTEXITCODE)" -ForegroundColor Red
            exit $LASTEXITCODE
        }
        $rebuilt++
    }
}

$needsLink = ($rebuilt -gt 0) -or !(Test-Path $OutFile)
if (-not $needsLink) {
    $outTime = (Get-Item $OutFile).LastWriteTimeUtc
    foreach ($obj in $objs) {
        if ((Get-Item $obj).LastWriteTimeUtc -gt $outTime) {
            $needsLink = $true
            break
        }
    }
}

if ($needsLink) {
    & $compiler @objs @ldflags -o $OutFile
    if ($LASTEXITCODE -ne 0) {
        Write-Host "Link failed with exit code $LASTEXITCODE" -ForegroundColor Red
        exit $LASTEXITCODE
    }
    Write-Host "Build successful ($rebuilt compiled): $OutFile" -ForegroundColor Green
} else {
    Write-Host "Up to date: $OutFile" -ForegroundColor Green
}
