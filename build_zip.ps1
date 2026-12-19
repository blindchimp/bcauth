# build_zip.ps1
# Copyright (c) 2026-present, Dwyco, Inc.
#
# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this file,
# You can obtain one at https://mozilla.org/MPL/2.0/.

#
# Build and package script for bcauth Qt6 app on Windows (portable ZIP)
# Usage:
#   .\build_zip.ps1 [-QtPath <path>] [-OutputDir <dir>] [-BuildDir <dir>]
#                   [-Crypto8Dir <path>] [-Clean] [-SkipBuild] [-Help]
#
# Produces a portable ZIP distribution containing the built bcauth.exe with
# all required Qt runtime dependencies, QML modules, multimedia/SQL/platform
# plugins, and a README.txt. The ZIP is named
#   bcauth-<version>-win64.zip
# and can be extracted and run without installation.
#
# Requirements:
#   * Qt 6.12+ MSVC kit (e.g. C:\Qt\6.12.1\msvc2022_64)
#   * Visual Studio 2022 C++ tools (found automatically via vswhere)
#   * CMake (Qt's bundled CMake or cmake on PATH)
#   * Ninja (Qt's bundled Ninja or ninja on PATH), else the VS generator
#   * protoc (on PATH, or under %Protobuf_ROOT%\bin / %PROTOC_ROOT%\bin)
#   * dwyco crypto8 sources (auto-detected under %USERPROFILE%\dwyco\bld\crypto8
#     and %USERPROFILE%\git\dwyco\bld\crypto8; override with -Crypto8Dir or
#     the BCAUTH_CRYPTO8_DIR environment variable)

[CmdletBinding()]
param(
    [string]$QtPath,
    [string]$OutputDir,
    [string]$BuildDir,
    [string]$Crypto8Dir,
    [switch]$Clean,
    [switch]$SkipBuild,
    [switch]$Help
)

$ErrorActionPreference = "Stop"
if (Test-Path Variable:PSNativeCommandUseErrorActionPreference) {
    $PSNativeCommandUseErrorActionPreference = $false
}

# ---------------------------------------------------------------------------
# Configuration
# ---------------------------------------------------------------------------
$APP_NAME     = "bcauth"
$EXE_NAME     = "$APP_NAME.exe"
$PROJECT_DIR  = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $BuildDir)  { $BuildDir  = Join-Path ([System.IO.Path]::GetTempPath()) "bcauth-build" }
if (-not $OutputDir) { $OutputDir = $PROJECT_DIR }
$VERSION_FILE = Join-Path $PROJECT_DIR "VERSION.txt"

function Fail([string]$Message) {
    Write-Host ""
    Write-Host "Error: $Message" -ForegroundColor Red
    exit 1
}

# ---------------------------------------------------------------------------
# Help
# ---------------------------------------------------------------------------
function Show-Help {
    Write-Host "Usage: .\build_zip.ps1 [options]"
    Write-Host ""
    Write-Host "Options:"
    Write-Host "  -QtPath <path>      Path to Qt installation (e.g. C:\Qt\6.12.1\msvc2022_64)"
    Write-Host "                      Searched automatically if omitted."
    Write-Host "  -OutputDir <dir>    Directory to place the final ZIP (default: project root)"
    Write-Host "  -BuildDir <dir>     CMake build directory (default: %TEMP%\bcauth-build)"
    Write-Host "  -Crypto8Dir <path>  Directory containing the dwyco crypto8 sources"
    Write-Host "                      (auto-detected if omitted)."
    Write-Host "  -Clean              Remove previous build directory before starting"
    Write-Host "  -SkipBuild          Skip cmake configure & build; only re-package"
    Write-Host "  -Help               Show this help message"
    Write-Host ""
    Write-Host "Environment:"
    Write-Host "  QT_PATH             Path to Qt installation (used if -QtPath not given)"
    Write-Host "  BCAUTH_CRYPTO8_DIR  Path to crypto8 sources (used if -Crypto8Dir not given)"
    Write-Host "  Protobuf_ROOT       Protoc installation root (expects bin\protoc.exe)"
    Write-Host "  PROTOC_ROOT         Alternative protoc installation root"
    exit 0
}

if ($Help) { Show-Help }

# ---------------------------------------------------------------------------
# Version (mirrors CMakeLists.txt / build_appimage.sh)
# ---------------------------------------------------------------------------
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

    return "$major+$build-$sha"
}

