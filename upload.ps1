# Upload WiFi setup firmware (close serial monitor first)
Set-Location $PSScriptRoot
python -m platformio run -t upload @args
if ($LASTEXITCODE -eq 0) {
    Write-Host "`nOpening serial monitor (Ctrl+C to exit)...`n" -ForegroundColor Green
    python -m platformio device monitor -b 115200
}
