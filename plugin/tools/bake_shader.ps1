# Procedural Armor Destruction, ENB edition - compiles the merging shader (shaders\PAD\Merge.hlsl) once, here: the game never does
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe'
Set-Location "$root\shaders"
$all = @(
  @('vs_5_0', 'vs', 'Merge_vs'), @('vs_5_0', 'full', 'Merge_full'), @('ps_5_0', 'copy', 'Merge_copy'),
  @('ps_5_0', 'wear', 'Merge_wear'), @('ps_5_0', 'near', 'Merge_near'), @('ps_5_0', 'near', 'Merge_exact', '/D', 'EXACT'),
  @('ps_5_0', 'wear', 'Merge_wear_msn', '/D', 'MODELSPACENORMALS'), @('ps_5_0', 'near', 'Merge_near_msn', '/D', 'MODELSPACENORMALS'),
  @('ps_5_0', 'near', 'Merge_exact_msn', '/D', 'MODELSPACENORMALS', '/D', 'EXACT'))
# side by side: they do not depend on each other
$jobs = foreach ($a in $all) {
  $more = if ($a.Count -gt 3) { $a[3..($a.Count - 1)] } else { @() }
  Start-Process $fxc -ArgumentList (@('/nologo', '/O3', '/T', $a[0], '/E', $a[1], '/I', '.') + $more + @('/Fo', "PAD\$($a[2]).cso", 'PAD\Merge.hlsl')) -NoNewWindow -PassThru
}
$jobs | ForEach-Object { $null = $_.Handle }
$jobs | Wait-Process
if ($jobs | Where-Object { $_.ExitCode }) { 'FAILED'; exit 1 }
'SHADERS OK'
