param(
    [string]$CompilerDirectory = "C:/msys64/mingw64/bin",
    [string]$PreviewDirectory
)
$ErrorActionPreference = "Stop"
$testDir = Join-Path $PSScriptRoot ".test-build"
New-Item -ItemType Directory -Path $testDir -Force | Out-Null
$originalPath = $env:PATH
try {
    $env:PATH = $CompilerDirectory + ";" + $env:PATH
    $executable = Join-Path $testDir "tests.exe"
    & (Join-Path $CompilerDirectory "g++.exe") -std=c++17 -O2 -Wall "-I$PSScriptRoot" (Join-Path $PSScriptRoot "tests.cpp") -o $executable
    if ($LASTEXITCODE -ne 0) { throw "Test compilation failed" }
    if ($PreviewDirectory) {
        New-Item -ItemType Directory -Path $PreviewDirectory -Force | Out-Null
        & $executable (Resolve-Path $PreviewDirectory).Path
    }
    else { & $executable }
    if ($LASTEXITCODE -ne 0) { throw "LCARS watch tests failed" }
}
finally { $env:PATH = $originalPath }
