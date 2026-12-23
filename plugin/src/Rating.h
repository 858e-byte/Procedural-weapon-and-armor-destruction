// Procedural Armor Destruction - worn armour counts for less: the game's own armour rating goes down (0.15.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Rating
{
	void Install();
	// what is left of the protection of what each actor wears (1 = all of it); those not named have all of it. Main thread
	void Publish(std::unordered_map<RE::FormID, float> a_left);
	// true once the game was seen to follow: the extra damage on worn pieces, which it replaces, is then left out. Any thread
	bool Works();
	void Clear();
}
