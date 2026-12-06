<#
.SYNOPSIS
    Cleanly stop and remove Wireless Battery Pro autostart and registry configuration.
#>
[CmdletBinding()]
param(
    [switch]$KeepSettings
)

$ErrorActionPreference = 'Continue'
$exePath = Join-Path $PSScriptRoot "WirelessBattery.exe"

if (Test-Path $exePath) {
    Write-Host "[-] Stopping Wireless Battery Pro..." -ForegroundColor Cyan
    & $exePath --quit
    Start-Sleep -Milliseconds 400
}

Get-Process -Name "WirelessBattery" -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue

$runRegPath = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run"
if (Get-ItemProperty -Path $runRegPath -Name "WirelessBattery" -ErrorAction SilentlyContinue) {
    Remove-ItemProperty -Path $runRegPath -Name "WirelessBattery" -Force
    Write-Host "    Removed HKCU Run\WirelessBattery autostart entry." -ForegroundColor Green
}

if (-not $KeepSettings -and (Test-Path "HKCU:\Software\WirelessBattery")) {
    Remove-Item -Path "HKCU:\Software\WirelessBattery" -Recurse -Force
    Write-Host "    Removed HKCU\Software\WirelessBattery settings." -ForegroundColor Green
}

Write-Host "[+] Rollback complete." -ForegroundColor Green
