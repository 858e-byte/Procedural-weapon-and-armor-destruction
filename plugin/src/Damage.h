// Procedural Armor Destruction - damage where the blow lands (no game code: the plugin and tools\damage_lab compile this file)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// From a mesh and the blows it took, the mesh as it looks now. Everything is worked out again from the list of blows, in the
// mesh's rest pose, so only the blows have to be saved.
//   1. Blows close together make a site; a site has a material (Material.h) and grows with each blow.
//   2. The triangles around a site are split finer. Whether an edge is split depends on its two places only, so both sides of
//      a texture seam are split alike: no crack.
//   3. Metal is pushed in: sharp in the middle, wide and shallow around (as a real dent: the reflection bends far around it).
//      A blade leaves a narrow groove. Cloth is not pushed: it is slit along the blow. Past a threshold, a piece of ragged
//      outline comes off there, and only there.
//   4. The cut follows the outline exactly (triangles are cut along it); the rim is given a little thickness.
// The first vertices of the result are the mesh's own, in order: what another mod does to them by index still fits.
// The idea of a dent map centred on the blow: Patkar et al., "Efficient Denting and Bending of Rigid Bodies", 2014.
#pragma once

#include <unordered_set>
#include "Material.h"
#include "Rule.h"

namespace PAD::Damage
{
	using Rule::D3;

	enum Weapon : std::uint8_t
	{
		kUnknown, kBlunt, kBlade, kPierce,
		kFire, kFrost, kShock,  // 0.15.0: spells; only fire opens anything, and only what burns
		kAcid                   // 0.15.1: eats through everything, metal too
	};

	struct Hit
	{
		D3           pos, dir;        // rest pose; dir: the way the blow goes
		float        energy = 1.0f;   // a plain blow 1, a power attack about 1.7, a blocked one less
		std::uint8_t weapon = kUnknown;
	};

	struct Params
	{
		float dentDepth = 2.0f;    // units, the deepest dent
		float chunkScale = 1.0f;   // size of what comes off
		float toughness = 1.0f;    // x the energy a site takes before a piece comes off
		int   maxVertices = 60000; // of the result
		int   maxNew = 16000;      // vertices added to one mesh
	};

	struct Mesh
	{
		std::uint32_t                             stride = 0;
		std::uint64_t                             desc = 0;
		std::vector<std::uint8_t>                 raw;
		std::vector<std::array<std::uint32_t, 3>> tris;
		std::vector<std::uint8_t>                 material;  // per triangle
		std::vector<std::uint32_t>                part;      // per triangle: a tag of the caller's, kept by every piece of it

		std::vector<std::array<float, 3>>         grain;     // per triangle: the way its boards run (Material::Grain); may be empty

		std::size_t   Count() const { return stride ? raw.size() / stride : 0; }
		std::uint32_t At(int a_attribute) const { return static_cast<std::uint32_t>((desc >> (4 * a_attribute + 2)) & 0x3C); }
		bool          Has(int a_attribute) const { return ((desc >> 44) >> a_attribute) & 1; }
	};

	// one blow's own mark inside a site
	struct Mark
	{
		D3           pos, along;
		float        energy = 1.0f;
		std::uint8_t weapon = kUnknown;
		double       slide = 1.0;  // x its length: a slanting blow
	};

	struct Site
	{
		D3            pos, normal, along;  // along: the direction a blade cut follows, on the surface
		float         energy = 0.0f, blunt = 0.0f, blade = 0.0f, pierce = 0.0f;
		int           material = Material::kMetal;
		std::uint32_t seed = 0;
		std::vector<Mark> marks;  // the last 12
		double        edge = 99.0;      // metal, wood: how far the edge of the plate or board is, along "along" (Edges)
		int           hits = 0, lastHit = -1;
		float         burn = 0.0f;      // the fire (cloth, fur, leather) or the acid it took
		bool          burnt = false;    // its hole was burnt: nothing falls, it is ash
		double        give = 1.0;       // x its force, for what is cut away only: the most that may open (0.13.0)
		double        room = 99.0;      // how far in it can go before the armour's own skin
		bool          nick = false;     // a weapon's: a small outline around its place
		bool          open = false;     // something of it is cut away
		float         chunk = 0.0f;     // radius of the piece that came off (0: none yet)
		std::size_t   removed = 0;      // triangles of the result that were cut away for it
	};

	struct Result
	{
		Mesh                                      mesh;     // what stays
		std::vector<Site>                         sites;
		std::vector<std::array<std::uint32_t, 3>> gone;     // what was cut away (indices into mesh.raw)
		std::vector<std::uint16_t>                goneSite; // the site each triangle of gone belongs to
		std::vector<std::uint32_t>                gonePart;
		std::size_t                               own = 0;  // the first vertices are the input's own
		std::size_t                               rim = 0;  // mesh.tris from here on: the thin edge of the cuts
		bool                                      full = false;  // the vertex budget ran out: some sites are coarser
	};

	namespace Detail
	{
		inline std::uint32_t Mix32(std::uint32_t x)
		{
			x ^= x >> 16;
			x *= 0x7feb352du;
			x ^= x >> 15;
			x *= 0x846ca68bu;
			return x ^ (x >> 16);
		}
		inline double Lattice(int x, int y, int z, std::uint32_t a_seed)
		{
			return Mix32(static_cast<std::uint32_t>(x) * 73856093u ^ static_cast<std::uint32_t>(y) * 19349663u ^ static_cast<std::uint32_t>(z) * 83492791u ^ a_seed) / 2147483648.0 - 1.0;
		}
		// smooth noise, -1 to 1, of a place only
		inline double Noise(const D3& p, double a_size, std::uint32_t a_seed)
		{
			const double X = p.x / a_size, Y = p.y / a_size, Z = p.z / a_size;
			const int    x = static_cast<int>(std::floor(X)), y = static_cast<int>(std::floor(Y)), z = static_cast<int>(std::floor(Z));
			auto         s = [](double t) { return t * t * (3 - 2 * t); };
			const double u = s(X - x), v = s(Y - y), w = s(Z - z);
			double       o = 0;
			for (int i = 0; i < 8; ++i)
				o += Lattice(x + (i & 1), y + ((i >> 1) & 1), z + (i >> 2), a_seed) * ((i & 1) ? u : 1 - u) * (((i >> 1) & 1) ? v : 1 - v) * ((i >> 2) ? w : 1 - w);
			return o;
		}
		inline D3 Unit(const D3& v, const D3& a_else = { 0, 0, 1 })
		{
			const double l = v.Len();
			return l > 1e-9 ? v * (1.0 / l) : a_else;
		}
		inline D3 Bytes(const std::uint8_t* p) { return { p[0] / 127.5 - 1.0, p[1] / 127.5 - 1.0, p[2] / 127.5 - 1.0 }; }
		inline std::uint8_t Byte(double v) { return static_cast<std::uint8_t>(std::clamp(std::lround((v + 1.0) * 127.5), 0l, 255l)); }

		struct Work
		{
			Mesh            m;
			std::vector<D3> pos;

