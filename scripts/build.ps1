param(
    [ValidateSet("win11-msvc-debug", "win11-msvc-release", "win11-msvc-relwithdebinfo", "win11-msvc-headless")]
    [string]$Preset = "win11-msvc-release",
    [switch]$ConfigureOnly,
    [switch]$SkipTests,
    [string]$QtPrefix = ""
)

$ErrorActionPreference = 'Stop'

function Find-VcVars64 {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2>$null | Select-Object -First 1)
        if ($vsPath) {
            $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path $candidate) { return $candidate }
        }
    }

    $roots = @(
        "${env:ProgramFiles}\Microsoft Visual Studio",
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio"
    )
    foreach ($root in $roots) {
        if (-not (Test-Path $root)) { continue }
        $found = Get-ChildItem -Path $root -Directory -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending |
            ForEach-Object {
                Get-ChildItem -Path $_.FullName -Directory -ErrorAction SilentlyContinue |
                    ForEach-Object { Join-Path $_.FullName "VC\Auxiliary\Build\vcvars64.bat" }
            } |
            Where-Object { Test-Path $_ } |
            Select-Object -First 1
        if ($found) { return $found }
    }

    throw "Visual Studio C++ x64 toolset (vcvars64.bat) not found."
}

function Import-VsDevEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        return
    }
    $vcvars = Find-VcVars64
    $envDump = cmd.exe /d /c "`"$vcvars`" >nul && set"
    if ($LASTEXITCODE -ne 0) {
        throw "Failed to initialize MSVC x64 environment from $vcvars"
    }
    foreach ($line in $envDump) {
        $eq = $line.IndexOf('=')
        if ($eq -gt 0) {
            $name = $line.Substring(0, $eq)
            $val  = $line.Substring($eq + 1)
            [System.Environment]::SetEnvironmentVariable($name, $val, "Process")
        }
    }
}

Import-VsDevEnvironment

$cfgArgs = @("--preset", $Preset)
if ($QtPrefix) {
    $cfgArgs += "-DCMAKE_PREFIX_PATH=$QtPrefix"
}

& cmake @cfgArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$rootDir = Split-Path -Parent $PSScriptRoot
$ccSrc = Join-Path $rootDir "build\$Preset\compile_commands.json"
$ccDst = Join-Path $rootDir "compile_commands.json"
if (Test-Path $ccSrc) {
    Copy-Item -LiteralPath $ccSrc -Destination $ccDst -Force
}

if ($ConfigureOnly) { exit 0 }

& cmake --build --preset $Preset
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (-not $SkipTests) {
    & ctest --preset $Preset --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
