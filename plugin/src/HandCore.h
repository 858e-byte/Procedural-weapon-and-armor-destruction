// Procedural Armor Destruction, VR edition - blows struck on the small anvil with one's own hands: what needs no game (tools\hand_test)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>

namespace PAD::HandCore
{
	struct Point { float x = 0, y = 0, z = 0; };  // from the middle of the anvil's face, z up, in the game's units (70 to a metre)

	inline constexpr float kFast = 70.0f;       // a metre a second downwards: a blow, not a hand laid down
	inline constexpr float kTorn = 1500.0f;     // no hand is that quick: the tracking jumped, or the player was moved
	inline constexpr float kLow = -20.0f, kHigh = 90.0f;  // the hand, when it stops: at the anvil, up to what a held hammer or sword leaves
	inline constexpr float kBare = 45.0f, kArmed = 100.0f;  // how far aside: an empty hand; with a weapon drawn
	inline constexpr float kRest = 0.2f;        // seconds between two blows

	struct Blow
	{
		float speed = 0.0f, height = 0.0f, aside = 0.0f;
	};

	// one hand, followed from look to look. A blow: it comes down fast near the anvil, then stops or goes up. The next one needs it raised first.
	// It does not matter what the hand holds: the end of a hammer or of a sword is not asked for
	class Hand
	{
	public:
		std::optional<Blow> Look(const Point& a_at, float a_dt, float a_reach)
		{
			if (!known || a_dt <= 0.0f || a_dt > 0.25f)
				return Restart(a_at);
			const float vx = (a_at.x - last.x) / a_dt, vy = (a_at.y - last.y) / a_dt, vz = (a_at.z - last.z) / a_dt;
			if (!std::isfinite(vx + vy + vz) || std::sqrt(vx * vx + vy * vy + vz * vz) > kTorn)
				return Restart(a_at);
			last = a_at;
			rest = (std::max)(0.0f, rest - a_dt);
			const float aside = std::hypot(a_at.x, a_at.y), down = -vz;
			nearest = (std::min)(nearest, aside);
			fastest = (std::max)(fastest, down);
			if (vz > 20.0f)
				raised = true;
			if (down >= kFast) {
				peak = (std::max)(peak, down);
				return std::nullopt;
			}
			if (peak <= 0.0f || down > peak * 0.4f)
				return std::nullopt;
			const float was = peak;
			peak = 0.0f;
			if (!raised || rest > 0.0f || aside > a_reach || a_at.z < kLow || a_at.z > kHigh)
				return std::nullopt;
			raised = false;
			rest = kRest;
			return Blow{ was, a_at.z, aside };
		}

		float nearest = 1e9f, fastest = 0.0f;  // for the log, when no blow is felt

	private:
		std::optional<Blow> Restart(const Point& a_at)
		{
			known = std::isfinite(a_at.x + a_at.y + a_at.z);
			last = a_at;
			peak = 0.0f;
			return std::nullopt;
		}

		Point last;
		bool  known = false, raised = true;
		float peak = 0.0f, rest = 0.0f;
	};
}
