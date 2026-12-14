[CmdletBinding()]
param(
    [string]$Preset = "win11-msvc-release",
    [string]$QtBinDir = "",
    [string]$OutputDir = "",
    [switch]$SkipBuild,
    [switch]$RequireInstaller
)

$ErrorActionPreference = "Stop"
$RepoRoot = Split-Path -Parent $PSScriptRoot

function Get-ProjectVersion {
    $cmake = Get-Content (Join-Path $RepoRoot "CMakeLists.txt") -Raw
    if ($cmake -match 'project\(\s*AvsPrism[\s\S]*?VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)') {
        return $Matches[1]
    }
    throw "Could not parse PROJECT_VERSION from CMakeLists.txt"
}

function Find-WinDeployQt([string]$HintBin) {
    $candidates = @()
    if ($HintBin) { $candidates += $HintBin }
    if ($env:QT_ROOT_DIR) { $candidates += (Join-Path $env:QT_ROOT_DIR "bin") }
    if ($env:Qt6_DIR) {
        $candidates += (Join-Path $env:Qt6_DIR "..\..\..\bin")
        $candidates += (Join-Path $env:Qt6_DIR "bin")
    }
    $candidates += "C:\Qt\6.10.3\msvc2022_64\bin"

    foreach ($dir in $candidates) {
        if (-not $dir) { continue }
        foreach ($exe in @("windeployqt6.exe", "windeployqt.exe")) {
            $p = Join-Path $dir $exe
            if (Test-Path $p) { return (Resolve-Path $p).Path }
        }
    }
    foreach ($exe in @("windeployqt6.exe", "windeployqt.exe")) {
        $cmd = Get-Command $exe -ErrorAction SilentlyContinue
        if ($cmd) { return $cmd.Source }
    }
    throw "windeployqt not found. Pass -QtBinDir or set QT_ROOT_DIR."
}

function Find-Iscc {
    $cmd = Get-Command "ISCC.exe" -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $paths = @(
        "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
        "${env:ProgramFiles}\Inno Setup 6\ISCC.exe",
        (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe")
    )
    foreach ($p in $paths) {
        if ($p -and (Test-Path $p)) { return $p }
    }
    return $null
}

Push-Location $RepoRoot
try {
    $version = Get-ProjectVersion
    $buildDir = Join-Path $RepoRoot "build\$Preset"
    if (-not $SkipBuild) {
        $qtPrefix = ""
        if ($QtBinDir) { $qtPrefix = Split-Path -Parent $QtBinDir }
        & "$RepoRoot\scripts\build.ps1" -Preset $Preset -SkipTests -QtPrefix $qtPrefix
        if ($LASTEXITCODE -ne 0) { throw "Build failed for preset $Preset" }
    }

    $exePath = Join-Path $buildDir "AvsPrism.exe"
    if (-not (Test-Path $exePath)) { throw "Executable not found: $exePath" }
    $workerPath = Join-Path $buildDir "AvsPrismWorker.exe"
    if (-not (Test-Path $workerPath)) { throw "Worker executable not found: $workerPath" }

    $distRoot = if ($OutputDir) { $OutputDir } else { Join-Path $RepoRoot "dist" }
    $stagingDir = Join-Path $distRoot "portable"
    if (Test-Path $distRoot) { Remove-Item -Recurse -Force $distRoot }
    New-Item -ItemType Directory -Force -Path $stagingDir | Out-Null

    Copy-Item $exePath -Destination $stagingDir
    Copy-Item $workerPath -Destination $stagingDir
    Copy-Item (Join-Path $RepoRoot "LICENSE") -Destination $stagingDir
    Copy-Item (Join-Path $RepoRoot "README.md") -Destination $stagingDir

    $windeployqt = Find-WinDeployQt $QtBinDir
    & $windeployqt --release --no-translations --no-opengl-sw --no-compiler-runtime --no-system-d3d-compiler --no-system-dxc-compiler --dir $stagingDir (Join-Path $stagingDir "AvsPrism.exe")
    if ($LASTEXITCODE -ne 0) { throw "windeployqt failed with exit code $LASTEXITCODE" }

    # Copy lightweight MSVC CRT runtime DLLs directly (portable & clean Windows 11 ready without 25MB vc_redist)
    $crtDlls = @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "concrt140.dll")
    foreach ($dll in $crtDlls) {
        $sysDll = Join-Path $env:SystemRoot "System32\$dll"
        if (Test-Path $sysDll) { Copy-Item $sysDll -Destination $stagingDir -Force }
    }

    # Portable ZIP: files placed directly at archive root for in-place Updater ZIP extraction
    $zipName = "AvsPrism-$version-windows-x64.zip"
    $zipPath = Join-Path $distRoot $zipName
    Compress-Archive -Path "$stagingDir\*" -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Host "Created portable archive: $zipPath" -ForegroundColor Green

    # Inno Setup 6 Installer
    $issPath = Join-Path $buildDir "AvsPrism.iss"
    $iscc = Find-Iscc
    if ($iscc -and (Test-Path $issPath)) {
        & $iscc "/DStagingDir=$stagingDir" "/DOutputDir=$distRoot" $issPath
        if ($LASTEXITCODE -ne 0) { throw "ISCC.exe failed with exit code $LASTEXITCODE" }
        Write-Host "Created installer: $(Join-Path $distRoot "AvsPrism-$version-windows-x64-setup.exe")" -ForegroundColor Green
    } elseif ($RequireInstaller) {
        throw "Inno Setup 6 (ISCC.exe) is required but was not found (issPath=$issPath)."
    } else {
        Write-Warning "Inno Setup 6 (ISCC.exe) not found locally — skipped .exe installer (portable .zip still created)."
    }

    # Generate SHA256SUMS.txt (lowercase hex + two spaces + filename, ASCII LF — matches Updater::findSha256)
    $sha = [System.Security.Cryptography.SHA256]::Create()
    $artifacts = Get-ChildItem -Path $distRoot -File | Where-Object {
        $_.Extension -in @(".zip", ".exe")
    } | Sort-Object Name
    $lines = @()
    foreach ($art in $artifacts) {
        $fs = [System.IO.File]::OpenRead($art.FullName)
        try {
            $bytes = $sha.ComputeHash($fs)
        } finally {
            $fs.Dispose()
        }
        $hash = ([System.BitConverter]::ToString($bytes) -replace '-', '').ToLowerInvariant()
        $lines += "$hash  $($art.Name)"
    }
    $sha.Dispose()
    $sumsPath = Join-Path $distRoot "SHA256SUMS.txt"
    [System.IO.File]::WriteAllText($sumsPath, (($lines -join "`n") + "`n"), [System.Text.Encoding]::ASCII)
    Write-Host "Generated checksums: $sumsPath" -ForegroundColor Green
    Get-Content $sumsPath | ForEach-Object { Write-Host "  $_" }
}
finally {
    Pop-Location
}
