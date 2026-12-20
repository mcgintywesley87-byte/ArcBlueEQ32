# Route Windows default playback to VB-Cable so system audio can pass through
# the Blue Escapade standalone app. Run this only after Blue Escapade is open
# and already listening to CABLE Output, sending to the Pyle.
# Does not reboot. Does not change communication-device defaults.

$ErrorActionPreference = 'Stop'
$targetName = 'CABLE Input (VB-Audio Virtual Cable)'

if (-not (Get-Module -ListAvailable -Name AudioDeviceCmdlets)) {
    throw "AudioDeviceCmdlets is not installed. Install it with: Install-Module AudioDeviceCmdlets -Scope CurrentUser -Force"
}
Import-Module AudioDeviceCmdlets -ErrorAction Stop

$playback = Get-AudioDevice -List | Where-Object { $_.Type -eq 'Playback' -and $_.Name -eq $targetName }
if (-not $playback) {
    $available = (Get-AudioDevice -List | Where-Object { $_.Type -eq 'Playback' } | ForEach-Object { " - $($_.Name)" }) -join [Environment]::NewLine
    throw "Could not find playback device '$targetName'. Available playback devices:`n$available`nIf VB-Cable was just installed, reboot and try again."
}

Write-Host "Current default playback: $((Get-AudioDevice -Playback).Name)"
Set-AudioDevice -ID $playback.ID | Out-Null
$now = Get-AudioDevice -Playback
if ($now.Name -ne $targetName) {
    throw "Failed to set default playback to '$targetName'. It is currently '$($now.Name)'."
}
Write-Host "Default playback is now: $($now.Name)"
Write-Host "Keep Blue Escapade running. Input should be CABLE Output, output should be Speakers (2- PYLE BT)."
