# Downloads Astronomy Engine (MIT licence, by Don Cross) once into .deps/,
# pinned to one revision and checked by SHA-256. build.ps1 and test.ps1 call
# this; it prints the folder holding astronomy.c and astronomy.h.
$ErrorActionPreference = "Stop"
$revision = "865d3da7d8112bbc7911238052c6af4aaf877181"
$expected = @{
    "astronomy.c" = "3EF243A3EE4C10FC05A5CB460D753E4E17EB2F57DAD7892690E12599088717AC"
    "astronomy.h" = "0C130854EE55B466DEE98928AD72E3C5092BC862D37A2BBA036C5568C811EDBE"
}
$depsDir = Join-Path $PSScriptRoot ".deps"
New-Item -ItemType Directory -Path $depsDir -Force | Out-Null
foreach ($name in $expected.Keys) {
    $destination = Join-Path $depsDir $name
    if (-not (Test-Path $destination)) {
        $partial = "$destination.part"
        & curl.exe -fL --connect-timeout 15 --max-time 120 --retry 2 --silent --show-error --output $partial "https://raw.githubusercontent.com/cosinekitty/astronomy/$revision/source/c/$name"
        if ($LASTEXITCODE -ne 0) { throw "Could not download $name" }
        Move-Item -LiteralPath $partial -Destination $destination -Force
    }
    $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $destination).Hash
    if ($hash -ne $expected[$name]) {
        Remove-Item -LiteralPath $destination -Force
        throw "$name does not match the pinned revision (SHA-256 $hash); deleted, run again to re-download"
    }
}
$depsDir
