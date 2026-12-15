param([Parameter(Mandatory=$true)][ValidatePattern('^COM\d+$')][string]$Port)
$ErrorActionPreference = "Stop"
# No Python dependency. Opening CDC without DTR/RTS avoids requesting a reset.
$serial = New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.ReadTimeout = 300
$serial.WriteTimeout = 1000
try {
    Write-Host "Setting UTC from the PC on $Port; close any other serial monitor."
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    $reply = ""
    while ([DateTime]::UtcNow -lt $deadline) {
        if (-not $serial.IsOpen) {
            try { $serial.Open() } catch { Start-Sleep -Milliseconds 500; continue }
        }
        $unix = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
        $serial.WriteLine("T $unix")
        Start-Sleep -Milliseconds 500
        $reply += $serial.ReadExisting()
        if ($reply.Contains("TIME OK")) {
            Write-Host "UTC confirmed by the LCARS watch."
            return
        }
        if ($reply.Length -gt 4096) { $reply = $reply.Substring($reply.Length - 2048) }
    }
    throw "No TIME OK acknowledgement. Firmware may be running, but UTC is not confirmed. Close serial monitors and retry .\set-time.ps1 -Port $Port."
}
finally {
    # The ESP32-S3 USB serial port can report "device not functioning" on close
    # even after a confirmed reply; that must not turn success into failure.
    try { if ($serial.IsOpen) { $serial.Close() } } catch { }
    try { $serial.Dispose() } catch { }
}
