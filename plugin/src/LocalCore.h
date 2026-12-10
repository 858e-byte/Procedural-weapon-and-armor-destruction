// Procedural Armor Destruction - one worn piece and all the blows it took: what it looks like now (no game code; run on a thread
// of its own by Local.cpp, and by tools\damage_lab on files)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "WeaponCore.h"

#include <functional>
#include <map>
#include <memory>
#include <mutex>

namespace PAD::Local
{
	using Rule::D3;

	// a 3D part as its file made it; shared by everyone who wears it. The materials are found the first time they are needed
	struct Source
	{
		Damage::Mesh              mesh;  // material empty until Ready
		std::vector<D3>           pos;
		std::string               name, words, files[3];  // lower case: the shape, the piece, the textures (colour, normal, mask)
		bool                      skin = false;
		std::once_flag            once;
		std::string               madeOf;  // for the log
		bool                      told = false;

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
				mesh.material = Material::Judge(uv, mesh.tris, Rule::Weld(p), t, Material::Prior(words, name, files[0]), Material::IsHard(words, name));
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
		std::uint64_t                                 off = 0;                 // what had come off then: a plate gone is no longer behind a hole
		std::vector<std::pair<std::uint64_t, Landed>> landed;                  // a blow's print -> where
		std::map<std::uint64_t, Rule::Behind>         behind;                  // a hole's print -> what is seen through it
		std::map<std::uint64_t, float>                fallen;                  // a site -> the size at which a piece of it last fell
	};

