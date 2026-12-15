# Procedural Armor Destruction - builds the test zip in plugin\dist (install it with Vortex)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$ver = '0.27.5'
$stage = Join-Path $root "dist\stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force "$stage\SKSE\Plugins", "$stage\Shaders\PAD", "$stage\ProceduralArmorDestruction\Source" | Out-Null
Copy-Item "$root\build\windows\x64\release\ProceduralArmorDestruction.dll" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_FRENCH.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Materials.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Spells.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\shaders\PAD\Wear.hlsli" "$stage\Shaders\PAD\"
# 0.25.0: in a folder of its own: the same names in Procedural Combat Scars made Vortex see conflicts
# MIT (his decision, 10/12): our licence, the notices of what it is built with, and the sources
Copy-Item -Recurse "$root\src", "$root\shaders", "$root\tools" "$stage\ProceduralArmorDestruction\Source\"
Copy-Item "$root\xmake.lua", "$root\build.cmd" "$stage\ProceduralArmorDestruction\Source\"
# the menu's API header, and Core Impact Framework's (optional source of blows, GPL-3 like the mod)
New-Item -ItemType Directory -Force "$stage\ProceduralArmorDestruction\Source\extern" | Out-Null
Copy-Item -Recurse "$root\..\extern\SKSEMenuFramework" "$stage\ProceduralArmorDestruction\Source\extern\SKSEMenuFramework"
Copy-Item -Recurse "$root\..\extern\CoreImpactFramework" "$stage\ProceduralArmorDestruction\Source\extern\CoreImpactFramework"
Copy-Item "$root\LICENSE.txt", "$root\THIRD_PARTY.txt" "$stage\ProceduralArmorDestruction\"
Copy-Item "$root\LISEZMOI_TEST.md" "$stage\ProceduralArmorDestruction\"
$zip = Join-Path $root "dist\ProceduralArmorDestruction_$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Remove-Item -Recurse -Force $stage
Get-Item $zip | Select-Object FullName, Length

