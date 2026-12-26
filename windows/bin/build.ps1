# Builds BloodQL for Windows into build\BloodQL.exe.
# Needs the `blood` command on PATH (0.0.23 for Windows x86-64) and its usual
# Clang + Windows SDK / MSVC requirements.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
Push-Location $root
try {
    New-Item -ItemType Directory -Force -Path build | Out-Null
    blood build bloodqlwin.main -o build\BloodQL.exe
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} finally {
    Pop-Location
}