			std::uint32_t Between(std::uint32_t a, std::uint32_t b, double t)
			{
				const std::size_t s = m.stride, n = m.Count();
				m.raw.resize((n + 1) * s);
				const std::uint8_t *A = &m.raw[a * s], *B = &m.raw[b * s];
				std::uint8_t*       o = &m.raw[n * s];
				std::memcpy(o, t < 0.5 ? A : B, s);
				const D3 p = pos[a] + (pos[b] - pos[a]) * t;
				Rule::WritePosition(o, static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
				auto mixFloat = [&](std::size_t at) {
					float x, y;
					std::memcpy(&x, A + at, 4);
					std::memcpy(&y, B + at, 4);
					x = static_cast<float>(x + (y - x) * t);
					std::memcpy(o + at, &x, 4);
				};
				auto mixHalf = [&](std::size_t at) {
					std::uint16_t x, y;
					std::memcpy(&x, A + at, 2);
					std::memcpy(&y, B + at, 2);
					const float fx = Rule::HalfToFloat(x), fy = Rule::HalfToFloat(y);
					x = Rule::FloatToHalf(static_cast<float>(fx + (fy - fx) * t));
					std::memcpy(o + at, &x, 2);
				};
				auto mixByte = [&](std::size_t at) { o[at] = static_cast<std::uint8_t>(std::lround(A[at] + (B[at] - A[at]) * t)); };
				mixFloat(12);  // bitangent x
				if (m.Has(1))
					mixHalf(m.At(1)), mixHalf(m.At(1) + 2);
				if (m.Has(3))
					for (int k = 0; k < 4; ++k)
						mixByte(m.At(3) + k);
				if (m.Has(4))
					for (int k = 0; k < 4; ++k)
						mixByte(m.At(4) + k);
				if (m.Has(5))
					for (int k = 0; k < 4; ++k)
						mixByte(m.At(5) + k);
				if (m.Has(6)) {
					// the bones of both ends, the four strongest kept
					const std::size_t                              at = m.At(6);
					std::array<std::pair<float, std::uint8_t>, 8>  w{};
					int                                            c = 0;
					for (int e = 0; e < 2; ++e)
						for (int k = 0; k < 4; ++k) {
							const std::uint8_t* v = (e ? B : A) + at;
							std::uint16_t       h;
							std::memcpy(&h, v + 2 * k, 2);
							const float f = Rule::HalfToFloat(h) * static_cast<float>(e ? t : 1 - t);
							if (f <= 0)
								continue;
							int j = 0;
							while (j < c && w[j].second != v[8 + k])
								++j;
							w[j].second = v[8 + k];
							w[j].first += f;
							c = (std::max)(c, j + 1);
						}
					std::sort(w.begin(), w.begin() + c, [](auto& x, auto& y) { return x.first > y.first; });
					float sum = 0;
					for (int k = 0; k < 4; ++k)
						sum += k < c ? w[k].first : 0.0f;
					for (int k = 0; k < 4; ++k) {
						const std::uint16_t h = Rule::FloatToHalf(k < c && sum > 0 ? w[k].first / sum : 0.0f);
						std::memcpy(o + at + 2 * k, &h, 2);
						o[at + 8 + k] = k < c ? w[k].second : 0;
					}
				}
				pos.push_back(Rule::IsSanePosition({ static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) }) ? D3(Rule::ReadPosition(o)) : pos[a]);
				return static_cast<std::uint32_t>(n);
			}

			D3 Normal(std::size_t v) const { return m.Has(3) ? Bytes(&m.raw[v * m.stride + m.At(3)]) : D3(0, 0, 1); }
		};

		inline std::uint64_t Pair(std::uint32_t a, std::uint32_t b) { return (static_cast<std::uint64_t>((std::min)(a, b)) << 32) | (std::max)(a, b); }

		// what a site does, in its own frame
		struct Shape
		{
			double core = 2.6, narrow = 2.6, wide = 8.0;  // radii: along, across, of the shallow part
			double depth = 0.0, shallow = 0.0;            // how far in
			double cutLong = 0.0, cutWide = 0.0;          // half sizes of what is cut away (0: nothing)
			double ragged = 0.3;                          // how uneven the outline is
			double size = 0.8;                            // the edge length wanted around it
			double reach = 0.0;                           // nothing changes beyond
			double thick = 0.0;                           // of the rim
			// metal and wood break towards an edge: a bite out of it (0.13.0). 0: an outline around the site, 1: a bite, 2: a star
			int    mode = 0;
			double far_ = 0.0, back = 0.0, half = 0.0;    // bite: how far the edge is, how far it goes behind the blow, half its width there
			double crack = 0.0;                           // 0..1: how far the crack has run; 2: the piece is off
			double bend = 0.0;                            // how far out the piece is bent before it goes
			double hair = 0.0;                            // half the width of the crack
			bool   burnt = false;
			bool   short_ = false;                        // wood: it ends before the edge
		};

		inline double ChunkAt(int a_material)
		{
			switch (a_material) {
			case Material::kLeather: return 3.2;
			case Material::kCloth: return 2.4;
			case Material::kFur: return 2.4;
			case Material::kMail: return 4.0;
			case Material::kWood: return 3.4;
			default: return 4.2;
			}
		}

		inline Shape ShapeAt(const Site& s, const Params& p, bool a_mayOpen)
		{
			Shape        o;
			const double total = (std::max)(1e-6, static_cast<double>(s.blunt + s.blade + s.pierce));
			const double bl = s.blunt / total, cu = s.blade / total, pi = s.pierce / total;
			const double at = ChunkAt(s.material) * p.toughness, over = s.energy - at;
			auto         grow = [](double a_from, double a_to, double a_e) { return a_from + (a_to - a_from) * (1.0 - std::exp(-a_e)); };
			if (s.material == Material::kMetal || s.material == Material::kWood || s.material == Material::kMail) {
				// blunt: round and wide; a blade: a long narrow groove; an arrow: a small pit
				o.core = 2.9 * bl + 3.8 * cu + 1.3 * pi;  // how far the prints reach
				o.narrow = 2.9 * bl + 0.75 * cu + 1.1 * pi;
				o.depth = p.dentDepth * (0.62 * bl + 0.42 * cu + 0.45 * pi) * (0.55 + 0.45 * (1.0 - std::exp(-s.energy * 0.5)));
				o.wide = 8.5 * bl + 6.0 * cu + 4.0 * pi;
				o.shallow = p.dentDepth * (0.55 * bl + 0.22 * cu + 0.12 * pi) * (1.0 - std::exp(-s.energy * 0.35));
				if (s.material == Material::kMail)
					o.depth *= 0.6, o.shallow *= 1.5;
				o.size = (std::clamp)(0.42 * bl + 0.34 * cu + 0.36 * pi, 0.3, 0.8);
				o.thick = s.material == Material::kWood ? 0.7 : 0.28;
				o.ragged = s.material == Material::kWood ? 0.55 : 0.38;
				if (s.nick) {
					const double r = grow(2.3, 6.2, (std::max)(0.0, over) * 0.28) * p.chunkScale;
					o.cutLong = r * 1.35;
					o.cutWide = r * 0.7;
				} else {
				const bool   wood = s.material == Material::kWood, mail = s.material == Material::kMail;
				// a blade hardly opens metal, and never mail; the nearer the edge, the sooner it gives
				const double force = wood ? s.blade * 1.15 + s.blunt + s.pierce * 0.3 : mail ? s.pierce + 0.35 * s.blunt : s.blunt + 0.6 * s.blade + 0.5 * s.pierce;
				const double reach = wood ? 16.0 : 9.5;
				const bool   star = !mail && !wood && s.edge > reach;
				const double need = at * (star ? 1.75 : mail ? 1.0 : 0.78 + 0.045 * (std::min)(s.edge, 9.5));
				const double left = force - need;
				if (mail) {
					if (left >= 0) {
						o.cutLong = o.cutWide = grow(1.3, 3.8, left * 0.28) * p.chunkScale;
					} else if (s.pierce > 0.8) {
						o.cutLong = o.cutWide = 0.4 + 0.2 * (std::min)(3.0, static_cast<double>(s.pierce));
						o.ragged = 0.25;
					}
				} else if (star && (pi <= 0.5 || left >= 0)) {
					// far from any edge: it tears open from the middle, the points bent in
					if (left >= (pi > 0.5 ? 0.0 : -1.5)) {
						o.mode = 2;
						o.crack = left >= 0 ? 2.0 : 1.0;
						o.cutLong = left >= 0 ? grow(2.6, 4.6, left * 0.22) * p.chunkScale : 0.8 + 1.1 * (left + 1.5);
						o.cutWide = left >= 0 ? o.cutLong * 0.55 : 0.2;
						o.half = left >= 0 ? 0.9 + 0.12 * (std::min)(left, 6.0) : 0.05;
						o.bend = o.depth * 0.8;
					}
				} else if (!star && left >= (pi > 0.5 ? 0.0 : -1.7)) {  // under arrows: their hole, until the piece goes
					o.mode = 1;
					o.far_ = (std::max)(0.4, s.edge);
					if (wood && s.edge > reach)  // no end of the board near: a length of it breaks out, splintered at both ends
						o.far_ = 4.5 + 0.4 * (std::clamp)(left, 0.0, 8.0), o.short_ = true;
					o.half = (wood ? 1.5 + 0.10 * (std::clamp)(left, 0.0, 8.0) : (std::clamp)(1.1 + 0.24 * o.far_, 1.4, 2.9) + grow(0.0, 2.4, (std::max)(0.0, left) * 0.16)) * p.chunkScale;
					o.back = wood ? 1.6 + 0.5 * (std::clamp)(left, 0.0, 8.0) : 1.0 + grow(0.0, 1.6, (std::max)(0.0, left) * 0.25);
					o.crack = left >= 0 ? 2.0 : (std::min)(1.0, (left + 1.7) / 1.1);
					o.bend = left >= 0 || wood ? 0.0 : 1.7 * (std::clamp)((left + 0.6) / 0.6, 0.0, 1.0);
					o.hair = wood ? 0.10 : 0.10 + 0.12 * (std::min)(1.0, o.crack);
					o.cutLong = o.far_ + o.back;
					o.cutWide = left >= 0 ? o.half : 0.2;
				} else if (pi > 0.5 && s.pierce > 1.4) {
					o.cutLong = o.cutWide = 0.45 + 0.15 * (std::min)(3.0, static_cast<double>(s.energy));  // an arrow goes through
					o.ragged = 0.2;
				}
				}
			} else {
				const bool leather = s.material == Material::kLeather, fur = s.material == Material::kFur;
				// soft: nothing to push in but a little give; a blade or a point opens it, a mace hardly does
				o.depth = leather ? 0.45 * (1.0 - std::exp(-s.energy * 0.6)) : 0.0;
				o.core = leather ? 2.6 : 0.0;
				o.narrow = leather ? (cu > 0.4 ? 1.0 : 2.6) : 0.0;
				o.wide = 0.0;
				o.thick = leather ? 0.16 : 0.0;
				o.size = 0.55;
				const double sharp = s.blade + (leather ? 1.5 : 1.35) * s.pierce + 0.22 * s.blunt;  // a point goes through sooner than an edge
				if (over >= 0 && sharp > 0.65 * at) {
					const double r = grow(2.0, 5.6, over * 0.30) * p.chunkScale;
					o.cutLong = r * (fur ? 1.1 : 1.45);
					o.cutWide = r * (fur ? 0.95 : 0.75);
					o.ragged = fur ? 0.6 : 0.5;
				} else if (sharp > (leather ? 1.1 : 0.7)) {
					if (pi > 0.6) {
						o.cutLong = o.cutWide = 0.45 + 0.12 * (std::min)(4.0, static_cast<double>(s.pierce));
					} else {
						o.cutLong = grow(1.6, 5.5, (sharp - 0.5) * 0.45);
						o.cutWide = grow(0.22, fur ? 1.2 : 0.75, (sharp - 0.5) * 0.35);
					}
					o.ragged = 0.22;
				}
			}
			if (s.burn > 0) {
				// only acid gets here on metal, mail and wood
				const double from = (s.material == Material::kMetal ? 3.4 : s.material == Material::kWood ? 3.0 : s.material == Material::kLeather ? 2.6 : s.material == Material::kMail ? 2.2 :
									 s.material == Material::kFur ? 0.9 : 1.2) * p.toughness;
				const double r = s.burn >= from ? grow(0.9, 5.2, (s.burn - from) * 0.30) * p.chunkScale : 0.0;
				if (r > 0 && r * r > 0.8 * o.cutLong * o.cutWide) {  // the bigger hole of the two: a crack never closes a burn
					o.cutLong = o.mode ? r : (std::max)(r, (std::min)(o.cutLong, r * 1.6));
					o.cutWide = r;
					o.ragged = 0.8;
					o.thick = 0.0;
					o.burnt = true;
					o.mode = 0;  // eaten in place, not broken off
				}
			}
			if (!a_mayOpen) {
				o.cutLong = o.cutWide = o.bend = 0.0;
				o.mode = 0;
			}
			const double cut = (std::max)(o.cutLong, o.cutWide + (o.mode == 1 ? o.half : 0.0));
			if (o.mode)
				o.size = (std::min)(o.size, 0.42);
			else if (cut > 0)
				o.size = (std::min)(o.size, (std::clamp)((std::min)(o.cutLong, o.cutWide) * 0.5, 0.35, 0.9));
			o.reach = (std::max)({ o.depth > 0 ? 1.35 * (std::max)(o.core, o.narrow) + 1.6 : 0.0, o.shallow > 0 ? o.wide * 1.25 : 0.0, cut * (1.0 + o.ragged) + 0.8 });
			return o;
		}

