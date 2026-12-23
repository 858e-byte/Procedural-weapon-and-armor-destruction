// Procedural Armor Destruction - weapons hung on bones: claws, flails, whips (0.30.4, the study of all the author's weapons: 99 of them wore down with nothing to
// be seen, Rigid.cpp taking only models without bones). No game code: run on Local's thread by the plugin (Cut.cpp ShowBoned), and by tools\boned_test
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Claws (one bone) are straight at rest: what Weapon::Make does to a blade is right for them. A flail or a whip is a chain of bones, lying anyhow at rest (a
// whip is coiled): a flail is chipped on its head, at the end of its chain, and either breaks between two links: all that hangs past it falls.
#pragma once

#include "WeaponCore.h"

namespace PAD::Boned
{
	using Rule::D3;

	enum Kind : int
	{
		kStraight = 0,
		kFlail,
		kWhip
	};
	struct Ask
	{
		int                                    kind = kStraight;
		std::vector<std::vector<std::uint8_t>> rank;      // per part, per bone: how many of the weapon's bones are above it
		int                                    most = 0;  // the highest: the flail's head, the whip's end
		D3                                     neck;      // at rest, the bone the head hangs from
	};
	struct Out
	{
		bool                                      touched = false;
		Damage::Mesh                              mesh;       // part: the triangle of the source each comes from
		std::vector<std::array<std::uint32_t, 3>> falls;      // indices into mesh.raw
		std::vector<std::uint32_t>                fallsPart;  // as mesh.part
	};
	struct Result
	{
		std::vector<Out> parts;
		D3               at;
		bool             snapped = false;
		int              nicks = 0, cut = 0;  // cut: the first rank that falls
	};

	// the rank of the bone that holds each vertex most
	inline std::vector<std::uint8_t> RankOf(const Damage::Mesh& m, const std::vector<std::uint8_t>& a_bones)
	{
		std::vector<std::uint8_t> out(m.Count(), 0);
		if (!m.Has(6))
			return out;
		for (std::size_t v = 0; v < out.size(); ++v) {
			const auto* at = &m.raw[v * m.stride + m.At(6)];
			float       most = 0.0f;
			for (int k = 0; k < 4; ++k) {
				std::uint16_t h;
				std::memcpy(&h, at + 2 * k, 2);
				if (const float w = Rule::HalfToFloat(h); w > most && at[8 + k] < a_bones.size())
					most = w, out[v] = a_bones[at[8 + k]];
			}
		}
		return out;
	}

	// a_m: the parts at rest, each with mesh.part = its triangles' own numbers; a_nickable: 0 for the blood laid over a blade
	inline Result Make(const std::vector<const Damage::Mesh*>& a_m, const std::vector<std::uint8_t>& a_nickable, const Weapon::Ask& a_wear, const Ask& a)
	{
		Result r;
		r.parts.resize(a_m.size());
		if (a.kind == kStraight) {
			auto made = Weapon::Make(a_m, a_nickable, a_wear);
			r.snapped = made.snapped, r.nicks = made.nicks, r.at = made.at;
			for (std::size_t i = 0; i < made.parts.size(); ++i) {
				auto& o = r.parts[i];
				o.touched = made.parts[i].touched;
				o.mesh = std::move(made.parts[i].mesh);
				o.falls = std::move(made.parts[i].falls);
				o.fallsPart.assign(o.falls.size(), 0);
			}
			return r;
		}
		std::vector<std::vector<std::uint8_t>> rank;
		for (std::size_t i = 0; i < a_m.size(); ++i) {
			rank.push_back(RankOf(*a_m[i], i < a.rank.size() ? a.rank[i] : std::vector<std::uint8_t>{}));
			r.parts[i].mesh = *a_m[i];
			r.parts[i].mesh.material.assign(a_m[i]->tris.size(), Material::kMetal);
		}
		// 1. the flail's head, chipped as a mace's: a mesh of its own for the time of the work
		if (a.kind == kFlail && a_wear.wear >= 4.0f) {
			std::vector<Damage::Mesh>        heads(a_m.size());
			std::vector<const Damage::Mesh*> p;
			for (std::size_t i = 0; i < a_m.size(); ++i) {
				auto& h = heads[i];
				h.stride = a_m[i]->stride, h.desc = a_m[i]->desc;
				std::unordered_map<std::uint32_t, std::uint32_t> at;
				for (std::size_t t = 0; t < a_m[i]->tris.size(); ++t) {
					auto x = a_m[i]->tris[t];
					if (std::ranges::any_of(x, [&](auto v) { return rank[i][v] < a.most; }))
						continue;
					for (auto& v : x) {
						auto [it, fresh] = at.try_emplace(v, static_cast<std::uint32_t>(at.size()));
						if (fresh)
							h.raw.insert(h.raw.end(), a_m[i]->raw.begin() + static_cast<std::ptrdiff_t>(std::size_t{ v } * h.stride), a_m[i]->raw.begin() + static_cast<std::ptrdiff_t>((std::size_t{ v } + 1) * h.stride));
						v = it->second;
					}
					h.tris.push_back(x);
					h.part.push_back(static_cast<std::uint32_t>(t));
				}
				p.push_back(&h);
			}
			auto ask = a_wear;
			ask.broken = false, ask.kind = Weapon::kBlunt, ask.grip = a.neck;
			D3 far_;  // a short head: taken from a little further back, so that it has a length to be measured along
			for (auto* h : p)
				for (auto& v : Damage::Positions(*h))
					if (const D3 d = v - a.neck; d.Len() > far_.Len())
						far_ = d;
			if (const double l = far_.Len(); l > 0.5 && l < 12.0)
				ask.grip = a.neck - far_ * ((12.0 - l) / l);
			auto made = Weapon::Make(p, a_nickable, ask);
			r.nicks = made.nicks;
			for (std::size_t i = 0; i < made.parts.size(); ++i) {
				auto& n = made.parts[i];
				auto& o = r.parts[i];
				if (!n.touched || o.mesh.Count() + n.mesh.Count() > 65000)
					continue;
				const auto  base = static_cast<std::uint32_t>(o.mesh.Count());
				std::size_t k = 0;
				for (std::size_t t = 0; t < o.mesh.tris.size(); ++t) {
					if (std::ranges::none_of(o.mesh.tris[t], [&](auto v) { return rank[i][v] < a.most; }))
						continue;
					o.mesh.tris[k] = o.mesh.tris[t], o.mesh.part[k] = o.mesh.part[t];
					++k;
				}
				o.mesh.tris.resize(k), o.mesh.part.resize(k);
				o.mesh.raw.insert(o.mesh.raw.end(), n.mesh.raw.begin(), n.mesh.raw.end());
				for (std::size_t t = 0; t < n.mesh.tris.size(); ++t) {
					const auto& x = n.mesh.tris[t];
					o.mesh.tris.push_back({ x[0] + base, x[1] + base, x[2] + base });
					o.mesh.part.push_back(n.mesh.part[t]);
				}
				o.mesh.material.assign(o.mesh.tris.size(), Material::kMetal);
				o.touched = true;
			}
		}
		// 2. it breaks between two links: the handle always stays
		if (a_wear.broken && a.most >= 1) {
			const std::uint32_t h = Damage::Detail::Mix32(a_wear.seed ^ 0xC4A1Bu);
			r.cut = a.kind == kWhip ? (std::max)(1, static_cast<int>(std::lround(a.most * (0.30 + 0.35 * ((h & 0xFF) / 255.0))))) : 1 + static_cast<int>(h % static_cast<std::uint32_t>(a.most));
			// some hang nearly all of themselves past the first bones (a nunchaku's first stick): what stays must be worth holding
			std::vector<double> area(static_cast<std::size_t>(a.most) + 1, 0.0);
			double              all = 0.0;
			for (std::size_t i = 0; i < a_m.size(); ++i) {
				const auto pos = Damage::Positions(*a_m[i]);
				for (auto& t : a_m[i]->tris) {
					const double s = (pos[t[1]] - pos[t[0]]).Cross(pos[t[2]] - pos[t[0]]).Len();
					area[(std::min)(static_cast<std::size_t>(a.most), static_cast<std::size_t>((std::max)({ rank[i][t[0]], rank[i][t[1]], rank[i][t[2]] })))] += s, all += s;
				}
			}
			const auto Stays = [&](int a_cut) { double s = 0; for (int k = 0; k < a_cut; ++k) s += area[static_cast<std::size_t>(k)]; return s; };
			while (r.cut < a.most && Stays(r.cut) < 0.12 * all)
				++r.cut;
			D3          mid;
			std::size_t n = 0;
			for (std::size_t i = 0; i < a_m.size(); ++i) {
				auto& o = r.parts[i];
				std::vector<std::uint8_t> off(a_m[i]->tris.size());
				for (std::size_t t = 0; t < off.size(); ++t)
					off[t] = std::ranges::any_of(a_m[i]->tris[t], [&](auto v) { return rank[i][v] >= r.cut; });
				const auto  pos = Damage::Positions(o.mesh);
				std::size_t k = 0;
				for (std::size_t t = 0; t < o.mesh.tris.size(); ++t) {
					if (o.mesh.part[t] < off.size() && off[o.mesh.part[t]]) {
						o.falls.push_back(o.mesh.tris[t]);
						o.fallsPart.push_back(o.mesh.part[t]);
						mid = mid + pos[o.mesh.tris[t][0]], ++n;
						continue;
					}
					o.mesh.tris[k] = o.mesh.tris[t], o.mesh.part[k] = o.mesh.part[t];
					++k;
				}
				o.mesh.tris.resize(k), o.mesh.part.resize(k), o.mesh.material.resize(k);
				o.touched = o.touched || !o.falls.empty();
				r.snapped = r.snapped || !o.falls.empty();
			}
			if (n)
				r.at = mid * (1.0 / static_cast<double>(n));
		}
		return r;
	}
}
