// Procedural Armor Destruction - the numbers of Zones.cpp, with no game code (0.30.6)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace PAD::ZonesCore
{
	// [Rules] of its INI: what it multiplies a hit by, by verdict
	struct Rules
	{
		float gap = 1.0f, covered = 1.0f, half = 1.0f;
	};

	// a blow in a hole that it took for armour: what the hit must be multiplied by to be as on bare skin
	// a_half: it said "half" and not "covered"; a_system: its armour system already took its part; a_before, a_after: the hit before and after it
	constexpr float GiveBack(const Rules& a_r, bool a_half, bool a_system, float a_before, float a_after)
	{
		const float was = a_half ? a_r.half : a_r.covered;
		float       m = was > 0.001f ? a_r.gap / was : 1.0f;  // 0: this hit is meant to do nothing
		if (a_system && a_after > 0.001f && a_before > a_after)
			m *= (std::min)(a_before / a_after, 20.0f);  // its cap: 95 % stopped
		return m >= 0.0f && m <= 100.0f ? m : 1.0f;
	}

	static_assert(GiveBack({}, false, false, 0.0f, 10.0f) == 1.0f);                        // it changes nothing: neither do we
	static_assert(GiveBack({ 1.5f, 0.75f, 1.0f }, false, false, 0.0f, 10.0f) == 2.0f);     // x0.75 becomes x1.5
	static_assert(GiveBack({ 1.5f, 0.75f, 1.0f }, true, false, 0.0f, 10.0f) == 1.5f);
	static_assert(GiveBack({}, false, true, 100.0f, 20.0f) == 5.0f);                       // steel plate stopped 80 %
	static_assert(GiveBack({}, false, true, 20.0f, 20.0f) == 1.0f);
	static_assert(GiveBack({}, false, true, 0.0f, 20.0f) == 1.0f);                         // not seen before
	static_assert(GiveBack({}, false, true, 1000.0f, 1.0f) == 20.0f);
	static_assert(GiveBack({ 1.5f, 0.0f, 1.0f }, false, false, 0.0f, 10.0f) == 1.0f);
}
