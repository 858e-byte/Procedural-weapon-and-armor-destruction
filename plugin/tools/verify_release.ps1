# Procedural Armor Destruction - step 25: checks before a zip. Builds the plugin and the desk tools, runs the morph and
# save tests, and compares the plugin's rule (Rule.h, rule_check) with the Python rule (pad_rule.py) on a fixed sample
# of 500 meshes of his mods (every 16th of the survey). Verdict at the end; exit code 0 only if everything passed.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $root 'work\verify'
New-Item -ItemType Directory -Force $work | Out-Null
$fail = @()

Set-Location $root
$b = & .\build.cmd 2>&1 | Out-String
# an incremental build does not print again the warnings of files already compiled: rebuild our target whole
$env:XMAKE_GLOBALDIR = 'H:\sbx\CLAUDE\MODS-STUDY\toolchain\xmake-home'
$env:XMAKE_PKG_CACHEDIR = 'H:\sbx\CLAUDE\MODS-STUDY\toolchain\xmake-home\cache'
$env:XMAKE_PKG_INSTALLDIR = 'H:\sbx\CLAUDE\MODS-STUDY\toolchain\xmake-home\packages'
$env:XMAKE_TMPDIR = 'H:\sbx\CLAUDE\MODS-STUDY\toolchain\xmake-home\tmp'
$b += & 'H:\sbx\CLAUDE\MODS-STUDY\toolchain\xmake\xmake.exe' build -r -y ProceduralArmorDestruction 2>&1 | Out-String
if ($b -notmatch 'build ok' -or $b -match 'error C') { $fail += 'plugin build' }
if ($b -match '(?m)^(\x1b\[[0-9;]*m)*src\\[^\r\n]*warning C\d+') { $fail += 'plugin warnings' }  # our files only (CommonLib's own warnings are not ours)
$t = & .\tools\rule_check\build.cmd 2>&1 | Out-String
if ($t -match 'error|warning') { $fail += 'rule_check build' }

$vc = 'H:\VS\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
foreach ($test in 'remorph_test', 'save_test') {
    cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\$test\main.cpp`" /Fe:$test.exe > $test.log 2>&1"
    if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\$test.log" -Pattern 'warning|error' -Quiet)) { $fail += "$test build"; continue }
    $o = & "$work\$test.exe" | Out-String
    "$test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += $test }
}

# 0.9.1: the vertices as the engine really holds them (the bytes of the .nif files), read and written by the plugin's code
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\vertex_test\main.cpp`" /Fe:vertex_test.exe > vertex_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\vertex_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'vertex_test build' }
else {
    py (Join-Path $root 'tools\vertex_test\export.py') (Join-Path $root 'work\survey\survey.jsonl') "$work\vertices.bin" 16
    $o = & "$work\vertex_test.exe" "$work\vertices.bin" | Out-String
    "vertex_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'vertex_test' }
}

# 0.10.0: local damage (tools\damage_lab): the meshes it makes (no crack, good weights), and whole fights through the plugin's own code
$d = cmd /c "tools\damage_lab\build.cmd" 2>&1 | Out-String
if ($d -match 'error|warning') { $fail += 'damage_lab build' }
foreach ($run in @(@('damage', 'many.padm', '--check'), @('worn', 'body30.padm'), @('worn', 'shields30.padm'), @('weapon', 'weapons40.padm', '--check'), @('hang', 'many.padm', '--check'), @('element', 'spells.tsv'))) {
    $o = & (Join-Path $root "work\lab\$($run[0]).exe") (Join-Path $root "work\lab\$($run[1])") $run[2] | Out-String
    "$($run[0]) :"; ($o -split "`n" | Select-Object -Last 6) -join "`n"
    if ($o -notmatch 'ALL OK') { $fail += "damage_lab $($run[0])" }
}

$sample = Join-Path $work 'sample.jsonl'
if (-not (Test-Path $sample)) {
    $i = 0
    Get-Content (Join-Path $root 'work\survey\survey.jsonl') -Encoding UTF8 | ForEach-Object { if (($i++ % 16) -eq 0) { $_ } } |
        Set-Content $sample -Encoding UTF8
}
# 0.9.5: with the naked body of his game, as the plugin has it (body armours, light pieces)
$body = 'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets\malebody_1.nif'
py (Join-Path $root 'tools\rule_export.py') $sample $work "--body=$body" | Out-Null
& (Join-Path $root 'work\rule_check\rule_check.exe') "$work\meshes.bin" "$work\cpp.tsv" "$work\timing.tsv" "--body=$work\body.bin"
$c = py (Join-Path $root 'tools\rule_compare.py') $work 2>&1 | Out-String
($c -split "`n" | Select-Object -First 6) -join "`n"
if ($c -notmatch 'identical \(same triangles, same verdict\): \d+ \(100\.00 %\)') { $fail += 'C++ / Python rule' }

if ($fail.Count -eq 0) { "`nVERDICT: OK - ready to pack" ; exit 0 }
"`nVERDICT: NOT OK - " + ($fail -join ', ')
exit 1
