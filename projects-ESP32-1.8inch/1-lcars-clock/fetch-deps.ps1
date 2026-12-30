# Downloads the two C libraries the sky and satellite screens use, once, into
# .deps/, each pinned to one revision and checked by SHA-256:
#   Astronomy Engine (MIT licence, Don Cross): Sun, Moon, planets and stars.
#   SGP4 (Unlicense, Aaron Holinch's C port of Vallado's SGP4): satellite orbits.
# build.ps1 and test.ps1 call this; it prints the folder holding the files.
$ErrorActionPreference = "Stop"
$sources = @(
    @{ Url = "https://raw.githubusercontent.com/cosinekitty/astronomy/865d3da7d8112bbc7911238052c6af4aaf877181/source/c"
       Files = @{ "astronomy.c" = "3EF243A3EE4C10FC05A5CB460D753E4E17EB2F57DAD7892690E12599088717AC"
                  "astronomy.h" = "0C130854EE55B466DEE98928AD72E3C5092BC862D37A2BBA036C5568C811EDBE" } },
    @{ Url = "https://raw.githubusercontent.com/aholinch/sgp4/552cb1489a52c3023ae70cb6c7e239e84c5950fe/src/c"
       Files = @{ "SGP4.c" = "461C5C70E16C1DE6B2E7850C0A45745288CDB3AB5C42B74BF24DBED3C2B4D027"
                  "SGP4.h" = "D12BF2F20A88AAA92FFFC64F5292A93C84333D1B9EC2F8F8ADA2FFAE3DFD6762" } }
)
$depsDir = Join-Path $PSScriptRoot ".deps"
New-Item -ItemType Directory -Path $depsDir -Force | Out-Null
foreach ($source in $sources) {
    foreach ($name in $source.Files.Keys) {
        $destination = Join-Path $depsDir $name
        if (-not (Test-Path $destination)) {
            $partial = "$destination.part"
            & curl.exe -fL --connect-timeout 15 --max-time 120 --retry 2 --silent --show-error --output $partial "$($source.Url)/$name"
            if ($LASTEXITCODE -ne 0) { throw "Could not download $name" }
            Move-Item -LiteralPath $partial -Destination $destination -Force
        }
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $destination).Hash
        if ($hash -ne $source.Files[$name]) {
            Remove-Item -LiteralPath $destination -Force
            throw "$name does not match the pinned revision (SHA-256 $hash); deleted, run again to re-download"
        }
    }
}
$depsDir
