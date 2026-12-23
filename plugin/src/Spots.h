// Procedural Armor Destruction - where a blow or a spell lands when the game does not say (plan 2, points 1 and 2; 0.17.0).
// No game code: the plugin (main.cpp HitSink, Wear.cpp OnElement) and tools\spots_test compile this file.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Before, such a blow fell on the trunk, the shoulders, the upper arms or the thighs, and a spell on the trunk only: forearms,
// lower legs, hands, feet and the head never took anything. Here a part of the body is drawn by its surface (measured on the
// game's naked bodies, hands, feet and head: plugin\work\etude2\surfaces.py, 11/12), then a place along it, then the place is
// pushed out of the limb toward the attacker by the limb's thickness: it is on (or just outside) the skin, where the armour is.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace PAD::Spots
{
	struct V
	{
		double x = 0, y = 0, z = 0;
		V      operator+(const V& o) const { return { x + o.x, y + o.y, z + o.z }; }
		V      operator-(const V& o) const { return { x - o.x, y - o.y, z - o.z }; }
		V      operator*(double s) const { return { x * s, y * s, z * s }; }
		double Dot(const V& o) const { return x * o.x + y * o.y + z * o.z; }
		double Len() const { return std::sqrt(Dot(*this)); }
	};

	// a part of the body: from bone a to bone b (b empty: a, stretched along a_extend times its parent's way), its thickness
	struct Part
	{
		const char* name;
		float       weight;      // share of the body's surface, %
		const char* a[2];        // left, right (the trunk and head: the same)
		const char* b[2];
		const char* before[2];   // for a part with no bone after it (hand, head): the bone before, to know its way
		float       extend;      // how far past a, in times the length before -> a
		float       radius;      // from the bone to the skin, units (front and back)
		float       wide;        // ... to the left and right (the trunk is wider than deep)
		float       ahead;       // the part's middle is this far ahead of its bones (the spine is near the back)
		float       start;       // places from this far along the part (limbs: never right at the joint, where the next part's
		                         // flesh covers the bone; the trunk goes down to the hips)
	};

	// surfaces (naked body 7 300 u2 + hands ~750 + feet ~850 + head ~860): trunk 2 900, thighs 2 100, calves 1 150, upper
	// arms 870, head 860, feet 700, forearms 600, hands 600
	inline constexpr Part kParts[]{
		{ "trunk", 30.0f, { "NPC Pelvis [Pelv]", "NPC Pelvis [Pelv]" }, { "NPC Neck [Neck]", "NPC Neck [Neck]" }, { nullptr, nullptr }, 0.0f, 10.0f, 12.0f, 4.0f, -0.08f },
		{ "thigh", 21.0f, { "NPC L Thigh [LThg]", "NPC R Thigh [RThg]" }, { "NPC L Calf [LClf]", "NPC R Calf [RClf]" }, { nullptr, nullptr }, 0.0f, 7.2f, 7.2f, 0.0f, 0.12f },
		{ "calf", 12.0f, { "NPC L Calf [LClf]", "NPC R Calf [RClf]" }, { "NPC L Foot [Lft ]", "NPC R Foot [Rft ]" }, { nullptr, nullptr }, 0.0f, 4.3f, 4.3f, 0.0f, 0.12f },
		{ "upper arm", 9.0f, { "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]" }, { "NPC L Forearm [LLar]", "NPC R Forearm [RLar]" }, { nullptr, nullptr }, 0.0f, 5.2f, 5.2f, 0.0f, 0.12f },
		{ "head", 9.0f, { "NPC Head [Head]", "NPC Head [Head]" }, { nullptr, nullptr }, { "NPC Neck [Neck]", "NPC Neck [Neck]" }, 1.0f, 6.5f, 6.5f, 1.5f, 0.0f },
		{ "foot", 7.0f, { "NPC L Foot [Lft ]", "NPC R Foot [Rft ]" }, { "NPC L Toe0 [LToe]", "NPC R Toe0 [RToe]" }, { nullptr, nullptr }, 0.0f, 3.0f, 3.0f, 0.0f, 0.12f },
		{ "forearm", 6.0f, { "NPC L Forearm [LLar]", "NPC R Forearm [RLar]" }, { "NPC L Hand [LHnd]", "NPC R Hand [RHnd]" }, { nullptr, nullptr }, 0.0f, 3.0f, 3.0f, 0.0f, 0.12f },
		{ "hand", 6.0f, { "NPC L Hand [LHnd]", "NPC R Hand [RHnd]" }, { nullptr, nullptr }, { "NPC L Forearm [LLar]", "NPC R Forearm [RLar]" }, 0.45f, 2.6f, 2.6f, 0.0f, 0.0f },
	};
	inline constexpr int kCount = static_cast<int>(sizeof(kParts) / sizeof(kParts[0]));

	// the next of a small random sequence (the same in the tools)
	inline std::uint32_t Next(std::uint32_t& io_state)
	{
		io_state = io_state * 1664525u + 1013904223u;
		return io_state >> 8;  // 24 bits
	}
	inline double Unit(std::uint32_t& io_state) { return static_cast<double>(Next(io_state)) / 16777216.0; }

	// a part drawn by its surface; a_noHead: not the head (a sword's blow aimed by the game at the body)
	inline int PickPart(std::uint32_t& io_state, bool a_noHead = false)
	{
		double total = 0;
		for (int k = 0; k < kCount; ++k)
			total += a_noHead && std::string_view(kParts[k].name) == "head" ? 0.0 : kParts[k].weight;
		double r = Unit(io_state) * total;
		for (int k = 0; k < kCount; ++k) {
			const double w = a_noHead && std::string_view(kParts[k].name) == "head" ? 0.0 : kParts[k].weight;
			if (r < w)
				return k;
			r -= w;
		}
		return 0;
	}

	// the place on part k between its bones' places a_from and a_to (a_to: already stretched for hand and head), seen from
	// a_toward (unit, from the body to the attacker or caster). a_ahead: the wearer's forward (unit, level). t in [0, 1] along
	// the part, a_spread in [-1, 1] around it (up to 60 degrees either way of the side facing the attacker). The place is 3
	// units out of the skin. The engine looks for the blow's surface from 14 units before the place to 12 after it
	// (LocalCore.h Land): a place from 9 units in the skin to 12 out still meets the armour first.
	inline V Place(int k, const V& a_from, const V& a_to, const V& a_toward, const V& a_ahead, double t, double a_spread)
	{
		const Part&  p = kParts[k];
		const V      axis = a_to - a_from;
		const double len = axis.Len();
		const V      u = len > 1e-6 ? axis * (1.0 / len) : V{ 0, 0, 1 };
		auto square = [&](const V& a_v) {  // a_v square to the limb, unit (0 if along it)
			const V      s = a_v - u * a_v.Dot(u);
			const double l = s.Len();
			return l > 1e-3 ? s * (1.0 / l) : V{};
		};
		V out = square(a_toward);
		if (out.Len() < 0.5)
			out = std::fabs(u.z) < 0.9 ? square(V{ -u.y, u.x, 0 }) : V{ 1, 0, 0 };
		const V      side{ u.y * out.z - u.z * out.y, u.z * out.x - u.x * out.z, u.x * out.y - u.y * out.x };
		const double turn = a_spread * 1.05;
		const V      radial = out * std::cos(turn) + side * std::sin(turn);
		// an oval: radius ahead and behind, wide to the sides
		const V      fwd = square(a_ahead);
		const double c = fwd.Len() > 0.5 ? radial.Dot(fwd) : 1.0;
		const double r = std::sqrt(c * c * p.radius * p.radius + (1.0 - c * c) * p.wide * p.wide);
		const V      centre = a_from + axis * (p.start + (0.92 - p.start) * t) + fwd * p.ahead;
		return centre + radial * (r + 3.0);
	}
}
