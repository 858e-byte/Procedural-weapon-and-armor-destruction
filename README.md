# Procedural Weapon and Armor Destruction VR 0.3.1 - sources

Skyrim VR edition of Procedural Weapon and Armor Destruction (GPL-3.0-or-later: plugin/LICENSE.txt; others' work: plugin/THIRD_PARTY.txt).
A beta: built and tested outside the game only.

To build: Visual Studio build tools, xmake, and CommonLibSSE-NG 7.5.4 (commit c542446) in `<toolchain>/src/commonlibsse-ng`. Set
PAD_TOOLCHAIN to that toolchain folder, edit TOOL in plugin/build.cmd, then run it. tools/address_test/ids.py checks the addresses
against the VR Address Library (give it the csv).
