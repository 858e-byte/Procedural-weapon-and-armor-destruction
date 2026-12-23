// Procedural Armor Destruction - mending by hand at the armour table and the grindstone (0.27.0, ):
// Improve on a worn-down piece mends it instead (the mod's material); once whole, Improve improves it as the game does
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Smith
{
	void Install();  // kDataLoaded
	bool Installed();  // VR edition: the improve menu goes through the mod
	void Refresh();  // 0.27.2: main thread, when a bench opens and after each mending: what can be mended
	void OnBench(int a_try = 0);  // 0.27.4: main thread, when a bench opens: mends at once what the improve menu does not show; then Refresh
}
