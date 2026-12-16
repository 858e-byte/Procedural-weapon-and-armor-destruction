# Procedural Armor Destruction - desk test of the shader injection on any shader pack (0.27.6): Community Shaders 1.9 / 2.x,
# Lite, Bottled Shaders. Copies the pack's Shaders folder (only read) to plugin\work\packs\<name>, injects the wear code with
# inject_test and compiles pixel shader variants with fxc, the original and ours side by side ('+marks': our code is in it).
# Usage: tools\shader_packs.ps1 <name> <the pack's Shaders folder>
# SPDX-License-Identifier: GPL-3.0-or-later
param([string]$Name, [string]$Src)
$ErrorActionPreference = 'Continue'
$root = Split-Path $PSScriptRoot -Parent
$S = Join-Path $root 'work\packs'
New-Item -ItemType Directory -Force $S | Out-Null
if (-not (Test-Path "$S\inject_test.exe")) {
  cmd /c "call `"H:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && cd /d `"$S`" && cl /nologo /std:c++20 /EHsc /O2 `"$root\tools\inject_test.cpp`" /Fe:inject_test.exe >cl.log"
}
$fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe'
$dst = Join-Path $S "tree_$Name"
if (Test-Path $dst) { Remove-Item -Recurse -Force $dst }
Copy-Item -Recurse $Src $dst
Copy-Item -Recurse (Join-Path $root 'shaders\PAD') (Join-Path $dst 'PAD')
Move-Item (Join-Path $dst 'Lighting.hlsl') (Join-Path $dst 'Lighting.original.hlsl')
& "$S\inject_test.exe" (Join-Path $dst 'Lighting.original.hlsl') (Join-Path $dst 'Lighting.hlsl') | Out-Null
$variants = @(
  @('SKINNED'),
  @('SKINNED', 'MODELSPACENORMALS'),
  @('SKINNED', 'SPECULAR', 'SOFT_LIGHTING'),
  @('SKINNED', 'SPECULAR', 'ENVMAP'),
  @('SKINNED', 'DEFERRED', 'SPECULAR'),
  @('SKINNED', 'TRUE_PBR'),
  @('SPECULAR'),
  @('LANDSCAPE'),
  @('LANDSCAPE', 'LANDSCAPE_SEAMS'),
  @('FACEGEN'),
  @('SKINNED', 'ENABLE_LL'),  # 0.28.0: Linear Lighting (the marks drawn in gamma, then back)
  @('SKINNED', 'SPECULAR', 'ENABLE_LL', 'ENABLE_ACESCG')
)
Set-Location $dst
foreach ($v in $variants) {
  $defs = @('/D', 'PSHADER') + ($v | ForEach-Object { '/D'; $_ })
  $row = @()
  foreach ($f in 'Lighting.original.hlsl', 'Lighting.hlsl') {
    $out = & $fxc /nologo /T ps_5_0 /E main /I . @defs /Fc last.asm /Fo last.cso $f 2>&1 | Out-String
    $ok = $LASTEXITCODE -eq 0
    $t = $ok -and (Select-String -Path last.asm -Pattern 'PADWear' -Quiet)
    $first = if ($ok) { '' } else { ($out -split "`n" | Where-Object { $_ -match 'error' } | Select-Object -First 1).Trim() }
    $row += ($(if ($ok) { 'ok' } else { 'FAIL' }) + $(if ($t) { '+marks' } else { '' }) + $(if ($first) { ' [' + $first.Substring(0, [Math]::Min(110, $first.Length)) + ']' } else { '' }))
  }
  '{0,-8} {1,-32} original {2,-12} ours {3}' -f $Name, ($v -join ' '), $row[0], $row[1]
}
