param(
    [ValidateSet("win11-msvc-debug", "win11-msvc-release", "win11-msvc-relwithdebinfo")]
    [string]$Preset = "win11-msvc-release",
    [switch]$ConfigureOnly,
    [switch]$SkipTests,
    [string]$QtPrefix = ""
)

$ErrorActionPreference = 'Stop'

function Import-VsDevEnvironment {
    if (Get-Command cl.exe -ErrorAction SilentlyContinue) {
        return
    }
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (-not (Test-Path $vswhere)) {
        throw "vswhere.exe not found; please install Visual Studio 2022/2026 with C++ workload."
    }
    $vsPath = (& $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1)
    if (-not $vsPath) {
        throw "Visual Studio C++ x64 toolset not found."
    }
    $vcvars = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
    if (-not (Test-Path $vcvars)) {
        throw "vcvars64.bat not found at $vcvars"
    }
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

if ($ConfigureOnly) { exit 0 }

& cmake --build --preset $Preset
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if (-not $SkipTests) {
    & ctest --preset $Preset --output-on-failure
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