		// a site as if struck only as hard as it may open
		inline Site Less(const Site& s)
		{
			Site        less = s;
			const float k = static_cast<float>(s.give);
			// to the same thousandth however it was reached: a hole on the verge must not depend on the last digit
			for (float* f : { &less.burn, &less.energy, &less.blunt, &less.blade, &less.pierce })
				*f = std::round(*f * k * 1024.0f) / 1024.0f;
			less.give = 1.0;
			return less;
		}

		// the dents as hard as it was struck, what is cut away as much as may open; never through the skin under it
		inline Shape ShapeOf(const Site& s, const Params& p, bool a_mayOpen)
		{
			Shape o = ShapeAt(s, p, a_mayOpen);
			if (a_mayOpen && s.give < 1.0) {
				Shape c = ShapeAt(Less(s), p, true);
				c.core = o.core, c.narrow = o.narrow, c.wide = o.wide, c.depth = o.depth, c.shallow = o.shallow;
				c.reach = (std::max)(o.reach, c.reach);
				c.size = (std::min)(o.size, c.size);
				o = c;
			}
			if (const double in = o.depth * 1.35 + o.shallow; in > s.room && in > 0) {
				const double k = (std::max)(0.0, s.room) / in;
				o.depth *= k, o.shallow *= k;
			}
			return o;
		}

		struct Frame
		{
			const Site* s;
			Shape       f;
			D3          v;  // across

			D3 Local(const D3& p) const
			{
				const D3 o = p - s->pos;
				return { o.Dot(s->along), o.Dot(v), o.Dot(s->normal) };
			}
			// a bite: half its width at a place along it (0 at its end behind the blow, the most at the edge of the plate)
			double Half(const D3& p, double a_s) const
			{
				const double q = (std::clamp)(a_s / (f.far_ + f.back), 0.0, 1.4);
				if (s->material == Material::kWood)  // a strip of board: the same width all along, splintered at its end
					return f.half * (std::min)(1.0, q * 3.5) * (1.0 + 0.10 * Noise(p, 2.2, s->seed));
				return f.half * std::pow(q, 0.62) * (1.0 + 0.34 * Noise(p, 2.1, s->seed) + 0.14 * Noise(p, 0.7, s->seed ^ 91u));
			}
			// how far inside the bite (below zero) or outside it a place is, in units, roughly
			double Bite(const D3& l, const D3& p) const
			{
				const double at = l.x + f.back;
				if (s->material == Material::kWood && at > -2.2 && at < 2.2) {
					const double splinter = 1.5 * Noise({ p.x, p.y, p.z }, 0.55, s->seed ^ 7u);
					return (std::max)(std::fabs(l.y) - f.half * (1.0 + 0.10 * Noise(p, 2.2, s->seed)), -(at + splinter));
				}
				if (at <= 0)
					return std::sqrt(at * at + l.y * l.y);
				return std::fabs(l.y) - Half(p, at);
			}
			double Star(const D3& l, double a_ragged) const
			{
				const double r = std::sqrt(l.x * l.x + l.y * l.y), t = std::atan2(l.y, l.x);
				const int    n = 4 + static_cast<int>(s->seed % 3);
				return r - (f.half + (f.cutLong - f.half) * std::pow(std::fabs(std::cos(0.5 * n * t + (n % 2 ? 0.0 : 0.4))), 7.0) * (1.0 + a_ragged));
			}
			// below zero: cut away. A place only, so every triangle around it agrees
			double Outline(const D3& p) const
			{
				if (f.cutLong <= 0)
					return 1.0;
				const D3 l = Local(p);
				if (std::fabs(l.z) > 2.2 + 0.35 * f.cutLong)
					return 1.0;  // another layer, the other side of the limb
				if (f.mode == 2)
					return Star(l, 0.25 * Noise(p, 1.2, s->seed));
				if (f.mode == 1) {
					const double bite = Bite(l, p);
					if (f.short_ && l.x > f.far_ - 2.0)
						return (std::max)(bite, l.x - f.far_ - 1.5 * Noise(p, 0.55, s->seed ^ 19u));
					if (l.x > f.far_ + 4.0)
						return (std::max)(bite, l.x - f.far_ - 4.0);
					if (f.crack >= 2.0)
						return bite;
					// the crack: along one side of the piece, from behind the blow to the edge
					const double at = l.x + f.back, run = (f.far_ + f.back + 1.5) * f.crack;
					const double side = at <= 0 ? std::sqrt(at * at + l.y * l.y) : std::fabs(l.y - Half(p, at));
					const double w = f.hair * (f.crack >= 1.0 ? 1.0 : std::sqrt((std::max)(0.0, 1.0 - at / (std::max)(run, 0.1))));
					return (std::max)(side - w, at - run);
				}
				const double n = Noise(p, (std::max)(0.8, f.cutWide * 0.75), s->seed) * 0.65 + Noise(p, (std::max)(0.45, f.cutWide * 0.3), s->seed ^ 0x5bd1e995u) * 0.35;
				return std::sqrt(l.x * l.x / (f.cutLong * f.cutLong) + l.y * l.y / (f.cutWide * f.cutWide)) - 1.0 + f.ragged * n;
			}
			double Push(const D3& p) const
			{
				const D3 l = Local(p);
				if (l.z < -3.0 - 0.3 * (f.mode == 1 ? f.cutLong : 0.0) || l.z > 4.5)
					return 0.0;
				double d = 0.0;
				if (f.mode == 1 && l.x < f.far_ + 4.0) {
					const double bite = Bite(l, p), at = l.x + f.back;
					if (f.bend > 0 && bite < 0 && at > 0) {
						// held on one side only: it turns out around that side, the most at the edge
						const double w = Half(p, at);
						d -= f.bend * (std::clamp)((l.y + w) / (2 * w + 1e-6), 0.0, 1.0) * (std::clamp)(at / (f.far_ + f.back), 0.0, 1.0);
					} else if (f.crack >= 2.0 && s->material == Material::kMetal && bite >= 0 && bite < 1.6) {
						// the edge left behind: bent here in, there out
						const double near_ = 1.0 - bite / 1.6;
						d += near_ * near_ * (0.25 + 0.95 * Noise(p, 2.6, s->seed ^ 0x77u));
					}
				} else if (f.mode == 2 && f.bend > 0) {
					const double r = std::sqrt(l.x * l.x + l.y * l.y) / (f.cutLong * 1.15);
					if (r < 1.0)
						d += f.bend * (1.0 - r) * (1.0 - r) * 1.6;
				}
				if (f.depth > 0) {
					// each blow its own print: a flat bottom, steep walls, a slight swelling around. A soft slope does not show
					double deep = 0.0, lip = 0.0;
					for (auto& m : s->marks) {
						const bool   blade = m.weapon == kBlade, point = m.weapon == kPierce;
						const double big = 0.85 + 0.15 * m.energy;
						const double lx = (blade ? 3.4 : (point ? 0.75 : 2.0) * m.slide) * big, ly = (blade ? 0.42 : point ? 0.75 : 2.0) * big;
						const D3     o = p - m.pos;
						const double x = o.Dot(m.along), y = o.Dot(s->normal.Cross(m.along));
						const double q = std::sqrt(x * x / (lx * lx) + y * y / (ly * ly)) * (1.0 + 0.12 * Noise(p, 0.9, s->seed ^ 77u));
						const double h = f.depth * (blade ? 0.75 : 1.0) * (std::min)(1.0, 0.55 + 0.25 * m.energy);
						if (q < 1.0) {
							const double w = std::clamp((q - 0.30) / 0.70, 0.0, 1.0);
							deep = (std::max)(deep, h * (1.0 - w * w * (3 - 2 * w)) + 0.30 * (std::min)(deep, h));
						} else if (q < 1.7) {
							lip = (std::max)(lip, 0.16 * h * std::sin((q - 1.0) / 0.7 * 3.14159));
						}
					}
					d += deep > 0.02 ? (std::min)(deep, f.depth * 1.35) : -lip;
				}
				if (f.shallow > 0) {
					const double q = (l.x * l.x + l.y * l.y) / (f.wide * f.wide);
					if (q < 1.5)
						d += f.shallow * (std::max)(0.0, std::exp(-2.2 * q) - std::exp(-3.3));
				}
				return d * std::clamp((l.z + 3.0) / 1.2, 0.0, 1.0);
			}
		};
	}

