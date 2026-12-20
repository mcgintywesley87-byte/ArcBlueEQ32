param($t,$exe,$set,$dd,$origId,$origName)
$ErrorActionPreference='Continue'
function GetSetup(){
  $raw = Get-Content $set -Raw
  $out = [regex]::Match($raw,'audioOutputDeviceName="([^"]*)"').Groups[1].Value
  $in  = [regex]::Match($raw,'audioInputDeviceName="([^"]*)"').Groups[1].Value
  $rate= [regex]::Match($raw,'audioDeviceRate="([^"]*)"').Groups[1].Value
  "out='$out' in='$in' rate=$rate"
}
function SetDefaultByName($part){
  $d = Get-AudioDevice -List | ? { $_.Type -eq 'Playback' -and $_.Name -like "*$part*" } | Select -First 1
  if(-not $d){ throw "no playback device matching $part" }
  Set-AudioDevice -ID $d.ID | Out-Null
  (Get-AudioDevice -Playback).Name
}
function MeasureTone($ms){
  $sp = New-Object Media.SoundPlayer "$t\tone440q.wav"
  $sp.Play()
  $lines = powershell -NoProfile -ExecutionPolicy Bypass -File "$t\meter.ps1" -Ms $ms | ? { $_ -match 'CABLE Input|Stealth|PYLE' }
  $sp.Stop()
  $lines | % { $_.Substring(0,[Math]::Min(120,$_.Length)) }
  return $lines
}
function PeakOf($lines,$part){
  $l = $lines | ? { $_ -match $part } | Select -First 1
  if(-not $l){ return 0 }
  return [double]($l.Trim().Split(' ',[StringSplitOptions]::RemoveEmptyEntries)[0])
}
function FailSafe($why){
  "FAILSAFE: $why"
  Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force
  Start-Sleep 1
  try { Set-AudioDevice -ID $origId | Out-Null } catch {}
  if((Get-AudioDevice -Playback).Name -match 'CABLE'){
    $real = Get-AudioDevice -List | ? { $_.Type -eq 'Playback' -and $_.Name -like '*Stealth*' } | Select -First 1
    if(-not $real){ $real = Get-AudioDevice -List | ? { $_.Type -eq 'Playback' -and $_.Name -like '*PYLE*' } | Select -First 1 }
    if($real){ Set-AudioDevice -ID $real.ID | Out-Null }
  }
  Copy-Item "$t\settings.good.xml" $set -Force
  "default now: $((Get-AudioDevice -Playback).Name)"
}

# ---- TEST 1: normal path ----
Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 1
Copy-Item "$t\settings.good.xml" $set -Force
$def1 = SetDefaultByName 'CABLE Input'
"=== TEST1 normal: default=$def1 ==="
$app = Start-Process $exe -PassThru
Start-Sleep 8
"app pid $($app.Id) running=$(-not $app.HasExited)"
$m1 = MeasureTone 3500
$m1
$pCable1 = PeakOf $m1 'CABLE Input'
$pStealth1 = PeakOf $m1 'Stealth'
$pPyle1 = PeakOf $m1 'PYLE'
"peaks cable=$pCable1 stealth=$pStealth1 pyle=$pPyle1"
$ok1 = ($pStealth1 -gt 0.01)
"TEST1 stealth-nonzero=$ok1"

# ---- TEST 2: broken device + input restore ----
Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 2
(Get-Content "$t\settings.good.xml" -Raw).Replace('audioOutputDeviceName="Speakers (Stealth 700X Gen 3)"','audioOutputDeviceName="Speakers (Broken Headset)"') | Set-Content $set -Encoding UTF8
"broken settings before launch: $(GetSetup)"
$def2 = SetDefaultByName 'CABLE Input'
"=== TEST2 broken-guard: default=$def2 ==="
$app2 = Start-Process $exe -PassThru
Start-Sleep 8
"app2 pid $($app2.Id) running=$(-not $app2.HasExited)"
$m2 = MeasureTone 3500
$m2
$pCable2 = PeakOf $m2 'CABLE Input'
$pStealth2 = PeakOf $m2 'Stealth'
$pPyle2 = PeakOf $m2 'PYLE'
"peaks cable=$pCable2 stealth=$pStealth2 pyle=$pPyle2"
'--- log ---'
Get-Content "$dd\audio-guard.log" -ErrorAction SilentlyContinue | Select -Last 20
Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 2
"settings after exit: $(GetSetup)"
$log = Get-Content "$dd\audio-guard.log" -ErrorAction SilentlyContinue
$inputRestored = [bool]($log | Select-String 'input .* -> .*CABLE Output')
$outputFixed = [bool]($log | Select-String "output -> 'Speakers \(Stealth 700X Gen 3\)' ok")
$ok2 = ($pStealth2 -gt 0.01) -and $inputRestored
"TEST2 stealth-nonzero=$($pStealth2 -gt 0.01) inputRestored=$inputRestored outputFixed=$outputFixed ok=$ok2"

# ---- leave running if both passed ----
Copy-Item "$t\settings.good.xml" $set -Force
if($ok1 -and $ok2){
  "=== LEAVE: both tests passed ==="
  $defL = SetDefaultByName 'CABLE Input'
  "default set to $defL"
  $appL = Start-Process $exe -PassThru
  Start-Sleep 8
  if($appL.HasExited){ FailSafe 'app exited on leave-running launch'; 'OVERALL FAIL'; return }
  $mL = MeasureTone 3500
  $mL
  $pSL = PeakOf $mL 'Stealth'
  "leave-running stealth peak=$pSL"
  if($pSL -gt 0.01){
    "OVERALL PASS; app pid $($appL.Id) still running=$(-not $appL.HasExited); default=$((Get-AudioDevice -Playback).Name)"
    "preferred-output: $(Get-Content "$dd\preferred-output.txt" -ErrorAction SilentlyContinue)"
    "preferred-input: $(Get-Content "$dd\preferred-input.txt" -ErrorAction SilentlyContinue)"
  } else {
    FailSafe "leave-running confirm peak was $pSL"
    'OVERALL FAIL'
  }
} else {
  FailSafe "tests failed: test1=$ok1 test2=$ok2"
  'OVERALL FAIL'
}
