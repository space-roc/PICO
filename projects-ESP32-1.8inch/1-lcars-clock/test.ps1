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
    # Astronomy Engine and SGP4, compiled once (again if the source is newer).
    $depsDir = & (Join-Path $PSScriptRoot "fetch-deps.ps1")
    $objects = @()
    foreach ($source in @((Join-Path $depsDir "astronomy.c"), (Join-Path $depsDir "SGP4.c"), (Join-Path $PSScriptRoot "Orbit.c"))) {
        $object = Join-Path $testDir ([IO.Path]::GetFileNameWithoutExtension($source) + ".o")
        if (-not (Test-Path $object) -or (Get-Item $object).LastWriteTime -lt (Get-Item $source).LastWriteTime) {
            & (Join-Path $CompilerDirectory "gcc.exe") -O2 "-I$depsDir" -c $source -o $object
            if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $source" }
        }
        $objects += $object
    }
    $executable = Join-Path $testDir "tests.exe"
    & (Join-Path $CompilerDirectory "g++.exe") -std=c++17 -O2 -Wall "-I$PSScriptRoot" "-I$depsDir" (Join-Path $PSScriptRoot "tests.cpp") $objects -o $executable
    if ($LASTEXITCODE -ne 0) { throw "Test compilation failed" }
    if ($PreviewDirectory) {
        New-Item -ItemType Directory -Path $PreviewDirectory -Force | Out-Null
        & $executable (Resolve-Path $PreviewDirectory).Path
    }
    else { & $executable }
    if ($LASTEXITCODE -ne 0) { throw "LCARS watch tests failed" }
}
finally { $env:PATH = $originalPath }