	// blows close together are one site. a_near(p, normal, material): the surface nearest to a place; false when too far
	template <class Near>
	std::vector<Site> Sites(const std::vector<Hit>& a_hits, Near&& a_near)
	{
		std::vector<Site> out;
		for (int i = 0; i < static_cast<int>(a_hits.size()); ++i) {
			const Hit& h = a_hits[i];
			D3         p = h.pos, n;
			int        material = 0;
			if (!a_near(p, n, material))
				continue;
			if (h.weapon == kFrost || h.weapon == kShock || (h.weapon == kFire && (material == Material::kMetal || material == Material::kMail || material == Material::kWood)))
				continue;  // a mark on the surface at most (Paint)
			float energy = h.energy;
			double straight = 1.0;
			if (h.weapon != kAcid && (material == Material::kMetal || material == Material::kWood || material == Material::kMail)) {
				// slanting, it slides: less force, a longer mark (a blade always comes slanting a little)
				straight = std::fabs(Detail::Unit(h.dir, n).Dot(n));
				energy *= static_cast<float>(h.weapon == kBlade ? (std::min)(1.0, 0.55 + 0.75 * straight) : 0.30 + 0.70 * straight);
			}
			Site*  best = nullptr;
			double bestD = 4.2;
			for (auto& s : out)
				if (const double d = (s.pos - p).Len(); d < bestD && s.normal.Dot(n) > 0.3 && s.material == material) {
					bestD = d;
					best = &s;
				}
			if (!best) {
				out.push_back({});
				best = &out.back();
				best->pos = p;
				best->normal = n;
				best->material = material;
				best->seed = Detail::Mix32(static_cast<std::uint32_t>(std::lround(p.x * 40)) * 7919u ^ static_cast<std::uint32_t>(std::lround(p.y * 40)) * 104729u ^
				                           static_cast<std::uint32_t>(std::lround(p.z * 40)) * 1299709u);
				// the blade's line: the blow's way along the surface; straight in, any line (but always the same)
				D3 a = h.dir - n * h.dir.Dot(n);
				if (a.Len() < 0.25) {
					const double t = (best->seed % 6283u) / 1000.0;
					const D3     u = Detail::Unit(n.Cross(std::fabs(n.z) < 0.9 ? D3(0, 0, 1) : D3(1, 0, 0)));
					a = u * std::cos(t) + n.Cross(u) * std::sin(t);
				}
				best->along = Detail::Unit(a, { 1, 0, 0 });
			}  // its middle stays where the first blow fell: what has opened keeps its place and its way (0.13.0)
			if (h.weapon == kFire || h.weapon == kAcid) {
				best->burn += energy;
				++best->hits;
				best->lastHit = i;
				continue;
			}
			best->energy += energy;
			(h.weapon == kBlade ? best->blade : h.weapon == kPierce ? best->pierce : best->blunt) += energy;
			++best->hits;
			{
				D3 a = h.dir - best->normal * h.dir.Dot(best->normal);
				best->marks.push_back({ p, a.Len() < 0.25 ? best->along : Detail::Unit(a, best->along), energy, h.weapon, 1.0 + 1.1 * (1.0 - straight) });
				if (best->marks.size() > 12)
					best->marks.erase(best->marks.begin());
			}
			best->lastHit = i;
		}
		return out;
	}

	// the surface of a mesh nearest to a place (its vertices, then the triangles around): for Sites
	inline bool Nearest(const Mesh& a_m, const std::vector<D3>& a_pos, D3& io_p, D3& o_n, int& o_material, double a_far = 12.0)
	{
		double      best = a_far * a_far;
		std::size_t tri = a_m.tris.size();
		D3          at;
		for (std::size_t t = 0; t < a_m.tris.size(); ++t) {
			const D3 &a = a_pos[a_m.tris[t][0]], &b = a_pos[a_m.tris[t][1]], &c = a_pos[a_m.tris[t][2]];
			const D3  lo((std::min)({ a.x, b.x, c.x }), (std::min)({ a.y, b.y, c.y }), (std::min)({ a.z, b.z, c.z }));
			const D3  hi((std::max)({ a.x, b.x, c.x }), (std::max)({ a.y, b.y, c.y }), (std::max)({ a.z, b.z, c.z }));
			const D3  o((std::max)({ lo.x - io_p.x, 0.0, io_p.x - hi.x }), (std::max)({ lo.y - io_p.y, 0.0, io_p.y - hi.y }), (std::max)({ lo.z - io_p.z, 0.0, io_p.z - hi.z }));
			if (o.Dot(o) >= best)
				continue;
			// the nearest point of the triangle
			const D3     ab = b - a, ac = c - a, ap = io_p - a;
			const double d1 = ab.Dot(ap), d2 = ac.Dot(ap), aa = ab.Dot(ab), cc = ac.Dot(ac), bc = ab.Dot(ac), den = aa * cc - bc * bc;
			double       u = den > 1e-12 ? (cc * d1 - bc * d2) / den : 0.0, v = den > 1e-12 ? (aa * d2 - bc * d1) / den : 0.0;
			if (u < 0 || v < 0 || u + v > 1) {
				double e = 1e300;
				auto   side = [&](const D3& p0, const D3& p1, double u0, double v0, double u1, double v1) {
                    const D3     s = p1 - p0;
                    const double t2 = std::clamp((io_p - p0).Dot(s) / (std::max)(s.Dot(s), 1e-12), 0.0, 1.0);
                    const D3     q = io_p - (p0 + s * t2);
                    if (q.Dot(q) < e) {
                        e = q.Dot(q);
                        u = u0 + (u1 - u0) * t2;
                        v = v0 + (v1 - v0) * t2;
                    }
				};
				side(a, b, 0, 0, 1, 0);
				side(b, c, 1, 0, 0, 1);
				side(c, a, 0, 1, 0, 0);
			}
			const D3 q = a + ab * u + ac * v, w = io_p - q;
			if (w.Dot(w) < best) {
				best = w.Dot(w);
				tri = t;
				at = q;
			}
		}
		if (tri == a_m.tris.size())
			return false;
		const auto& t = a_m.tris[tri];
		D3          n;
		if (a_m.Has(3))
			for (auto v : t)
				n = n + Detail::Bytes(&a_m.raw[v * a_m.stride + a_m.At(3)]);
		if (n.Len() < 0.3)
			n = (a_pos[t[1]] - a_pos[t[0]]).Cross(a_pos[t[2]] - a_pos[t[0]]);
		io_p = at;
		o_n = Detail::Unit(n);
		o_material = tri < a_m.material.size() ? a_m.material[tri] : static_cast<int>(Material::kMetal);
		return true;
	}

