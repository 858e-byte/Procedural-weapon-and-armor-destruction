# Procedural Armor Destruction - builds the test zip in plugin\dist (install it with Vortex)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$ver = '0.16.0'
$stage = Join-Path $root "dist\stage"
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force "$stage\SKSE\Plugins", "$stage\Shaders\PAD", "$stage\Source" | Out-Null
Copy-Item "$root\build\windows\x64\release\ProceduralArmorDestruction.dll" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_FRENCH.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Materials.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\data\SKSE\Plugins\ProceduralArmorDestruction_Spells.ini" "$stage\SKSE\Plugins\"
Copy-Item "$root\shaders\PAD\Wear.hlsli" "$stage\Shaders\PAD\"
# MIT (his decision, 10/12): our licence, the notices of what it is built with, and the sources
Copy-Item -Recurse "$root\src", "$root\shaders", "$root\tools" "$stage\Source\"
Copy-Item "$root\xmake.lua", "$root\build.cmd" "$stage\Source\"
# only the menu's API header: Core Impact Framework and Precision (GPL) are not used any more
New-Item -ItemType Directory -Force "$stage\Source\extern" | Out-Null
Copy-Item -Recurse "$root\..\extern\SKSEMenuFramework" "$stage\Source\extern\SKSEMenuFramework"
Copy-Item "$root\LICENSE.txt", "$root\THIRD_PARTY.txt" "$stage\"
Copy-Item "$root\LISEZMOI_TEST.md" "$stage\"
$zip = Join-Path $root "dist\ProceduralArmorDestruction_$ver.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Remove-Item -Recurse -Force $stage
Get-Item $zip | Select-Object FullName, Length

