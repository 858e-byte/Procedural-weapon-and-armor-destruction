# Procedural Armor Destruction - builds the test zip in plugin\dist (install it with Vortex)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$ver = '0.36.2'
$stage = Join-Path $root "dist\stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
$docs = "$stage\Docs\Procedural Weapon and Armor Destruction"
New-Item -ItemType Directory -Force "$stage\SKSE\Plugins", "$stage\Shaders\PAD", $docs | Out-Null
Copy-Item "$root\build\windows\x64\release\ProceduralArmorDestruction.dll" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_FRENCH.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Materials.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Spells.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Lines.tsv" "$stage\SKSE\Plugins\"  # 0.31.0: what people say
Copy-Item "$root\shaders\PAD\Wear.hlsli" "$stage\Shaders\PAD\"
Copy-Item "$root\data\ProceduralArmorDestruction.esp" "$stage\"  # 0.30.0: the repair powder (ESL); 0.30.1: and the dialogue
# 0.35.0: the field repair kit: its models, pictures and animations (Open Animation Replacer)
Copy-Item -Recurse "$root\data\meshes", "$root\data\textures" "$stage\"
New-Item -ItemType Directory -Force "$stage\SEQ" | Out-Null
Copy-Item "$root\data\SEQ\ProceduralArmorDestruction.seq" "$stage\SEQ\"
# 0.29.3: only the mod (his decision, 16/12): the sources are on GitHub. The licence and the notices stay with the DLL
# (the GPL asks for them), in a folder of their own like the public zip's: same names in Procedural Combat Scars made Vortex see conflicts
Copy-Item "$root\LICENSE.txt", "$root\THIRD_PARTY.txt" $docs
$zip = Join-Path $root "dist\ProceduralArmorDestruction_$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Remove-Item -Recurse -Force $stage
Get-Item $zip | Select-Object FullName, Length