	inline std::vector<D3> Positions(const Mesh& a_m)
	{
		std::vector<D3> o(a_m.Count());
		for (std::size_t v = 0; v < o.size(); ++v)
			o[v] = D3(Rule::ReadPosition(&a_m.raw[v * a_m.stride]));
		return o;
	}

	// a_mayOpen: per site, whether it may be cut away (something is seen behind it); empty = all may
	// ------------------------------------------------------------------------------------------------ marks of spells (0.15.0)
	struct Tint
	{
		D3           pos, normal;
		float        energy = 1.0f;
		std::uint8_t element = kFire;
	};

	// gives a mesh vertex colours (white), in the engine's own order: after the tangents, before the bones. False: it cannot
	inline bool AddColours(Mesh& io_m)
	{
		if (io_m.Has(5))
			return true;
		if (io_m.Has(7) || io_m.Has(8) || io_m.stride + 4 > 60)
			return false;
		const std::uint32_t       at = io_m.Has(6) ? io_m.At(6) : io_m.stride, was = io_m.stride, now = was + 4;
		std::vector<std::uint8_t> raw(io_m.Count() * now, 0xFF);
		for (std::size_t v = 0; v < io_m.Count(); ++v) {
			std::memcpy(&raw[v * now], &io_m.raw[v * was], at);
			std::memcpy(&raw[v * now + at + 4], &io_m.raw[v * was + at], was - at);
		}
		io_m.raw.swap(raw);
		io_m.stride = now;
		auto set = [&](int a_shift, std::uint64_t a_value) { io_m.desc = (io_m.desc & ~(0xFull << a_shift)) | (a_value << a_shift); };
		set(0, now / 4);
		set(4 * 5 + 4, at / 4);
		if (io_m.Has(6))
			set(4 * 6 + 4, at / 4 + 1);
		io_m.desc |= 1ull << (44 + 5);
		return true;
	}

	// darkens what fire and lightning touched. a_material: per vertex (0: burns, 1: metal)
	inline void Paint(Mesh& io_m, const std::vector<Tint>& a_tints)
	{
		using namespace Detail;
		if (!io_m.Has(5))
			return;
		std::vector<std::uint8_t> hard(io_m.Count(), 0);
		for (std::size_t t = 0; t < io_m.tris.size() && t < io_m.material.size(); ++t)
			if (io_m.material[t] == Material::kMetal || io_m.material[t] == Material::kMail)
				for (auto v : io_m.tris[t])
					hard[v] = 1;
		for (std::size_t v = 0; v < io_m.Count(); ++v) {
			const D3 p(Rule::ReadPosition(&io_m.raw[v * io_m.stride]));
			double   c[3]{ 1, 1, 1 };
			for (auto& t : a_tints) {
				const D3     o = p - t.pos;
				const double z = o.Dot(t.normal), e = t.energy;
				const bool   acid = t.element == kAcid, fire = t.element == kFire || acid;  // acid spreads as a burn does
				const double r = fire ? (std::min)(8.5, 2.6 + 2.0 * std::sqrt(e)) : (std::min)(5.0, 1.8 + 1.1 * std::sqrt(e));
				if (z > 4.0 || z < -5.0 || o.Len() > r * 1.5)
					continue;
				const D3     flat = o - t.normal * z;
				double       w;
				if (fire) {
					w = 1.0 - flat.Len() / r + 0.55 * Noise(p, 1.7, 0xF12Eu) + 0.25 * Noise(p, 0.7, 0x51u);
				} else {
					// lightning: thin branches from where it struck
					const D3     u = Unit(std::fabs(t.normal.z) < 0.9 ? t.normal.Cross({ 0, 0, 1 }) : t.normal.Cross({ 1, 0, 0 })), s = t.normal.Cross(u);
					const double a = std::atan2(flat.Dot(s), flat.Dot(u)) + 0.9 * Noise(p, 1.4, 0x5A0Cu);
					w = 1.0 - flat.Len() / (r * (0.30 + 0.9 * std::pow(std::fabs(std::cos(2.5 * a)), 5.0)));
				}
				w = std::clamp(w * 1.6, 0.0, 1.0) * (std::min)(1.0, 0.45 + 0.45 * e);
				const double soft[3]{ 0.12, 0.09, 0.08 }, metal[3]{ 0.40, 0.30, 0.24 }, spark[3]{ 0.14, 0.14, 0.17 }, eaten[3]{ 0.40, 0.46, 0.20 };
				const double* to = acid ? eaten : !fire ? spark : hard[v] ? metal : soft;
				for (int k = 0; k < 3; ++k)
					c[k] = (std::min)(c[k], 1.0 + (to[k] - 1.0) * w);
			}
			auto* q = &io_m.raw[v * io_m.stride + io_m.At(5)];
			for (int k = 0; k < 3; ++k)
				q[k] = static_cast<std::uint8_t>(std::lround(q[k] * c[k]));
		}
	}

	// how far a site moves another 3D part at a place: as its own
	inline D3 Beside(const Site& s, const Params& a_p, bool a_mayOpen, const D3& a_at)
	{
		using namespace Detail;
		const Frame f{ &s, ShapeOf(s, a_p, a_mayOpen), Unit(s.normal.Cross(s.along), { 0, 1, 0 }) };
		if ((a_at - s.pos).Len() > f.f.reach)
			return {};
		Shape bare = f.f;  // the dents alone: not the bent edges
		bare.mode = 0;
		const D3     d = s.normal * -Frame{ &s, bare, f.v }.Push(a_at);
		const double l = d.Len();
		return l > a_p.dentDepth * 1.5 ? d * (a_p.dentDepth * 1.5 / l) : d;
	}

	// how far in a site pushes what lies under it at a place (0: nothing there)
	inline D3 Under(const Site& s, const Params& a_p, bool a_mayOpen, const D3& a_at)
	{
		using namespace Detail;
		if ((a_at - s.pos).Len() > 16.0)
			return {};
		const Frame  f{ &s, ShapeOf(s, a_p, a_mayOpen), Unit(s.normal.Cross(s.along), { 0, 1, 0 }) };
		const double z = (a_at - s.pos).Dot(s.normal), d = (a_at - s.pos - s.normal * z).Len();
		if (z > 1.5 || z < -9.0 || d > f.f.reach * 1.25 + 1.0)
			return {};
		Shape bare = f.f;  // the dents alone: not the bent edges
		bare.mode = 0;
		const Frame  g{ &s, bare, f.v };
		const double fade = std::clamp((f.f.reach * 1.25 + 1.0 - d) / 1.5, 0.0, 1.0);
		// a body is made of big triangles: each corner goes in as far as the deepest place around it
		const D3     flat = a_at - s.normal * z;
		double       deep = (std::max)(0.0, g.Push(flat));
		for (int k = 0; k < 16; ++k) {
			const double t = k * 0.7853981634, r = k < 8 ? 1.3 : 2.6;
			deep = (std::max)(deep, g.Push(flat + s.along * (r * std::cos(t)) + f.v * (r * std::sin(t))));
		}
		return s.normal * -(deep + 0.35 * fade);
	}

