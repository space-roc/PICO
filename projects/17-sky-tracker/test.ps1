param([string]$CompilerDirectory = "C:/msys64/mingw64/bin")
$ErrorActionPreference = "Stop"
$testDir = Join-Path $PSScriptRoot ".test-build"
New-Item -ItemType Directory -Path $testDir -Force | Out-Null
$originalPath = $env:PATH
try {
    $env:PATH = $CompilerDirectory + ";" + $env:PATH
    $revision = "865d3da7d8112bbc7911238052c6af4aaf877181"
    foreach ($file in @("astronomy.c", "astronomy.h")) {
        & curl.exe -fL --connect-timeout 15 --max-time 60 --silent --show-error `
            --output (Join-Path $testDir $file) "https://raw.githubusercontent.com/cosinekitty/astronomy/$revision/source/c/$file"
        if ($LASTEXITCODE -ne 0) { throw "Test dependency download failed: $file" }
    }
    $object = Join-Path $testDir "astronomy.o"
    & (Join-Path $CompilerDirectory "gcc.exe") -O2 -c (Join-Path $testDir "astronomy.c") -o $object
    if ($LASTEXITCODE -ne 0) { throw "Astronomy Engine compilation failed" }
    $executable = Join-Path $testDir "tests.exe"
    & (Join-Path $CompilerDirectory "g++.exe") -std=c++17 -O2 "-I$testDir" (Join-Path $PSScriptRoot "tests.cpp") $object -o $executable
    if ($LASTEXITCODE -ne 0) { throw "Test compilation failed" }
    & $executable
    if ($LASTEXITCODE -ne 0) { throw "Tracker tests failed" }
}
finally { $env:PATH = $originalPath }
