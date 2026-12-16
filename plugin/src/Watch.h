// Procedural Armor Destruction - what the log needs to read a test without asking (0.26.0, idea 22): the settings changed in the
// menu, and the frames per second in a fight
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Watch
{
	// every frame, main thread (the player's update)
	void Tick();
	// 0.27.9 (idea 4 of the 0.27.8): a fight where the last whole second had fewer than 45 frames (until one has 52): the
	// enemies get less detail and wait their turn
	bool Strained();
}