	// where each metal or wooden site would break to: the nearest edge of its plate (the mesh's own border, another material, a
	// sharp fold); for wood, along the grain. After Sites, before Build
	inline void Edges(const Mesh& a_m, const std::vector<D3>& a_pos, std::vector<Site>& io_sites)
	{
		using namespace Detail;
		if (std::ranges::none_of(io_sites, [](auto& s) { return s.material == Material::kMetal || s.material == Material::kWood; }))
			return;
		std::vector<Rule::Vec3> places(a_pos.size());
		for (std::size_t v = 0; v < a_pos.size(); ++v)
			places[v] = { static_cast<float>(a_pos[v].x), static_cast<float>(a_pos[v].y), static_cast<float>(a_pos[v].z) };
		const auto                                                             place = Rule::Weld(places);
		const std::size_t                                                      nt = a_m.tris.size();
		std::unordered_map<std::uint64_t, std::array<std::uint32_t, 2>>        edge;
		std::vector<std::array<std::uint32_t, 3>>                              beside(nt, { UINT32_MAX, UINT32_MAX, UINT32_MAX });
		std::vector<D3>                                                        normal(nt);
		edge.reserve(nt * 2);
		for (std::uint32_t t = 0; t < nt; ++t) {
			const auto& T = a_m.tris[t];
			normal[t] = Unit((a_pos[T[1]] - a_pos[T[0]]).Cross(a_pos[T[2]] - a_pos[T[0]]));
			for (std::uint32_t k = 0; k < 3; ++k) {
				auto [it, fresh] = edge.try_emplace(Pair(place[T[k]], place[T[(k + 1) % 3]]), std::array<std::uint32_t, 2>{ t, k });
				if (!fresh) {
					beside[t][k] = it->second[0];
					beside[it->second[0]][it->second[1]] = t;
				}
			}
		}
		for (auto& s : io_sites) {
			if (s.material != Material::kMetal && s.material != Material::kWood)
				continue;
			const bool wood = s.material == Material::kWood;
			// the boards under the blow: the one way most of the wood around it runs
			double xx = 0, xy = 0, yy = 0;
			const D3 u = Unit(s.along - s.normal * s.along.Dot(s.normal), { 1, 0, 0 }), v = s.normal.Cross(u);
			for (std::uint32_t t = 0; wood && t < nt && t < a_m.grain.size(); ++t) {
				const auto& g = a_m.grain[t];
				if ((g[0] == 0 && g[1] == 0 && g[2] == 0) || normal[t].Dot(s.normal) < 0.5)
					continue;
				const auto& T = a_m.tris[t];
				double      d = 1e9;  // the nearest place of the triangle, roughly: boards are made of a few big ones
				for (int i = 0; i <= 4; ++i)
					for (int j = 0; i + j <= 4; ++j)
						d = (std::min)(d, (a_pos[T[0]] * (i / 4.0) + a_pos[T[1]] * (j / 4.0) + a_pos[T[2]] * ((4 - i - j) / 4.0) - s.pos).Len());
				if (d > 8.0)
					continue;
				const D3     w{ g[0], g[1], g[2] };
				const double near_ = 1.0 / (2.5 + d * d) / (std::max)(1e-9, w.Len()) * (std::min)(1.0, w.Len()), x = w.Dot(u), y = w.Dot(v);
				xx += near_ * x * x, xy += near_ * x * y, yy += near_ * y * y;
			}
			const bool   boards = xx + yy > 1e-9;
			const double turn = 0.5 * std::atan2(2 * xy, xx - yy);
			const D3     grain = boards ? Unit(u * std::cos(turn) + v * std::sin(turn)) : Unit(s.along);
			const D3 across = s.normal.Cross(grain);
			// from the triangle under the blow, outwards over the same plate
			std::uint32_t first = UINT32_MAX;
			double        best = 1e9;
			for (std::uint32_t t = 0; t < nt; ++t) {
				if (t < a_m.material.size() && a_m.material[t] != s.material)
					continue;
				const auto&  T = a_m.tris[t];
				const D3     c = (a_pos[T[0]] + a_pos[T[1]] + a_pos[T[2]]) * (1.0 / 3.0);
				const double d = (std::min)({ (c - s.pos).Len(), (a_pos[T[0]] - s.pos).Len(), (a_pos[T[1]] - s.pos).Len(), (a_pos[T[2]] - s.pos).Len() }) + (normal[t].Dot(s.normal) < 0.2 ? 3.0 : 0.0);
				if (d < best)
					best = d, first = t;
			}
			if (first == UINT32_MAX)
				continue;
			const double                      most = wood ? 18.0 : 11.0;
			std::vector<std::uint32_t>        go{ first };
			std::unordered_set<std::uint32_t> seen{ first };
			double                            nearest = 1e9;
			D3                                to;
			for (std::size_t i = 0; i < go.size(); ++i) {
				const auto& T = a_m.tris[go[i]];
				for (int k = 0; k < 3; ++k) {
					const D3 &   a = a_pos[T[k]], e = a_pos[T[(k + 1) % 3]] - a;
					const double t = (std::clamp)((s.pos - a).Dot(e) / (std::max)(e.Dot(e), 1e-12), 0.0, 1.0);
					D3           p = a + e * t;
					const auto   n = beside[go[i]][k];
					const bool   end = n == UINT32_MAX || (n < a_m.material.size() && a_m.material[n] != s.material) || normal[n].Dot(normal[go[i]]) < 0.15;
					if (end) {
						double d = (p - s.pos).Len();
						if (boards) {
							// the place of this border in line with the blow, along the boards
							const double y0 = (a - s.pos).Dot(across), y1 = (a + e - s.pos).Dot(across);
							if ((std::min)(std::fabs(y0), std::fabs(y1)) > 1.2 && (y0 < 0) == (y1 < 0))
								continue;
							p = a + e * (std::fabs(y1 - y0) > 1e-6 ? (std::clamp)(-y0 / (y1 - y0), 0.0, 1.0) : 0.5);
							d = std::fabs((p - s.pos).Dot(grain));
						}
						if (d < nearest)
							nearest = d, to = p;
					} else if ((p - s.pos).Len() < most && normal[n].Dot(s.normal) > -0.2 && seen.insert(n).second) {
						go.push_back(n);
					}
				}
			}
			D3 way = to - s.pos;
			way = way - s.normal * way.Dot(s.normal);
			if (nearest < 1e8 && nearest <= most) {
				s.edge = nearest;
				if (boards)
					s.along = way.Dot(grain) < 0 ? grain * -1.0 : grain;
				else if (way.Len() > 0.25)
					s.along = Unit(way, s.along);
			} else if (boards) {
				s.along = grain;
			}
		}
	}

