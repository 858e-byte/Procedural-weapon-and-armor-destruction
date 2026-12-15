// Procedural Armor Destruction - what the log needs to read a test without asking (0.26.0, idea 22): the settings changed in the
// menu, and the frames per second in a fight
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Watch
{
	// every frame, main thread (the player's update)
	void Tick();
}
