param([string]$CompilerDirectory="C:/msys64/mingw64/bin",[string]$Catalog)
$ErrorActionPreference="Stop"
$testDir=Join-Path $PSScriptRoot ".test-build"
New-Item -ItemType Directory $testDir -Force | Out-Null
$oldPath=$env:PATH
try {
    $env:PATH=$CompilerDirectory+";"+$env:PATH
    $revision="552cb1489a52c3023ae70cb6c7e239e84c5950fe"
    foreach($file in @("SGP4.c","SGP4.h")) {
        & curl.exe -fL --connect-timeout 15 --max-time 60 --silent --show-error --output (Join-Path $testDir $file) "https://raw.githubusercontent.com/aholinch/sgp4/$revision/src/c/$file"
        if($LASTEXITCODE -ne 0){throw "Failed to fetch $file"}
    }
    & (Join-Path $CompilerDirectory "gcc.exe") -O2 "-I$testDir" -c (Join-Path $PSScriptRoot "Orbit.c") -o (Join-Path $testDir "Orbit.o")
    if($LASTEXITCODE -ne 0){throw "Orbit wrapper compilation failed"}
    & (Join-Path $CompilerDirectory "gcc.exe") -O2 -c (Join-Path $testDir "SGP4.c") -o (Join-Path $testDir "SGP4.o")
    if($LASTEXITCODE -ne 0){throw "SGP4 compilation failed"}
    $exe=Join-Path $testDir "tests.exe"
    & (Join-Path $CompilerDirectory "g++.exe") -std=c++17 -O2 -Wall -Wextra (Join-Path $PSScriptRoot "tests.cpp") (Join-Path $testDir "Orbit.o") (Join-Path $testDir "SGP4.o") -o $exe
    if($LASTEXITCODE -ne 0){throw "Test compilation failed"}
    if($Catalog){& $exe (Resolve-Path -LiteralPath $Catalog).Path}else{& $exe}
    if($LASTEXITCODE -ne 0){throw "Starlink tests failed"}
}
finally {$env:PATH=$oldPath}
