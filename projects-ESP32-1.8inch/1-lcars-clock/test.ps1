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
    # Astronomy Engine, for the sky positions test (compiled once).
    $depsDir = & (Join-Path $PSScriptRoot "fetch-astronomy.ps1")
    $astroObject = Join-Path $testDir "astronomy.o"
    if (-not (Test-Path $astroObject) -or (Get-Item $astroObject).LastWriteTime -lt (Get-Item (Join-Path $depsDir "astronomy.c")).LastWriteTime) {
        & (Join-Path $CompilerDirectory "gcc.exe") -O2 -c (Join-Path $depsDir "astronomy.c") -o $astroObject
        if ($LASTEXITCODE -ne 0) { throw "Astronomy Engine compilation failed" }
    }
    $executable = Join-Path $testDir "tests.exe"
    & (Join-Path $CompilerDirectory "g++.exe") -std=c++17 -O2 -Wall "-I$PSScriptRoot" "-I$depsDir" (Join-Path $PSScriptRoot "tests.cpp") $astroObject -o $executable
    if ($LASTEXITCODE -ne 0) { throw "Test compilation failed" }
    if ($PreviewDirectory) {
        New-Item -ItemType Directory -Path $PreviewDirectory -Force | Out-Null
        & $executable (Resolve-Path $PreviewDirectory).Path
    }
    else { & $executable }
    if ($LASTEXITCODE -ne 0) { throw "LCARS watch tests failed" }
}
finally { $env:PATH = $originalPath }