$VERSION = Generate-Version
Write-Host "=========================================="
Write-Host "Building $APP_NAME  (version $VERSION)"
Write-Host "=========================================="
Write-Host "Project dir: $PROJECT_DIR"
Write-Host "Build dir:   $BuildDir"

# ---------------------------------------------------------------------------
# Qt detection
# ---------------------------------------------------------------------------
function Test-QtKit([string]$Path) {
    if (-not $Path) { return $false }
    return ((Test-Path (Join-Path $Path "bin\windeployqt.exe")) -and
            (Test-Path (Join-Path $Path "lib\cmake\Qt6\Qt6Config.cmake")))
}

function Find-Qt {
    # 1. Explicit parameter
    if ($QtPath) {
        if (Test-QtKit $QtPath) { return (Resolve-Path $QtPath).Path }
        Fail ("Qt MSVC kit not found at '$QtPath' " +
              "(expected bin\windeployqt.exe and lib\cmake\Qt6\Qt6Config.cmake).")
    }

    # 2. QT_PATH / QTDIR environment variables
    foreach ($envName in @("QT_PATH", "QTDIR")) {
        $candidate = [Environment]::GetEnvironmentVariable($envName)
        if ($candidate -and (Test-QtKit $candidate)) {
            return (Resolve-Path $candidate).Path
        }
    }

    # 3. Common install roots, newest version first. Only MSVC x64 kits
    #    (e.g. 6.12.1\msvc2022_64) are considered since this script builds
    #    with the MSVC toolchain.
    $roots = @("C:\Qt")
    if ($env:USERPROFILE) { $roots += (Join-Path $env:USERPROFILE "Qt") }
    $kits = @()
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        foreach ($verDir in (Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue)) {
            $verMatch = [regex]::Match($verDir.Name, '^(\d+(?:\.\d+)*)')
            if (-not $verMatch.Success) { continue }
            $parsedVersion = $null
            try { $parsedVersion = [version]$verMatch.Groups[1].Value } catch { continue }
            foreach ($kitDir in (Get-ChildItem -Path $verDir.FullName -Directory -ErrorAction SilentlyContinue)) {
                if ($kitDir.Name -notmatch '^msvc\d+_64$') { continue }
                if (Test-QtKit $kitDir.FullName) {
                    $kits += [pscustomobject]@{ Path = $kitDir.FullName; Version = $parsedVersion }
                }
            }
        }
    }
    if ($kits.Count -gt 0) {
        # Prefer Qt 6.12+ kits; fall back to the newest kit found so CMake can
        # report its own version error if the installation is too old.
        $chosen = $kits |
            Where-Object { $_.Version -ge [version]"6.12.0" } |
            Sort-Object Version -Descending |
            Select-Object -First 1
        if (-not $chosen) {
            $chosen = $kits | Sort-Object Version -Descending | Select-Object -First 1
        }
        return (Resolve-Path $chosen.Path).Path
    }

    return ""
}

$QT_PATH = Find-Qt
if (-not $QT_PATH) {
    Fail ("Qt not found.`n" +
          "  Install Qt 6.12+ (MSVC 2022 64-bit) from https://www.qt.io/download-qt-installer`n" +
          "  Then pass -QtPath <path>, or set the QT_PATH environment variable.")
}
$QT_BIN         = Join-Path $QT_PATH "bin"
$WINDDEPLOYQT   = Join-Path $QT_BIN "windeployqt.exe"
$QT_INSTALL_ROOT = Split-Path -Parent (Split-Path -Parent $QT_PATH)
Write-Host "Qt found:    $QT_PATH"

# Make Qt's tools (qmlimportscanner, qmake, qtpaths, ...) discoverable.
$env:PATH = "$QT_BIN;$env:PATH"

# ---------------------------------------------------------------------------
# CMake / Ninja detection
# ---------------------------------------------------------------------------
function Find-CMake {
    $candidates = @()
    if ($env:CMAKE) {
        $cmd = Get-Command $env:CMAKE -ErrorAction SilentlyContinue
        if ($cmd) { $candidates += $cmd.Source }
    }
    $candidates += @(
        (Join-Path $QT_INSTALL_ROOT "Tools\CMake_64\bin\cmake.exe"),
        (Join-Path $QT_INSTALL_ROOT "Tools\CMake\bin\cmake.exe")
    )
    $onPath = Get-Command cmake.exe -ErrorAction SilentlyContinue
    if ($onPath) { $candidates += $onPath.Source }
    if ($env:ProgramFiles) {
        $candidates += (Join-Path $env:ProgramFiles "CMake\bin\cmake.exe")
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path $c)) { return $c }
    }
    return ""
}

