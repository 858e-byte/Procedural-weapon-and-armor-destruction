// Procedural Armor Destruction - a weapon worn by the blows it gives: nicks on its edge, then it snaps (0.12.0). No game code:
// run on Local's thread by the plugin, and by tools\damage_lab\weapon.cpp on files
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// What it looks like comes from its wear, a number of its own (its seed) and its kind alone: nothing else to save. The same
// wear always gives the same nicks, and more wear only adds to them.
#pragma once

#include "Damage.h"

#include <map>
#include <optional>

namespace PAD::Weapon
{
	using Rule::D3;

	enum Kind : int
	{
		kEdged = 0,  // swords, daggers: nicks along the blade, the blade snaps
		kAxe,        // nicks on the axe's edge, the haft snaps
		kBlunt,      // maces, hammers: chips at the ends of the head (0.20.1), the haft snaps
		kShaft       // staves: no nick; the shaft snaps
	};
	// 0.29.2 (his wish: "not every weapon breaks the same way"): how its matter breaks (Grade.h, Weapons.cpp TemperOf)
	enum : int
	{
		kTough = 0,  // steel, iron and most metals: as up to the 0.29.1
		kBrittle,    // glass, stalhrim, bone: more and smaller chips; it snaps jagged and the far end flies in shards
		kWoody,      // wood: a long slanting break, splintered
		kHard,       // ebony, daedric: fewer nicks, it bends late
		kSoft        // elven, silver, gold: it bends sooner and further
	};

	struct Ask
	{
		float         wear = 0.0f;  // 0..100
		bool          broken = false;
		std::uint32_t seed = 1;
		int           kind = kEdged;
		// 0.21.0: what the spells it stopped left: fire (bent, its edge run), acid and poison (eaten), lightning (burnt notches)
		float         heat = 0.0f, eaten = 0.0f, arc = 0.0f;
		D3            grip;  // where the hand holds it, in the frame of the meshes
		int           temper = kTough;  // 0.29.2
	};

	struct Frame
	{
		D3     grip, length, width, thick;
		double reach = 0.0;  // from the hand to the far end
		double L(const D3& p) const { return (p - grip).Dot(length); }
		double W(const D3& p) const { return (p - grip).Dot(width); }
	};

	// which way it points, and which way its edge is
	inline std::optional<Frame> Measure(const std::vector<const std::vector<D3>*>& a_parts, const D3& a_grip)
	{
		Frame f;
		f.grip = a_grip;
		D3 tip;
		for (auto* p : a_parts)
			for (auto& v : *p)
				if (const D3 d = v - a_grip; d.Len() > tip.Len())
					tip = d;
		if (tip.Len() < 8.0)
			return std::nullopt;
		// weapons are built along an axis: the far corner of an axe's head must not tilt it
		const double ax = std::fabs(tip.x), ay = std::fabs(tip.y), az = std::fabs(tip.z);
		f.length = ax > ay && ax > az ? D3(tip.x > 0 ? 1 : -1, 0, 0) : ay > az ? D3(0, tip.y > 0 ? 1 : -1, 0) : D3(0, 0, tip.z > 0 ? 1 : -1);
		const D3 u = std::fabs(f.length.x) > 0.5 ? D3(0, 1, 0) : D3(1, 0, 0), v = f.length.Cross(u);
		for (auto* p : a_parts)
			for (auto& q : *p)
				f.reach = (std::max)(f.reach, f.L(q));
		if (f.reach < 8.0)
			return std::nullopt;
		double uu = 0, uv = 0, vv = 0, mu = 0, mv = 0, n = 0;
		for (int round = 0; round < 2; ++round)
			for (auto* p : a_parts)
				for (auto& q : *p) {
					if (f.L(q) < 0.45 * f.reach)
						continue;
					const double a = (q - a_grip).Dot(u), b = (q - a_grip).Dot(v);
					if (round == 0) {
						mu += a, mv += b, n += 1;
					} else {
						uu += (a - mu / n) * (a - mu / n), uv += (a - mu / n) * (b - mv / n), vv += (b - mv / n) * (b - mv / n);
					}
				}
		if (n < 3)
			return std::nullopt;
		const double t = 0.5 * std::atan2(2 * uv, uu - vv);
		f.width = u * std::cos(t) + v * std::sin(t);
		f.thick = f.length.Cross(f.width);
		return f;
	}

