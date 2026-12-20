param([int]$Ms = 3000)
Add-Type -TypeDefinition (Get-Content (Join-Path $PSScriptRoot 'meter.cs') -Raw)
$peaks = [AB.Meter]::Sample($Ms)
$base='HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render'
foreach($k in $peaks.Keys){
  $g = ($k -split '\.')[-1]
  $p = Get-ItemProperty "$base\$g\Properties" -ErrorAction SilentlyContinue
  $n = $p.'{a45c254e-df1c-4efd-8020-67d146a850e0},2'; $d = $p.'{b3f8fa53-0004-438e-9003-51a46e139bfc},6'
  $f = $p.'{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0'
  $fmt = ''; if($f){ $fmt = "{0}Hz {1}ch {2}bit" -f [BitConverter]::ToUInt32($f,12),[BitConverter]::ToUInt16($f,10),[BitConverter]::ToUInt16($f,22) }
  '{0,-8:N4} {1} ({2}) [{3}] {4}' -f $peaks[$k],$n,$d,$fmt,$g
}