$CMAKE = Find-CMake
if (-not $CMAKE) {
    Fail ("cmake not found. Install CMake (https://cmake.org/download/) or the Qt`n" +
          "  Maintenance Tool's CMake component, or set the CMAKE environment variable.")
}
Write-Host "CMake:       $CMAKE"

# Prefer Qt's bundled Ninja when it is not already on PATH.
$NINJA = ""
$qtNinja = Join-Path $QT_INSTALL_ROOT "Tools\Ninja\ninja.exe"
$pathNinja = Get-Command ninja.exe -ErrorAction SilentlyContinue
if ($pathNinja) {
    $NINJA = $pathNinja.Source
} elseif (Test-Path $qtNinja) {
    $NINJA = $qtNinja
    $env:PATH = "$(Split-Path -Parent $qtNinja);$env:PATH"
}

# ---------------------------------------------------------------------------
# MSVC environment (so the script works outside a Developer Command Prompt)
# ---------------------------------------------------------------------------
function Import-MsvcEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) { return $true }

    $vswhere = ""
    if (${env:ProgramFiles(x86)}) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    }
    if (-not (Test-Path $vswhere)) { return $false }

    $vsPath = & $vswhere -latest -products * `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 `
        -property installationPath 2>$null | Select-Object -First 1
    if (-not $vsPath) { return $false }
    $vsPath = "$vsPath".Trim()

    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $vcvars)) { return $false }

    $envLines = & cmd.exe /d /s /c "`"$vcvars`" >nul 2>&1 && set"
    if ($LASTEXITCODE -ne 0) { return $false }
    foreach ($line in $envLines) {
        if ($line -match '^([^=]+)=(.*)$') {
            $name = $Matches[1]
            $value = $Matches[2]
            if ($name -notmatch '^=') {
                [Environment]::SetEnvironmentVariable($name, $value, "Process")
            }
        }
    }
    return [bool](Get-Command cl.exe -ErrorAction SilentlyContinue)
}

if (-not (Import-MsvcEnvironment)) {
    Fail ("MSVC C++ compiler (cl.exe) not found.`n" +
          "  Install Visual Studio 2022 with the 'Desktop development with C++' workload,`n" +
          "  or run this script from a 'Developer Command Prompt for VS 2022'.")
}
Write-Host "Compiler:    $((Get-Command cl.exe).Source)"

# ---------------------------------------------------------------------------
# protoc detection
# ---------------------------------------------------------------------------
function Find-Protoc {
    $cmd = Get-Command protoc.exe -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    foreach ($rootVar in @("Protobuf_ROOT", "PROTOC_ROOT")) {
        $root = [Environment]::GetEnvironmentVariable($rootVar)
        if ($root) {
            $p = Join-Path $root "bin\protoc.exe"
            if (Test-Path $p) { return $p }
        }
    }
    return ""
}

$PROTOC = Find-Protoc
if (-not $PROTOC) {
    Fail ("protoc was not found. Qt Protobuf needs the protobuf compiler at build time.`n" +
          "  Install protobuf and add protoc.exe to PATH, or set Protobuf_ROOT`n" +
          "  (or PROTOC_ROOT) to the installation directory containing bin\protoc.exe.")
}
$PROTOC_BIN_DIR = Split-Path -Parent $PROTOC
if (-not (($env:PATH -split ';') -contains $PROTOC_BIN_DIR)) {
    $env:PATH = "$PROTOC_BIN_DIR;$env:PATH"
}
if (-not $env:Protobuf_ROOT) {
    $env:Protobuf_ROOT = Split-Path -Parent $PROTOC_BIN_DIR
}
Write-Host "protoc:      $PROTOC"

