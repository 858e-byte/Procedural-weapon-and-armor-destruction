// Procedural Armor Destruction - how much of a spell an enchanted piece lets through to itself (0.15.2). No game code: the plugin
// and tools\damage_lab\element.cpp compile this file
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace PAD::Ward
{
	struct Rules
	{
		float floor = 0.5f;      // share of its resistance a piece keeps for itself just before it is destroyed
		float cap = 0.85f;       // never more than this is stopped
		float personal = 0.25f;  // share of the wearer's other resistance that counts for the piece
	};

	// a_piece: the resistance the piece's own enchantment gives, in percent; a_wearer: all of the wearer's, the piece's included;
	// a_wear: the piece's, 0..100. Returns what is left of the spell: 1 = all of it, more with a weakness
	inline float Left(float a_piece, float a_wearer, float a_wear, const Rules& a_r)
	{
		if (!std::isfinite(a_piece) || !std::isfinite(a_wearer) || !std::isfinite(a_wear))
			return 1.0f;
		const float own = std::clamp(a_piece, -100.0f, 100.0f) / 100.0f, others = std::clamp(a_wearer - a_piece, -100.0f, 100.0f) / 100.0f;
		const float worn = std::clamp(a_wear, 0.0f, 100.0f) / 100.0f;
		// a weakness does not wear off
		const float kept = own > 0.0f ? own * (1.0f - (1.0f - std::clamp(a_r.floor, 0.0f, 1.0f)) * worn) : own;
		return 1.0f - (std::min)(std::clamp(a_r.cap, 0.0f, 1.0f), kept + others * std::clamp(a_r.personal, 0.0f, 1.0f));
	}
}
