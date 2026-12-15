param(
    [string]$Port,
    [switch]$Upload
)

$ErrorActionPreference = "Stop"
if ($Upload -and ([string]::IsNullOrWhiteSpace($Port) -or $Port -notmatch '^COM\d+$')) {
    throw "Specify the ESP32 serial port, for example -Port COM5."
}
$sourceRevision = "fda89ff2ff32eb1bce561901225c6a36fa684237"
$vendorFiles = @(
    "Display_SPD2010.cpp",
    "Display_SPD2010.h",
    "I2C_Driver.cpp",
    "I2C_Driver.h",
    "TCA9554PWR.cpp",
    "TCA9554PWR.h",
    "Touch_SPD2010.cpp",
    "Touch_SPD2010.h",
    "esp_lcd_spd2010.c",
    "esp_lcd_spd2010.h"
)
$fqbn = "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=app3M_fat9M_16MB"

$cli = Get-Command arduino-cli -ErrorAction SilentlyContinue
if ($cli) {
    $arduinoCli = $cli.Source
}
else {
    $arduinoCli = Join-Path $env:LOCALAPPDATA "Programs\ArduinoCLI\arduino-cli.exe"
}
if (-not (Test-Path -LiteralPath $arduinoCli)) {
    throw "Arduino CLI not found. Install Arduino CLI, then install esp32:esp32@3.1.1."
}

$tempRoot = Join-Path $env:TEMP ("esp32-s3-starlink-" + [guid]::NewGuid().ToString("N"))
$sketchDir = Join-Path $tempRoot "StarlinkTracker"
$buildDir = Join-Path $tempRoot "build"
New-Item -ItemType Directory -Path $sketchDir -Force | Out-Null

