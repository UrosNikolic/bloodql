# Builds BloodQL for Windows and opens it. Pass the path of a SQLite database
# to open that one instead of the sample database.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
& (Join-Path $root "bin\build.ps1")
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $root "build\BloodQL.exe") @args
