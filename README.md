# Procedural Weapon and Armor Destruction - ENB Edition

This branch holds the **ENB edition** (0.3.0, made from 0.37.0 of the main edition). The main edition, for Community Shaders, is on
[`main`](https://github.com/858e-byte/Procedural-weapon-and-armor-destruction/tree/main).

Armour, shields and weapons dent, crack and break where the blows land, on any armour, without a patch. The main edition draws its
scratches, rust, blood and scorching through Community Shaders, which turns itself off under ENB. This edition draws them, with the
same code (`plugin/shaders/PAD/Wear.hlsli`), into **copies of the textures the gear already uses**; the game and ENB then draw the gear
as usual. Nothing is added to the game's or to ENB's shaders.

**Install this edition or the main one, never both.** If both are there, this one does nothing and says so.

**Status: beta, not released.** The marks, the holes and the falling pieces were seen in game under ENB 0.505 with an earlier build
(0.1.0). This version has only been checked out of the game.

## What differs from the main edition
- `plugin/src/MarkCore.h`, `plugin/src/Render.cpp`, `plugin/shaders/PAD/Merge.hlsl`: the marks drawn into the copies.
- `plugin/src/ShaderHook.cpp`: touches no shader any more.
- `[ENB]` in the INI and the menu: size of the copies, video memory.

## Requirements
SKSE, Address Library for SKSE Plugins. Recommended: Core Impact Framework, SKSE Menu Framework. Optional: Open Animation Replacer
(the gestures of the repair kit).

## Building
See [BUILD.md](BUILD.md).

## Licence
GPL-3.0-or-later (`plugin/LICENSE.txt`). Credits and notices: `plugin/THIRD_PARTY.txt`.

Author: nozarashi001
