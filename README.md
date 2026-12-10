# Procedural Weapon and Armor Destruction

An SKSE plugin for Skyrim Special Edition / Anniversary Edition: armour, shields and weapons that dent, crack and break
**where the blows land**, on any armour (base game or mods), without preparing the meshes and without Community Shaders.

- Each blow marks the place it hits, by its kind: a mace or hammer dents metal, a blade cuts a groove or slits cloth and
  leather, an arrow punches a hole. Past a few blows on the same place, a piece of the plate comes off and falls.
- Separate parts (pauldrons, tassets, arm and leg plates) come off whole when something stays under them.
- Shields break where they parry; weapons get nicked, a blade bends, then snaps.
- Fire, frost, shock, acid and stone spells leave their own marks; the armour rating goes down with the wear.
- Repair at the armour table or the forge with the armour's own material, in the field, or by a blacksmith.
- In-game menu with SKSE Menu Framework (status, test buttons, every setting, profiles).

**Status: in development, not released.** Built with CommonLibSSE-NG and xmake (`plugin\build.cmd`), packed by
`plugin\pack.ps1`.

## Requirements
SKSE, Address Library for SKSE Plugins. Optional: SKSE Menu Framework (in-game menu), Community Shaders (extra fine marks).

## Licence
GPL-3.0-or-later (`plugin\LICENSE.txt`), as required by CommonLibSSE-NG. Credits and the notices of what it is built with:
`plugin\THIRD_PARTY.txt`.

Author: nozarashi001