	// the outermost place of the weapon at a_l along it, on one side (a_side: +1 or -1)
	struct Edge
	{
		int    part = -1;
		D3     pos;
		double out = -1e9;
	};
	// 0.30.4: of the parts that take nicks only: the blood laid over a blade is a hair wider than it, so the edge found was often the blood's, and no nick was made
	inline Edge EdgeAt(const Frame& f, const std::vector<const Damage::Mesh*>& a_m, const std::vector<const std::vector<D3>*>& a_pos, double a_l, double a_side, const std::vector<std::uint8_t>& a_nickable = {})
	{
		Edge e;
		for (std::size_t i = 0; i < a_m.size(); ++i) {
			if (i < a_nickable.size() && !a_nickable[i])
				continue;
			for (auto& t : a_m[i]->tris)
				for (int k = 0; k < 3; ++k) {
					const D3 &a = (*a_pos[i])[t[k]], &b = (*a_pos[i])[t[(k + 1) % 3]];
					const double x = f.L(a) - a_l, y = f.L(b) - a_l;
					if ((x < 0) == (y < 0))
						continue;
					const D3 p = a + (b - a) * (x / (x - y));
					if (const double w = f.W(p) * a_side; w > e.out)
						e = { static_cast<int>(i), p, w };
				}
		}
		return e;
	}

	struct Out
	{
		bool                                      touched = false;
		Damage::Mesh                              mesh;   // what stays in hand
		std::vector<std::array<std::uint32_t, 3>> falls;  // the far end, when it snaps (indices into mesh.raw)
	};
	struct Result
	{
		std::vector<Out> parts;
		D3               at;         // where it snapped
		bool             snapped = false;
		int              shards = 1;  // 0.29.2: in how many pieces the far end falls (brittle: 3)
		int              nicks = 0;
	};

