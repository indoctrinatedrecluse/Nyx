param(
    [string]$BuildDir = "build/ci",
    [string]$OutDir = "dist/Nyx",
    [string]$QtDir = $env:QT_ROOT_DIR
)

$ErrorActionPreference = "Stop"

if (-not $QtDir) {
    if ($env:QTDIR) {
        $QtDir = $env:QTDIR
    } else {
        $QtDir = "C:\Qt\6.12.1\msvc2022_64"
    }
}

$coreExe = Join-Path $BuildDir "src\core\nyx-core.exe"
$hostExe = Join-Path $BuildDir "nyx-host.exe"
$windeployqt = Join-Path $QtDir "bin\windeployqt.exe"

if (-not (Test-Path $coreExe)) { throw "Missing $coreExe" }
if (-not (Test-Path $hostExe)) { throw "Missing $hostExe" }
if (-not (Test-Path $windeployqt)) { throw "Missing $windeployqt" }

if (Test-Path $OutDir) { Remove-Item -Recurse -Force $OutDir }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Copy-Item $coreExe $OutDir
Copy-Item $hostExe $OutDir

$themesDir = Join-Path $BuildDir "themes"
if (-not (Test-Path $themesDir)) { $themesDir = "themes" }
if (Test-Path $themesDir) {
    Copy-Item -Recurse $themesDir (Join-Path $OutDir "themes")
}

$qmlDir = Join-Path (Resolve-Path "src\host\qml") ""
& $windeployqt --no-translations --no-opengl-sw --qmldir $qmlDir (Join-Path $OutDir "nyx-host.exe")
if ($LASTEXITCODE -ne 0) {
    throw "windeployqt failed with exit code $LASTEXITCODE"
}

Write-Host "Packaged Nyx into $OutDir"
