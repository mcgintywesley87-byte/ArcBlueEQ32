# Restore Windows default playback to the Pyle PD3000BA receiver.
# Use this to hear the Pyle directly again, without going through Blue Escapade.

$ErrorActionPreference = 'Stop'
$targetName = 'Speakers (2- PYLE BT)'

if (-not (Get-Module -ListAvailable -Name AudioDeviceCmdlets)) {
    throw "AudioDeviceCmdlets is not installed. Install it with: Install-Module AudioDeviceCmdlets -Scope CurrentUser -Force"
}
Import-Module AudioDeviceCmdlets -ErrorAction Stop

$playback = Get-AudioDevice -List | Where-Object { $_.Type -eq 'Playback' -and $_.Name -eq $targetName }
if (-not $playback) {
    $available = (Get-AudioDevice -List | Where-Object { $_.Type -eq 'Playback' } | ForEach-Object { " - $($_.Name)" }) -join [Environment]::NewLine
    throw "Could not find playback device '$targetName'. Available playback devices:`n$available"
}

Write-Host "Current default playback: $((Get-AudioDevice -Playback).Name)"
Set-AudioDevice -ID $playback.ID | Out-Null
$now = Get-AudioDevice -Playback
if ($now.Name -ne $targetName) {
    throw "Failed to set default playback to '$targetName'. It is currently '$($now.Name)'."
}
Write-Host "Default playback is now: $($now.Name)"