	// cuts everything past a ragged line across the weapon; both sides of the break are closed
	inline void Snap(Out& io, const Frame& f, double a_at, std::uint32_t a_seed, int a_temper = kTough)
	{
		using namespace Damage::Detail;
		Work w{ std::move(io.mesh), {} };
		w.pos = Damage::Positions(w.m);
		// 0.29.2: glass and bone break jagged, wood along a long slant, splintered
		const double slope = (((a_seed >> 8) % 100) / 100.0 - 0.5) * (a_temper == kWoody ? 4.0 : 1.0);
		const double rough = a_temper == kBrittle ? 2.2 : a_temper == kWoody ? 1.1 : 0.5, fine = a_temper == kBrittle ? 0.45 : a_temper == kWoody ? 2.4 : 0.9;
		std::vector<double> F(w.pos.size());
		for (std::size_t v = 0; v < F.size(); ++v) {
			F[v] = f.L(w.pos[v]) - a_at - slope * f.W(w.pos[v]) + rough * Noise(w.pos[v], fine, a_seed);
			if (std::fabs(F[v]) < 1e-4)
				F[v] = 1e-4;
		}
		std::unordered_map<std::uint64_t, std::uint32_t> cross;
		auto at = [&](std::uint32_t a, std::uint32_t b) {
			auto [it, fresh] = cross.try_emplace(Pair(a, b), 0u);
			if (fresh) {
				const std::uint32_t lo = (std::min)(a, b), hi = (std::max)(a, b);
				it->second = w.Between(lo, hi, std::clamp(F[lo] / (F[lo] - F[hi]), 0.02, 0.98));
			}
			return it->second;
		};
		const auto                                           T = std::move(w.m.tris);
		const auto                                           part = std::move(w.m.part);
		std::vector<std::pair<std::uint32_t, std::uint32_t>> rim;  // the way round of what stays
		std::vector<std::uint32_t>                           rimPart;
		w.m.tris.clear();
		w.m.part.clear();
		auto keep = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t p) { w.m.tris.push_back({ a, b, c }), w.m.part.push_back(p); };
		auto go = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) { io.falls.push_back({ a, b, c }); };
		for (std::size_t i = 0; i < T.size(); ++i) {
			const auto& t = T[i];
			const auto  p = i < part.size() ? part[i] : 0u;
			const bool  off[3]{ F[t[0]] > 0, F[t[1]] > 0, F[t[2]] > 0 };
			const int   n = off[0] + off[1] + off[2];
			if (n == 0 || w.m.Count() > 60000) {
				keep(t[0], t[1], t[2], p);
			} else if (n == 3) {
				go(t[0], t[1], t[2]);
			} else {
				const int           k = n == 1 ? (off[0] ? 0 : off[1] ? 1 : 2) : (!off[0] ? 0 : !off[1] ? 1 : 2);
				const std::uint32_t a = t[k], b = t[(k + 1) % 3], c = t[(k + 2) % 3], ab = at(a, b), ac = at(a, c);
				if (n == 1) {
					go(a, ab, ac);
					keep(ab, b, c, p), keep(ab, c, ac, p);
					rim.push_back({ ac, ab });
				} else {
					keep(a, ab, ac, p);
					go(ab, b, c), go(ab, c, ac);
					rim.push_back({ ab, ac });
				}
				rimPart.push_back(p);
			}
		}
		io.touched = io.touched || !io.falls.empty();
		if (!rim.empty()) {
			// the two faces of the break: fans around their middle
			D3 mid;
			for (auto& [a, b] : rim)
				mid = mid + w.pos[a] + w.pos[b];
			mid = mid * (0.5 / static_cast<double>(rim.size()));
			for (const double side : { 1.0, -1.0 }) {
				std::unordered_map<std::uint32_t, std::uint32_t> own;
				auto flat = [&](std::uint32_t v, const D3* a_place) {
					auto [it, fresh] = own.try_emplace(a_place ? UINT32_MAX : v, 0u);
					if (fresh) {
						it->second = w.Between(v, v, 0.0);
						auto* raw = &w.m.raw[it->second * w.m.stride];
						if (a_place) {
							Rule::WritePosition(raw, static_cast<float>(a_place->x), static_cast<float>(a_place->y), static_cast<float>(a_place->z));
							w.pos[it->second] = *a_place;
						}
						if (w.m.Has(3)) {
							const D3 n = f.length * side;
							auto*    nb = raw + w.m.At(3);
							nb[0] = Byte(n.x), nb[1] = Byte(n.y), nb[2] = Byte(n.z);
						}
					}
					return it->second;
				};
				for (std::size_t i = 0; i < rim.size(); ++i) {
					const auto a = flat(rim[i].first, nullptr), b = flat(rim[i].second, nullptr), m = flat(rim[0].first, &mid);
					const D3   n = (w.pos[a] - w.pos[m]).Cross(w.pos[b] - w.pos[m]);
					const bool turn = n.Dot(f.length) * side < 0;
					if (side > 0)
						keep(m, turn ? b : a, turn ? a : b, rimPart[i]);
					else
						go(m, turn ? b : a, turn ? a : b);
				}
			}
		}
		w.m.material.assign(w.m.tris.size(), Material::kMetal);
		io.mesh = std::move(w.m);
	}

	// 0.20.1: a crumb the nicks cut off from the rest (the point of a spike) does not stay in the air. io_m.part: each triangle's place in
	// the mesh it comes from (a_was), where pieces already apart are left alone
	inline void DropCrumbs(Damage::Mesh& io_m, const Damage::Mesh& a_was)
	{
		auto pieces = [](const Damage::Mesh& m) {
			const auto                                  p = Damage::Positions(m);
			std::map<std::array<long, 3>, std::uint32_t> at;
			std::vector<std::uint32_t>                  of(p.size());
			for (std::uint32_t v = 0; v < p.size(); ++v)
				of[v] = at.try_emplace({ std::lround(p[v].x * 100), std::lround(p[v].y * 100), std::lround(p[v].z * 100) }, v).first->second;
			auto root = [&](std::uint32_t v) {
				while (of[v] != v)
					v = of[v] = of[of[v]];
				return v;
			};
			for (auto& t : m.tris)
				for (int k = 1; k < 3; ++k)
					if (const auto a = root(t[0]), b = root(t[k]); a != b)
						of[(std::max)(a, b)] = (std::min)(a, b);
			std::vector<std::uint32_t> out;
			for (auto& t : m.tris)
				out.push_back(root(t[0]));
			return out;
		};
		const auto was = pieces(a_was), now = pieces(io_m);
		const auto p = Damage::Positions(io_m);
		std::map<std::pair<std::uint32_t, std::uint32_t>, double> area;  // piece before, piece now
		std::map<std::uint32_t, double>                           whole;
		for (std::size_t t = 0; t < now.size(); ++t) {
			const auto&  T = io_m.tris[t];
			const double s = (p[T[1]] - p[T[0]]).Cross(p[T[2]] - p[T[0]]).Len();
			area[{ was[io_m.part[t]], now[t] }] += s;
			whole[was[io_m.part[t]]] += s;
		}
		std::size_t n = 0;
		for (std::size_t t = 0; t < now.size(); ++t) {
			const auto from = was[io_m.part[t]];
			if (area[{ from, now[t] }] < 0.08 * whole[from])
				continue;
			io_m.tris[n] = io_m.tris[t];
			io_m.part[n] = io_m.part[t];
			if (io_m.material.size() > t)
				io_m.material[n] = io_m.material[t];
			++n;
		}
		io_m.tris.resize(n);
		io_m.part.resize(n);
		if (io_m.material.size() > n)
			io_m.material.resize(n);
	}

	// how far along a blade its deepest nick is (share of its length from the hand)
	inline double FirstNick(std::uint32_t a_seed) { return 0.50 + 0.17 * ((Damage::Detail::Mix32(a_seed ^ 0x51CCu) & 0xFF) / 255.0); }

	inline Result Make(const std::vector<const Damage::Mesh*>& a_m, const std::vector<std::uint8_t>& a_nickable, const Ask& a)
	{
		using namespace Damage::Detail;
		Result                              r;
		std::vector<std::vector<D3>>        store;
		std::vector<const std::vector<D3>*> pos;
		for (auto* m : a_m)
			store.push_back(Damage::Positions(*m));
		for (auto& s : store)
			pos.push_back(&s);
		r.parts.resize(a_m.size());
		const auto f = Measure(pos, a.grip);
		if (!f)
			return r;
		// 0.20.1 (his wish: one hardly sees a weapon wear): one more every 4 of wear (6), larger; maces and hammers are chipped at the ends of their head
		// 1. the nicks: one more every 4 of wear, at places that depend on the seed only; the first ones deepen
		std::vector<std::vector<Damage::Site>> sites(a_m.size());
		int count = a.kind == kShaft ? 0 : a.kind == kBlunt ? (std::min)(14, static_cast<int>(a.wear / 7.0f)) : (std::min)(24, static_cast<int>(a.wear / 4.0f)) + (std::min)(5, static_cast<int>(a.eaten * 0.35f)) + (std::min)(4, static_cast<int>(a.arc * 0.35f));
		if (a.temper == kBrittle)  // 0.29.2: glass and bone chip more, in smaller bits; ebony and daedric hold
			count = (count * 3 + 1) / 2;
		else if (a.temper == kHard)
			count = (count * 2) / 3;
		if (count > 0) {
			std::vector<std::pair<double, double>> edge;  // axe: the slices where its edge is (place, side)
			if (a.kind != kEdged) {
				double                                     most = 0;
				std::vector<std::array<double, 3>>         all;
				for (int k = 0; k < 60; ++k)
					for (const double side : { 1.0, -1.0 }) {
						const double from = a.kind == kBlunt ? 0.75 : 0.4, l = f->reach * (from + (0.99 - from) * k / 59.0);
						const auto   e = EdgeAt(*f, a_m, pos, l, side, a_nickable);
						if (e.part >= 0)
							all.push_back({ l, side, e.out }), most = (std::max)(most, e.out);
					}
				for (auto& s : all)
					if (s[2] > 0.82 * most)
						edge.emplace_back(s[0], s[1]);
			}
			for (int k = 0; k < count; ++k) {
				const std::uint32_t h = Mix32(a.seed * 2654435761u + static_cast<std::uint32_t>(k) * 40503u);
				// towards the point, where one strikes; the first nick is the one the blade will break at
				double              l = f->reach * (k == 0 ? FirstNick(a.seed) : 0.52 + 0.22 * ((h & 0xFF) / 255.0 + ((h >> 8) & 0xFF) / 255.0)), side = (h >> 16) & 1 ? 1.0 : -1.0;
				if (a.kind != kEdged) {
					if (edge.empty())
						break;
					l = edge[h % edge.size()].first + ((h >> 20) % 100) / 100.0 - 0.5;
					side = edge[h % edge.size()].second;
				}
				const auto e = EdgeAt(*f, a_m, pos, l, side, a_nickable);
				if (e.part < 0 || (e.part < static_cast<int>(a_nickable.size()) && !a_nickable[static_cast<std::size_t>(e.part)]))
					continue;
				Damage::Site s;
				s.pos = e.pos + f->width * (side * (a.kind == kAxe ? -0.45 : a.kind == kBlunt ? -0.1 : 0.05));  // an axe's edge often ends in a see-through border
				s.normal = f->thick;
				s.along = Unit(f->length + f->width * (((h >> 24) % 100) / 100.0 - 0.5));
				s.energy = s.blade = 1.2f + 0.035f * (std::max)(0.0f, a.wear - 4.0f * static_cast<float>(k + 1)) + 0.6f * static_cast<float>((h >> 12) % 100) / 100.0f;
				if (k == 0 && a.kind == kEdged)
					s.energy = s.blade = s.energy + 1.0f + 0.02f * a.wear;
				s.material = Material::kMetal;
				s.seed = h;
				s.hits = 1;
				s.nick = true;
				sites[static_cast<std::size_t>(e.part)].push_back(s);
				++r.nicks;
			}
		}
		Damage::Params p;
		p.islands = 0.0f;  // 0.33.0: a blade's pieces have rules of their own (the snap)
		p.dentDepth = 0.0f;
		p.toughness = 0.25f;
		p.chunkScale = a.kind == kAxe ? 0.50f : a.kind == kBlunt ? 0.24f : 0.24f + 0.10f * static_cast<float>(std::clamp((f->reach - 35.0) / 35.0, 0.0, 1.0));  // 0.42, 0.24 up to the 0.20.0; a dagger keeps its size
		p.chunkScale *= 1.0f + 0.08f * (std::min)(1.0f, a.eaten / 12.0f);
		if (a.temper == kBrittle)
			p.chunkScale *= 0.65f;
		p.maxNew = 9000;
		for (std::size_t i = 0; i < a_m.size(); ++i) {
			auto& o = r.parts[i];
			o.mesh = *a_m[i];
			o.mesh.material.assign(o.mesh.tris.size(), Material::kMetal);
			o.mesh.part.resize(o.mesh.tris.size(), 0);
			if (!sites[i].empty()) {
				const auto tags = std::move(o.mesh.part);
				o.mesh.part.resize(o.mesh.tris.size());
				for (std::uint32_t t = 0; t < o.mesh.part.size(); ++t)
					o.mesh.part[t] = t;
				o.mesh = Damage::Build(o.mesh, sites[i], p).mesh;
				DropCrumbs(o.mesh, *a_m[i]);
				for (auto& t : o.mesh.part)
					t = tags[t];
				o.touched = true;
			}
		}
		// 3. 0.16.0 (point 29): a sword or dagger worn past 55 (70 up to the 0.20.0) bends a little, flatwise, from the middle to its point (at most
		// 4 % of its length at 100); the side comes from its seed. Nothing bends once it has snapped.
		// 0.21.0: and one that stopped flames bends more, its edge drawn in towards the point as if it had run
		const double melt = std::clamp((a.heat - 2.0) / 16.0, 0.0, 1.0);
		// 0.29.2: glass, stalhrim, bone never bend; ebony and daedric from 80; elven, silver, gold from 35 and further
		const double bendFrom = a.temper == kHard ? 80.0 : a.temper == kSoft ? 35.0 : 55.0, bendMost = a.temper == kSoft ? 0.065 : 0.04;
		if (!a.broken && a.kind == kEdged && a.temper != kBrittle && a.temper != kWoody && (a.wear > bendFrom || melt > 0.0)) {
			const double most = f->reach * (bendMost * std::clamp((a.wear - bendFrom) / (100.0 - bendFrom), 0.0, 1.0) + 0.07 * melt);
			const double from = f->reach * 0.45;
			const double side = (Mix32(a.seed ^ 0xBE4Du) & 1) ? 1.0 : -1.0;
			for (auto& o : r.parts) {
				const auto P = Damage::Positions(o.mesh);
				for (std::size_t v = 0; v < P.size(); ++v) {
					const double l = f->L(P[v]);
					if (l <= from)
						continue;
					const double t = (l - from) / (f->reach - from);
					D3           q = P[v] + f->thick * (side * most * t * t);
					if (melt > 0.0)
						q = q - f->width * (f->W(P[v]) * melt * t * (0.22 + 0.16 * Noise(P[v], 4.0, a.seed ^ 0x3E17u)));
					Rule::WritePosition(&o.mesh.raw[v * o.mesh.stride], static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z));
				}
				o.touched = true;
			}
		}
		// 2. it snaps
		if (a.broken) {
			const std::uint32_t h = Mix32(a.seed ^ 0xB10C5u);
			const double        at = f->reach * (a.kind == kEdged ? FirstNick(a.seed) : 0.36 + 0.14 * ((h & 0xFF) / 255.0));
			r.at = f->grip + f->length * at;
			for (auto& o : r.parts) {
				Snap(o, *f, at, h, a.temper);
				r.snapped = r.snapped || !o.falls.empty();
			}
			r.shards = a.temper == kBrittle ? 3 : 1;
		}
		return r;
	}
}