# ---------------------------------------------------------------------------
# crypto8 source detection
# ---------------------------------------------------------------------------
function Find-Crypto8 {
    $candidates = @()
    if ($env:BCAUTH_CRYPTO8_DIR) { $candidates += $env:BCAUTH_CRYPTO8_DIR }
    if ($env:USERPROFILE) {
        $candidates += (Join-Path $env:USERPROFILE "dwyco\bld\crypto8")
        $candidates += (Join-Path $env:USERPROFILE "git\dwyco\bld\crypto8")
    }
    if ($env:HOME) {
        $candidates += (Join-Path $env:HOME "dwyco\bld\crypto8")
        $candidates += (Join-Path $env:HOME "git\dwyco\bld\crypto8")
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path (Join-Path $c "gcm.cpp"))) {
            return (Resolve-Path $c).Path
        }
    }
    return ""
}

$CRYPTO8_DIR = ""
if ($Crypto8Dir) {
    if (Test-Path (Join-Path $Crypto8Dir "gcm.cpp")) {
        $CRYPTO8_DIR = (Resolve-Path $Crypto8Dir).Path
    } else {
        Fail ("Crypto8 sources not found at '$Crypto8Dir' (gcm.cpp missing).")
    }
} else {
    $CRYPTO8_DIR = Find-Crypto8
    if (-not $CRYPTO8_DIR) {
        Fail ("Crypto8 sources not found.`n" +
              "  Set BCAUTH_CRYPTO8_DIR or pass -Crypto8Dir <path> pointing at the dwyco/bld/crypto8 sources.")
    }
}
Write-Host "Crypto8:     $CRYPTO8_DIR"

# ---------------------------------------------------------------------------
# Configure & build
# ---------------------------------------------------------------------------
if ($Clean -and (Test-Path $BuildDir)) {
    Write-Host "Cleaning previous build directory..."
    Remove-Item -Recurse -Force $BuildDir
}

if (-not $SkipBuild) {
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

    $configureArgs = @(
        "-S", $PROJECT_DIR,
        "-B", $BuildDir,
        "-DCMAKE_PREFIX_PATH=$QT_PATH",
        "-DBCAUTH_CRYPTO8_DIR=$CRYPTO8_DIR"
    )

    if ($NINJA) {
        $USE_NINJA = $true
        $configureArgs += @("-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release")
        Write-Host "Generator:   Ninja ($NINJA)"
    } else {
        $USE_NINJA = $false
        $prevEap = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        $generatorHelp = (& $CMAKE --help 2>&1 | Out-String)
        $ErrorActionPreference = $prevEap
        if ($generatorHelp -match 'Visual Studio 17 2022') {
            $vsGenerator = "Visual Studio 17 2022"
        } elseif ($generatorHelp -match 'Visual Studio 16 2019') {
            $vsGenerator = "Visual Studio 16 2019"
        } else {
            Fail ("Neither ninja nor a Visual Studio CMake generator was found.`n" +
                  "  Install Ninja (or use the Qt Maintenance Tool's Ninja component) and retry.")
        }
        $configureArgs += @("-G", $vsGenerator, "-A", "x64")
        Write-Host "Generator:   $vsGenerator"
    }

    Write-Host ""
    Write-Host "=========================================="
    Write-Host "Configuring with CMake..."
    Write-Host "=========================================="
    & $CMAKE @configureArgs
    if ($LASTEXITCODE -ne 0) { Fail "CMake configuration failed." }

    Write-Host ""
    Write-Host "=========================================="
    Write-Host "Building..."
    Write-Host "=========================================="
    if ($USE_NINJA) {
        & $CMAKE --build $BuildDir --parallel
    } else {
        & $CMAKE --build $BuildDir --config Release --parallel
    }
    if ($LASTEXITCODE -ne 0) { Fail "Build failed." }
} else {
    Write-Host "Skipping build (-SkipBuild). Using existing binaries in $BuildDir"
}

# ---------------------------------------------------------------------------
# Locate the built executable
# ---------------------------------------------------------------------------
$exeCandidates = @(
    (Join-Path $BuildDir $EXE_NAME),
    (Join-Path $BuildDir "Release\$EXE_NAME"),
    (Join-Path $BuildDir "Debug\$EXE_NAME")
)
$BINARY = $null
foreach ($c in $exeCandidates) {
    if (Test-Path $c) { $BINARY = $c; break }
}
if (-not $BINARY) {
    Fail "Built executable ($EXE_NAME) not found under $BuildDir"
}
Write-Host "Binary:      $BINARY"