	inline Result Build(const Mesh& a_in, std::vector<Site> a_sites, const Params& a_p, const std::vector<std::uint8_t>& a_mayOpen = {})
	{
		using namespace Detail;
		Result r;
		r.own = a_in.Count();
		Work w{ a_in, Positions(a_in) };
		if (w.m.material.size() != w.m.tris.size())
			w.m.material.assign(w.m.tris.size(), Material::kMetal);
		if (w.m.part.size() != w.m.tris.size())
			w.m.part.assign(w.m.tris.size(), 0);
		std::vector<Frame> frames;
		for (std::size_t i = 0; i < a_sites.size(); ++i) {
			auto& s = a_sites[i];
			Frame f{ &s, ShapeOf(s, a_p, a_mayOpen.empty() || (i < a_mayOpen.size() && a_mayOpen[i])), Unit(s.normal.Cross(s.along), { 0, 1, 0 }) };
			s.open = f.f.cutLong > 0;
			s.burnt = f.f.burnt;
			s.chunk = f.f.mode == 1 ? (f.f.crack >= 2.0 ? static_cast<float>(f.f.half + f.f.back) : 0.0f) : f.f.mode == 2 && f.f.crack < 2.0 ? 0.0f : f.f.cutWide >= 1.2 ? static_cast<float>((std::max)(f.f.cutLong, f.f.cutWide)) : 0.0f;
			frames.push_back(f);
		}
		const std::size_t limit = (std::min)(r.own + static_cast<std::size_t>((std::max)(0, a_p.maxNew)), static_cast<std::size_t>(a_p.maxVertices));

		// 1. finer around the sites. An edge is split when it is too long for a site it passes near: a matter of places only
		auto split = [&](const D3& a, const D3& b) {
			const D3     s = b - a;
			const double len2 = s.Dot(s);
			for (auto& f : frames) {
				const double t = std::clamp((f.s->pos - a).Dot(s) / (std::max)(len2, 1e-12), 0.0, 1.0);
				const double d = (a + s * t - f.s->pos).Len();
				if (d > f.f.reach)
					continue;
				if (f.f.mode == 1) {
					// fine under the blows and along the line it breaks on; the piece itself need not be
					double line = 1e9;
					for (const D3& q : { a, (a + b) * 0.5, b })
						line = (std::min)(line, std::fabs(f.Bite(f.Local(q), q)));
					const double near_ = (std::min)(line, (std::max)(0.0, d - f.f.core * 1.25));
					const double want = f.f.size + (std::max)(0.0, near_ - 0.4) * 0.5;
					if (len2 > want * want * 1.96)
						return true;
					continue;
				}
				// fine in the middle and where it is cut, coarser towards the edge of what moves
				const double fine = (std::max)({ f.f.core, f.f.cutLong, f.f.cutWide }) * 1.25;
				const double want = d < fine ? f.f.size : f.f.size + (d - fine) * 0.45;
				if (len2 > want * want * 1.96)
					return true;
			}
			return false;
		};
		for (int round = 0; round < 6 && !frames.empty(); ++round) {
			std::unordered_map<std::uint64_t, std::uint32_t> middle;
			std::vector<std::array<std::uint32_t, 3>>        tris;
			std::vector<std::uint8_t>                        mat;
			std::vector<std::uint32_t>                       part;
			const auto&                                      T = w.m.tris;
			// what this round would add, first: a round is made whole or not at all (half a round would leave cracks)
			std::vector<std::uint8_t> mark(T.size(), 0);
			for (std::size_t t = 0; t < T.size(); ++t) {
				const D3 &a = w.pos[T[t][0]], &b = w.pos[T[t][1]], &c = w.pos[T[t][2]];
				const D3  mid = (a + b + c) * (1.0 / 3.0);
				const double big = (std::max)({ (a - mid).Len(), (b - mid).Len(), (c - mid).Len() });
				if (std::ranges::none_of(frames, [&](auto& f) { return (f.s->pos - mid).Len() < f.f.reach + big; }))
					continue;
				for (int k = 0; k < 3; ++k) {
					const std::uint32_t i = T[t][k], j = T[t][(k + 1) % 3];
					if (split(w.pos[i], w.pos[j])) {
						mark[t] |= 1 << k;
						middle.try_emplace(Pair(i, j), UINT32_MAX);
					}
				}
			}
			if (middle.empty())
				break;
			if (w.m.Count() + middle.size() > limit) {
				r.full = true;
				break;
			}
			auto mid = [&](std::uint32_t i, std::uint32_t j) {
				auto& v = middle[Pair(i, j)];
				if (v == UINT32_MAX)
					v = w.Between((std::min)(i, j), (std::max)(i, j), 0.5);
				return v;
			};
			tris.reserve(T.size() + middle.size() * 2);
			for (std::size_t t = 0; t < T.size(); ++t) {
				const auto old = T[t];
				auto       put = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
                    tris.push_back({ a, b, c });
                    mat.push_back(w.m.material[t]);
                    part.push_back(w.m.part[t]);
				};
				const int m = mark[t];
				if (!m) {
					put(old[0], old[1], old[2]);
					continue;
				}
				if (m == 7) {
					const auto a = mid(old[0], old[1]), b = mid(old[1], old[2]), c = mid(old[2], old[0]);
					put(old[0], a, c), put(a, old[1], b), put(c, b, old[2]), put(a, b, c);
					continue;
				}
				// turned so that the first edge is split (one edge), or the first two are (two edges)
				int k = 0;
				if (m == 1 || m == 2 || m == 4)
					k = m == 1 ? 0 : m == 2 ? 1 : 2;
				else
					k = m == 3 ? 0 : m == 6 ? 1 : 2;
				const std::uint32_t a = old[k], b = old[(k + 1) % 3], c = old[(k + 2) % 3], ab = mid(a, b);
				if (m == 1 || m == 2 || m == 4) {
					put(a, ab, c), put(ab, b, c);
				} else {
					const auto bc = mid(b, c);
					put(ab, b, bc);
					if ((w.pos[a] - w.pos[bc]).Len() < (w.pos[ab] - w.pos[c]).Len())
						put(a, ab, bc), put(a, bc, c);
					else
						put(a, ab, c), put(ab, bc, c);
				}
			}
			w.m.tris.swap(tris);
			w.m.material.swap(mat);
			w.m.part.swap(part);
		}

