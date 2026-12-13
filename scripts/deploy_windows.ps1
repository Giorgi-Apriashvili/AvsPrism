[CmdletBinding()]
param(
    [string]$Preset = "win11-msvc-release",
    [string]$OutputDir = "dist\AvsPrism-win64",
    [string]$QtBinDir = "C:\Qt\6.10.3\msvc2022_64\bin",
    [switch]$Zip
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot
Push-Location $RepoRoot

try {
    & "$RepoRoot\scripts\build.ps1" -Preset $Preset -SkipTests
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed for preset $Preset"
    }

    $exePath = Join-Path $RepoRoot "build\$Preset\AvsPrism.exe"
    if (-not (Test-Path $exePath)) {
        throw "Executable not found: $exePath"
    }

    $destDir = Join-Path $RepoRoot $OutputDir
    if (Test-Path $destDir) {
        Remove-Item -Recurse -Force $destDir
    }
    New-Item -ItemType Directory -Path $destDir | Out-Null

    Copy-Item $exePath -Destination $destDir
    Copy-Item (Join-Path $RepoRoot "LICENSE") -Destination $destDir
    Copy-Item (Join-Path $RepoRoot "README.md") -Destination $destDir

    $windeployqt = Join-Path $QtBinDir "windeployqt6.exe"
    if (-not (Test-Path $windeployqt)) {
        $windeployqt = Join-Path $QtBinDir "windeployqt.exe"
    }
    if (-not (Test-Path $windeployqt)) {
        throw "windeployqt not found in $QtBinDir. Pass -QtBinDir to specify your Qt 6 bin directory."
    }

    & $windeployqt --release --no-translations --no-opengl-sw --dir $destDir (Join-Path $destDir "AvsPrism.exe")
    if ($LASTEXITCODE -ne 0) {
        throw "windeployqt failed with exit code $LASTEXITCODE"
    }

    Write-Host "Portable Windows 11 package created at: $destDir" -ForegroundColor Green

    if ($Zip) {
        $zipPath = "$destDir.zip"
        if (Test-Path $zipPath) {
            Remove-Item -Force $zipPath
        }
        Compress-Archive -Path "$destDir\*" -DestinationPath $zipPath -CompressionLevel Optimal
        Write-Host "Archive created at: $zipPath" -ForegroundColor Green
    }
}
finally {
    Pop-Location
}
