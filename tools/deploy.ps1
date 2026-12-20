param([string]$Zip, [string[]]$AppArgs = @(), [int]$WatchSec = 0)
$ErrorActionPreference='Continue'
$p='C:\Users\mcgin\Documents\ArcBlueEQ32'; $t="$p\tools"; $rel="$p\build\ArcBlueEQ32_artefacts\Release\Standalone"; $exe="$rel\Arc Blue EQ32.exe"; $old="$rel\Arc Blue EQ32.prev.exe"; $dd="$env:APPDATA\Arc Blue EQ32"; $log="$dd\media-deck.log"
function Peaks($ms){ powershell -NoProfile -ExecutionPolicy Bypass -File "$t\meter.ps1" -Ms $ms | ? { $_ -match 'CABLE Input|Stealth|PYLE' } }
function PeakOf($lines,$part){ $l = $lines | ? { $_ -match $part } | Select -First 1; if(-not $l){ return 0 }; [double]($l.Trim().Split(' ',[StringSplitOptions]::RemoveEmptyEntries)[0]) }
if($Zip){ Expand-Archive "$t\$Zip" -DestinationPath $p -Force; "synced $Zip" }
Remove-Item $old -Force -ErrorAction SilentlyContinue
Rename-Item $exe 'Arc Blue EQ32.prev.exe'
$sw=[Diagnostics.Stopwatch]::StartNew()
& 'C:\Program Files\CMake\bin\cmake.exe' --build "$p\build" --config Release *> "$t\build-last.log"; $bx=$LASTEXITCODE
"BUILD EXIT $bx in $([int]$sw.Elapsed.TotalSeconds)s"
Get-Content "$t\build-last.log" | Select-String ': error |: warning C|Error copying|LNK' | Select -First 15 | % { $_.Line.Trim().Substring(0,[Math]::Min(220,$_.Line.Trim().Length)) }
if(-not (Test-Path $exe)){ Rename-Item $old 'Arc Blue EQ32.exe'; 'NO NEW EXE - current app left running'; return }
$n0 = @(Get-Content $log -ErrorAction SilentlyContinue).Count
Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep -Milliseconds 700
if($AppArgs.Count){ $app = Start-Process $exe -ArgumentList $AppArgs -PassThru } else { $app = Start-Process $exe -PassThru }
Start-Sleep 5
if($WatchSec -gt 0){ Start-Sleep $WatchSec }
"app pid $($app.Id) running=$(-not $app.HasExited)"
'--- media-deck.log (this run) ---'; @(Get-Content $log -ErrorAction SilentlyContinue) | Select -Skip $n0 | Select -Last 25
$m = Peaks 2500; $m
$pS = PeakOf $m 'Stealth'
"RESULT headset=$pS running=$(-not $app.HasExited)"
if($app.HasExited){
  'FAILSAFE: starting previous build'
  Get-Process 'Arc Blue EQ32' -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1
  $prev = Start-Process $old -PassThru; Start-Sleep 5; Peaks 2500; "prev pid $($prev.Id)"
}
"default playback: $((Get-AudioDevice -Playback).Name)"; Get-Process 'Arc Blue EQ32' | Select Id, Path | Format-Table -AutoSize | Out-String

