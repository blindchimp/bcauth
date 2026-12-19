# build_installer.ps1
# Copyright (c) 2026-present, Dwyco, Inc.
#
# Build bcauth and package it as a Windows installer (.exe).
#
# This script runs build_zip.ps1 (which builds bcauth and stages the app
# with windeployqt), then compiles bcauth.iss with Inno Setup 6.2's ISCC.
# Output: bcauth-<version>-win64-setup.exe in -OutputDir.
#
# Usage:
#   .\build_installer.ps1 [-QtPath <path>] [-OutputDir <dir>] [-BuildDir <dir>]
#                         [-Crypto8Dir <path>] [-Iscc <path>]
#                         [-Clean] [-SkipBuild] [-Help]

[CmdletBinding()]
param(
    [string]$QtPath,
    [string]$OutputDir,
    [string]$BuildDir,
    [string]$Crypto8Dir,
    [string]$Iscc,
    [switch]$Clean,
    [switch]$SkipBuild,
    [switch]$Help
)

$ErrorActionPreference = "Stop"
if (Test-Path Variable:PSNativeCommandUseErrorActionPreference) {
    $PSNativeCommandUseErrorActionPreference = $false
}

$APP_NAME    = "bcauth"
$PROJECT_DIR = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $BuildDir)  { $BuildDir  = Join-Path ([System.IO.Path]::GetTempPath()) "bcauth-build" }
if (-not $OutputDir) { $OutputDir = $PROJECT_DIR }
$VERSION_FILE = Join-Path $PROJECT_DIR "VERSION.txt"
$ISS_FILE     = Join-Path $PROJECT_DIR "bcauth.iss"

function Fail([string]$Message) {
    Write-Host ""
    Write-Host "Error: $Message" -ForegroundColor Red
    exit 1
}

function Show-Help {
    Write-Host "Usage: .\build_installer.ps1 [options]"
    Write-Host ""
    Write-Host "Options:"
    Write-Host "  -QtPath <path>      Path to Qt installation (e.g. C:\Qt\6.12.1\msvc2022_64)"
    Write-Host "  -OutputDir <dir>    Directory for the installer .exe (default: project root)"
    Write-Host "  -BuildDir <dir>     CMake build directory (default: %TEMP%\bcauth-build)"
    Write-Host "  -Crypto8Dir <path>  Directory containing the dwyco crypto8 sources"
    Write-Host "  -Iscc <path>        Path to Inno Setup 6 ISCC.exe (auto-detected if omitted)"
    Write-Host "  -Clean              Remove previous build directory before starting"
    Write-Host "  -SkipBuild          Reuse existing build; only re-stage and compile installer"
    Write-Host "  -Help               Show this help message"
    exit 0
}

if ($Help) { Show-Help }

function Find-Iscc {
    if ($Iscc) {
        if (Test-Path $Iscc) { return (Resolve-Path $Iscc).Path }
        Fail "ISCC.exe not found at '$Iscc'."
    }
    $candidates = @()
    if ($env:ISCC) { $candidates += $env:ISCC }
    if (${env:ProgramFiles(x86)}) {
        $candidates += (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe")
    }
    if ($env:ProgramFiles) {
        $candidates += (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe")
    }
    if ($env:LOCALAPPDATA) {
        $candidates += (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe")
    }
    $onPath = Get-Command iscc.exe -ErrorAction SilentlyContinue
    if ($onPath) { $candidates += $onPath.Source }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path $c)) { return (Resolve-Path $c).Path }
    }
    Fail ("Inno Setup 6 (ISCC.exe) not found.`n" +
          "  Install Inno Setup 6.2 from https://jrsoftware.org/isdl.php`n" +
          "  or pass -Iscc <path to ISCC.exe>.")
}

# Version: mirror build_zip.ps1 / CMakeLists.txt.
function Generate-Version {
    $major = ""
    if (Test-Path $VERSION_FILE) {
        $major = (Get-Content $VERSION_FILE -Raw).Trim()
    }
    if (-not $major) { $major = "0" }

    $build = ""
    try {
        $build = (& git -C $PROJECT_DIR rev-list --count HEAD 2>$null | Select-Object -First 1)
    } catch { }
    if ($build) { $build = "$build".Trim() }
    if (-not $build) { $build = "0" }

    $sha = ""
    try {
        $sha = (& git -C $PROJECT_DIR rev-parse --short HEAD 2>$null | Select-Object -First 1)
    } catch { }
    if ($sha) { $sha = "$sha".Trim() }
    if (-not $sha) { $sha = "unknown" }

    return @{
        Label = "$major+$build-$sha"
        Numeric = "$major.$build.0"
        FourPart = "$major.$build.0.0"
    }
}

$VERSION = Generate-Version
$ISCC_EXE = Find-Iscc
Write-Host "ISCC:        $ISCC_EXE"

# Build + stage the app (build_zip.ps1 leaves the staged tree in $BuildDir).
$buildZip = Join-Path $PROJECT_DIR "build_zip.ps1"
$zipArgs = @{
    BuildDir  = $BuildDir
    OutputDir = $OutputDir
}
if ($QtPath)     { $zipArgs.QtPath     = $QtPath }
if ($Crypto8Dir) { $zipArgs.Crypto8Dir = $Crypto8Dir }
if ($Clean)      { $zipArgs.Clean      = $true }
if ($SkipBuild)  { $zipArgs.SkipBuild  = $true }

Write-Host ""
Write-Host "=========================================="
Write-Host "Building and staging $APP_NAME..."
Write-Host "=========================================="
& $buildZip @zipArgs
if ($LASTEXITCODE -ne 0) { Fail "build_zip.ps1 failed (exit code $LASTEXITCODE)." }

$STAGE = Join-Path $BuildDir "$APP_NAME-$($VERSION.Label)-win64"
if (-not (Test-Path (Join-Path $STAGE "$APP_NAME.exe"))) {
    Fail "Staged application not found at '$STAGE'."
}

if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
}
$OutputDir = (Resolve-Path $OutputDir).Path

# Compile the Inno Setup script.
Write-Host ""
Write-Host "=========================================="
Write-Host "Compiling installer with Inno Setup..."
Write-Host "=========================================="
& $ISCC_EXE `
    "/DStageDir=$STAGE" `
    "/DOutputDir=$OutputDir" `
    "/DAppVersion=$($VERSION.Numeric)" `
    "/DAppVersionLabel=$($VERSION.Label)" `
    "/DVersionInfoVersion=$($VERSION.FourPart)" `
    $ISS_FILE
if ($LASTEXITCODE -ne 0) { Fail "Inno Setup compilation failed (exit code $LASTEXITCODE)." }

$INSTALLER = Join-Path $OutputDir "$APP_NAME-$($VERSION.Label)-win64-setup.exe"
if (-not (Test-Path $INSTALLER)) {
    Fail "Expected installer was not created: $INSTALLER"
}

Write-Host ""
Write-Host "=========================================="
Write-Host "Installer Complete!"
Write-Host "=========================================="
Write-Host "Installer: $INSTALLER"
Write-Host "Size:      $([math]::Round((Get-Item $INSTALLER).Length / 1MB, 1)) MB"
