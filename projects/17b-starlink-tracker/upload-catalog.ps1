param(
    [Parameter(Mandatory=$true)][ValidatePattern('^COM\d+$')][string]$Port,
    [Parameter(Mandatory=$true)][string]$Path
)
$ErrorActionPreference="Stop"
$resolved=(Resolve-Path -LiteralPath $Path).Path
if((Get-Item -LiteralPath $resolved).Length -gt 6MB){throw "Catalogue exceeds 6 MB."}
$serial=New-Object System.IO.Ports.SerialPort $Port,115200,None,8,One
$serial.DtrEnable=$false;$serial.RtsEnable=$false
$serial.ReadTimeout=1000;$serial.WriteTimeout=5000
function Wait-Reply([string]$Expected,[int]$Seconds=10) {
    $deadline=[DateTime]::UtcNow.AddSeconds($Seconds)
    while([DateTime]::UtcNow -lt $deadline) {
        try { $line=$serial.ReadLine().Trim() } catch [TimeoutException] {continue}
        if($line -eq $Expected){return}
        if($line -like '*CAT*ERROR*'){throw $line}
    }
    throw "No '$Expected' reply from tracker. Close serial monitors and retry."
}
try {
    $serial.Open();Start-Sleep -Milliseconds 300;$serial.DiscardInBuffer()
    $serial.WriteLine("BEGINCAT");Wait-Reply "CAT BEGIN"
    $rows=0
    foreach($line in [IO.File]::ReadLines($resolved)) {
        if($line.Length -gt 510){throw "CSV line too long."}
        $serial.WriteLine("D $line");Wait-Reply "CAT LINE"
        $rows++
        if($rows%250 -eq 0){Write-Host "Transferred $rows lines..."}
    }
    $serial.WriteLine("ENDCAT");Wait-Reply "CATALOG OK" 90
    Write-Host "Catalogue validated and saved on the tracker ($rows lines)."
}
finally {if($serial.IsOpen){$serial.Close()};$serial.Dispose()}