# ---------------------------------------------------------------------------
# Stage the distribution tree
# ---------------------------------------------------------------------------
$STAGING = Join-Path $BuildDir "$APP_NAME-$VERSION-win64"
if (Test-Path $STAGING) { Remove-Item -Recurse -Force $STAGING }
New-Item -ItemType Directory -Force -Path $STAGING | Out-Null

# Copy the executable into the staging root
Copy-Item -Path $BINARY -Destination (Join-Path $STAGING $EXE_NAME)

# Run windeployqt: bundles Qt DLLs, QML modules (via --qmldir), platform/sql/
# multimedia/imageformat plugins, and the MSVC compiler runtime.
Write-Host ""
Write-Host "=========================================="
Write-Host "Running windeployqt..."
Write-Host "=========================================="
Push-Location $STAGING
try {
    $exePath = Join-Path $STAGING $EXE_NAME
    & $WINDDEPLOYQT --release --compiler-runtime `
        --qmldir (Join-Path $PROJECT_DIR "qml") `
        --dir "$STAGING" `
        "$exePath"
    if ($LASTEXITCODE -ne 0) { Fail "windeployqt failed." }
} finally {
    Pop-Location
}

# ---------------------------------------------------------------------------
# A short README inside the distribution
# ---------------------------------------------------------------------------
$README_TEXT = @"
bcauth - portable distribution (version $VERSION)
====================================================

Contents:
  bcauth.exe        - the application executable
  *.dll             - Qt runtime libraries and third-party libraries
  platforms/, sqldrivers/, multimedia/, ... - Qt plugins
  qml/              - bundled Qt QML modules
  translations/     - Qt translations (optional)
  vc_redist.x64.exe - Microsoft Visual C++ runtime installer

Run bcauth.exe directly; no installation is required. If Windows reports
missing VCRUNTIME140.dll / MSVCP140.dll, run vc_redist.x64.exe once.

The vault is stored in the app's per-user data folder (%APPDATA%\bcauth)
by default. On first run you can choose a different vault location, such
as a synced folder.

If Windows SmartScreen warns about an unrecognized app, choose
"More info" -> "Run anyway" (this build is not code-signed).
"@
Set-Content -Path (Join-Path $STAGING "README.txt") -Value $README_TEXT -Encoding UTF8

# ---------------------------------------------------------------------------
# Create the portable ZIP
# ---------------------------------------------------------------------------
$ZIP_NAME = "$APP_NAME-$VERSION-win64.zip"
if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
}
$ZIP_PATH = Join-Path $OutputDir $ZIP_NAME

Write-Host ""
Write-Host "=========================================="
Write-Host "Packaging ZIP..."
Write-Host "=========================================="

# Build the archive entry-by-entry rather than using
# ZipFile.CreateFromDirectory: Windows PowerShell 5.1 (.NET Framework) stores
# backslash separators with that API, while the ZIP specification requires
# forward slashes. Entries are placed under a single top-level folder named
# after $STAGING so extracting produces one self-contained directory.
if (Test-Path $ZIP_PATH) { Remove-Item -Force $ZIP_PATH }

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem -ErrorAction SilentlyContinue

$STAGING_LEAF = Split-Path -Leaf $STAGING
$archive = [System.IO.Compression.ZipFile]::Open(
    $ZIP_PATH, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    # Include the top-level folder itself.
    [void]$archive.CreateEntry("$STAGING_LEAF/")
    foreach ($item in (Get-ChildItem -Path $STAGING -Recurse -Force)) {
        $rel = $item.FullName.Substring($STAGING.Length + 1).Replace('\', '/')
        $entryName = "$STAGING_LEAF/$rel"
        if ($item.PSIsContainer) {
            [void]$archive.CreateEntry("$entryName/")
        } else {
            [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile(
                $archive, $item.FullName, $entryName,
                [System.IO.Compression.CompressionLevel]::Optimal)
        }
    }
} finally {
    $archive.Dispose()
}

Write-Host ""
Write-Host "=========================================="
Write-Host "Build Complete!"
Write-Host "=========================================="
Write-Host "ZIP:  $ZIP_PATH"
Write-Host "Size: $([math]::Round((Get-Item $ZIP_PATH).Length / 1MB, 1)) MB"
Write-Host ""
Write-Host "To use: extract the ZIP and run $EXE_NAME."
