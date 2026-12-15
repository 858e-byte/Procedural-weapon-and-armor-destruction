// Procedural Armor Destruction - reading the co-save record 'PADS' (versions 1 to 7), with no game code: the plugin
// (Wear.cpp Load) and the desk test tools\save_test compile the same reader.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Layout, per entry: the fixed fields (SavedV1 / SavedV2 / SavedV3, written raw), then from v3 the dents and from v4
// the tears and the chips: each list = count (u32), then per mark: name length (u16), name bytes, 8 floats.
// 0.7.8: an entry whose actor or piece is gone (a plugin was removed) still has its lists read (before, they were not,
// and every entry after it was read from the wrong place); values are kept within their bounds.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace PAD::SaveFormat
{
	inline constexpr int kZones = 8;

	struct SavedV1
	{
		std::uint32_t actor, armor;
		float         wear, material, seed;
		float         zoneDamage[2];
		std::uint32_t broken;
	};
	struct SavedV2
	{
		std::uint32_t actor, armor;
		float         wear, material, seed;
		float         zoneDamage[2];
		std::uint32_t broken;
		float         damage;
		std::uint32_t destroyed;
	};
	struct SavedV3  // also v4, v5
	{
		std::uint32_t actor, armor;
		float         wear, material, seed;
		float         zoneDamage[kZones];
		std::uint32_t broken, solid;
		float         damage;
		std::uint32_t destroyed;
	};
	static_assert(sizeof(SavedV1) == 32 && sizeof(SavedV2) == 40 && sizeof(SavedV3) == 68);

	struct Mark
	{
		std::string bone;
		float       f[8]{};  // local xyz, direction xyz, strength, radius
	};

	struct Entry
	{
		SavedV3           fields{};
		bool              resolved = false;  // both forms found in this game
		float             rust = 0.0f;       // v6 (0.18.0), after the lists
		std::uint32_t     copyBase = 0, copyNumber = 0;  // v7 (0.20.0): the copy's number in the game (CopyBook.h); 0: none
		std::vector<Mark> lists[4];          // dents, tears, chips; v5: every blow (strength = energy, radius = weapon kind + 1)
	};

	struct Result
	{
		std::vector<Entry> entries;
		int                lost = 0;        // actor or piece gone
		int                clamped = 0;     // values brought back within bounds
		bool               truncated = false;
		const char*        reason = "";
	};

	inline float Finite(float a_v, float a_lo, float a_hi, int& io_clamped)
	{
		if (!std::isfinite(a_v)) {
			++io_clamped;
			return a_lo;
		}
		if (a_v < a_lo || a_v > a_hi) {
			++io_clamped;
			return std::clamp(a_v, a_lo, a_hi);
		}
		return a_v;
	}

	// a_r: Read(void* data, std::uint32_t length) -> bytes read; Resolve(std::uint32_t saved, std::uint32_t& out) -> bool
	template <class R>
	Result ReadRecord(R& a_r, std::uint32_t a_version)
	{
		Result res;
		if (a_version < 1 || a_version > 7) {
			res.reason = "unknown version";
			return res;
		}
		auto get = [&](auto& v) { return a_r.Read(&v, sizeof(v)) == sizeof(v); };
		std::uint32_t n = 0;
		if (!get(n)) {
			res.truncated = true;
			res.reason = "no count";
			return res;
		}
		if (n > 100000) {
			res.truncated = true;
			res.reason = "absurd count";
			return res;
		}
		for (std::uint32_t k = 0; k < n; ++k) {
			Entry e;
			auto& f = e.fields;
			if (a_version == 1) {
				SavedV1 o{};
				if (!get(o)) {
					res.truncated = true;
					res.reason = "entry cut short";
					break;
				}
				f = { o.actor, o.armor, o.wear, o.material, o.seed, { o.zoneDamage[0], o.zoneDamage[1] }, o.broken, 0u, 0.0f, 0u };
			} else if (a_version == 2) {
				SavedV2 o{};
				if (!get(o)) {
					res.truncated = true;
					res.reason = "entry cut short";
					break;
				}
				f = { o.actor, o.armor, o.wear, o.material, o.seed, { o.zoneDamage[0], o.zoneDamage[1] }, o.broken, 0u, o.damage, o.destroyed };
			} else if (!get(f)) {
				res.truncated = true;
				res.reason = "entry cut short";
				break;
			}
			// the lists come with the entry, resolved or not: always read them (0.7.8)
			bool bad = false;
			const int nLists = a_version >= 5 ? 4 : a_version == 4 ? 3 : a_version == 3 ? 1 : 0;
			for (int l = 0; l < nLists && !bad; ++l) {
				std::uint32_t nd = 0;
				if (!get(nd) || nd > 1024) {
					bad = true;
					break;
				}
				for (std::uint32_t m = 0; m < nd; ++m) {
					std::uint16_t len = 0;
					Mark          mk;
					if (!get(len) || len > 255) {
						bad = true;
						break;
					}
					mk.bone.resize(len);
					if (len && a_r.Read(mk.bone.data(), len) != len) {
						bad = true;
						break;
					}
					if (!get(mk.f)) {
						bad = true;
						break;
					}
					bool finite = true;
					for (float x : mk.f)
						finite = finite && std::isfinite(x);
					if (!finite) {
						++res.clamped;
						continue;  // a mark that cannot be placed is dropped
					}
					mk.f[6] = Finite(mk.f[6], 0.0f, l == 3 ? 100.0f : 4.0f, res.clamped);   // strength
					mk.f[7] = Finite(mk.f[7], 0.1f, 50.0f, res.clamped);  // radius
					e.lists[l].push_back(std::move(mk));
				}
			}
			if (bad) {
				res.truncated = true;
				res.reason = "mark list cut short";
				break;
			}
			if (a_version >= 6 && !get(e.rust)) {
				res.truncated = true;
				res.reason = "entry cut short";
				break;
			}
			e.rust = Finite(e.rust, 0.0f, 1.0f, res.clamped);
			if (a_version >= 7 && (!get(e.copyBase) || !get(e.copyNumber))) {
				res.truncated = true;
				res.reason = "entry cut short";
				break;
			}
			if (std::uint32_t base = 0; e.copyNumber == 0 || e.copyNumber > 0xFFFF || !a_r.Resolve(e.copyBase, base))
				e.copyBase = e.copyNumber = 0;
			else
				e.copyBase = base;
			// bounds
			f.wear = Finite(f.wear, 0.0f, 1.0f, res.clamped);
			f.material = Finite(f.material, 0.0f, 2.0f, res.clamped);
			f.seed = Finite(f.seed, 0.0f, 1e6f, res.clamped);
			f.damage = Finite(f.damage, 0.0f, 100.0f, res.clamped);
			for (auto& z : f.zoneDamage)
				z = Finite(z, 0.0f, 100.0f, res.clamped);
			if ((f.broken & ~0x3FFu) || (f.solid & ~0xFFu)) {  // 0.17.0: bits 8 and 9 of broken = a split helmet's half
				++res.clamped;
				f.broken &= 0x3FFu;
				f.solid &= 0xFFu;
			}
			f.destroyed = f.destroyed == 2u ? 2u : f.destroyed ? 1u : 0u;  // 0.17.0: 2 = in ruins (still worn)
			std::uint32_t actor = 0, armor = 0;
			e.resolved = a_r.Resolve(f.actor, actor) && a_r.Resolve(f.armor, armor);
			if (!e.resolved) {
				++res.lost;
				continue;
			}
			f.actor = actor;
			f.armor = armor;
			res.entries.push_back(std::move(e));
		}
		return res;
	}
}
