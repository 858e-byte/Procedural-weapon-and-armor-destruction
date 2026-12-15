// Procedural Armor Destruction - the wearer's body shape (RaceMenu / OBody sliders) for the body shown in a hole (0.21.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// RaceMenu shapes a worn piece with one .tri file only, the armour's: the piece of body we hang under it was never shaped (his test
// of the 0.20.1). Here its own .tri is read (BodySlide's format), and RaceMenu is asked how far each slider of the wearer is, through
// the interface it gives to other plugins (read in its public sources; nothing of it is copied but the order of its functions).
// The reader has no game code: tools\shape_test compiles it.
#pragma once

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace PAD::BodyShape
{
	struct Delta
	{
		std::uint16_t v = 0;
		std::int16_t  x = 0, y = 0, z = 0;
	};
	struct Slider
	{
		std::string        name;
		float              scale = 0.0f;
		std::vector<Delta> deltas;
	};
	using File = std::map<std::string, std::vector<Slider>>;  // per 3D shape of the model

	// BodySlide's .tri ("PIRT"): false when it is not one, or is cut short
	inline bool Parse(const std::vector<std::uint8_t>& a_raw, File& o_file)
	{
		std::size_t at = 0;
		bool        ok = true;
		auto        take = [&](void* a_to, std::size_t a_n) {
            if (!ok || a_raw.size() - at < a_n) {
                ok = false;
                return;
            }
            std::memcpy(a_to, a_raw.data() + at, a_n);
            at += a_n;
		};
		auto name = [&]() {
			std::uint8_t n = 0;
			take(&n, 1);
			std::string s(ok ? n : 0, '\0');
			if (ok)
				take(s.data(), s.size());
			return s;
		};
		char magic[4]{};
		take(magic, 4);
		if (!ok || std::memcmp(magic, "PIRT", 4) != 0)
			return false;
		std::uint16_t shapes = 0;
		take(&shapes, 2);
		for (int i = 0; i < shapes && ok; ++i) {
			auto&         sliders = o_file[name()];
			std::uint16_t n = 0;
			take(&n, 2);
			for (int k = 0; k < n && ok; ++k) {
				Slider s;
				s.name = name();
				std::uint16_t count = 0;
				take(&s.scale, 4);
				take(&count, 2);
				if (!ok || (a_raw.size() - at) / sizeof(Delta) < count)
					return false;
				s.deltas.resize(count);
				if (count)
					take(s.deltas.data(), count * sizeof(Delta));
				sliders.push_back(std::move(s));
			}
		}
		return ok;
	}

#ifndef PAD_STANDALONE_SHAPE
	void Connect();  // at kPostPostLoad: asks RaceMenu (skee64) for its interface
	bool Ready();
	// what a_actor's sliders add to each of the a_count vertices of a_shape (a_tri: the model's BODYTRI). Empty: nothing, or no RaceMenu.
	// o_print changes when the body does. Main thread
	std::uint64_t Print(RE::Actor* a_actor, const std::string& a_tri, const std::string& a_shape);  // 0.23.0: o_print alone, without the work
	std::vector<RE::NiPoint3> Offsets(RE::Actor* a_actor, const std::string& a_tri, const std::string& a_shape, std::size_t a_count, std::uint64_t& o_print);
#endif
}