		// 2. cut along the outlines
		std::vector<std::pair<std::uint32_t, std::uint32_t>> rim;      // edges of what stays along a cut, with the way round
		std::vector<std::uint16_t>                           rimSite;
		std::vector<std::uint8_t>                            rimMat;
		std::vector<std::uint32_t>                           rimPart;
		for (std::size_t i = 0; i < frames.size(); ++i) {
			const Frame& f = frames[i];
			if (f.f.cutLong <= 0)
				continue;
			const double                                     far_ = (std::max)(f.f.cutLong, f.f.cutWide) * (1.0 + f.f.ragged) + (f.f.mode == 1 ? f.f.half + 5.5 : 1.5);
			std::unordered_map<std::uint64_t, std::uint32_t> cross;
			std::unordered_map<std::uint32_t, double>        value;
			auto                                             F = [&](std::uint32_t v) {
                auto [it, fresh] = value.try_emplace(v, 0.0);
                if (fresh) {
                    it->second = f.Outline(w.pos[v]);
                    if (std::fabs(it->second) < 1e-4)
                        it->second = 1e-4;  // never exactly on the line
                }
                return it->second;
			};
			auto at = [&](std::uint32_t a, std::uint32_t b) {
				auto [it, fresh] = cross.try_emplace(Pair(a, b), 0u);
				if (fresh) {
					const std::uint32_t lo = (std::min)(a, b), hi = (std::max)(a, b);
					const double        x = F(lo), y = F(hi);
					it->second = w.Between(lo, hi, std::clamp(x / (x - y), 0.02, 0.98));
				}
				return it->second;
			};
			std::vector<std::array<std::uint32_t, 3>> tris;
			std::vector<std::uint8_t>                 mat;
			std::vector<std::uint32_t>                part;
			for (std::size_t t = 0; t < w.m.tris.size(); ++t) {
				const auto T = w.m.tris[t];
				const auto M = w.m.material[t];
				const auto P = w.m.part[t];
				auto       keep = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
                    tris.push_back({ a, b, c });
                    mat.push_back(M);
                    part.push_back(P);
				};
				auto go = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
					r.gone.push_back({ a, b, c });
					r.goneSite.push_back(static_cast<std::uint16_t>(i));
					r.gonePart.push_back(P);
				};
				// near enough only; another material is split along the line too (its neighbour is: no crack) but all of it stays
				const bool mine = M == f.s->material;
				if ((std::min)({ (w.pos[T[0]] - f.s->pos).Len(), (w.pos[T[1]] - f.s->pos).Len(), (w.pos[T[2]] - f.s->pos).Len() }) > far_) {
					keep(T[0], T[1], T[2]);
					continue;
				}
				const bool in[3]{ F(T[0]) < 0, F(T[1]) < 0, F(T[2]) < 0 };
				const int  n = in[0] + in[1] + in[2];
				if (n == 0) {
					keep(T[0], T[1], T[2]);
				} else if (n == 3) {
					mine ? go(T[0], T[1], T[2]) : keep(T[0], T[1], T[2]);
				} else if (w.m.Count() + 2 > limit + 2000 || w.m.Count() + 2 > static_cast<std::size_t>(a_p.maxVertices)) {
					n == 2 && mine ? go(T[0], T[1], T[2]) : keep(T[0], T[1], T[2]);
					r.full = true;
				} else {
					// the odd corner out first
					const int           k = n == 1 ? (in[0] ? 0 : in[1] ? 1 : 2) : (!in[0] ? 0 : !in[1] ? 1 : 2);
					const std::uint32_t a = T[k], b = T[(k + 1) % 3], c = T[(k + 2) % 3], ab = at(a, b), ac = at(a, c);
					if (!mine) {
						keep(a, ab, ac), keep(ab, b, c), keep(ab, c, ac);
						continue;
					}
					if (n == 1) {
						go(a, ab, ac);
						keep(ab, b, c), keep(ab, c, ac);
						rim.push_back({ ac, ab });
					} else {
						keep(a, ab, ac);
						go(ab, b, c), go(ab, c, ac);
						rim.push_back({ ab, ac });
					}
					rimSite.push_back(static_cast<std::uint16_t>(i));
					rimPart.push_back(P);
					rimMat.push_back(M);
				}
			}
			w.m.tris.swap(tris);
			w.m.material.swap(mat);
			w.m.part.swap(part);
		}
		// what is left hanging in the air inside a hole (crumbs, the rivets of a piece that went) goes with it
		if (!r.gone.empty()) {
			std::vector<Rule::Vec3> places(w.pos.size());
			for (std::size_t v = 0; v < places.size(); ++v)
				places[v] = { static_cast<float>(w.pos[v].x), static_cast<float>(w.pos[v].y), static_cast<float>(w.pos[v].z) };
			const auto                 place = Rule::Weld(places);
			std::vector<std::uint32_t> up(places.size());
			for (std::uint32_t v = 0; v < up.size(); ++v)
				up[v] = v;
			auto root = [&](std::uint32_t v) {
				while (up[v] != v)
					v = up[v] = up[up[v]];
				return v;
			};
			for (auto& t : w.m.tris) {
				up[root(place[t[1]])] = root(place[t[0]]);
				up[root(place[t[2]])] = root(place[t[0]]);
			}
			std::unordered_map<std::uint32_t, std::pair<double, D3>> size;  // area, middle x area
			std::vector<std::uint32_t>                               of(w.m.tris.size());
			for (std::size_t t = 0; t < w.m.tris.size(); ++t) {
				const auto&  T = w.m.tris[t];
				const double a = (w.pos[T[1]] - w.pos[T[0]]).Cross(w.pos[T[2]] - w.pos[T[0]]).Len() / 2;
				auto&        s = size[of[t] = root(place[T[0]])];
				s.first += a;
				s.second = s.second + (w.pos[T[0]] + w.pos[T[1]] + w.pos[T[2]]) * (a / 3.0);
			}
			std::unordered_map<std::uint32_t, std::uint16_t> falls;
			for (auto& [c, s] : size)
				if (s.first > 1e-9 && s.first < 2.5)
					for (std::size_t i = 0; i < frames.size(); ++i)
						if (a_sites[i].chunk > 0 && frames[i].Outline(s.second * (1.0 / s.first)) < 0.35) {
							falls.emplace(c, static_cast<std::uint16_t>(i));
							break;
						}
			if (!falls.empty()) {
				std::size_t n = 0;
				for (std::size_t t = 0; t < w.m.tris.size(); ++t) {
					if (auto it = falls.find(of[t]); it != falls.end()) {
						r.gone.push_back(w.m.tris[t]);
						r.goneSite.push_back(it->second);
						r.gonePart.push_back(w.m.part[t]);
						continue;
					}
					w.m.tris[n] = w.m.tris[t];
					w.m.material[n] = w.m.material[t];
					w.m.part[n++] = w.m.part[t];
				}
				w.m.tris.resize(n);
				w.m.material.resize(n);
				w.m.part.resize(n);
				// no rim along a crumb that went
				std::size_t k = 0;
				for (std::size_t i = 0; i < rim.size(); ++i)
					if (!falls.contains(root(place[rim[i].first]))) {
						rim[k] = rim[i];
						rimSite[k] = rimSite[i];
						rimMat[k] = rimMat[i];
						rimPart[k++] = rimPart[i];
					}
				rim.resize(k), rimSite.resize(k), rimMat.resize(k), rimPart.resize(k);
			}
		}
		for (auto s : r.goneSite)
			++a_sites[s].removed;

		// 3. push in. Vertices at the same place move together (their normals may differ at a hard edge: the site's is used)
		const std::size_t                                nv = w.m.Count();
		std::vector<double>                              push(nv, 0.0);
		std::vector<D3>                                  to(w.pos);
		std::vector<std::uint8_t>                        moved(nv, 0);
		std::vector<std::uint8_t>                        hard(nv, 0);  // belongs to a triangle that can be pushed
		for (std::size_t t = 0; t < w.m.tris.size(); ++t)
			for (auto v : w.m.tris[t])
				hard[v] |= 1 << w.m.material[t];
		for (auto& t : r.gone)
			for (auto v : t)
				hard[v] |= 0xFF;
		{
			// a place counts as hard if any of its vertices is: a seam between two parts stays closed
			std::vector<Rule::Vec3> places(nv);
			for (std::size_t v = 0; v < nv; ++v)
				places[v] = { static_cast<float>(w.pos[v].x), static_cast<float>(w.pos[v].y), static_cast<float>(w.pos[v].z) };
			const auto                place = Rule::Weld(places);
			std::vector<std::uint8_t> all(nv, 0);
			for (std::size_t v = 0; v < nv; ++v)
				all[place[v]] |= hard[v];
			for (std::size_t v = 0; v < nv; ++v)
				hard[v] = all[place[v]];
			for (std::size_t v = 0; v < nv; ++v) {
				D3 d;
				for (auto& f : frames) {
					if ((w.pos[v] - f.s->pos).Len() > f.f.reach)
						continue;
					// every layer there goes in together, by the same amount: none comes out through another
					d = d - f.s->normal * f.Push(w.pos[v]);
				}
				if (const double l = d.Len(); l > 1e-5) {
					to[v] = w.pos[v] + d * ((std::min)(l, a_p.dentDepth * 1.5) / l);
					moved[v] = 1;
				}
			}
			// the light: each normal turns as the surface under it turned
			std::vector<D3> before(nv), after(nv);
			auto            add = [&](const std::array<std::uint32_t, 3>& t) {
                if (!moved[t[0]] && !moved[t[1]] && !moved[t[2]])
                    return;
                const D3 b = (w.pos[t[1]] - w.pos[t[0]]).Cross(w.pos[t[2]] - w.pos[t[0]]), a = (to[t[1]] - to[t[0]]).Cross(to[t[2]] - to[t[0]]);
                for (auto v : t) {
                    before[place[v]] = before[place[v]] + b;
                    after[place[v]] = after[place[v]] + a;
                }
			};
			for (auto& t : w.m.tris)
				add(t);
			for (auto& t : r.gone)
				add(t);
			for (std::size_t v = 0; v < nv; ++v) {
				std::uint8_t* raw = &w.m.raw[v * w.m.stride];
				if (moved[v])
					Rule::WritePosition(raw, static_cast<float>(to[v].x), static_cast<float>(to[v].y), static_cast<float>(to[v].z));
				const D3 &b = before[place[v]], &a = after[place[v]];
				if (!w.m.Has(3) || b.Len() < 1e-9 || a.Len() < 1e-9)
					continue;
				const D3 ub = Unit(b), ua = Unit(a);
				if (ub.Dot(ua) > 0.99999)
					continue;
				// the turn that takes ub to ua
				const D3     ax = ub.Cross(ua);
				const double c = ub.Dot(ua), k = 1.0 / (std::max)(1.0 + c, 0.05);
				auto         turn = [&](const D3& x) { return x * c + ax.Cross(x) + ax * (ax.Dot(x) * k); };
				auto*        nb = raw + w.m.At(3);
				const D3     n = Unit(turn(Unit(Bytes(nb))));
				float        bx = 0;
				std::memcpy(&bx, raw + 12, 4);
				if (w.m.Has(4)) {
					auto*    tb = raw + w.m.At(4);
					const D3 t = turn(Bytes(tb)), bi = turn({ bx, nb[3] / 127.5 - 1.0, tb[3] / 127.5 - 1.0 });
					tb[0] = Byte(t.x), tb[1] = Byte(t.y), tb[2] = Byte(t.z), tb[3] = Byte(bi.z);
					nb[3] = Byte(bi.y);
					bx = static_cast<float>(std::clamp(bi.x, -1.0, 1.0));
					std::memcpy(raw + 12, &bx, 4);
				}
				nb[0] = Byte(n.x), nb[1] = Byte(n.y), nb[2] = Byte(n.z);
			}
		}
		w.pos.swap(to);

		// 4. the rim: a thin edge going in, seen from both sides
		r.rim = w.m.tris.size();
		std::unordered_map<std::uint64_t, std::uint32_t> inner;
		auto                                             below = [&](std::uint32_t v, std::uint16_t a_site) {
            auto [it, fresh] = inner.try_emplace((static_cast<std::uint64_t>(a_site) << 32) | v, 0u);
            if (fresh) {
                const std::uint32_t n = w.Between(v, v, 0.0);
                const auto&         f = frames[a_site];
                D3                  l = w.pos[v] - f.s->pos;
                l = l - f.s->normal * l.Dot(f.s->normal);
                const D3 p = w.pos[v] - f.s->normal * f.f.thick;
                w.pos[n] = p;
                std::uint8_t* raw = &w.m.raw[n * w.m.stride];
                Rule::WritePosition(raw, static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
                it->second = n;
            }
            return it->second;
		};
		for (std::size_t i = 0; i < rim.size(); ++i) {
			const auto& f = frames[rimSite[i]];
			if (f.f.thick <= 0 || w.m.Count() + 2 > static_cast<std::size_t>(a_p.maxVertices))
				continue;
			const auto [a, b] = rim[i];
			const auto c = below(a, rimSite[i]), d = below(b, rimSite[i]);
			for (const std::array<std::uint32_t, 3>& t : { std::array<std::uint32_t, 3>{ a, c, b }, { b, c, d }, { a, b, c }, { b, d, c } }) {
				w.m.tris.push_back(t);
				w.m.material.push_back(rimMat[i]);
				w.m.part.push_back(rimPart[i]);
			}
		}
		r.mesh = std::move(w.m);
		r.sites = std::move(a_sites);
		return r;
	}
}
