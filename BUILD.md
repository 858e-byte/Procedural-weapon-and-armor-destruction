# Building the ENB edition

Needs Visual Studio's C++ build tools, xmake 3, CommonLibSSE-NG and the Windows SDK (fxc).

1. `plugin/tools/bake_shader.ps1` compiles `plugin/shaders/PAD/Merge.hlsl` into the nine `Merge_*.cso` (already here). Set the place of `fxc.exe` at its top.
2. `plugin/xmake.lua` gives where CommonLibSSE-NG is looked for; `plugin/build.cmd` shows the author's commands: set `TOOL` to your own folder.
3. In the game: the DLL, INIs and Lines.tsv go to `SKSE/Plugins`, the `.cso` to `Shaders/PADENB`, `plugin/data` holds the rest.

Licence: GPL-3.0-or-later (`plugin/LICENSE.txt`, `plugin/THIRD_PARTY.txt`).