	struct Part
	{
		std::shared_ptr<Source>   src;
		std::vector<std::uint8_t> removed;  // per triangle: already off (zones, chips); empty = none
	};
	struct Ask
	{
		std::vector<Part>                 parts;
		std::vector<Damage::Hit>          hits;  // oldest first
		std::shared_ptr<const Rule::Mesh> body;  // the naked body, same rest pose; null: none to lend
		Damage::Params                    params;
		std::shared_ptr<Memory>           memory;
		std::optional<Weapon::Ask>        weapon;           // 0.12.0: a weapon: its look comes from its wear, not from blows
		bool                              scorch = false;   // 0.15.0: vertex colours may be added for the marks of spells
		bool                              openAll = false;  // a shield: a hole may open on nothing
		bool                              fresh = false;  // the last blow is new: what comes off now falls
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
			Damage::Result r;
			std::vector<std::array<std::uint32_t, 3>> falls;  // what breaks off with this blow
			std::vector<std::uint32_t>                fallsPart;  // as r.mesh.part: the triangle of the source each comes from
		};
		std::vector<Out>          parts;
		std::vector<std::uint8_t> show;   // triangles of the naked body
		std::vector<Rule::Vec3>   sunk;   // 0.13.0: how far each of its vertices goes in, under the dents (empty: none shown)
		std::vector<Hole>         holes;
		float                     gone = 0.0f;   // share of the piece's surface that is off (local damage only)
		int                       struck = -1;   // the material the last blow met; -1: none
		D3                        fallAt;        // where the newest piece came off
		bool                      fell = false;
		int                       fellOf = 0;    // its material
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
		if (out.part >= 0) {
			if (skin)
				out.part = -1;  // bare skin: nothing to mark
			return out;
		}
		double far_ = 9.0;
		for (int i = 0; i < static_cast<int>(a_parts.size()); ++i) {
			const auto& s = *a_parts[i].src;
			D3          p = a_h.pos, n;
			int         m = 0;
			if (s.skin || !Damage::Nearest(s.mesh, s.pos, p, n, m, far_))
				continue;
			far_ = (p - a_h.pos).Len();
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

	// what is seen through what a_site would cut away of part a_i (kept: asked once)
	inline const Rule::Behind& Look(const Ask& a, Memory& io_mem, const Damage::Mesh& a_base, const Damage::Site& a_asked, std::size_t a_i)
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
		if (auto it = io_mem.behind.find(print); it != io_mem.behind.end())
			return it->second;
		Damage::Params flat = a.params;
		flat.dentDepth = 0;
		const auto   one = Damage::Build(a_base, { a_site }, flat);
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
				store[j] = Plain(tris, j == a_i ? Damage::Positions(one.mesh) : s.pos);
				in.push_back({ &store[j], s.skin, false, false });
				sel.emplace_back(j == a_i ? tris.size() : 0, std::uint8_t{ 0 });
				if (j == a_i)
					std::fill(sel.back().begin() + static_cast<std::ptrdiff_t>(stay), sel.back().end(), std::uint8_t{ 1 });
			}
			b = Rule::LookBehind(in, sel, a.body.get());
		}
		if (io_mem.behind.size() > 400)
			io_mem.behind.clear();
		return io_mem.behind.emplace(print, std::move(b)).first->second;
	}

	template <class Load>
	Answer Work(Ask& a, Load&& a_load, const std::vector<Material::Fix>& a_fixes)
	{
		Answer out;
		out.parts.resize(a.parts.size());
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
			return out;
		}
		for (auto& p : a.parts)
			p.src->Ready(a_load, a_fixes);
		auto& mem = *a.memory;
		if (a.fresh && mem.landed.empty() && a.hits.size() > 1) {
			// nothing known of the older blows (a save loaded, a new body shape): what they took off fell long ago
			const Damage::Hit last = a.hits.back();
			a.hits.pop_back();
			a.fresh = false;
			Work(a, a_load, a_fixes);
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
		// 2. which of them may open: something must be seen through the hole
		for (std::size_t i = 0; i < a.parts.size(); ++i) {
			if (sites[i].empty())
				continue;
			std::vector<std::uint8_t> may(sites[i].size(), 1);
			for (std::size_t k = 0; k < sites[i].size(); ++k) {
				auto& site = sites[i][k];
				// the armour's own skin under it: it is not pressed through
				for (std::size_t j = 0; j < a.parts.size(); ++j)
					if (a.parts[j].src->skin && !a.openAll)
						for (int r = 0; r < 7; ++r) {  // around it too: a body is not flat
							const D3 side = site.along * (r ? 1.7 * std::cos(r * 1.0471976) : 0.0) + site.normal.Cross(site.along) * (r ? 1.7 * std::sin(r * 1.0471976) : 0.0);
							site.room = (std::min)(site.room, Clearance(*a.parts[j].src, site.pos + side, site.normal));
						}
				if (a.openAll || Damage::Detail::ShapeOf(site, a.params, true).cutLong <= 0)
					continue;
				// 0.13.0: too big to open, it opens less (it used to close again)
				may[k] = 0;
				// by steps that do not depend on the last blow: a step that was open is asked again, and is open again
				for (int step = static_cast<int>(std::floor(std::log((std::max)(0.5f, site.energy + site.burn)) / std::log(1.09) + 1e-6)); step >= -8; --step) {
					site.give = (std::min)(1.0, std::pow(1.09, step) / (std::max)(0.01f, site.energy + site.burn));
					if (Damage::Detail::ShapeOf(site, a.params, true).cutLong <= 0)
						break;
					const auto& seen = Look(a, mem, base[i], site, i);
					if (!seen.open)
						continue;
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
			}
			// 3. the mesh as it is now
			auto& o = out.parts[i];
			o.r = Damage::Build(base[i], sites[i], a.params, may);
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
		// the marks of fire and lightning, on every part they reach
		std::vector<Damage::Tint> tints;
		for (std::size_t i = 0; i < a.parts.size(); ++i)
			for (std::size_t h = 0; h < hits[i].size(); ++h)
				if (hits[i][h].weapon == Damage::kFire || hits[i][h].weapon == Damage::kShock || hits[i][h].weapon == Damage::kAcid)
					tints.push_back({ on[i][h].pos, on[i][h].normal, hits[i][h].energy, hits[i][h].weapon });
		for (std::size_t j = 0; j < a.parts.size() && !tints.empty(); ++j) {
			const auto& src = *a.parts[j].src;
			if (src.skin || !(a.scorch || src.mesh.Has(5)))
				continue;
			if (std::ranges::none_of(src.pos, [&](auto& p) { return std::ranges::any_of(tints, [&](auto& t) { return (t.pos - p).Len() < 9.0; }); }))
				continue;
			Touch(j);
			if (Damage::AddColours(out.parts[j].r.mesh))
				Damage::Paint(out.parts[j].r.mesh, tints);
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
		auto Inside = [](const Damage::Site& s) { return s.chunk > 0 && s.removed > 0 && (!s.burnt || (s.material == Material::kMetal && s.chunk > 3.2f)) && s.material != Material::kCloth && s.material != Material::kFur; };
		// the inside of a plate is drawn where a piece went: through the hole one sees metal, not the world behind (0.13.0)
		for (auto& o : out.parts) {
			if (!o.touched || a.openAll || std::ranges::none_of(o.r.sites, [&](auto& s) { return Inside(s); }))
				continue;
			auto&             m = o.r.mesh;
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
				if (std::ranges::none_of(o.r.sites, [&](auto& s) { return Inside(s) && (s.pos - c).Len() < 9.0 + s.chunk && (c - s.pos).Dot(s.normal) < 0.5; }))
					continue;
				m.tris.push_back({ T[0], T[2], T[1] });
				m.material.push_back(m.material[t]);
				m.part.push_back(m.part[t]);
			}
		}
		// the body lent under the holes goes in with the dents: it must not come out through them
		if (a.body && std::ranges::any_of(out.show, [](auto v) { return v != 0; })) {
			out.sunk.assign(a.body->pos.size(), Rule::Vec3{});
			std::vector<std::uint8_t> used(a.body->pos.size(), 0);
			for (std::size_t t = 0; t < out.show.size(); ++t)
				if (out.show[t])
					for (auto v : a.body->tris[t])
						used[v] = 1;
			for (std::size_t v = 0; v < used.size(); ++v) {
				if (!used[v])
					continue;
				D3 most;
				for (auto& o : out.parts)
					for (auto& s : o.r.sites)
						if (const D3 d = Damage::Under(s, a.params, s.open, D3(a.body->pos[v])); d.Len() > most.Len())
							most = d;
				out.sunk[v] = { static_cast<float>(most.x), static_cast<float>(most.y), static_cast<float>(most.z) };
			}
		}
		return out;
	}
}
