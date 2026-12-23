# Procedural Armor Destruction - step 25: checks before a zip. Builds the plugin and the desk tools, runs the morph and
# save tests, and compares the plugin's rule (Rule.h, rule_check) with the Python rule (pad_rule.py) on a fixed sample
# of 500 meshes of his mods (every 16th of the survey). Verdict at the end; exit code 0 only if everything passed.
# -Quick (plan 2, point 35): about 50 meshes instead of 500 and the light desk checks only - a few minutes, little memory, for
# small versions while he plays; the full run before the zips of big versions.
# 0.34.0: -Part <name>: one of the independent parts only; verify_parallel.ps1 runs them all at the same time (same checks)
param([switch]$Quick, [string]$Part = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$work = Join-Path $root ($(if ($Quick) { 'work\verify_quick' } else { 'work\verify' }))
if ($Part) { $work = Join-Path $work $Part }  # its own folder: the tests all compile to main.obj
New-Item -ItemType Directory -Force $work | Out-Null
$fail = @()
function Want([string]$a_part) { return $Part -eq '' -or $Part -eq $a_part }

Set-Location $root
if (Want 'build') {
$b = & .\build.cmd 2>&1 | Out-String
# an incremental build does not print again the warnings of files already compiled: rebuild our target whole
$env:XMAKE_GLOBALDIR = 'C:\skyrim-dev\toolchain\xmake-home'
$env:XMAKE_PKG_CACHEDIR = 'C:\skyrim-dev\toolchain\xmake-home\cache'
$env:XMAKE_PKG_INSTALLDIR = 'C:\skyrim-dev\toolchain\xmake-home\packages'
$env:XMAKE_TMPDIR = 'C:\skyrim-dev\toolchain\xmake-home\tmp'
$b += & 'C:\skyrim-dev\toolchain\xmake\xmake.exe' build -r -y ProceduralArmorDestruction 2>&1 | Out-String
if ($b -notmatch 'build ok' -or $b -match 'error C') { $fail += 'plugin build' }
if ($b -match '(?m)^(\x1b\[[0-9;]*m)*src\\[^\r\n]*warning C\d+') { $fail += 'plugin warnings' }  # our files only (CommonLib's own warnings are not ours)
$t = & .\tools\rule_check\build.cmd 2>&1 | Out-String
if ($t -match 'error|warning') { $fail += 'rule_check build' }
}

$vc = 'C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
if (Want 'desk') {
foreach ($test in 'remorph_test', 'save_test', 'fall_test', 'copy_test') {  # fall_test: 0.18.0, the pieces that fall
    cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\$test\main.cpp`" /Fe:$test.exe > $test.log 2>&1"
    if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\$test.log" -Pattern 'warning|error' -Quiet)) { $fail += "$test build"; continue }
    $o = & "$work\$test.exe" | Out-String
    "$test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += $test }
}

# 0.36.3: armours with physics told from the others, on his TIWOBA Dawnguard (src\CompatCore.h); TrueArmor with Equipment Durability System
$smp = Get-ChildItem 'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\armor\84_dawn' -Filter *.nif | ForEach-Object {
    "$(if ([Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($_.FullName)).Contains('HDT Skinned Mesh Physics Object')) { 1 } else { 0 })|$($_.FullName)" }
[IO.File]::WriteAllLines("$work\smp.txt", [string[]]$smp)
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\compat_test\main.cpp`" /Fe:compat_test.exe > compat_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\compat_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'compat_test build' }
else {
    $o = & "$work\compat_test.exe" "$work\smp.txt" | Out-String
    "compat_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'compat_test' }
}

# 0.21.0: the files of body sliders of his game (src\BodyShape.h)
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\shape_test\main.cpp`" /Fe:shape_test.exe > shape_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\shape_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'shape_test build' }
else {
    $assets = 'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets'
    $o = & "$work\shape_test.exe" "$assets\malebody.tri" "$assets\femalebody.tri" "$assets\1stpersonmalebody.tri" | Out-String
    "shape_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'shape_test' }
}

# 0.9.1: the vertices as the engine really holds them (the bytes of the .nif files), read and written by the plugin's code
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\vertex_test\main.cpp`" /Fe:vertex_test.exe > vertex_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\vertex_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'vertex_test build' }
else {
    py (Join-Path $root 'tools\vertex_test\export.py') (Join-Path $root 'work\survey\survey.jsonl') "$work\vertices.bin" $(if ($Quick) { 160 } else { 16 })
    $o = & "$work\vertex_test.exe" "$work\vertices.bin" | Out-String
    "vertex_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'vertex_test' }
}

}
if (Want 'lab') {
# 0.10.0: local damage (tools\damage_lab): the meshes it makes (no crack, good weights), and whole fights through the plugin's own code
$d = cmd /c "tools\damage_lab\build.cmd" 2>&1 | Out-String
if ($d -match 'error|warning') { $fail += 'damage_lab build' }
$runs = @(@('damage', 'many.padm', '--check'), @('damage', 'bones.padm', '--check'), @('damage', 'many.padm', '--check', '--elements'), @('damage', 'bones.padm', '--check', '--elements'), @('worn', 'body30.padm'), @('worn', 'shields30.padm'), @('weapon', 'weapons40.padm', '--check'), @('hang', 'many.padm', '--check'), @('element', 'spells.tsv'))
if ($Quick) { $runs = @(@('worn', 'shields30.padm'), @('weapon', 'weapons40.padm', '--check'), @('element', 'spells.tsv')) }
foreach ($run in $runs) {
    $o = & (Join-Path $root "work\lab\$($run[0]).exe") (Join-Path $root "work\lab\$($run[1])") $run[2] $run[3] | Out-String
    "$($run[0]) :"; ($o -split "`n" | Select-Object -Last 6) -join "`n"
    if ($o -notmatch 'ALL OK') { $fail += "damage_lab $($run[0])" }
}

}
if (Want 'mesh') {
# 0.30.4: claws, flails and whips (src\BonedCore.h): nicks, the break, what falls (work\lab\boned.*: tools\boned_test\export.py on his 97 weapons)
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\boned_test\main.cpp`" /Fe:boned_test.exe > boned_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\boned_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'boned_test build' }
else {
    $o = & "$work\boned_test.exe" "$root\work\lab\boned.padm" "$root\work\lab\boned.txt" | Out-String
    "boned_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'boned_test' }
}

# 0.37.1: outfits in many pieces open over the skin and the pieces worn under them (LocalCore.h Ask::under), on his TIWOBA Dawnguard and Modular Mage
py -X utf8 (Join-Path $root 'tools\under_test\export.py') "$work" | Out-Null
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\under_test\main.cpp`" /Fe:under_test.exe > under_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\under_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'under_test build' }
else {
    foreach ($outfit in 'dawn', 'mage') {
        $o = & "$work\under_test.exe" "$work\$outfit.padm" 90 | Out-String
        "under_test $outfit :"; ($o -split "`n" | Select-Object -Last 3) -join "`n"
        if ($o -notmatch 'ALL OK') { $fail += "under_test $outfit" }
    }
}

# 0.17.4: a shield split in two, the plugin's rule (src\Split.h) against the Python one, on 30 of his shields
py (Join-Path $root 'tools\shield_split.py') "--dump=$work\shields.bin" 2 | Out-Null
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\split_test\main.cpp`" /Fe:split_test.exe > split_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\split_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'split_test build' }
else {
    $o = & "$work\split_test.exe" "$work\shields.bin" | Out-String
    "split_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'split_test' }
}

# 0.22.0: the hair under a split helmet (src\HairFit.h), on his helmets and hairs
py (Join-Path $root 'tools\hair_test\export.py') "$work\hair.bin" $(if ($Quick) { 4 } else { 24 }) | Out-Null
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\hair_test\main.cpp`" /Fe:hair_test.exe > hair_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\hair_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'hair_test build' }
else {
    $o = & "$work\hair_test.exe" "$work\hair.bin" | Out-String
    "hair_test :"; ($o -split "`n" | Select-String -Pattern 'BAD|ALL OK') -join "`n"
    if ($o -notmatch 'ALL OK') { $fail += 'hair_test' }
}

}
if (Want 'body') {
# 0.23.0: the lent body stays under the armour (LocalCore.h Inside); the wear shader drawn out of the game (picture: $work\shader.ppm)
# 0.25.0: and the skin seen in the holes is not drawn out: men's armours, then women's (body30.py, femme30.py of work\lab)
foreach ($one in @(@('flesh_test', (Join-Path $root 'work\lab\body30.padm'), ''), @('flesh_test', (Join-Path $root 'work\lab\femme30.padm'), ''), @('gap_test', (Join-Path $root 'work\lab\body30.padm'), '40 1'), @('gap_test', (Join-Path $root 'work\lab\femme30.padm'), '40 1'), @('inside_test', (Join-Path $root 'work\lab\body30.padm'), ''), @('shader_view', (Join-Path $root 'shaders\PAD'), "$work\shader.ppm"))) {
    $test = $one[0]
    cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 `"$root\tools\$test\main.cpp`" /Fe:$test.exe > $test.log 2>&1"
    if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\$test.log" -Pattern 'warning|error' -Quiet)) { $fail += "$test build"; continue }
    $more = @($one[2] -split ' ')  # 0.30.8: gap_test: the body is there wherever one sees in (blows, half the breastplate gone)
    $o = & "$work\$test.exe" $one[1] @more | Out-String
    "$test :"; ($o -split "`n" | Select-Object -Last 2) -join "`n"
    if ($o -notmatch 'ALL OK') { $fail += $test }
}

}
if (Want 'text') {
# 0.31.0: which line people say (src\ReactCore.h), on the real list; and the .esp holds that very list
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\react_test\main.cpp`" /Fe:react_test.exe > react_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\react_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'react_test build' }
else {
    $o = & "$work\react_test.exe" "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Lines.tsv" | Out-String
    "react_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'react_test' }
}
# 0.35.0: the field repair kit (src\KitCore.h): the gestures, the moments of the blows, the clips and the .esp agree
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\kit_test\main.cpp`" /Fe:kit_test.exe > kit_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\kit_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'kit_test build' }
else {
    $o = & "$work\kit_test.exe" "$root" | Out-String
    "kit_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'kit_test' }
}
# 0.36.1: the lent body's own physics, plate by plate (src\BounceCore.h), on 60 of his torso armours (tools\bounce_test\export.py)
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\bounce_test\main.cpp`" /Fe:bounce_test.exe > bounce_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\bounce_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'bounce_test build' }
else {
    $o = & "$work\bounce_test.exe" "$root\work\lab\bounce.bin" | Out-String
    "bounce_test :"; $o
    if ($o -notmatch 'ALL OK' -or $o -match 'no armour') { $fail += 'bounce_test' }
}
py -X utf8 (Join-Path $root 'tools\make_powder_esp.py') "$work\check.esp" | Out-Null
if ((Get-FileHash "$work\check.esp").Hash -ne (Get-FileHash "$root\data\ProceduralArmorDestruction.esp").Hash) { $fail += 'the .esp is older than the list of lines (make_powder_esp.py)' }

# 0.17.2: every setting and message has its French line
$o = py (Join-Path $root 'tools\fr_check.py') | Out-String
"fr_check :"; ($o -split "`n" | Select-Object -Last 2) -join "`n"
if ($o -notmatch 'TOUT EST TRADUIT') { $fail += 'fr_check' }

# 0.17.0: where a blow with no place and a spell land (src\Spots.h), on the game's naked bodies
foreach ($sex in 'male', 'female') {
    $o = py (Join-Path $root 'tools\spots_check.py') $sex | Out-String
    "spots_check $sex :"; ($o -split "`n" | Select-Object -Last 2) -join "`n"
    if ($o -notmatch 'ALL OK') { $fail += "spots_check $sex" }
}

# 0.16.3: a bow's string, the plugin's rule (src\Bow.h) against the Python one, on his bows
py (Join-Path $root 'tools\bow_check.py') (Join-Path $root 'work\arcs\arcs.tsv') "--dump=$work\bows.bin" | Out-Null
cmd /c "call `"$vc`" >nul 2>&1 && cd /d `"$work`" && cl /nologo /std:c++latest /EHsc /O2 /W4 `"$root\tools\bow_test\main.cpp`" /Fe:bow_test.exe > bow_test.log 2>&1"
if ($LASTEXITCODE -ne 0 -or (Select-String -Path "$work\bow_test.log" -Pattern 'warning|error' -Quiet)) { $fail += 'bow_test build' }
else {
    $o = & "$work\bow_test.exe" "$work\bows.bin" | Out-String
    "bow_test :"; $o
    if ($o -notmatch 'ALL OK') { $fail += 'bow_test' }
}

}
if (Want 'build') {
$sample = Join-Path $work 'sample.jsonl'
if (-not (Test-Path $sample)) {
    $i = 0
    $every = $(if ($Quick) { 160 } else { 16 })
    Get-Content (Join-Path $root 'work\survey\survey.jsonl') -Encoding UTF8 | ForEach-Object { if (($i++ % $every) -eq 0) { $_ } } |
        Set-Content $sample -Encoding UTF8
}
# 0.9.5: with the naked body of his game, as the plugin has it (body armours, light pieces)
$body = 'C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition\Data\meshes\actors\character\character assets\malebody_1.nif'
py (Join-Path $root 'tools\rule_export.py') $sample $work "--body=$body" | Out-Null
& (Join-Path $root 'work\rule_check\rule_check.exe') "$work\meshes.bin" "$work\cpp.tsv" "$work\timing.tsv" "--body=$work\body.bin"
$c = py (Join-Path $root 'tools\rule_compare.py') $work 2>&1 | Out-String
($c -split "`n" | Select-Object -First 6) -join "`n"
if ($c -notmatch 'identical \(same triangles, same verdict\): \d+ \(100\.00 %\)') { $fail += 'C++ / Python rule' }

}
if ($fail.Count -eq 0) { if ($Quick) { "`nVERDICT: OK (quick$(if ($Part) { ", part $Part" }): run it whole before a big zip)" } else { "`nVERDICT: OK - ready to pack" } ; exit 0 }
"`nVERDICT: NOT OK - " + ($fail -join ', ')
exit 1
