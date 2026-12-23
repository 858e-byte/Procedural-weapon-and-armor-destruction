// Procedural Armor Destruction - one worn piece and all the blows it took: what it looks like now (no game code; run on a thread
// of its own by Local.cpp, and by tools\damage_lab on files)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "HairFit.h"
#include "BonedCore.h"
#include "WeaponCore.h"

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace PAD::Local
{
#ifdef PAD_LOCAL_PROFILE
	// 0.27.9: the time of each step of Work, summed (tools\local_bench); nothing in the game
	inline std::vector<std::pair<std::string, double>> g_stageMs;
	inline std::chrono::steady_clock::time_point        g_stageAt;
	inline void Stage(const char* a_name)
	{
		const auto now = std::chrono::steady_clock::now();
		const double ms = std::chrono::duration<double, std::milli>(now - g_stageAt).count();
		g_stageAt = now;
		if (std::string_view(a_name) == "0 start")
			return;
		for (auto& [n, sum] : g_stageMs)
			if (n == a_name) {
				sum += ms;
				return;
			}
		g_stageMs.emplace_back(a_name, ms);
	}
#else
	inline void Stage(const char*) {}
#endif
	using Rule::D3;

	// a 3D part as its file made it; shared by everyone who wears it. The materials are found the first time they are needed
	struct Source
	{
		Damage::Mesh              mesh;  // material empty until Ready
		std::vector<D3>           pos;
		std::string               name, words, files[3];  // lower case: the shape, the piece, the textures (colour, normal, mask)
		bool                      skin = false;
		bool twoSided = false;  // 0.21.0: the game already draws the inside of its faces
		std::once_flag            once;
		std::string               madeOf;  // for the log
		bool                      told = false;
		std::atomic<bool>         warmAsked{ false };  // 0.28.1: its matter is judged ahead of the first blow (Cut::Preload)

		// 0.18.1: on a piece made of bone, what was found hard is bone, each separate part of the mesh judged as one: a cold grey
		// or blue one is not (bone is warm). It stays metal if it reflects (a belt, studs), else it is cloth (the blue scarf of
		// the bonemold cuirass)
		void Bones(const std::vector<std::uint32_t>& a_place, const std::vector<Material::Feature>& a_look)
		{
			Rule::UnionFind uf(a_place.size());
			for (auto& t : mesh.tris)
				uf.Join(a_place[t[0]], a_place[t[1]]), uf.Join(a_place[t[1]], a_place[t[2]]);
			struct Sum
			{
				double n = 0, warm = 0, mask = 0, shine = 0;
			};
			std::map<std::uint32_t, Sum> sums;
			auto                         hard = [&](std::size_t t) { return mesh.material[t] == Material::kMetal || mesh.material[t] == Material::kWood; };
			float                        top = 0.0f;
			for (std::size_t t = 0; t < mesh.tris.size() && t < a_look.size(); ++t)
				if (hard(t)) {
					auto& s = sums[uf.Find(a_place[mesh.tris[t][0]])];
					s.n += 1, s.warm += a_look[t].warm, s.mask += a_look[t].mask, s.shine += a_look[t].shine;
					top = (std::max)(top, a_look[t].mask);
				}
			for (std::size_t t = 0; t < mesh.tris.size(); ++t)
				if (hard(t)) {
					const auto& s = sums[uf.Find(a_place[mesh.tris[t][0]])];
					const double warm = s.warm / (std::max)(1.0, s.n), mask = s.mask / (std::max)(1.0, s.n);
					const bool   metal = top > 0.08f && warm < 0.06 && mask > 0.40 * top;  // (dragon bone: its belt 0.00 and 0.60, its bone 0.13 to 0.21 and 0.10 at most)
					mesh.material[t] = metal ? Material::kMetal : warm > -0.02 ? Material::kBone : Material::kCloth;
				}
		}

		// a_load: a texture file's bytes ("textures\..."), empty when there is none
		template <class Load>
		void Ready(Load&& a_load, const std::vector<Material::Fix>& a_fixes)
		{
			std::call_once(once, [&]() {
				if (skin) {
					mesh.material.assign(mesh.tris.size(), Material::kCloth);
					return;
				}
				if (const int k = Material::Fixed(a_fixes, name, files[0]); k >= 0) {
					mesh.material.assign(mesh.tris.size(), static_cast<std::uint8_t>(k));
					madeOf = std::string(Material::kNames[k]) + " (corrected by hand)";
					return;
				}
				Dds::Image         im[3];
				Material::Textures t;
				for (int i = 0; i < 3; ++i)
					if (!files[i].empty()) {
						const std::vector<std::uint8_t> b = a_load(files[i]);
						if (!b.empty() && !Dds::Decode(b, 256, im[i]))
							(i == 0 ? t.colour : i == 1 ? t.normal : t.mask) = &im[i];
					}
				std::vector<std::array<float, 2>> uv(mesh.Count());
				if (mesh.Has(1))
					for (std::size_t v = 0; v < uv.size(); ++v) {
						std::uint16_t h[2];
						std::memcpy(h, &mesh.raw[v * mesh.stride + mesh.At(1)], 4);
						uv[v] = { Rule::HalfToFloat(h[0]), Rule::HalfToFloat(h[1]) };
					}
				std::vector<Rule::Vec3> p;
				for (std::size_t v = 0; v < mesh.Count(); ++v)
					p.push_back(Rule::ReadPosition(&mesh.raw[v * mesh.stride]));
				std::vector<Material::Feature> look;
				mesh.material = Material::Judge(uv, mesh.tris, Rule::Weld(p), t, Material::Prior(words, name, files[0]), Material::IsHard(words, name), &look);
				if (Material::IsBone(words, name, files[0]))
					Bones(Rule::Weld(p), look);
				else if (Material::IsBrittle(words, name))  // 0.29.1: glass, stalhrim: their hard parts break as bone
					for (auto& m : mesh.material)
						if (m == Material::kMetal || m == Material::kMail)
							m = Material::kBone;
				if (std::ranges::count(mesh.material, static_cast<std::uint8_t>(Material::kWood)) > 0)
					mesh.grain = Material::Grain(uv, mesh.tris, p, mesh.material, t.colour);
				for (int k = 0; k < Material::kKinds; ++k)
					if (const auto n = std::ranges::count(mesh.material, static_cast<std::uint8_t>(k)))
						madeOf += std::format("{}{} {}%", madeOf.empty() ? "" : ", ", Material::kNames[k], 100 * n / static_cast<std::ptrdiff_t>(mesh.tris.size()));
			});
		}
	};

	// where a blow landed, once found: kept, so that old blows cost nothing again
	struct Landed
	{
		int part = -1;  // -1: on bare skin, or beside the piece
		D3  pos, normal;
		int material = 0;
	};
	struct Memory
	{
		std::vector<std::pair<const void*, std::shared_ptr<Source>>> shifted;  // 0.28.1: a part moved into the common rest pose, made once
		std::uint64_t                                 off = 0;                 // what had come off then: a plate gone is no longer behind a hole
		std::vector<std::pair<std::uint64_t, Landed>> landed;                  // a blow's print -> where
		std::map<std::uint64_t, Rule::Behind>         behind;                  // a hole's print -> what is seen through it
		std::vector<Rule::Vec3>                       inside;                  // 0.23.0: the lent body kept under the armour (Inside)
		std::vector<float>                            limit;                   // 0.24.0: ... how far each of its places may go in
		std::shared_ptr<HairFit::Surface>             layers;                  // 0.25.0: the whole piece, all its parts
		std::uint64_t                                 underPrint = 0;          // 0.37.1: which other pieces (Ask::under) the answers above are about
		std::vector<D3>                               underPos;                // ... theirs, as Around_ wants them, only what is around this piece
		std::vector<std::array<std::uint32_t, 3>>     underTris;
		std::shared_ptr<HairFit::Surface>             flesh;                   // 0.25.0: the lent body, to know how far it is under a plate
		std::vector<D3>                               bodyPos;                 // 0.25.0: the body's, as Around_ wants them
		std::vector<std::array<std::uint32_t, 3>>     bodyTris;
		std::vector<Rule::Vec3>                       way;                     // 0.25.0: ... and its outward way, of length 1
		std::vector<std::uint8_t>                     outside;                 // ... and where that is not enough
		std::shared_ptr<std::vector<std::uint8_t>>    ownSkin;                 // 0.30.2: the lent body's triangles over the armour's own skin
		std::map<std::uint64_t, float>                fallen;                  // a site -> the size at which a piece of it last fell
	};

	struct Part
	{
		std::shared_ptr<Source>   src;
		std::vector<std::uint8_t> removed;  // per triangle: already off (zones, chips); empty = none
		D3                        shift;    // 0.28.1 (ETUDE_ARMURES_0280, case 1): from this part's own rest pose to the common one
	};
	struct Ask
	{
		std::vector<Part>                 parts;
		std::vector<Damage::Hit>          hits;  // oldest first
		std::shared_ptr<const Rule::Mesh> body;  // the naked body, same rest pose; null: none to lend
		// 0.37.1 (his test: a belt, a skirt, stockings worn apart from the body piece never opened): what the wearer's other pieces and skin draw, same
		// rest pose: a hole may open on it. Only for a piece not worn on the body slot, which has no body to lend; nothing is added to the picture
		std::shared_ptr<const std::vector<Rule::Mesh>> under;
		std::uint64_t                     underPrint = 0;  // of which they are: another print, the holes are asked again
		Damage::Params                    params;
		std::shared_ptr<Memory>           memory;
		void (*quiet)() = nullptr;                // 0.25.0: called by each thread that helps (a low priority, in the game)
		std::optional<Weapon::Ask>        weapon;           // 0.12.0: a weapon: its look comes from its wear, not from blows
		std::optional<Boned::Ask>         boned;            // 0.30.4: ... and it hangs on bones (a claw, a flail, a whip)
		bool                              scorch = false;   // 0.15.0: vertex colours may be added for the marks of spells
		bool                              grime = false;    // 0.17.2: blows darken where they fell (needs colours too)
		bool                              openAll = false;  // a shield: a hole may open on nothing
		bool                              fillBody = true;  // 0.20.1: the lent body, whole around the holes (off: pictures before it)
		bool                              fillSeen = true;  // 0.30.8: ... and wherever it is seen through what is gone (off: as before it)
		bool                              fresh = false;  // the last blow is new: what comes off now falls
		bool                              warmOnly = false;  // 0.28.1 (ETUDE_ARMURES_0280, case 2: a first blow of 1.4 to 4.2 s on armours of many
		                                                     // parts, nearly all of it judging the matter of every part): only that, ahead of the fight
		int                               rank = 2;       // 0.26.0 (idea 19): 0 the player, 1 a follower, 2 anyone else: the lower first
	};

	struct Hole
	{
		D3    pos;
		float radius = 0.0f;
		int   part = 0;
	};
	struct Answer
	{
		struct Out
		{
			bool           touched = false;
			std::uint64_t  print = 0;  // 0.25.0: of its vertices and triangles: the same print, the same picture, nothing to make again
			Damage::Result r;
			std::vector<std::array<std::uint32_t, 3>> falls;  // what breaks off with this blow
			std::vector<std::uint32_t>                fallsPart;  // as r.mesh.part: the triangle of the source each comes from
		};
		std::vector<Out>          parts;
		std::vector<std::vector<Damage::Tint>> spells;  // 0.23.0: per part, the places spells touched, the strongest first (for the shader)
		std::vector<std::uint8_t> show;   // triangles of the naked body
		std::vector<Rule::Vec3>   sunk;   // 0.13.0: how far each of its vertices goes in, under the dents (empty: none shown)
		std::vector<Hole>         holes;
		float                     gone = 0.0f;   // share of the piece's surface that is off (local damage only)
		int                       struck = -1;   // the material the last blow met; -1: none
		D3                        fallAt;        // where the newest piece came off
		bool                      fell = false;
		int                       fellOf = 0;    // its material
		int                       shards = 1;    // 0.29.2: a weapon of glass or bone: its far end falls in so many pieces
	};

	inline std::uint64_t Print(const D3& p, int a_more = 0)
	{
		auto q = [](double v) { return static_cast<std::uint64_t>(std::llround(v * 64.0)) & 0xFFFFF; };
		return q(p.x) | (q(p.y) << 20) | (q(p.z) << 40) | (static_cast<std::uint64_t>(a_more & 15) << 60);
	}

	inline Rule::Mesh Plain(const std::vector<std::array<std::uint32_t, 3>>& a_tris, const std::vector<D3>& a_pos)
	{
		Rule::Mesh m;
		m.pos.reserve(a_pos.size());
		for (auto& v : a_pos)
			m.pos.push_back({ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) });
		m.tris.reserve(a_tris.size());
		for (auto& t : a_tris)
			m.tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
		return m;
	}

	// the first surface a blow meets: from outside, along its way; else the nearest one
	inline Landed Land(const std::vector<Part>& a_parts, const Damage::Hit& a_h)
	{
		const D3 d = Damage::Detail::Unit(a_h.dir, { 0, -1, 0 });
		Landed   out;
		double   best = 26.0;
		bool     skin = false;
		for (int i = 0; i < static_cast<int>(a_parts.size()); ++i) {
			const auto& s = *a_parts[i].src;
			const D3    o = a_h.pos - d * 14.0;
			for (std::size_t t = 0; t < s.mesh.tris.size(); ++t) {
				if (!a_parts[i].removed.empty() && a_parts[i].removed[t])
					continue;
				const D3 &a = s.pos[s.mesh.tris[t][0]], u = s.pos[s.mesh.tris[t][1]] - a, v = s.pos[s.mesh.tris[t][2]] - a, pv = d.Cross(v);
				const double det = u.Dot(pv);
				if (det < 1e-9)
					continue;
				const D3     tv = o - a;
				const double x = tv.Dot(pv) / det;
				if (x < 0 || x > 1)
					continue;
				const D3     q = tv.Cross(u);
				const double y = q.Dot(d) / det, r = v.Dot(q) / det;
				if (y < 0 || x + y > 1 || r <= 0 || r >= best)
					continue;
				best = r;
				skin = s.skin;
				out.part = i;
				out.pos = o + d * r;
				out.material = s.mesh.material[t];
				D3 n;
				if (s.mesh.Has(3))
					for (auto k : s.mesh.tris[t])
						n = n + Damage::Detail::Bytes(&s.mesh.raw[k * s.mesh.stride + s.mesh.At(3)]);
				out.normal = Damage::Detail::Unit(n.Len() > 0.3 ? n : u.Cross(v));
			}
		}
		if (out.part >= 0 && !skin)
			return out;
		// 0.21.0 (his log of the 0.20.1: a third of the blows 15 to 28 units from the nearest bone, beside the armour: it wore down and
		// nothing showed): the nearest place of the piece, as far as a weapon is wide. 9 up to the 0.20.1. On its bare skin: close by only
		double far_ = skin ? 7.0 : 24.0;
		const D3 from = skin ? out.pos : a_h.pos;
		out = {};
		for (int i = 0; i < static_cast<int>(a_parts.size()); ++i) {
			const auto& s = *a_parts[i].src;
			D3          p = from, n;
			int         m = 0;
			if (s.skin || !Damage::Nearest(s.mesh, s.pos, p, n, m, far_))
				continue;
			far_ = (p - from).Len();
			out = { i, p, n, m };
		}
		return out;
	}

	// how far under a place the armour's own skin is, less a little; far: none
	inline double Clearance(const Source& a_skin, const D3& a_pos, const D3& a_normal)
	{
		const D3 o = a_pos + a_normal * 0.5, d = a_normal * -1.0;
		double   best = 99.0;
		for (auto& T : a_skin.mesh.tris) {
			const D3 &   p = a_skin.pos[T[0]], u = a_skin.pos[T[1]] - p, v = a_skin.pos[T[2]] - p, pv = d.Cross(v);
			const double det = u.Dot(pv);
			if (det < 1e-9)
				continue;
			const D3     tv = o - p;
			const double x = tv.Dot(pv) / det;
			if (x < 0 || x > 1)
				continue;
			const D3     q = tv.Cross(u);
			const double y = q.Dot(d) / det, r = v.Dot(q) / det;
			if (y >= 0 && x + y <= 1 && r > 0 && r < best)
				best = r;
		}
		return best > 8.0 ? 99.0 : (std::max)(0.0, (best - 0.5) * 0.85 - 0.1);
	}

	// 0.25.0 (his tests: frames lost in fights; a piece took up to four seconds): only what is around a hole says what is seen through it. The
	// triangles with a corner within a_far of a_at, on vertices of their own; o_of: which they were
	inline Rule::Mesh Around_(const std::vector<std::array<std::uint32_t, 3>>& a_tris, const std::vector<D3>& a_pos, const D3& a_at, double a_far, std::vector<std::uint32_t>& o_of)
	{
		Rule::Mesh                                       m;
		std::unordered_map<std::uint32_t, std::uint32_t> at;
		const double                                     far2 = a_far * a_far;
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			const auto& x = a_tris[t];
			if (std::ranges::none_of(x, [&](auto v) { const D3 d = a_pos[v] - a_at; return d.Dot(d) < far2; }))
				continue;
			std::array<std::uint32_t, 3> y{};
			for (int k = 0; k < 3; ++k) {
				auto [it, fresh] = at.try_emplace(x[k], static_cast<std::uint32_t>(m.pos.size()));
				if (fresh)
					m.pos.push_back({ static_cast<float>(a_pos[x[k]].x), static_cast<float>(a_pos[x[k]].y), static_cast<float>(a_pos[x[k]].z) });
				y[k] = it->second;
			}
			m.tris.push_back({ static_cast<std::uint16_t>(y[0]), static_cast<std::uint16_t>(y[1]), static_cast<std::uint16_t>(y[2]) });
			o_of.push_back(static_cast<std::uint32_t>(t));
		}
		return m;
	}

	// 0.37.1: what is worn under the piece, for a quick look along a ray (its own indices are short: by lots)
	inline void AddUnder(const Memory& a_mem, HairFit::Surface& o_to)
	{
		std::vector<HairFit::V>                          at;
		std::vector<HairFit::Tri>                        tris;
		std::unordered_map<std::uint32_t, std::uint16_t> of;
		const auto                                       Flush = [&]() {
            if (!tris.empty())
                o_to.Add(at, tris);
            at.clear(), tris.clear(), of.clear();
		};
		for (auto& t : a_mem.underTris) {
			if (at.size() > 60000)
				Flush();
			std::array<std::uint16_t, 3> y{};
			for (int k = 0; k < 3; ++k) {
				auto [it, fresh] = of.try_emplace(t[k], static_cast<std::uint16_t>(at.size()));
				if (fresh) {
					const auto& q = a_mem.underPos[t[k]];
					at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
				}
				y[k] = it->second;
			}
			tris.push_back({ y[0], y[1], y[2] });
		}
		Flush();
	}

	// what is seen through what a_site would cut away of part a_i (kept: asked once)
	inline const Rule::Behind& Look(const Ask& a, Memory& io_mem, const Damage::Mesh& a_base, const Damage::Site& a_asked, std::size_t a_i, std::mutex& io_lock)
	{
		// asked of the opening alone: the answer must not depend on how deep the dents around it are by now
		Damage::Site a_site = Damage::Detail::Less(a_asked);
		a_site.room = 99.0;
		a_site.marks.clear();
		const auto shape = Damage::Detail::ShapeOf(a_site, a.params, true);
		auto       round = [](double v, double k) { return static_cast<std::uint64_t>(std::llround(v * k)); };
		auto       print = Print(a_site.pos, static_cast<int>(a_i));
		for (auto v : { round(shape.cutLong, 1e6), round(shape.cutWide, 1e6), round(shape.half, 1e6), round(shape.crack, 1e6), round(shape.hair, 1e6), round(shape.size, 1e6), round(shape.ragged, 1e6),
				 round(a_site.along.x, 1e6), round(a_site.along.y, 1e6), round(a_site.along.z, 1e6), static_cast<std::uint64_t>(a_site.seed), static_cast<std::uint64_t>(a_site.material) })
			print = (print ^ v) * 1099511628211ull;
		{
			std::scoped_lock l(io_lock);
			if (auto it = io_mem.behind.find(print); it != io_mem.behind.end())
				return it->second;  // a map: it stays where it is
		}
		Damage::Params flat = a.params;
		flat.dentDepth = 0;
		flat.islands = 0.0f;  // 0.33.0: only a cut-out of the armour is worked on here: its edges are not holes
		flat.flaps = false;  // 0.18.0: what is asked is the hole: its flap counted as matter left there, and the hole was made smaller for it
		constexpr double kFar = 30.0;
		Damage::Mesh     near_;
		{
			near_.stride = a_base.stride, near_.desc = a_base.desc;
			std::unordered_map<std::uint32_t, std::uint32_t> at;
			const bool                                       grain = !a_base.grain.empty();
			for (std::size_t t = 0; t < a_base.tris.size(); ++t) {
				auto x = a_base.tris[t];
				if (std::ranges::none_of(x, [&](auto v) { const D3 d = D3(Rule::ReadPosition(&a_base.raw[static_cast<std::size_t>(v) * a_base.stride])) - a_site.pos; return d.Dot(d) < kFar * kFar; }))
					continue;
				for (auto& v : x) {
					auto [it, fresh] = at.try_emplace(v, static_cast<std::uint32_t>(at.size()));
					if (fresh) {
						const auto* p = &a_base.raw[static_cast<std::size_t>(v) * a_base.stride];
						near_.raw.insert(near_.raw.end(), p, p + a_base.stride);
					}
					v = it->second;
				}
				near_.tris.push_back(x);
				near_.material.push_back(a_base.material[t]);
				near_.part.push_back(a_base.part[t]);
				if (grain)
					near_.grain.push_back(a_base.grain[t]);
			}
		}
		const auto   one = Damage::Build(near_, { a_site }, flat);
		Rule::Behind b;
		if (one.gone.empty()) {
			b.open = true;
		} else if (one.mesh.Count() < 65535) {
			std::vector<Rule::Mesh>                store(a.parts.size());
			std::vector<Rule::Shape3D>             in;
			std::vector<std::vector<std::uint8_t>> sel;
			for (std::size_t j = 0; j < a.parts.size(); ++j) {
				const auto&                               s = *a.parts[j].src;
				std::vector<std::array<std::uint32_t, 3>> tris;
				std::size_t                               stay = 0;
				if (j == a_i) {
					tris.assign(one.mesh.tris.begin(), one.mesh.tris.begin() + static_cast<std::ptrdiff_t>(one.rim));
					stay = tris.size();
					tris.insert(tris.end(), one.gone.begin(), one.gone.end());
				} else {
					for (std::size_t t = 0; t < s.mesh.tris.size(); ++t)
						if (a.parts[j].removed.empty() || !a.parts[j].removed[t])
							tris.push_back(s.mesh.tris[t]);
				}
				std::vector<std::uint32_t> of;
				store[j] = j == a_i ? Plain(tris, Damage::Positions(one.mesh)) : Around_(tris, s.pos, a_site.pos, kFar, of);
				in.push_back({ &store[j], s.skin, false, false });
				sel.emplace_back(j == a_i ? tris.size() : 0, std::uint8_t{ 0 });
				if (j == a_i)
					std::fill(sel.back().begin() + static_cast<std::ptrdiff_t>(stay), sel.back().end(), std::uint8_t{ 1 });
			}
			if (a.body) {
				std::vector<std::uint32_t> of;
				const auto                 flesh = Around_(io_mem.bodyTris, io_mem.bodyPos, a_site.pos, kFar, of);
				b = Rule::LookBehind(in, sel, &flesh);
				if (!b.show.empty()) {
					std::vector<std::uint8_t> whole(a.body->tris.size(), 0);
					for (std::size_t t = 0; t < b.show.size() && t < of.size(); ++t)
						whole[of[t]] = b.show[t];
					b.show = std::move(whole);
				}
			} else {
				Rule::Mesh worn;  // 0.37.1: what is worn under it
				if (!io_mem.underTris.empty()) {
					std::vector<std::uint32_t> of;
					worn = Around_(io_mem.underTris, io_mem.underPos, a_site.pos, kFar, of);
					if (!worn.tris.empty() && worn.pos.size() <= 65535) {
						in.push_back({ &worn, false, false, false });
						sel.emplace_back();
					}
				}
				b = Rule::LookBehind(in, sel, nullptr, worn.tris.empty() ? nullptr : &a_site.normal);
			}
		}
		std::scoped_lock l(io_lock);
		return io_mem.behind.emplace(print, std::move(b)).first->second;
	}

	// 0.23.0 (his captures of the 0.22.0: arms of the lent body coming out beside the sleeves): how far each vertex of the body must go in to be under
	// the armour as its author made it. From the vertex, straight in: a face of the armour that looks outward there means it is outside of it
	// 0.24.0 (his test: the body under the armour stretched, odd): an arm pushed in by more than its own half came out on its other side, and from an
	// arm or a thigh the ray went on to the armour of the trunk or of the other leg. Never past a share of the limb's own thickness (o_limit);
	// where that is not enough the place is still outside (o_out): it is not drawn there, the armour is
	constexpr float kPress = 1.9f;  // 0.25.0: how far a dent may press the flesh, at most

	inline std::vector<Rule::Vec3> Inside(const std::vector<Part>& a_parts, const Rule::Mesh& a_body, std::vector<float>* o_limit = nullptr, std::vector<std::uint8_t>* o_out = nullptr, std::vector<Rule::Vec3>* o_way = nullptr)
	{
		constexpr float kMost = 6.0f, kUnder = 0.25f, kDeep = 4.5f;  // 0.30.10: 3 deep before (his captures: full hips, by RaceMenu, came out through the armour)
		using HairFit::V;
		const std::size_t       n = a_body.pos.size();
		std::vector<Rule::Vec3> out(n, Rule::Vec3{});
		// the armour's faces that look outward, seen along a ray (Surface keeps no side: each is asked by its own normal, below)
		std::vector<V>            at;
		std::vector<HairFit::Tri> tris;
		HairFit::Surface          all;
		for (auto& p : a_parts) {
			if (p.src->skin || p.src->pos.size() > 65535)
				continue;
			at.clear(), tris.clear();
			for (auto& q : p.src->pos)
				at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
			for (auto& t : p.src->mesh.tris)
				tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
			all.Add(at, tris);
		}
		if (all.Empty())
			return out;
		all.Build();
		// the body's own outward way, one for all the vertices of a place
		std::unordered_map<std::uint64_t, std::uint32_t> first;
		std::vector<std::uint32_t>                       place(n);
		std::vector<V>                                   way;
		for (std::size_t v = 0; v < n; ++v) {
			auto [it, fresh] = first.try_emplace(Print(D3(a_body.pos[v])), static_cast<std::uint32_t>(way.size()));
			if (fresh)
				way.emplace_back();
			place[v] = it->second;
		}
		std::vector<std::vector<std::uint32_t>> by(way.size());
		for (auto& t : a_body.tris) {
			const auto P = [&](int k) { return V{ a_body.pos[t[k]].x, a_body.pos[t[k]].y, a_body.pos[t[k]].z }; };
			const V    c = (P(1) - P(0)).Cross(P(2) - P(0));
			for (int k = 0; k < 3; ++k) {
				way[place[t[k]]] = way[place[t[k]]] + c;
				by[place[t[k]]].push_back(place[t[(k + 1) % 3]]);
				by[place[t[k]]].push_back(place[t[(k + 2) % 3]]);
			}
		}
		// 0.24.0: the two sides of a crease (the navel, the spine, between two muscles) look at each other: pushed each its own way, they came apart
		// by several units, and the skin was drawn out between them. The way in is the way of the whole place: what is within two units and a half
		std::vector<V> spot(way.size());
		for (std::size_t v = 0; v < n; ++v)
			spot[place[v]] = { a_body.pos[v].x, a_body.pos[v].y, a_body.pos[v].z };
		constexpr float kAround = 2.5f;
		std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells;
		const auto Cell = [&](const V& p, int dx, int dy, int dz) {
			const auto c = [](float a, int d) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(a / 2.5f)) + d + 100000) & 0x1FFFFF; };
			return c(p.x, dx) | c(p.y, dy) << 21 | c(p.z, dz) << 42;
		};
		for (std::uint32_t k = 0; k < way.size(); ++k)
			cells[Cell(spot[k], 0, 0, 0)].push_back(k);
		std::vector<std::vector<std::pair<std::uint32_t, float>>> near_(way.size());
		for (std::size_t k = 0; k < way.size(); ++k)
			for (int c = 0; c < 27; ++c)
				if (auto it = cells.find(Cell(spot[k], c % 3 - 1, c / 3 % 3 - 1, c / 9 - 1)); it != cells.end())
					for (auto o : it->second)
						if (const float d = (spot[o] - spot[k]).Len(); d < kAround)
							near_[k].emplace_back(o, 1.0f - d / kAround);
		{
			const auto own = way;  // long as the surface around: a big triangle counts more
			for (std::size_t k = 0; k < way.size(); ++k) {
				V sum;
				for (auto& [o, w] : near_[k])
					sum = sum + own[o] * w;
				if (sum.Len() > 1e-6f)
					way[k] = sum;
			}
		}
		std::vector<float>        in(way.size(), 0.0f), limit(way.size(), kDeep), need;
		std::vector<std::uint8_t> done(way.size(), 0), bare(way.size(), 0);
		HairFit::Surface          flesh;
		at.clear(), tris.clear();
		if (n <= 65535) {
			for (auto& q : a_body.pos)
				at.push_back({ q.x, q.y, q.z });
			for (auto& t : a_body.tris)
				tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
			flesh.Add(at, tris);
			flesh.Build();
		}
		for (std::size_t v = 0; v < n; ++v) {
			const auto k = place[v];
			if (done[k]++)
				continue;
			const float l = way[k].Len();
			if (l < 1e-6f)
				continue;
			way[k] = way[k] * (1.0f / l);
			const V     from{ a_body.pos[v].x, a_body.pos[v].y, a_body.pos[v].z };
			const float thick = flesh.Empty() ? kMost * 2 : flesh.Nearest(from, way[k] * -1.0f, 0.4f, 40.0f);
			in[k] = all.Outward(from, way[k] * -1.0f, (std::min)(kMost, 0.5f * thick));
			limit[k] = (std::min)(kDeep, 0.28f * thick);
			// 0.24.0 (seen on a whole armour: the naked groin between the tassets as soon as any hole was open): where the whole armour covers
			// nothing, its author shows nothing: no more is shown there once it is holed
			bare[k] = !all.Inside(from - way[k] * 1.0f, way[k], 15.0f) && in[k] <= 0.0f ? 1 : 0;
		}
		// a lone vertex is a strap, not a sleeve: the middle one of its neighbours; then smooth, never less than needed by much
		std::vector<float> next(in.size()), some;
		for (std::size_t k = 0; k < in.size(); ++k) {
			some = { in[k] };
			for (auto o : by[k])
				some.push_back(in[o]);
			std::ranges::nth_element(some, some.begin() + static_cast<std::ptrdiff_t>(some.size() / 2));
			next[k] = some[some.size() / 2];
		}
		in = next;
		need = in;
		next = limit;
		for (std::size_t k = 0; k < in.size(); ++k)  // the thinnest place around: no step from a wrist to an arm
			for (auto o : by[k])
				next[k] = (std::min)(next[k], limit[o]);
		limit = next;
		for (std::size_t k = 0; k < in.size(); ++k)
			in[k] = (std::min)(in[k], limit[k]);
		for (int pass = 0; pass < 4; ++pass) {
			for (std::size_t k = 0; k < in.size(); ++k) {
				float sum = in[k];
				for (auto o : by[k])
					sum += in[o];
				next[k] = (std::max)(0.9f * in[k], sum / static_cast<float>(by[k].size() + 1));
			}
			in.swap(next);
		}
		for (int pass = 0; pass < 2; ++pass) {  // 0.24.0: ... and as far in as the place around it
			for (std::size_t k = 0; k < in.size(); ++k) {
				float sum = 0.0f, all_ = 0.0f;
				for (auto& [o, w] : near_[k])
					if (way[o].Dot(way[k]) > 0.0f)
						sum += in[o] * w, all_ += w;
				next[k] = all_ > 0.0f ? (pass ? sum / all_ : (std::max)(in[k], sum / all_)) : in[k];
			}
			in.swap(next);
		}
		if (o_limit) {
			o_limit->resize(n);
			for (std::size_t v = 0; v < n; ++v)
				(*o_limit)[v] = limit[place[v]] + kUnder;
		}
		if (o_way) {
			o_way->resize(n);
			for (std::size_t v = 0; v < n; ++v)
				(*o_way)[v] = { way[place[v]].x, way[place[v]].y, way[place[v]].z };
		}
		if (o_out) {
			o_out->resize(n);
			for (std::size_t v = 0; v < n; ++v)
				(*o_out)[v] = bare[place[v]] ? 2 : need[place[v]] > in[place[v]] + kUnder ? 1 : 0;
		}
		for (std::size_t v = 0; v < n; ++v)
			if (const float d = in[place[v]]; d > 0.02f) {
				const V w = way[place[v]] * -(d + kUnder);
				out[v] = { w.x, w.y, w.z };
			}
		return out;
	}

	// 0.30.9 (study of his 1 901 body armours: on UBE, whose groin is modelled fold by fold, the skin was drawn out there, each side of a fold going its
	// own way): an edge of the skin shown that is drawn out gives: its two ends go nearer to what both do. The other edges are not touched
	inline void Slacken(const Rule::Mesh& a_body, const std::vector<std::uint8_t>& a_show, std::vector<Rule::Vec3>& o_sunk)
	{
		if (o_sunk.size() != a_body.pos.size())
			return;
		std::unordered_map<std::uint64_t, std::uint32_t> first;  // the places: a seam of the texture has its vertices twice
		std::vector<std::uint32_t>                       place(a_body.pos.size());
		std::vector<D3>                                  at, move;
		for (std::size_t v = 0; v < place.size(); ++v) {
			auto [it, fresh] = first.try_emplace(Print(D3(a_body.pos[v])), static_cast<std::uint32_t>(at.size()));
			if (fresh)
				at.push_back(D3(a_body.pos[v])), move.push_back(D3(o_sunk[v]));
			place[v] = it->second;
		}
		std::vector<std::uint8_t> moved(at.size(), 0);
		for (int pass = 0; pass < 60; ++pass) {
			bool any = false;
			for (std::size_t t = 0; t < a_show.size() && t < a_body.tris.size(); ++t)
				if (a_show[t])
					for (int k = 0; k < 3; ++k) {
						const auto x = place[a_body.tris[t][k]], y = place[a_body.tris[t][(k + 1) % 3]];
						const D3   d = move[x] - move[y];
						if (d.Dot(d) < 0.04)
							continue;
						const double was = (at[x] - at[y]).Len(), is = (at[x] + move[x] - at[y] - move[y]).Len();
						if (is <= 1.5 * was + 0.25)
							continue;
						move[x] = move[x] - d * 0.25, move[y] = move[y] + d * 0.25;
						moved[x] = moved[y] = 1, any = true;
					}
			if (!any)
				break;
		}
		for (std::size_t v = 0; v < place.size(); ++v)
			if (moved[place[v]])
				o_sunk[v] = { static_cast<float>(move[place[v]].x), static_cast<float>(move[place[v]].y), static_cast<float>(move[place[v]].z) };
	}

	// 0.30.2: the lent body is taken off where the armour's own skin is (within kOwnSkin units in or out, facing the same way): a triangle goes when its
	// three corners are all over it, so that the two overlap where the own skin ends. Nothing left: an empty list
	constexpr float kOwnSkin = 4.0f;
	inline std::vector<std::uint8_t> OverOwnSkin(const HairFit::Surface& own, const Rule::Mesh& body)
	{
		std::vector<std::uint8_t> out;
		if (own.Empty())
			return out;
		std::vector<D3> way(body.pos.size());
		for (auto& t : body.tris) {
			const D3 p(body.pos[t[0]]), n = (D3(body.pos[t[1]]) - p).Cross(D3(body.pos[t[2]]) - p);
			for (auto v : t)
				way[v] = way[v] + n;
		}
		// smoothed: in a fold of the flesh one place's own way out may look anywhere
		for (int pass = 0; pass < 4; ++pass) {
			std::vector<D3> next(way.size());
			for (std::size_t v = 0; v < way.size(); ++v)
				next[v] = way[v] = Damage::Detail::Unit(way[v]);
			for (auto& t : body.tris)
				for (int k = 0; k < 3; ++k)
					next[t[k]] = next[t[k]] + way[t[(k + 1) % 3]] + way[t[(k + 2) % 3]];
			way.swap(next);
		}
		const auto Over = [&](const D3& p, const D3& n) {
			const D3 o = p + n * kOwnSkin;
			return own.Outward({ static_cast<float>(o.x), static_cast<float>(o.y), static_cast<float>(o.z) },
					   { static_cast<float>(-n.x), static_cast<float>(-n.y), static_cast<float>(-n.z) }, 2.0f * kOwnSkin) > 0.0f;
		};
		std::vector<std::uint8_t> over(body.pos.size());
		for (std::size_t v = 0; v < over.size(); ++v)
			over[v] = Over(D3(body.pos[v]), Damage::Detail::Unit(way[v]));
		// a place left alone among others that are over it (a fold) is over it too. 0.30.3: once, and only when nearly all are: a real gap of the own skin stays one
		for (int pass = 0; pass < 1; ++pass) {
			std::vector<std::uint32_t> with(over.size()), all(over.size());
			for (auto& t : body.tris)
				for (int k = 0; k < 3; ++k)
					all[t[k]] += 2, with[t[k]] += over[t[(k + 1) % 3]] + over[t[(k + 2) % 3]];
			for (std::size_t v = 0; v < over.size(); ++v)
				if (!over[v] && all[v] && with[v] * 10 >= all[v] * 9)
					over[v] = 1;
		}
		out.resize(body.tris.size());
		for (std::size_t t = 0; t < body.tris.size(); ++t) {
			const auto& T = body.tris[t];
			out[t] = over[T[0]] && over[T[1]] && over[T[2]];
		}
		return out;
	}
	// 0.30.3: ... a little less of it: the two skins overlap by a_rings triangles where the own one ends (a slit was seen between them under the arm)
	inline void Overlap(std::vector<std::uint8_t>& o_over, const Rule::Mesh& a_body, int a_rings)
	{
		for (int ring = 0; ring < a_rings; ++ring) {
			std::vector<std::uint8_t> edge(a_body.pos.size(), 0);
			for (std::size_t t = 0; t < o_over.size() && t < a_body.tris.size(); ++t)
				if (!o_over[t])
					for (auto v : a_body.tris[t])
						edge[v] = 1;
			for (std::size_t t = 0; t < o_over.size() && t < a_body.tris.size(); ++t)
				if (o_over[t] && std::ranges::any_of(a_body.tris[t], [&](auto v) { return edge[v] != 0; }))
					o_over[t] = 0;
		}
	}
	// 0.30.8 (his captures: the sky seen between the chest and the strap of a ruined iron armour): the body shown was what lies right behind a hole and
	// a little around it. From the side or from below one sees farther in, where the armour has no skin of its own. A place of the body is shown when it
	// is seen through what is gone (a_gone) and nothing that stays (a_stay) is in the way; one seen as much beside the whole armour is not ours to show.
	// a_not: triangles never shown (over the armour's own skin: they are not looked at, which saves most of the time)
	inline void ShowSeen(const HairFit::Surface& a_gone, const HairFit::Surface& a_stay, const Rule::Mesh& a_body, const std::vector<Rule::Vec3>& a_sunk,
		const std::vector<std::uint8_t>& a_not, int a_rays, int a_helpers, void (*a_quiet)(), std::vector<std::uint8_t>& o_show)
	{
		if (a_gone.Empty())
			return;
		const std::size_t         n = a_body.pos.size();
		std::vector<D3>           way(n);
		std::vector<std::uint8_t> ask(n, 0);
		for (std::size_t t = 0; t < a_body.tris.size(); ++t) {
			const auto& T = a_body.tris[t];
			const D3    p(a_body.pos[T[0]]), c = (D3(a_body.pos[T[1]]) - p).Cross(D3(a_body.pos[T[2]]) - p);
			for (auto v : T) {
				way[v] = way[v] + c;
				if (t >= a_not.size() || !a_not[t])
					ask[v] = 1;
			}
		}
		const int                 kRays = a_rays;
		constexpr float           kFar = 60.0f;
		std::vector<std::uint8_t> through(n, 0), free(n, 0);
		// 0.30.9: one look for each small patch of skin (1.5 units, facing the same way): a fine body (UBE: 29 000 places) took twice as long
		std::vector<std::uint32_t> head(n);
		{
			std::unordered_map<std::uint64_t, std::uint32_t> first;
			const auto                                       c = [](double x) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::floor(x / 1.5)) + 4096) & 0x1FFF; };
			for (std::uint32_t v = 0; v < n; ++v) {
				head[v] = v;
				if (!ask[v] || way[v].Len() < 1e-9)
					continue;
				const D3   w = Damage::Detail::Unit(way[v]);
				const auto side = static_cast<std::uint64_t>(std::lround((w.x + 1.0) * 1.5) * 16 + std::lround((w.y + 1.0) * 1.5) * 4 + std::lround((w.z + 1.0) * 1.5));
				head[v] = first.try_emplace(c(a_body.pos[v].x) | c(a_body.pos[v].y) << 13 | c(a_body.pos[v].z) << 26 | side << 39, v).first->second;
			}
		}
		// how many rays from each place in a_want go out: through what is gone (a_beside: neither through it nor stopped)
		const auto Count = [&](const std::vector<std::uint8_t>& a_want, bool a_beside, std::vector<std::uint8_t>& o_n) {
			std::atomic<std::size_t> next{ 0 };
			const auto               Some = [&]() {
            for (std::size_t from_; (from_ = next.fetch_add(256)) < n;)
                for (std::size_t v = from_; v < (std::min)(n, from_ + 256); ++v) {
                    if (!a_want[v] || head[v] != v || way[v].Len() < 1e-9)
                        continue;
                    const D3         w = Damage::Detail::Unit(way[v]);
                    const D3         x = Damage::Detail::Unit(std::fabs(w.z) < 0.9 ? w.Cross(D3(0, 0, 1)) : w.Cross(D3(1, 0, 0))), y = w.Cross(x);
                    const D3         o = D3(a_body.pos[v]) + (v < a_sunk.size() ? D3(a_sunk[v]) : D3()) + w * 0.05;
                    const HairFit::V from{ static_cast<float>(o.x), static_cast<float>(o.y), static_cast<float>(o.z) };
                    for (int r = 0; r < kRays; ++r) {  // over the half sphere it looks at, evenly (a spiral)
                        const double     up = 1.0 - 0.92 * (r + 0.5) / kRays, out = std::sqrt(1.0 - up * up), turn = r * 2.399963;
                        const D3         q = w * up + x * (out * std::cos(turn)) + y * (out * std::sin(turn));
                        const HairFit::V d{ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) };
                        if (a_gone.Hides(from, d, kFar) != a_beside && !a_stay.Hides(from, d, kFar))
                            ++o_n[v];
                    }
                }
			};
			std::vector<std::thread> more;
			for (int k = 0; k < a_helpers; ++k)
				more.emplace_back([&]() {
					if (a_quiet)
						a_quiet();
					Some();
				});
			Some();
			for (auto& x : more)
				x.join();
			for (std::size_t v = 0; v < n; ++v)
				o_n[v] = o_n[head[v]];
		};
		// a little farther along the skin, where nothing can be seen but through what is gone: the rays are few
		constexpr float    kMore = 8.0f;
		std::vector<float> dist;
		const auto         Spread = [&](auto&& a_from, auto&& a_may) {
			dist.assign(n, 1e9f);
			for (std::size_t v = 0; v < n; ++v)
				if (a_from(v))
					dist[v] = 0.0f;
			for (bool moved = true; moved;) {
				moved = false;
				for (const auto& T : a_body.tris)
					for (int k = 0; k < 3; ++k)
						for (int e = 1; e < 3; ++e) {
							const auto x = T[k], y = T[(k + e) % 3];
							if (dist[x] < kMore && dist[y] > 0.0f && a_may(y))
								if (const float d = dist[x] + static_cast<float>((D3(a_body.pos[x]) - D3(a_body.pos[y])).Len()); d < dist[y] && d <= kMore)
									dist[y] = d, moved = true;
						}
			}
		};
		Count(ask, false, through);
		Spread([&](std::size_t v) { return through[v] != 0; }, [](auto) { return true; });
		std::vector<std::uint8_t> near_(n, 0);
		for (std::size_t v = 0; v < n; ++v)
			if (dist[v] <= kMore)
				near_[head[v]] = 1;
		ask.swap(near_);
		Count(ask, true, free);
		// 0.30.9: the chest was seen a little by the collar or a sleeve before anything was gone: shown all the same. Not the groin, seen under a skirt, nor the arms, that may be under gloves
		float low = 1e9f, high = -1e9f;
		for (auto& q : a_body.pos)
			low = (std::min)(low, q.z), high = (std::max)(high, q.z);
		const float               hips = low + 0.62f * (high - low);
		std::vector<std::uint8_t> seen(n, 0);
		for (std::size_t v = 0; v < n; ++v)
			seen[v] = through[v] > 0 && through[v] * (a_body.pos[v].z > hips && std::fabs(a_body.pos[v].x) < 16.0f ? 3 : 1) > free[v];
		Spread([&](std::size_t v) { return seen[v] != 0; }, [&](auto v) { return free[v] == 0; });
		o_show.resize(a_body.tris.size(), 0);
		for (std::size_t t = 0; t < a_body.tris.size(); ++t) {
			const auto& T = a_body.tris[t];
			if ((seen[T[0]] || seen[T[1]] || seen[T[2]]) || (dist[T[0]] <= kMore && dist[T[1]] <= kMore && dist[T[2]] <= kMore))
				o_show[t] = 1;
		}
	}
	inline void TakeOff(const std::vector<std::uint8_t>& a_over, std::vector<std::uint8_t>& o_show)
	{
		for (std::size_t t = 0; t < o_show.size() && t < a_over.size(); ++t)
			if (a_over[t])
				o_show[t] = 0;
		if (std::ranges::none_of(o_show, [](auto v) { return v != 0; }))
			o_show.clear();
	}
	inline std::shared_ptr<std::vector<std::uint8_t>> OwnSkin(const Ask& a, Memory& mem)
	{
		if (!mem.ownSkin) {
			HairFit::Surface own;
			for (auto& p : a.parts)
				if (p.src->skin && p.src->pos.size() <= 65535) {
					std::vector<HairFit::V>   at;
					std::vector<HairFit::Tri> tris;
					for (auto& q : p.src->pos)
						at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
					for (auto& t : p.src->mesh.tris)
						tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
					own.Add(at, tris);
				}
			own.Build();
			mem.ownSkin = std::make_shared<std::vector<std::uint8_t>>(OverOwnSkin(own, *a.body));
		}
		return mem.ownSkin;
	}
	inline void HideOverOwnSkin(const Ask& a, Memory& mem, std::vector<std::uint8_t>& o_show) { TakeOff(*OwnSkin(a, mem), o_show); }

	template <class Load>
	Answer WorkIn(Ask& a, Load&& a_load, const std::vector<Material::Fix>& a_fixes)
	{
		Stage("0 start");
		Answer out;
		out.parts.resize(a.parts.size());
		if (a.weapon && a.boned) {
			std::vector<const Damage::Mesh*> m;
			std::vector<std::uint8_t>        nickable;
			for (auto& p : a.parts)
				m.push_back(&p.src->mesh), nickable.push_back(p.src->skin ? 0 : 1);
			auto r = Boned::Make(m, nickable, *a.weapon, *a.boned);
			for (std::size_t i = 0; i < r.parts.size(); ++i) {
				out.parts[i].touched = r.parts[i].touched;
				out.parts[i].r.mesh = std::move(r.parts[i].mesh);
				if (a.fresh)
					out.parts[i].falls = std::move(r.parts[i].falls), out.parts[i].fallsPart = std::move(r.parts[i].fallsPart);
			}
			out.fell = a.fresh && r.snapped;
			out.fallAt = r.at;
			return out;
		}
		if (a.weapon) {
			std::vector<const Damage::Mesh*> m;
			std::vector<std::uint8_t>        nickable;
			for (auto& p : a.parts) {
				m.push_back(&p.src->mesh);
				nickable.push_back(p.src->skin ? 0 : 1);
			}
			auto r = Weapon::Make(m, nickable, *a.weapon);
			for (std::size_t i = 0; i < r.parts.size(); ++i) {
				out.parts[i].touched = r.parts[i].touched;
				out.parts[i].r.mesh = std::move(r.parts[i].mesh);
				if (a.fresh)
					out.parts[i].falls = std::move(r.parts[i].falls);
			}
			out.fell = a.fresh && r.snapped;
			out.fallAt = r.at;
			out.shards = r.shards;
			return out;
		}
		for (auto& p : a.parts)
			p.src->Ready(a_load, a_fixes);
		if (a.warmOnly)
			return out;
		// 0.26.0 (idea 18): splitting and pushing in on a few threads more, as the places of step 2 (the same result)
		a.params.quiet = a.quiet;
		a.params.helpers = static_cast<int>((std::min)(1u, std::thread::hardware_concurrency() / 8));  // 0.27.1: one at most (his frames in fights)
		auto& mem = *a.memory;
		if (a.fresh && mem.landed.empty() && a.hits.size() > 1) {
			// nothing known of the older blows (a save loaded, a new body shape): what they took off fell long ago
			const Damage::Hit last = a.hits.back();
			a.hits.pop_back();
			a.fresh = false;
			WorkIn(a, a_load, a_fixes);
			a.fresh = true;
			a.hits.push_back(last);
		}
		std::uint64_t off = 1469598103934665603ull;
		for (auto& p : a.parts) {
			off = (off ^ 7) * 1099511628211ull;
			for (auto b : p.removed)
				off = (off ^ (b ? 1u : 0u)) * 1099511628211ull;
		}
		if (mem.off != off) {
			mem.off = off;
			mem.behind.clear();
			// a blow on what has come off since is asked again
			std::erase_if(mem.landed, [&](auto& x) { return x.second.part >= 0 && (x.second.part >= static_cast<int>(a.parts.size()) || !a.parts[static_cast<std::size_t>(x.second.part)].removed.empty()); });
		}
		// 0.37.1: other pieces under this one (put on, taken off): what its holes open on is asked again
		if (const auto print = a.under && !a.body && !a.openAll ? a.underPrint | 1 : 0; mem.underPrint != print) {
			mem.underPrint = print;
			mem.behind.clear();
			mem.layers = nullptr;
			mem.underPos.clear(), mem.underTris.clear();
			if (print) {
				D3 lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
				for (auto& p : a.parts)
					for (auto& q : p.src->pos) {
						lo = { (std::min)(lo.x, q.x), (std::min)(lo.y, q.y), (std::min)(lo.z, q.z) };
						hi = { (std::max)(hi.x, q.x), (std::max)(hi.y, q.y), (std::max)(hi.z, q.z) };
					}
				constexpr double kBy = 16.0;  // farther than LookBehind looks
				for (auto& m : *a.under) {
					std::vector<std::uint32_t> at(m.pos.size(), UINT32_MAX);
					for (auto& t : m.tris) {
						if (std::ranges::none_of(t, [&](auto v) {
								const auto& q = m.pos[v];
								return q.x > lo.x - kBy && q.y > lo.y - kBy && q.z > lo.z - kBy && q.x < hi.x + kBy && q.y < hi.y + kBy && q.z < hi.z + kBy;
							}))
							continue;
						std::array<std::uint32_t, 3> y{};
						for (int k = 0; k < 3; ++k) {
							if (at[t[k]] == UINT32_MAX)
								at[t[k]] = static_cast<std::uint32_t>(mem.underPos.size()), mem.underPos.emplace_back(m.pos[t[k]]);
							y[k] = at[t[k]];
						}
						mem.underTris.push_back(y);
					}
				}
			}
		}
		Stage("ready");  // 0.27.9: local_bench only
		// 1. where each blow landed
		std::vector<std::vector<Damage::Hit>> hits(a.parts.size());
		std::vector<std::vector<Landed>>      on(a.parts.size());
		decltype(mem.landed)                  kept;
		for (auto& h : a.hits) {
			const auto  print = Print(h.pos, h.weapon);
			const auto  it = std::ranges::find_if(mem.landed, [&](auto& x) { return x.first == print; });
			const auto  l = it != mem.landed.end() && it->second.part < static_cast<int>(a.parts.size()) ? it->second : Land(a.parts, h);
			kept.emplace_back(print, l);
			const bool last = &h == &a.hits.back();
			if (last)
				out.struck = l.part < 0 ? -1 : l.material;
			if (l.part < 0)
				continue;
			hits[l.part].push_back(h);
			on[l.part].push_back(l);
		}
		mem.landed = std::move(kept);

		double                        total = 0.0, gone = 0.0;
		std::vector<Damage::Mesh>     base(a.parts.size());
		std::vector<Damage::Result>   result(a.parts.size());
		std::vector<std::vector<Damage::Site>> sites(a.parts.size());
		auto                          area = [](const std::vector<D3>& p, const auto& T) {
            double s = 0;
            for (auto& t : T)
                s += (p[t[1]] - p[t[0]]).Cross(p[t[2]] - p[t[0]]).Len() / 2;
            return s;
		};
		for (std::size_t i = 0; i < a.parts.size(); ++i) {
			const auto& s = *a.parts[i].src;
			const auto& rem = a.parts[i].removed;
			if (!s.skin)
				total += area(s.pos, s.mesh.tris);
			if (hits[i].empty())
				continue;
			auto& m = base[i];
			m.stride = s.mesh.stride;
			m.desc = s.mesh.desc;
			m.raw = s.mesh.raw;
			for (std::size_t t = 0; t < s.mesh.tris.size(); ++t)
				if (rem.empty() || !rem[t]) {
					m.tris.push_back(s.mesh.tris[t]);
					m.material.push_back(s.mesh.material[t]);
					if (!s.mesh.grain.empty())
						m.grain.push_back(s.mesh.grain[t]);
					m.part.push_back(static_cast<std::uint32_t>(t));
				}
			std::size_t next = 0;
			sites[i] = Damage::Sites(hits[i], [&](D3& p, D3& n, int& k) {
				const auto& l = on[i][next++];
				p = l.pos;
				n = l.normal;
				k = l.material;
				return true;
			});
			Damage::Edges(m, s.pos, sites[i]);
		}
		Stage("1 landed");  // 0.27.9: local_bench only
		// 2. which of them may open: something must be seen through the hole
		for (std::size_t i = 0; i < a.parts.size(); ++i) {
			if (sites[i].empty())
				continue;
			std::vector<std::uint8_t> may(sites[i].size(), 1);
			// 0.25.0: what every place of it asks about, made once; then the places, on a few threads (nothing of one depends on another)
			if (a.body && !a.openAll && a.body->pos.size() <= 65535) {
				if (!mem.flesh) {
					mem.flesh = std::make_shared<HairFit::Surface>();
					std::vector<HairFit::V>   at;
					std::vector<HairFit::Tri> tris;
					for (auto& q : a.body->pos)
						at.push_back({ q.x, q.y, q.z });
					for (auto& t : a.body->tris)
						tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
					mem.flesh->Add(at, tris);
					mem.flesh->Build();
				}
				if (mem.bodyPos.size() != a.body->pos.size()) {
					mem.bodyPos.clear(), mem.bodyTris.clear();
					for (auto& q : a.body->pos)
						mem.bodyPos.emplace_back(q);
					for (auto& t : a.body->tris)
						mem.bodyTris.push_back({ t[0], t[1], t[2] });
				}
			}
			// 0.30.9 (study of his 9 634 gauntlets, boots, helmets and small pieces: boots of 25 000 triangles took 38 s for twelve blows): without a body too
			if (!a.openAll) {
				if (!mem.layers) {
					mem.layers = std::make_shared<HairFit::Surface>();
					std::vector<HairFit::V>   at;
					std::vector<HairFit::Tri> tris;
					for (auto& q : a.parts) {
						if (q.src->pos.size() > 65535)
							continue;
						at.clear(), tris.clear();
						for (auto& x : q.src->pos)
							at.push_back({ static_cast<float>(x.x), static_cast<float>(x.y), static_cast<float>(x.z) });
						for (auto& x : q.src->mesh.tris)
							tris.push_back({ static_cast<std::uint16_t>(x[0]), static_cast<std::uint16_t>(x[1]), static_cast<std::uint16_t>(x[2]) });
						mem.layers->Add(at, tris);
					}
					if (!mem.underTris.empty())  // 0.37.1
						AddUnder(mem, *mem.layers);
					mem.layers->Build();
				}
			}
			if (mem.behind.size() > 6000)  // 400 before: a badly beaten piece asks more than a thousand: they were all worked out again at each blow
				mem.behind.clear();
			std::mutex lock;
			const auto One = [&](std::size_t k) {
				auto& site = sites[i][k];
				// 0.25.0 (his question: the skin misshapen under what came off): a dent pushed the flesh in with it, by as much, and the hole then showed it
				// beaten like the plate. The plate stops against the body instead, and presses it by kPress at most
				if (a.body && !a.openAll && a.body->pos.size() <= 65535) {
					const auto  V_ = [](const D3& q) { return HairFit::V{ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) }; };
					const float gap = mem.flesh->Empty() ? 99.0f : mem.flesh->Nearest(V_(site.pos + site.normal * 3.0), V_(site.normal * -1.0), 0.0f, 25.0f) - 3.0f;
					if (gap < 22.0f)
						site.room = (std::min)(site.room, static_cast<double>((std::max)(gap, 0.0f)) + kPress + 0.6);
				}
				// the armour's own skin under it: it is not pressed through
				for (std::size_t j = 0; j < a.parts.size(); ++j)
					if (a.parts[j].src->skin && !a.openAll)
						for (int r = 0; r < 7; ++r) {  // around it too: a body is not flat
							const D3 side = site.along * (r ? 1.7 * std::cos(r * 1.0471976) : 0.0) + site.normal.Cross(site.along) * (r ? 1.7 * std::sin(r * 1.0471976) : 0.0);
							site.room = (std::min)(site.room, Clearance(*a.parts[j].src, site.pos + side, site.normal));
						}
				if (a.openAll || Damage::Detail::ShapeOf(site, a.params, true).cutLong <= 0)
					return;
				// 0.13.0: too big to open, it opens less (it used to close again)
				may[k] = 0;
				// by steps that do not depend on the last blow: a step that was open is asked again, and is open again
				// 0.25.0: a place with nothing behind it at all, neither another layer nor the body, opens at no step: asked once, by a few rays
				if (mem.layers && (!a.body || mem.flesh)) {
					const auto V_ = [](const D3& q) { return HairFit::V{ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) }; };
					bool       any = false;
					for (int r = 0; r < 13 && !any; ++r) {
						const double at = r < 7 ? 1.2 : 2.8;
						const D3     side = r ? site.along * (at * std::cos(r * 1.0471976)) + site.normal.Cross(site.along) * (at * std::sin(r * 1.0471976)) : D3();
						const auto   o = V_(site.pos + side + site.normal * 1.0), d = V_(site.normal * -1.0);
						any = mem.layers->Nearest(o, d, 1.15f, 10.5f) < 10.5f || (a.body && mem.flesh->Nearest(o, d, 0.0f, 12.5f) < 12.5f);
					}
					if (!any)
						return;
				}
				// 0.25.0: every other step, always the same ones: what is open must not depend on the blows before (a save loaded again)
				for (int step = static_cast<int>(std::floor(std::log((std::max)(0.5f, site.All())) / std::log(1.09) + 1e-6)); step >= -8; --step) {
					if (step % 2 != 0)
						continue;
					site.give = (std::min)(1.0, std::pow(1.09, step) / (std::max)(0.01f, site.All()));
					if (Damage::Detail::ShapeOf(site, a.params, true).cutLong <= 0)
						break;
					const auto& seen = Look(a, mem, base[i], site, i, lock);
					if (!seen.open)
						continue;
					std::scoped_lock l(lock);
					may[k] = 1;
					if (!seen.show.empty()) {
						out.show.resize(seen.show.size(), 0);
						for (std::size_t t = 0; t < out.show.size(); ++t)
							out.show[t] |= seen.show[t];
					}
					break;
				}
				if (!may[k])
					site.give = 1.0;
			};
			{
				std::atomic<std::size_t> next{ 0 };
				const auto               Some = [&]() {
                    for (std::size_t k; (k = next++) < sites[i].size();)
                        One(k);
				};
				std::vector<std::thread> more;
				const auto               n = (std::min)({ std::size_t{ 2 }, sites[i].size() / 3, static_cast<std::size_t>(std::thread::hardware_concurrency() / 6) });  // 0.27.1: 2, not 3
				for (std::size_t k = 0; k < n; ++k)
					more.emplace_back([&]() {
						if (a.quiet)
							a.quiet();
						Some();
					});
				Some();
				for (auto& x : more)
					x.join();
			}
			Stage("2 may open");
			// 3. the mesh as it is now
			auto& o = out.parts[i];
			// 0.30.10 (his log: the Shinobi suit of UBE, 49 888 triangles made 67 000: more than one list of the game holds; it was never cut again): a
			// heavy part is refined less
			auto part = a.params;
			if (const auto n = static_cast<int>(base[i].tris.size()); n > 30000)
				part.maxNew = (std::min)(part.maxNew, (std::max)(600, (62000 - n) * 10 / 18));
			o.r = Damage::Build(base[i], sites[i], part, may);
			// ... and less again for as long as it is too much
			while (o.r.mesh.tris.size() > 62000 && part.maxNew > 300) {
				part.maxNew /= 2;
				o.r = Damage::Build(base[i], sites[i], part, may);
			}
			Stage("3 build");
			o.touched = true;
			const auto p = Damage::Positions(o.r.mesh);
			gone += area(p, o.r.gone);
			for (std::size_t k = 0; k < o.r.sites.size(); ++k) {
				const auto& s = o.r.sites[k];
				if (!s.open || s.removed == 0)
					continue;
				const auto shape = Damage::Detail::ShapeOf(s, a.params, true);
				out.holes.push_back({ s.pos, static_cast<float>((std::max)(shape.cutLong, shape.cutWide)), static_cast<int>(i) });
				if (s.chunk <= 0 || s.burnt)
					continue;
				// a piece falls when the hole is made, then each time it has grown well
				float& was = mem.fallen.try_emplace((static_cast<std::uint64_t>(i) << 32) | s.seed, 0.0f).first->second;
				if (s.chunk > was + (was > 0 ? 1.3f : 0.0f)) {
					if (a.fresh) {
						out.fell = true;
						out.fallAt = s.pos;
						out.fellOf = s.material;
						for (std::size_t t = 0; t < o.r.gone.size(); ++t)
							if (o.r.goneSite[t] == k) {
								o.falls.push_back(o.r.gone[t]);
								o.fallsPart.push_back(o.r.gonePart[t]);
							}
					}
					was = s.chunk;
				}
			}
		}
		out.gone = total > 0 ? static_cast<float>(gone / total) : 0.0f;
		auto Touch = [&](std::size_t j) {
			const auto& src = *a.parts[j].src;
			auto&       o = out.parts[j];
			if (o.touched)
				return;
			o.touched = true;
			o.r.mesh.stride = src.mesh.stride;
			o.r.mesh.desc = src.mesh.desc;
			o.r.mesh.raw = src.mesh.raw;
			o.r.own = src.pos.size();
			for (std::size_t t = 0; t < src.mesh.tris.size(); ++t)
				if (a.parts[j].removed.empty() || !a.parts[j].removed[t]) {
					o.r.mesh.tris.push_back(src.mesh.tris[t]);
					o.r.mesh.material.push_back(src.mesh.material[t]);
					o.r.mesh.part.push_back(static_cast<std::uint32_t>(t));
				}
			o.r.rim = o.r.mesh.tris.size();
		};
		Stage("holes listed");  // 0.27.9: local_bench only
		// 0.23.0: where each spell touched, the places close together as one
		{
			std::vector<Damage::Tint> all;
			for (std::size_t i = 0; i < a.parts.size(); ++i)
				for (std::size_t h = 0; h < hits[i].size(); ++h) {
					const auto& x = hits[i][h];
					if (x.weapon < Damage::kFire || x.weapon > Damage::kRot)
						continue;
					const auto& l = on[i][h];
					auto        at = std::ranges::find_if(all, [&](auto& t) { return t.element == x.weapon && t.normal.Dot(l.normal) > 0.2 && (t.pos - l.pos).Len() < 4.5; });
					if (at != all.end())
						at->energy = (std::min)(12.0f, at->energy + x.energy);
					else
						all.push_back({ l.pos, l.normal, x.energy, x.weapon });
				}
			std::ranges::sort(all, [](auto& x, auto& y) { return x.energy > y.energy; });
			// 0.24.0 (his test: shadow never seen): each element's strongest place first, then the second ones: none hides another
			{
				std::array<int, 32>                         of{};
				std::vector<std::pair<int, Damage::Tint>> ranked;
				for (auto& t : all)
					ranked.emplace_back(of[t.element & 31]++, t);
				std::ranges::stable_sort(ranked, [](auto& x, auto& y) { return x.first < y.first; });
				for (std::size_t k = 0; k < all.size(); ++k)
					all[k] = ranked[k].second;
			}
			out.spells.resize(a.parts.size());
			for (std::size_t j = 0; j < a.parts.size(); ++j)
				if (!a.parts[j].src->skin)
					for (auto& t : all)
						if (out.spells[j].size() < 16 && std::ranges::any_of(a.parts[j].src->pos, [&](auto& p) { return (t.pos - p).Dot(t.pos - p) < 64.0; }))
							out.spells[j].push_back(t);
		}
		// the marks of fire and lightning, on every part they reach
		std::vector<Damage::Tint> tints;
		for (std::size_t i = 0; i < a.parts.size(); ++i)
			for (std::size_t h = 0; h < hits[i].size(); ++h)
				if (hits[i][h].weapon == Damage::kFire || hits[i][h].weapon == Damage::kShock || hits[i][h].weapon == Damage::kAcid || hits[i][h].weapon == Damage::kRot ||
					(a.grime && (hits[i][h].weapon == Damage::kBlunt || hits[i][h].weapon == Damage::kBlade || hits[i][h].weapon == Damage::kPierce)))
					tints.push_back({ on[i][h].pos, on[i][h].normal, hits[i][h].energy, hits[i][h].weapon });
		for (std::size_t j = 0; j < a.parts.size() && !tints.empty(); ++j) {
			const auto& src = *a.parts[j].src;
			if (src.skin || !(a.scorch || a.grime || src.mesh.Has(5)))
				continue;
			if (std::ranges::none_of(src.pos, [&](auto& p) { return std::ranges::any_of(tints, [&](auto& t) { return (t.pos - p).Len() < 9.0; }); }))
				continue;
			Touch(j);
			if (Damage::AddColours(out.parts[j].r.mesh))
				Damage::Paint(out.parts[j].r.mesh, tints);
		}
		Stage("spells");  // 0.27.9: local_bench only
		// 0.18.1: the cracks of bone are dark lines
		for (auto& o : out.parts) {
			if (!o.touched || std::ranges::none_of(o.r.sites, [](auto& s) { return s.material == Material::kBone || s.cold > 0.0f; }))
				continue;
			if ((a.scorch || a.grime || o.r.mesh.Has(5)) && Damage::AddColours(o.r.mesh))
				Damage::PaintCracks(o.r.mesh, o.r.sites, a.params);
		}
		// the other 3D parts there (a layer under it, an ornament on it) go in with it, by the same amount
		for (std::size_t j = 0; j < a.parts.size(); ++j) {
			const auto& src = *a.parts[j].src;
			if (src.skin || a.openAll)
				continue;  // the armour's own skin is never changed: the dent stops above it (Clearance)
			auto& o = out.parts[j];
			auto  place = [&](std::size_t v) { return o.touched ? D3(Rule::ReadPosition(&o.r.mesh.raw[v * o.r.mesh.stride])) : src.pos[v]; };
			std::vector<std::pair<std::size_t, D3>> moves;
			const std::size_t                       n = o.touched ? o.r.mesh.Count() : src.pos.size();
			for (std::size_t i = 0; i < a.parts.size(); ++i) {
				if (i == j || !out.parts[i].touched)
					continue;
				for (auto& s : out.parts[i].r.sites)
					for (std::size_t v = 0; v < n; ++v) {
						const D3 p = place(v), away = p - s.pos;
						if (away.Dot(away) > 200.0)
							continue;
						if (const D3 d = Damage::Beside(s, a.params, s.open, p); d.Len() > 0.005)
							moves.emplace_back(v, d);
					}
			}
			if (moves.empty())
				continue;
			Touch(j);
			std::map<std::size_t, D3> most;
			for (auto& [v, d] : moves)
				if (auto& m = most[v]; d.Len() > m.Len())
					m = d;
			for (auto& [v, d] : most) {
				const D3 p = place(v) + d;
				Rule::WritePosition(&o.r.mesh.raw[v * o.r.mesh.stride], static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
			}
		}
		Stage("bone cracks");  // 0.27.9: local_bench only
		// 0.26.0 (his test of the 0.26.0: holes that look empty, dark; tools\hole_test: through the holes of 12 armours of his game, 22 % of the rays met
		// the back of a layer, the body being behind it two times in three, most often less than 3 units behind the hole). Many armours are made of two
		// sheets: the outside, and a lining turned to the body right behind it. A blow cut the outside only when the lining was another 3D part or another
		// matter; the lining's back was then seen in the hole, drawn dark as an inside. What lies right behind an open hole and is turned to the body goes
		// with it, a little wider than the hole (the rest of it stays hidden behind the plate). Never the armour's own skin, nor what faces outward
		// (a layer under the armour, chain mail under a plate: seen in the hole as before)
		// TRIAL, OFF (14/12, tools\hole_test): the dark inside went from 10.5 to 9.2 % of the rays through the holes of his armours, but the world seen
		// through went from 3.4 to 4.2 % on 30 others. Built with /DPAD_LINING_CUT only, to compare
#ifdef PAD_LINING_CUT
		if (!a.openAll)
#else
		if (false)
#endif
			for (std::size_t i = 0; i < out.parts.size(); ++i)
				for (auto& s : out.parts[i].r.sites) {
					if (!s.open || s.removed == 0)
						continue;
					const auto   f = Damage::Detail::ShapeOf(s, a.params, true);
					const double L = (std::max)(f.cutLong, 0.3) * (1.25 + f.ragged), W = (std::max)(f.cutWide > 0 ? f.cutWide : f.cutLong, 0.3) * (1.25 + f.ragged);
					const D3     side = s.normal.Cross(s.along);
					for (std::size_t j = 0; j < out.parts.size(); ++j) {
						if (a.parts[j].src->skin)
							continue;
						auto&      o = out.parts[j];
						const auto& src = *a.parts[j].src;
						// a quick look first: anything of it near enough at all
						if (std::ranges::none_of(src.pos, [&](const D3& q) { return (q - s.pos).Dot(q - s.pos) < (L + 4.0) * (L + 4.0) + (W + 4.0) * (W + 4.0); }))
							continue;
						Touch(j);
						const auto                                 p = Damage::Positions(o.r.mesh);
						const std::size_t                          end = j == i ? o.r.rim : o.r.mesh.tris.size();  // the rim of a cut is not a lining
						std::vector<std::uint8_t>                  drop(o.r.mesh.tris.size(), 0);
						std::size_t                                n = 0;
						for (std::size_t t = 0; t < end; ++t) {
							const auto& T = o.r.mesh.tris[t];
							const D3    c = (p[T[0]] + p[T[1]] + p[T[2]]) * (1.0 / 3.0), up = (p[T[1]] - p[T[0]]).Cross(p[T[2]] - p[T[0]]);
							const double deep = (c - s.pos).Dot(s.normal);
							if (deep > 0.3 || deep < -3.5 || up.Dot(s.normal) > -0.2 * up.Len())
								continue;  // not right behind, or not turned to the body
							const bool in = std::ranges::any_of(T, [&](auto v) {
								const D3     d = p[v] - s.pos;
								const double x = d.Dot(s.along) / L, y = d.Dot(side) / W;
								return x * x + y * y < 1.0;
							});
							if (in)
								drop[t] = 1, ++n;
						}
						if (!n)
							continue;
						auto&       m = o.r.mesh;
						const bool  grain = m.grain.size() == m.tris.size();
						std::size_t k = 0;
						for (std::size_t t = 0; t < m.tris.size(); ++t)
							if (!drop[t]) {
								m.tris[k] = m.tris[t], m.material[k] = m.material[t], m.part[k] = m.part[t];
								if (grain)
									m.grain[k] = m.grain[t];
								++k;
							}
						o.r.rim -= static_cast<std::size_t>(std::ranges::count(drop.begin(), drop.begin() + static_cast<std::ptrdiff_t>((std::min)(o.r.rim, drop.size())), std::uint8_t{ 1 }));
						m.tris.resize(k), m.material.resize(k), m.part.resize(k);
						if (grain)
							m.grain.resize(k);
					}
				}
		auto Lined = [](const Damage::Site& s) { return s.chunk > 0 && s.removed > 0 && (!s.burnt || s.material == Material::kCloth || (s.material == Material::kMetal && s.chunk > 3.2f)) && s.material != Material::kFur; };
		Stage("insides 0.26.0");  // 0.27.9: local_bench only
		// 0.20.1: cloth too (his capture: the world seen through a robe, between the legs), and as far as the other side of a skirt
		// the inside of a plate is drawn where a piece went: through the hole one sees metal, not the world behind (0.13.0)
		std::vector<std::size_t> linedFrom(out.parts.size(), SIZE_MAX);  // 0.27.0: where each part's insides begin
		for (std::size_t j = 0; j < out.parts.size(); ++j) {
			auto& o = out.parts[j];
			// 0.21.0 (his videos of the 0.20.1: black patches with broken edges spreading over mail under fire): faces the game draws on both
			// sides already had an inside; ours lay on them, lit from the wrong way
			if (!o.touched || a.openAll || a.parts[j].src->twoSided || std::ranges::none_of(o.r.sites, [&](auto& s) { return Lined(s); }))
				continue;
			auto&             m = o.r.mesh;
			linedFrom[j] = m.tris.size();
			if (a.scorch || a.grime || m.Has(5))
				Damage::AddColours(m);
			std::unordered_map<std::uint32_t, std::uint32_t> turned;
			const auto        p = Damage::Positions(m);
			const std::size_t n = o.r.rim;
			// only where the author drew no inside: two faces at the same place would flicker
			std::vector<std::uint64_t> at(p.size());
			for (std::size_t v = 0; v < p.size(); ++v)
				at[v] = (static_cast<std::uint64_t>(std::llround(p[v].x * 50) & 0x1FFFFF) << 42) | (static_cast<std::uint64_t>(std::llround(p[v].y * 50) & 0x1FFFFF) << 21) |
				        static_cast<std::uint64_t>(std::llround(p[v].z * 50) & 0x1FFFFF);
			auto key = [&](const std::array<std::uint32_t, 3>& T) {
				std::array<std::uint64_t, 3> k{ at[T[0]], at[T[1]], at[T[2]] };
				std::ranges::sort(k);
				return (k[0] * 1099511628211ull ^ k[1]) * 1099511628211ull ^ k[2];
			};
			std::unordered_map<std::uint64_t, int> faces;
			for (std::size_t t = 0; t < n; ++t)
				++faces[key(m.tris[t])];
			for (std::size_t t = 0; t < n && m.tris.size() < 60000; ++t) {
				const auto T = m.tris[t];
				if (faces[key(T)] > 1)
					continue;
				const D3   c = (p[T[0]] + p[T[1]] + p[T[2]]) * (1.0 / 3.0);
				const D3   u = p[T[1]] - p[T[0]], w = p[T[2]] - p[T[0]], out_ = Damage::Detail::Unit(u.Cross(w));
				if (std::ranges::none_of(o.r.sites, [&](auto& s) {
						if (!Lined(s))
							return false;
						const double deep = (c - s.pos).Dot(s.normal);
						if (s.material != Material::kCloth && (s.pos - c).Len() < 9.0 + s.chunk && deep < 0.5)
							return true;  // 0.23.0: else the far side below, whatever it is made of (his capture: the grass seen through a leather skirt)
						// cloth: the far side only, the one whose inside looks at the hole. Near the hole, inside faces came out of the seams
						return deep < -3.0 && deep > -40.0 && out_.Dot(s.normal) < -0.2 && (c - s.pos - s.normal * deep).Len() < 10.0 + s.chunk;
					}))
					continue;
				// 0.23.0 (his capture: a white glare in the hole): they had the outside's normals, lit by the sun behind them. Corners of their own,
				// turned to the inside, dark as it is in there
				std::array<std::uint32_t, 3> own{ T[0], T[1], T[2] };
				if (m.Count() + 3 < 60000)
					for (auto& v : own) {
						auto [it, fresh] = turned.try_emplace(v, static_cast<std::uint32_t>(m.Count()));
						if (fresh) {
							const std::vector<std::uint8_t> one(m.raw.begin() + static_cast<std::ptrdiff_t>(v * m.stride), m.raw.begin() + static_cast<std::ptrdiff_t>((v + 1) * m.stride));
							m.raw.insert(m.raw.end(), one.begin(), one.end());
							auto* q = &m.raw[static_cast<std::size_t>(it->second) * m.stride];
							if (m.Has(3))
								for (int k = 0; k < 3; ++k)
									q[m.At(3) + k] = static_cast<std::uint8_t>(255 - q[m.At(3) + k]);
							if (m.Has(5))
								for (int k = 0; k < 3; ++k)
									q[m.At(5) + k] = static_cast<std::uint8_t>(q[m.At(5) + k] * 0.38);
						}
						v = it->second;
					}
				m.tris.push_back({ own[0], own[2], own[1] });
				m.material.push_back(m.material[t]);
				m.part.push_back(m.part[t]);
			}
		}
		const auto seen = out.show;  // 0.24.0: what is right behind a hole
		Stage("cloth");  // 0.27.9: local_bench only
		// 0.20.1: the body lent under the holes, whole around them (Rule::FillBody)
		// also where another layer was seen straight behind a hole: looked at from the side, one saw past it
		if (a.body && a.fillBody && (std::ranges::any_of(out.show, [](auto v) { return v != 0; }) ||
										(!out.holes.empty() && std::ranges::none_of(a.parts, [](auto& p) { return p.src->skin; })))) {
			std::vector<Rule::Mesh>                store(a.parts.size());
			std::vector<Rule::Shape3D>             in;
			std::vector<std::vector<std::uint8_t>> sel;
			for (std::size_t j = 0; j < a.parts.size(); ++j) {
				const auto&                               s = *a.parts[j].src;
				const auto&                               o = out.parts[j];
				std::vector<std::array<std::uint32_t, 3>> tris;
				const bool                                cut = o.touched && !o.r.gone.empty();
				std::size_t                               stay = 0;
				if (cut) {
					tris.assign(o.r.mesh.tris.begin(), o.r.mesh.tris.begin() + static_cast<std::ptrdiff_t>(o.r.rim));
					stay = tris.size();
					tris.insert(tris.end(), o.r.gone.begin(), o.r.gone.end());
				} else {
					for (std::size_t t = 0; t < s.mesh.tris.size(); ++t)
						if (a.parts[j].removed.empty() || !a.parts[j].removed[t])
							tris.push_back(s.mesh.tris[t]);
				}
				store[j] = Plain(tris, cut ? Damage::Positions(o.r.mesh) : s.pos);
				in.push_back({ &store[j], s.skin, false, false });
				sel.emplace_back(cut ? tris.size() : 0, std::uint8_t{ 0 });
				if (cut)
					std::fill(sel.back().begin() + static_cast<std::ptrdiff_t>(stay), sel.back().end(), std::uint8_t{ 1 });
			}
			Rule::FillBody(in, sel, *a.body, out.show);
		}
		Stage("body: FillBody");
		// the body lent under the holes goes in with the dents: it must not come out through them
		if (a.body) {
			// 0.23.0: nor through the armour itself, when its shape is not quite the body's (Inside: worked out once)
			if (mem.inside.size() != a.body->pos.size())
				mem.inside = Inside(a.parts, *a.body, &mem.limit, &mem.outside, &mem.way);
			out.sunk = mem.inside;
			Stage("body: Inside");
			// 0.24.0: what would still come out beside the armour is not drawn, but right behind a hole
			// 0.25.0 (his test: some places empty): nor within five units of one, for it is looked at from the side too; and only what is outside by all
			// its corners. Where the whole armour shows nothing (2), one corner is enough
			if (mem.outside.size() == a.body->pos.size()) {
				std::vector<D3> by;
				for (std::size_t t = 0; t < seen.size(); ++t)
					if (seen[t])
						by.push_back(D3(a.body->pos[a.body->tris[t][0]]));
				for (auto& h : out.holes)
					by.push_back(h.pos);
				for (std::size_t t = 0; t < out.show.size(); ++t) {
					if (!out.show[t] || (t < seen.size() && seen[t]))
						continue;
					const auto& tri = a.body->tris[t];
					const bool  bare = std::ranges::any_of(tri, [&](auto v) { return mem.outside[v] == 2; });
					if (!bare && !std::ranges::all_of(tri, [&](auto v) { return mem.outside[v] != 0; }))
						continue;
					const D3 at(a.body->pos[tri[0]]);
					if (bare || std::ranges::none_of(by, [&](auto& p) { const D3 d = p - at; return d.Dot(d) < 25.0; }))
						out.show[t] = 0;
				}
			}
		}
#ifndef PAD_NO_RIM_BODY
		Stage("body: outside check");  // 0.27.9: local_bench only
		// 0.27.5 (his test of the 0.27.4, Wind Ruler, front hole looked at from the side: "as if a part of the body did not exist"): the body was shown
		// under the hole only; looked at slantwise, one sees past the hole's edge, between the plate left and the flesh, and there was the inside of the
		// armour. The skin under the plate goes on for kRimBody units around what is shown (under the plate: hidden from the front), before the flesh
		// is pressed and smoothed below, so that it is pressed like the rest
		if (a.body && std::ranges::any_of(out.show, [](auto v) { return v != 0; })) {
			constexpr float    kRimBody = 8.0f;
			const auto&        B = *a.body;
			std::vector<float> dist(B.pos.size(), 1e9f);
			for (std::size_t t = 0; t < out.show.size() && t < B.tris.size(); ++t)
				if (out.show[t])
					for (auto v : B.tris[t])
						dist[v] = 0.0f;
			const auto len = [&](std::uint32_t x, std::uint32_t y) {
				const float dx = B.pos[x].x - B.pos[y].x, dy = B.pos[x].y - B.pos[y].y, dz = B.pos[x].z - B.pos[y].z;
				return std::sqrt(dx * dx + dy * dy + dz * dz);
			};
			for (bool moved = true; moved;) {  // along the skin, not through the air: the other arm stays out
				moved = false;
				for (const auto& T : B.tris)
					for (int k = 0; k < 3; ++k)
						for (int e = 1; e < 3; ++e) {
							const auto x = T[k], y = T[(k + e) % 3];
							if (dist[x] < kRimBody)
								if (const float d = dist[x] + len(x, y); d < dist[y] && d <= kRimBody)
									dist[y] = d, moved = true;
						}
			}
			const bool knowOut = mem.outside.size() == B.pos.size();
			for (std::size_t t = 0; t < out.show.size() && t < B.tris.size(); ++t)
				if (!out.show[t] && std::ranges::all_of(B.tris[t], [&](auto v) { return dist[v] <= kRimBody && (!knowOut || mem.outside[v] == 0); }))
					out.show[t] = 1;  // under the armour all round: it never comes out beside it
		}
#endif
		if (a.body && a.fillSeen && !a.openAll) {
			HairFit::Surface lost, stay;
			bool             any = false;
			for (std::size_t j = 0; j < a.parts.size(); ++j) {
				const auto&               s = *a.parts[j].src;
				const auto&               o = out.parts[j];
				std::vector<HairFit::V>   at, atSource;
				std::vector<HairFit::Tri> went, left;
				const auto                Put = [](const std::vector<D3>& p, std::vector<HairFit::V>& x) {
                    for (auto& q : p)
                        x.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
				};
				const auto T = [](auto& t) { return HairFit::Tri{ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) }; };
				if (s.pos.size() <= 65535) {
					Put(s.pos, atSource);
					if (!s.skin)
						for (std::size_t t = 0; t < s.mesh.tris.size() && t < a.parts[j].removed.size(); ++t)
							if (a.parts[j].removed[t])
								went.push_back(T(s.mesh.tris[t]));
					if (!went.empty())
						lost.Add(atSource, went), any = true;
				}
				if (o.touched) {
					const auto p = Damage::Positions(o.r.mesh);
					if (p.size() > 65535)
						continue;
					Put(p, at);
					for (std::size_t t = 0; t < o.r.mesh.tris.size() && t < o.r.rim; ++t)
						left.push_back(T(o.r.mesh.tris[t]));
					went.clear();
					if (!s.skin)
						for (auto& t : o.r.gone)
							went.push_back(T(t));
					if (!went.empty())
						lost.Add(at, went), any = true;
					stay.Add(at, left);
				} else if (s.pos.size() <= 65535) {
					for (std::size_t t = 0; t < s.mesh.tris.size(); ++t)
						if (t >= a.parts[j].removed.size() || !a.parts[j].removed[t])
							left.push_back(T(s.mesh.tris[t]));
					stay.Add(atSource, left);
				}
			}
			if (any) {
				lost.Build(), stay.Build();
				ShowSeen(lost, stay, *a.body, out.sunk, *OwnSkin(a, mem), a.rank == 2 ? 12 : 24, a.params.helpers, a.quiet, out.show);
			}
			Stage("body: seen");
		}
		if (a.body && std::ranges::any_of(out.show, [](auto v) { return v != 0; })) {
			std::vector<std::uint8_t> used(a.body->pos.size(), 0);
			std::vector<std::pair<const Damage::Site*, Damage::Detail::Shape>> pushes;
			for (auto& o : out.parts)
				for (auto& s : o.r.sites)
					pushes.emplace_back(&s, Damage::Detail::ShapeOf(s, a.params, s.open));
			for (std::size_t t = 0; t < out.show.size(); ++t)
				if (out.show[t])
					for (auto v : a.body->tris[t])
						used[v] = 1;
			std::vector<Rule::Vec3> press(used.size()), soft;
			for (std::size_t v = 0; v < used.size(); ++v) {
				if (!used[v])
					continue;
				D3 most;
				for (auto& [s, shape] : pushes) {
					// 0.25.0 (he saw it on the whole figure: the arms bent outward): the skin of the side that was struck only. A limb is thinner than a
					// dent reaches: its other side was pushed too, out of the arm
					const double faces = v < mem.way.size() ? s->normal.Dot(D3(mem.way[v])) : 1.0;
					if (faces <= 0.15)
						continue;
					if (const D3 d = Damage::Under(*s, shape, D3(a.body->pos[v])) * (std::min)(1.0, (faces - 0.15) * 2.0); d.Len() > most.Len())
						most = d;
				}
				if (const double l = most.Len(); l > kPress)
					most = most * (kPress / l);
				press[v] = { static_cast<float>(most.x), static_cast<float>(most.y), static_cast<float>(most.z) };
			}
			// 0.25.0: flesh gives softly: the print of the plate's edges goes out of it
			for (int pass = 0; pass < 6; ++pass) {
				soft = press;
				std::vector<float> n(used.size(), 1.0f);
				for (std::size_t t = 0; t < out.show.size(); ++t)
					if (out.show[t])
						for (int k = 0; k < 3; ++k) {
							const auto v = a.body->tris[t][k], o = a.body->tris[t][(k + 1) % 3];
							soft[v].x += press[o].x, soft[v].y += press[o].y, soft[v].z += press[o].z, n[v] += 1.0f;
							soft[o].x += press[v].x, soft[o].y += press[v].y, soft[o].z += press[v].z, n[o] += 1.0f;
						}
				for (std::size_t v = 0; v < used.size(); ++v)
					soft[v].x /= n[v], soft[v].y /= n[v], soft[v].z /= n[v];
				press.swap(soft);
			}
			for (std::size_t v = 0; v < used.size(); ++v)
				if (used[v]) {
					auto& q = out.sunk[v];
					q.x += press[v].x, q.y += press[v].y, q.z += press[v].z;
					if (v < mem.way.size())  // never outward, whatever the places around it brought
						if (const auto& w = mem.way[v]; q.x * w.x + q.y * w.y + q.z * w.z > 0.0f) {
							const float o = q.x * w.x + q.y * w.y + q.z * w.z;
							q.x -= o * w.x, q.y -= o * w.y, q.z -= o * w.z;
						}
					if (v < mem.limit.size())  // 0.24.0: all together, never through the limb
						if (const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z), may = 1.3f * mem.limit[v]; l > may)
							q.x *= may / l, q.y *= may / l, q.z *= may / l;
				}
			Slacken(*a.body, out.show, out.sunk);
		}
		Stage("body under, 0.27.5");  // 0.27.9: local_bench only
		// 0.27.0 (his test of the 0.26.0: holes that look empty, dark; tools\hole_test: nearly all the dark seen through the holes was these insides,
		// often with the skin shown right behind them). An inside stands where the back of the armour would be seen through a hole, so that the world
		// is not; where skin is shown behind it, the back of the armour is not drawn by the game and that skin is what one should see: it goes
		// 0.37.1: the same over what is worn under the piece: it is drawn already
		const bool lentSkin = a.body && a.body->pos.size() <= 65535 && std::ranges::any_of(out.show, [](auto v) { return v != 0; });
		if ((lentSkin || !mem.underTris.empty()) && std::ranges::any_of(linedFrom, [](auto f) { return f != SIZE_MAX; })) {
			HairFit::Surface          skin;
			std::vector<HairFit::V>   at;
			std::vector<HairFit::Tri> tris;
			for (std::size_t v = 0; lentSkin && v < a.body->pos.size(); ++v) {
				const auto& q = a.body->pos[v];
				const auto  d = v < out.sunk.size() ? out.sunk[v] : Rule::Vec3{};
				at.push_back({ q.x + d.x, q.y + d.y, q.z + d.z });
			}
			for (std::size_t t = 0; lentSkin && t < out.show.size() && t < a.body->tris.size(); ++t)
				if (out.show[t])
					tris.push_back({ static_cast<std::uint16_t>(a.body->tris[t][0]), static_cast<std::uint16_t>(a.body->tris[t][1]), static_cast<std::uint16_t>(a.body->tris[t][2]) });
			if (lentSkin)
				skin.Add(at, tris);
			skin.Build();
			HairFit::Surface worn;  // 0.37.1: only a face of it that looks at the hole (a cloak behind a skirt shows its back, which is not drawn)
			AddUnder(mem, worn);
			worn.Build();
			// (tried too: show the body behind an inside where it was not shown, the legs behind a skirt; tools\flesh_test found the skin drawn out
			// there, 5 344 edges of the trunk on 30 armours, for 0.4 % less dark: left out)
			for (std::size_t j = 0; j < out.parts.size() && (!skin.Empty() || !worn.Empty()); ++j) {
				if (linedFrom[j] == SIZE_MAX)
					continue;
				auto&       m = out.parts[j].r.mesh;
				const auto  p = Damage::Positions(m);
				std::size_t k = linedFrom[j];
				for (std::size_t t = linedFrom[j]; t < m.tris.size(); ++t) {
					const auto& T = m.tris[t];
					const D3    c = (p[T[0]] + p[T[1]] + p[T[2]]) * (1.0 / 3.0), n = Damage::Detail::Unit((p[T[1]] - p[T[0]]).Cross(p[T[2]] - p[T[0]]));
					// its front looks at the hole; right behind it, along the eye
					const HairFit::V from{ static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.z) }, in{ static_cast<float>(-n.x), static_cast<float>(-n.y), static_cast<float>(-n.z) };
					if (n.Len() > 0.5 && ((!skin.Empty() && skin.Nearest(from, in, 0.02f, 30.0f) < 30.0f) || (!worn.Empty() && worn.Outward(from, in, 30.0f) > 0.0f)))
						continue;
					m.tris[k] = m.tris[t], m.material[k] = m.material[t], m.part[k] = m.part[t];
					++k;
				}
				m.tris.resize(k), m.material.resize(k), m.part.resize(k);
			}
		}
		// 0.30.2 (a player's captures: skin with black scraps of cloth on it, on an armour of the 3BA kind; reproduced by armour_view with PAD_FAT=1.2): such
		// an armour has a whole body of its own under the cloth, made with it, and nearly the whole lent body was drawn over that one. Made with another
		// shape, or moved by other bones, it came out through the cloth. Where the armour's own skin is, the lent one is not shown: last, for what is
		// above goes by it
		if (a.body && !out.show.empty())
			HideOverOwnSkin(a, mem, out.show);
		for (auto& o : out.parts)
			if (o.touched) {
				std::uint64_t h = 1469598103934665603ull ^ o.r.mesh.tris.size();
				const auto&   raw = o.r.mesh.raw;
				for (std::size_t k = 0; k + 8 <= raw.size(); k += 8) {
					std::uint64_t x;
					std::memcpy(&x, &raw[k], 8);
					h = (h ^ x) * 1099511628211ull, h ^= h >> 29;
				}
				for (auto& f : o.r.mesh.tris)
					h = (h ^ (f[0] | static_cast<std::uint64_t>(f[1]) << 21 | static_cast<std::uint64_t>(f[2]) << 42)) * 1099511628211ull, h ^= h >> 29;
				o.print = h | 1;
			}
		Stage("before end (insides 0.27.0)");  // 0.27.9: local_bench only
		return out;
	}

	// 0.28.1 (ETUDE_ARMURES_0280, case 1: 19 armours of 450, the Bonemold cuirass of Dragonborn among them): the parts of one piece are
	// not always made in the same rest pose (one 120 units lower, as the game's own, another at the body's height). The blows and the
	// body are in the pose of the first part, and Land looks no farther than 26 units: a part made elsewhere was never struck. Each part
	// is moved into the common pose for the work (a copy, kept), and what comes out of it is moved back into its own
	inline std::shared_ptr<Source> Shifted(const Source& a_src, const D3& a_by)
	{
		auto o = std::make_shared<Source>();
		o->mesh = a_src.mesh;
		o->pos = a_src.pos;
		for (auto& q : o->pos)
			q = q + a_by;
		for (std::size_t v = 0; v < o->mesh.Count(); ++v) {
			auto*      at = &o->mesh.raw[v * o->mesh.stride];
			const auto q = Rule::ReadPosition(at);
			Rule::WritePosition(at, static_cast<float>(q.x + a_by.x), static_cast<float>(q.y + a_by.y), static_cast<float>(q.z + a_by.z));
		}
		o->name = a_src.name, o->words = a_src.words;
		for (int k = 0; k < 3; ++k)
			o->files[k] = a_src.files[k];
		o->skin = a_src.skin, o->twoSided = a_src.twoSided, o->madeOf = a_src.madeOf, o->told = true;
		std::call_once(o->once, []() {});  // its matter is the source's, judged already
		return o;
	}

	template <class Load>
	Answer Work(Ask& a, Load&& a_load, const std::vector<Material::Fix>& a_fixes)
	{
		// 0.30.1: the caller's own settings are given back at the end: asked again with the same Ask, the matter counted twice, three times...
		struct GiveBack
		{
			Ask&           ask;
			decltype(Ask::params) was;
			~GiveBack() { ask.params = was; }
		} giveBack{ a, a.params };
		// 0.29.1: how the metal of this piece stands fire and blows (once here: WorkIn calls itself)
		if (!a.weapon && !a.parts.empty() && a.parts[0].src) {
			const auto t = Material::TemperOf(a.parts[0].src->words + " " + a.parts[0].src->name);
			a.params.melt *= t.melt, a.params.toughness *= t.tough, a.params.chunkScale *= t.shard;
		}
		const auto moved = [](const Part& p) { return p.shift.Dot(p.shift) > 1e-6; };
		if (a.warmOnly || std::ranges::none_of(a.parts, moved))
			return WorkIn(a, a_load, a_fixes);
		if (!a.memory)
			a.memory = std::make_shared<Memory>();
		std::vector<std::shared_ptr<Source>> own(a.parts.size());
		std::vector<D3>                      by(a.parts.size());
		for (std::size_t i = 0; i < a.parts.size(); ++i) {
			auto& p = a.parts[i];
			if (!moved(p))
				continue;
			p.src->Ready(a_load, a_fixes);
			auto& kept = a.memory->shifted;
			auto  it = std::ranges::find_if(kept, [&](auto& e) { return e.first == p.src.get(); });
			if (it == kept.end()) {
				kept.emplace_back(p.src.get(), Shifted(*p.src, p.shift));
				it = kept.end() - 1;
			}
			own[i] = std::move(p.src);
			by[i] = p.shift;
			p.src = it->second;
			p.shift = D3();
		}
		Answer out = WorkIn(a, a_load, a_fixes);
		for (std::size_t i = 0; i < a.parts.size(); ++i) {
			if (!own[i])
				continue;
			a.parts[i].src = std::move(own[i]);
			a.parts[i].shift = by[i];
			const D3 back = by[i] * -1.0;
			if (i < out.parts.size() && out.parts[i].touched) {
				auto& r = out.parts[i].r;
				for (std::size_t v = 0; v < r.mesh.Count(); ++v) {
					auto*      at = &r.mesh.raw[v * r.mesh.stride];
					const auto q = Rule::ReadPosition(at);
					Rule::WritePosition(at, static_cast<float>(q.x + back.x), static_cast<float>(q.y + back.y), static_cast<float>(q.z + back.z));
				}
				for (auto& site : r.sites) {
					site.pos = site.pos + back;
					for (auto& m : site.marks)
						m.pos = m.pos + back;
				}
			}
			if (i < out.spells.size())
				for (auto& t : out.spells[i])
					t.pos = t.pos + back;
			for (auto& h : out.holes)
				if (h.part == static_cast<int>(i))
					h.pos = h.pos + back;
		}
		return out;
	}
}
