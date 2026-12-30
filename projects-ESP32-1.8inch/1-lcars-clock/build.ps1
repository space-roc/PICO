param(
    [string]$Port,
    [switch]$Upload,
    [switch]$KeepElf   # Copy the compiled ELF to .test-build/ (for decoding crash backtraces).
)

$ErrorActionPreference = "Stop"
if ($Upload -and ([string]::IsNullOrWhiteSpace($Port) -or $Port -notmatch '^COM\d+$')) {
    throw "Specify the ESP32-S3 serial port, for example -Port COM9."
}
# ESP32-S3R8: 16 MB flash, 8 MB octal PSRAM, native USB serial.
$fqbn = "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=app3M_fat9M_16MB"
$sketchFiles = @(
    "LcarsClock.ino", "InputEvent.h", "KnobBoard.h", "KnobBoard.cpp", "KnobPanelInit.c",
    "esp_lcd_sh8601.c", "esp_lcd_sh8601.h",
    "WatchConfig.h", "WatchFace.h", "LcarsStyle.h", "Stopwatch.h", "Chrono.h", "TinyFont.h",
    "SkyView.h", "SkyPositions.h", "SkySprites.h", "SkyStars.h", "Countdown.h",
    "Facts.h", "SatTrack.h", "SatService.h", "Orbit.h", "Orbit.c", "CatalogCsv.h", "CelestrakCA.h"
)

$cli = Get-Command arduino-cli -ErrorAction SilentlyContinue
if ($cli) { $arduinoCli = $cli.Source }
else { $arduinoCli = Join-Path $env:LOCALAPPDATA "Programs\ArduinoCLI\arduino-cli.exe" }
if (-not (Test-Path -LiteralPath $arduinoCli)) {
    throw "Arduino CLI not found. Install Arduino CLI, then install the esp32:esp32 core."
}

$tempRoot = Join-Path $env:TEMP ("esp32-knob-lcars-" + [guid]::NewGuid().ToString("N"))
$sketchDir = Join-Path $tempRoot "LcarsClock"
$buildDir = Join-Path $tempRoot "build"
New-Item -ItemType Directory -Path $sketchDir -Force | Out-Null

try {
    foreach ($file in $sketchFiles) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $file) -Destination $sketchDir
    }
    $secrets = Join-Path $PSScriptRoot "wifi_secrets.h"
    if (-not (Test-Path -LiteralPath $secrets)) {
        $secrets = Join-Path $PSScriptRoot "wifi_secrets.example.h"
        Write-Host "Wi-Fi not configured. The upload helper will set UTC over USB."
    }
    Copy-Item -LiteralPath $secrets -Destination (Join-Path $sketchDir "wifi_secrets.h")

    # Astronomy Engine (sky screen) and SGP4 (Starlink screen), downloaded once into .deps/.
    $depsDir = & (Join-Path $PSScriptRoot "fetch-deps.ps1")
    foreach ($file in @("astronomy.c", "astronomy.h", "SGP4.c", "SGP4.h")) {
        Copy-Item -LiteralPath (Join-Path $depsDir $file) -Destination $sketchDir
    }
    # The sketch passes the time in; drop the engine's own clock code.
    Set-Content -LiteralPath (Join-Path $sketchDir "build_opt.h") -Value "-DASTRONOMY_ENGINE_NO_CURRENT_TIME" -Encoding ASCII

    Write-Host "Compiling for ESP32-S3. A full build can take several minutes."
    & $arduinoCli compile --fqbn $fqbn --build-path $buildDir $sketchDir
    if ($LASTEXITCODE -ne 0) { throw "Arduino compilation failed with exit code $LASTEXITCODE." }
    if ($KeepElf) {
        New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot ".test-build") -Force | Out-Null
        Copy-Item -LiteralPath (Join-Path $buildDir "LcarsClock.ino.elf") -Destination (Join-Path $PSScriptRoot ".test-build\LcarsClock.elf")
    }

    if ($Upload) {
        Write-Host "Uploading to $Port. Close serial monitors using this port."
        & $arduinoCli upload --fqbn $fqbn --port $Port --input-dir $buildDir $sketchDir
        if ($LASTEXITCODE -ne 0) { throw "Upload to $Port failed with exit code $LASTEXITCODE." }
        Write-Host "LCARS clock uploaded to $Port."
        & (Join-Path $PSScriptRoot "set-time.ps1") -Port $Port
    }
    else {
        Write-Host "Compile complete. To upload, run .\build.ps1 -Port COM9 -Upload (use your board's port)."
    }
}
finally {
    if (Test-Path -LiteralPath $tempRoot) {
        $resolvedTemp = [IO.Path]::GetFullPath($tempRoot)
        $expectedParent = [IO.Path]::GetFullPath($env:TEMP).TrimEnd('\') + '\'
        if (-not $resolvedTemp.StartsWith($expectedParent, [StringComparison]::OrdinalIgnoreCase) -or
            (Split-Path $resolvedTemp -Leaf) -notmatch '^esp32-knob-lcars-[0-9a-f]{32}$') {
            throw "Refusing cleanup outside the generated temporary build directory."
        }
        try { Remove-Item -LiteralPath $resolvedTemp -Recurse -Force }
        catch { Write-Warning "Could not clean temporary build folder: $resolvedTemp. $($_.Exception.Message)" }
    }
}