try {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "StarlinkTracker.ino") -Destination $sketchDir
    # We pass explicit UTC into Astronomy Engine; disable its desktop clock API.
    Set-Content -LiteralPath (Join-Path $sketchDir "build_opt.h") -Value "-DASTRONOMY_ENGINE_NO_CURRENT_TIME" -Encoding ASCII

    foreach ($header in @("Pointing.h", "TrackerConfig.h", "TinyFont.h", "SatelliteService.h", "SatelliteGeometry.h", "CatalogSweep.h", "SatelliteColours.h", "CatalogCsv.h", "Orbit.h", "Orbit.c", "CelestrakCA.h", "partitions.csv")) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $header) -Destination $sketchDir
    }
    $secrets = Join-Path $PSScriptRoot "wifi_secrets.h"
    if (-not (Test-Path -LiteralPath $secrets)) {
        $secrets = Join-Path $PSScriptRoot "wifi_secrets.example.h"
        Write-Host "Wi-Fi not configured. Set UTC over USB and preload a catalogue with upload-catalog.ps1."
    }
    Copy-Item -LiteralPath $secrets -Destination (Join-Path $sketchDir "wifi_secrets.h")
    $sgpRevision = "552cb1489a52c3023ae70cb6c7e239e84c5950fe"
    foreach ($name in @("SGP4.c", "SGP4.h")) {
        Write-Host "Downloading pinned SGP4: $name"
        & curl.exe -fL --connect-timeout 15 --max-time 60 --retry 2 --silent --show-error --output (Join-Path $sketchDir $name) "https://raw.githubusercontent.com/aholinch/sgp4/$sgpRevision/src/c/$name"
        if ($LASTEXITCODE -ne 0) { throw "SGP4 download failed: $name" }
    }
    $astroRevision = "865d3da7d8112bbc7911238052c6af4aaf877181"
    foreach ($name in @("astronomy.c", "astronomy.h")) {
        Write-Host "Downloading pinned Astronomy Engine: $name"
        $destination = Join-Path $sketchDir $name
        & curl.exe -fL --connect-timeout 15 --max-time 60 --retry 2 --retry-max-time 150 --silent --show-error --output $destination "https://raw.githubusercontent.com/cosinekitty/astronomy/$astroRevision/source/c/$name"
        if ($LASTEXITCODE -ne 0) { throw "Astronomy Engine download failed: $name" }
    }

    $vendorBase = "https://raw.githubusercontent.com/waveshareteam/ESP32-S3-Touch-LCD-1.46/$sourceRevision/example/Arduino-3.1.1/examples/LVGL_Arduino"
    foreach ($file in $vendorFiles) {
        Write-Host "Downloading display driver: $file"
        $destination = Join-Path $sketchDir $file
        & curl.exe -fL --connect-timeout 15 --max-time 60 --retry 2 --retry-max-time 150 --silent --show-error --output $destination "$vendorBase/$file"
        if ($LASTEXITCODE -ne 0 -or (Get-Item -LiteralPath $destination).Length -eq 0) {
            throw "Failed to download the Waveshare display driver file: $file"
        }
    }

    # Bound touch packet reads and draining so a malformed packet cannot block IMU sampling.
    $touchPath = Join-Path $sketchDir "Touch_SPD2010.cpp"
    $touch = Get-Content -LiteralPath $touchPath -Raw
    $touch = $touch.Replace('uint8_t sample_data[4];', 'uint8_t sample_data[4] = {0};')
    $touch = $touch.Replace('uint8_t sample_data[8];', 'uint8_t sample_data[8] = {0};')
    $touch = $touch.Replace('uint8_t sample_data[18];', 'uint8_t sample_data[18] = {0};')
    $touch = $touch.Replace('uint8_t sample_data[4+(10*6)];', 'if (tp_status->read_len < 10 || tp_status->read_len > 64) return ESP_FAIL; uint8_t sample_data[4+(10*6)] = {0};')
    $touch = $touch.Replace('uint8_t sample_data[32];', 'if (tp_hdp_status->next_packet_len > 32) return ESP_FAIL; uint8_t sample_data[32] = {0};')
    $touch = $touch.Replace('read_tp_hdp(&tp_status, touch);', 'if (read_tp_hdp(&tp_status, touch) != ESP_OK) { write_tp_clear_int_cmd(); return ESP_FAIL; } unsigned drained = 0;')
    $touch = $touch.Replace('Read_HDP_REMAIN_DATA(&tp_hdp_status);', 'if (++drained > 4 || Read_HDP_REMAIN_DATA(&tp_hdp_status) != ESP_OK) { write_tp_clear_int_cmd(); return ESP_FAIL; }')
    Set-Content -LiteralPath $touchPath -Value $touch -Encoding UTF8

    # Register completion callback and remove the vendor startup test transfers.
    $displayPath = Join-Path $sketchDir "Display_SPD2010.cpp"
    $display = Get-Content -LiteralPath $displayPath -Raw
    $display = $display.Replace('.on_color_trans_done = NULL', '.on_color_trans_done = attitudeDisplayDone')
    $display = $display.Replace('  test_draw_bitmap(panel_handle);', '  // Startup pattern disabled; application owns DMA completion.')
    $display = $display.Replace('uint8_t LCD_Backlight = 60;', 'extern bool attitudeDisplayDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*, void*);' + "`nuint8_t LCD_Backlight = 60;")
    Set-Content -LiteralPath $displayPath -Value $display -Encoding UTF8
    Write-Host "Compiling for ESP32-S3. A full build can take several minutes; compiler commands below show progress."
    & $arduinoCli compile --verbose --fqbn $fqbn --build-path $buildDir $sketchDir
    if ($LASTEXITCODE -ne 0) {
        throw "Arduino compilation failed with exit code $LASTEXITCODE."
    }

    if ($Upload) {
        if ([string]::IsNullOrWhiteSpace($Port) -or $Port -notmatch '^COM\d+$') {
            throw "Specify the ESP32 serial port, for example -Port COM5."
        }
        # Arduino's bundled esptool verifies the chip as part of the upload.
        # Avoid a separate Python installation and an extra USB reset/port reopen.
        Write-Host "Uploading to $Port. Close serial monitors using this port."
        & $arduinoCli upload --verbose --fqbn $fqbn --port $Port --input-dir $buildDir $sketchDir
        if ($LASTEXITCODE -ne 0) {
            throw "Upload to $Port failed with exit code $LASTEXITCODE."
        }
        Write-Host "Starlink tracker uploaded to $Port."
        & (Join-Path $PSScriptRoot "set-time.ps1") -Port $Port
    }
    else {
        Write-Host "Compile complete. To upload, run .\build.ps1 -Port COM5 -Upload (use your board's port)."
    }
}
finally {
    if (Test-Path -LiteralPath $tempRoot) {
        $resolvedTemp = [IO.Path]::GetFullPath($tempRoot)
        $expectedParent = [IO.Path]::GetFullPath($env:TEMP).TrimEnd('\') + '\'
        if (-not $resolvedTemp.StartsWith($expectedParent, [StringComparison]::OrdinalIgnoreCase) -or
            (Split-Path $resolvedTemp -Leaf) -notmatch '^esp32-s3-starlink-[0-9a-f]{32}$') {
            throw "Refusing cleanup outside the generated temporary build directory."
        }
        # Antivirus/worker handles can briefly lock output files on Windows.
        # Cleanup must not hide the original compile or upload error.
        try { Remove-Item -LiteralPath $resolvedTemp -Recurse -Force }
        catch { Write-Warning "Could not clean temporary build folder: $resolvedTemp. $($_.Exception.Message)" }
    }
}






