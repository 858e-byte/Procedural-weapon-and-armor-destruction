// Procedural Armor Destruction - what an armour is made of, triangle by triangle (no game code: the plugin and tools\damage_lab
// compile this same file)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One 3D part often holds metal, leather, fur and cloth on a single texture (223 of 399 of his armours): the name of the part or
// the keywords of the piece are not enough. Each triangle is judged on its textures - colour, shine (alpha of the normal map),
// reflection mask, how rough the picture is - together with the words in the names and the kind of piece, then neighbours are
// made to agree.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cctype>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "Dds.h"

namespace PAD::Material
{
	enum Kind : std::uint8_t
	{
		kMetal, kLeather, kCloth, kFur, kMail, kWood, kBone, kKinds  // kBone: 0.18.1 (bone, bonemold, chitin, dragon bone and scales)
	};
	inline constexpr const char* kNames[kKinds]{ "metal", "leather", "cloth", "fur", "mail", "wood", "bone" };

	using Scores = std::array<float, kKinds>;

	// words (lower case) in a name, and what they speak for
	inline void AddWords(std::string_view a_lower, float a_weight, Scores& o_s)
	{
		struct Word
		{
			std::string_view w;
			Kind             k;
			float            f;
		};
		static constexpr Word kWords[]{ { "chainmail", kMail, 3 }, { "chain", kMail, 1.5f }, { "ringmail", kMail, 3 }, { "_mail", kMail, 2 }, { "fur", kFur, 5 },
			{ "pelt", kFur, 4 }, { "feather", kFur, 2 }, { "cloth", kCloth, 2.5f }, { "fabric", kCloth, 3 }, { "cape", kCloth, 2.5f }, { "cloak", kCloth, 2 },
			{ "skirt", kCloth, 1.2f }, { "robe", kCloth, 2.5f }, { "shirt", kCloth, 2.5f }, { "tunic", kCloth, 2.5f }, { "pants", kCloth, 2 }, { "linen", kCloth, 3 },
			{ "wool", kCloth, 3 }, { "silk", kCloth, 3 }, { "scarf", kCloth, 3 }, { "hood", kCloth, 2 }, { "sash", kCloth, 2.5f }, { "dress", kCloth, 2 },
			{ "sleeve", kCloth, 1.5f }, { "brief", kCloth, 2.5f }, { "underwear", kCloth, 3 }, { "leather", kLeather, 3 }, { "strap", kLeather, 2 },
			{ "belt", kLeather, 1.5f }, { "hide", kLeather, 1.5f }, { "satchel", kLeather, 2.5f }, { "pouch", kLeather, 2.5f }, { "bag", kLeather, 2 },
			{ "glove", kLeather, 1 }, { "boot", kLeather, 1 }, { "metal", kMetal, 3 }, { "steel", kMetal, 0.6f }, { "iron", kMetal, 0.6f }, { "plate", kMetal, 1 },
			{ "pauldron", kMetal, 1 }, { "buckle", kMetal, 3 }, { "rivet", kMetal, 3 }, { "bolt", kMetal, 3 }, { "gold", kMetal, 1 }, { "silver", kMetal, 1 },
			{ "ebony", kMetal, 0.6f }, { "elven", kMetal, 0.6f }, { "dwarven", kMetal, 1 }, { "glass", kMetal, 0.6f }, { "daedric", kMetal, 0.6f }, { "wood", kWood, 5.5f },
			{ "plank", kWood, 3 } };
		for (auto& w : kWords)
			if (a_lower.find(w.w) != std::string_view::npos)
				o_s[w.k] += w.f * a_weight;
	}

	struct Textures
	{
		const Dds::Image* colour = nullptr;  // each may be null
		const Dds::Image* normal = nullptr;  // its alpha: the shine
		const Dds::Image* mask = nullptr;    // the reflection mask
	};

	struct Feature
	{
		float lum = 0, sat = 0, warm = 0, shine = 0, mask = 0, rough = 0;
	};

	// a_uv: per vertex; a_tris: indices; a_place: the vertex each vertex shares its place with (Rule::Weld)
	template <class Tri>
	std::vector<std::uint8_t> Judge(const std::vector<std::array<float, 2>>& a_uv, const std::vector<Tri>& a_tris, const std::vector<std::uint32_t>& a_place,
		const Textures& a_tex, const Scores& a_prior, bool a_hard = false, std::vector<Feature>* o_features = nullptr)
	{
		const std::size_t    nt = a_tris.size();
		std::vector<Feature> f(nt);
		auto                 lumAt = [&](float u, float v) {
            const auto p = a_tex.colour->At(u, v);
            return (0.30f * p[0] + 0.59f * p[1] + 0.11f * p[2]) / 255.0f;
		};
		for (std::size_t t = 0; t < nt; ++t) {
			const auto &a = a_uv[a_tris[t][0]], &b = a_uv[a_tris[t][1]], &c = a_uv[a_tris[t][2]];
			Feature&    q = f[t];
			for (int k = 0; k < 4; ++k) {
				const float wa = k == 1 ? 0.6f : k == 0 ? 1 / 3.0f : 0.2f, wb = k == 2 ? 0.6f : k == 0 ? 1 / 3.0f : 0.2f, wc = 1 - wa - wb;
				const float u = a[0] * wa + b[0] * wb + c[0] * wc, v = a[1] * wa + b[1] * wb + c[1] * wc;
				if (a_tex.colour) {
					const auto  p = a_tex.colour->At(u, v);
					const float r = p[0] / 255.0f, g = p[1] / 255.0f, bl = p[2] / 255.0f, hi = (std::max)({ r, g, bl }), lo = (std::min)({ r, g, bl });
					const float l = 0.30f * r + 0.59f * g + 0.11f * bl;
					q.lum += l / 4;
					q.sat += (hi > 0.02f ? (hi - lo) / hi : 0.0f) / 4;
					q.warm += (hi > 0.02f ? (r - bl) / hi : 0.0f) / 4;
					// rough: how much the picture changes from one dot to the next, against its own brightness (fur, mail: a lot)
					const float du = 1.0f / a_tex.colour->w, dv = 1.0f / a_tex.colour->h;
					const float d = std::fabs(lumAt(u + du, v) - lumAt(u - du, v)) + std::fabs(lumAt(u, v + dv) - lumAt(u, v - dv));
					q.rough += d / (l + 0.06f) / 4;
				}
				if (a_tex.normal)
					q.shine += a_tex.normal->At(u, v)[3] / 255.0f / 4;
				if (a_tex.mask)
					q.mask += a_tex.mask->At(u, v)[0] / 255.0f / 4;
			}
		}
		// shine and mask are judged against the brightest of this 3D part: every author has his own scale
		auto top = [&](float Feature::* a_m) {
			std::vector<float> v;
			for (auto& q : f)
				v.push_back(q.*a_m);
			if (v.empty())
				return 0.0f;
			const auto k = v.begin() + static_cast<std::ptrdiff_t>(v.size() * 0.95);
			std::nth_element(v.begin(), k, v.end());
			return *k;
		};
		const float shineTop = top(&Feature::shine), maskTop = top(&Feature::mask);
		const bool  useMask = a_tex.mask && maskTop > 0.08f, useShine = a_tex.normal && shineTop > 0.08f && shineTop < 0.995f;
		std::vector<Scores> s(nt, a_prior);
		for (std::size_t t = 0; t < nt; ++t) {
			const Feature& q = f[t];
			Scores&        o = s[t];
			const float    m = useMask ? std::sqrt(std::clamp(q.mask / maskTop, 0.0f, 1.0f)) : -1.0f,  // root: a dim reflection is still metal
						sh = useShine ? std::clamp(q.shine / shineTop, 0.0f, 1.0f) : -1.0f;
			if (m >= 0) {  // the surest sign: the author painted where it reflects
				o[kMetal] += m < 0.28f ? (a_hard ? 2.0f : 10.0f) * (m - 0.28f) : 4.5f * (m - 0.28f);  // not painted: hardly ever metal
				o[kMail] += 1.5f * (m - 0.3f);
			}
			if (sh >= 0) {
				o[kMetal] += (m >= 0 ? 0.8f : 2.6f) * (sh - 0.45f);
				o[kCloth] += 1.2f * (0.30f - sh);
				o[kLeather] += 0.8f * (0.35f - std::fabs(sh - 0.35f));
			}
			if (a_tex.colour) {
				// gold is as warm as leather: the colour counts less where the mask says it reflects
				const float trust = m >= 0 ? std::clamp(1.3f - 2.2f * m, 0.0f, 1.0f) : 1.0f;
				const float brown = trust * std::clamp((q.warm - 0.18f) * 4.0f, -0.5f, 1.2f);
				o[kLeather] += 1.5f * brown;
				o[kWood] += 0.6f * brown;
				o[kMetal] += 1.4f * std::clamp(0.20f - q.sat, -0.35f, 0.2f) * 3.0f * (m >= 0 ? 0.3f * trust : 1.0f);
				o[kFur] += 2.2f * std::clamp(q.rough - 0.42f, -0.15f, 0.7f) * trust;
				o[kCloth] += 0.9f * std::clamp(0.30f - q.rough, -0.5f, 0.3f);
			}
		}
		// neighbours agree: each triangle takes part of its neighbours' scores (three rounds)
		std::unordered_map<std::uint64_t, std::array<std::uint32_t, 2>> edge;
		std::vector<std::array<std::uint32_t, 3>>                       beside(nt, { UINT32_MAX, UINT32_MAX, UINT32_MAX });
		edge.reserve(nt * 2);
		for (std::uint32_t t = 0; t < nt; ++t)
			for (std::uint32_t k = 0; k < 3; ++k) {
				const std::uint32_t i = a_place[a_tris[t][k]], j = a_place[a_tris[t][(k + 1) % 3]];
				const auto          key = (static_cast<std::uint64_t>((std::min)(i, j)) << 32) | (std::max)(i, j);
				auto [it, fresh] = edge.try_emplace(key, std::array<std::uint32_t, 2>{ t, k });
				if (!fresh) {
					beside[t][k] = it->second[0];
					beside[it->second[0]][it->second[1]] = t;
				}
			}
		for (int round = 0; round < 3; ++round) {
			auto n = s;
			for (std::size_t t = 0; t < nt; ++t)
				for (auto b : beside[t])
					if (b != UINT32_MAX)
						for (int k = 0; k < kKinds; ++k)
							n[t][k] += 0.45f * s[b][k];
			for (std::size_t t = 0; t < nt; ++t) {
				const float w = 1.0f + 0.45f * static_cast<float>(std::ranges::count_if(beside[t], [](auto b) { return b != UINT32_MAX; }));
				for (auto& x : n[t])
					x /= w;
			}
			s.swap(n);
		}
		std::vector<std::uint8_t> out(nt);
		for (std::size_t t = 0; t < nt; ++t)
			out[t] = static_cast<std::uint8_t>(std::ranges::max_element(s[t]) - s[t].begin());
		// specks: a patch of one kind under 12 triangles and 4 % of the part takes the kind that surrounds it most
		for (int round = 0; round < 2; ++round) {
			std::vector<std::uint8_t>  seen(nt, 0);
			std::vector<std::uint32_t> patch;
			for (std::uint32_t t = 0; t < nt; ++t) {
				if (seen[t])
					continue;
				patch.assign(1, t);
				seen[t] = 1;
				std::array<int, kKinds> around{};
				for (std::size_t i = 0; i < patch.size(); ++i)
					for (auto b : beside[patch[i]]) {
						if (b == UINT32_MAX)
							continue;
						if (out[b] != out[t])
							++around[out[b]];
						else if (!seen[b]) {
							seen[b] = 1;
							patch.push_back(b);
						}
					}
				const auto best = std::ranges::max_element(around);
				if (patch.size() < 12 && patch.size() < nt * 0.04 && *best > 0)
					for (auto x : patch)
						out[x] = static_cast<std::uint8_t>(best - around.begin());
			}
		}
		if (o_features)
			*o_features = std::move(f);
		return out;
	}

	// 0.18.1 (his question: "for armours made of bone, did you plan breaks and cracks?"): the pieces whose hard parts are bone,
	// horn, scales or shell, by their words only: bone has no look of its own in a texture. Not "dragon" alone: the dragon
	// priests' and many other armours are metal and cloth
	inline bool IsBone(std::string_view a_piece, std::string_view a_shape, std::string_view a_texture)
	{
		for (auto w : { "dragonbone", "dragonplate", "dragonscale", "dragon bone", "dragon scale", "dragon plate", "bonemold", "bone mold", "chitin", "skull", "antler", "ivory", "carapace",
				 "bones", "bone armor", "bone helm", "bone cuirass", "bone shield", "bone gaunt", "bone boot", "netch skull", "falmer" })
			if (a_piece.find(w) != std::string_view::npos || a_shape.find(w) != std::string_view::npos || a_texture.find(w) != std::string_view::npos)
				return true;
		return false;
	}

	// 0.29.1 (his wish: "can it shatter on impact and melt in fire?"): glass and stalhrim break as bone does (small pieces, cracks,
	// nothing bends), whatever their colour
	inline bool IsBrittle(std::string_view a_piece, std::string_view a_shape)
	{
		for (auto w : { "glass", "stalhrim" })
			if (a_piece.find(w) != std::string_view::npos || a_shape.find(w) != std::string_view::npos)
				return true;
		return false;
	}

	// 0.29.1: how its metal stands fire and blows, by its name. melt: x the heat before it runs and melts through (stalhrim never: ice that
	// does not melt; ebony and daedric late; gold, silver, elven soon). tough: x the force before a piece comes off. shard: x the size of what comes off
	struct Temper
	{
		float melt = 1.0f, tough = 1.0f, shard = 1.0f;
	};
	inline Temper TemperOf(std::string_view a_words)
	{
		const auto has = [&](std::string_view w) { return a_words.find(w) != std::string_view::npos; };
		if (has("stalhrim"))
			return { 100.0f, 1.0f, 0.75f };
		if (has("glass"))
			return { 1.6f, 0.85f, 0.65f };
		if (has("daedric"))
			return { 2.2f, 1.45f, 1.0f };
		if (has("ebony") || has("nightingale"))
			return { 1.9f, 1.35f, 1.0f };
		if (has("dwarven") || has("dwemer"))
			return { 0.85f, 1.1f, 1.0f };
		if (has("elven") || has("gilded") || has("golden") || has("gold"))
			return { 0.65f, 0.9f, 1.0f };
		if (has("silver"))
			return { 0.6f, 0.9f, 1.0f };
		if (has("orcish"))
			return { 1.2f, 1.15f, 1.0f };
		if (has("iron") || has("banded"))
			return { 0.95f, 0.9f, 1.0f };
		return {};
	}

	// bone, scales and chitin are hard: they dent, crack and chip as metal does, without reflecting
	inline bool IsHard(std::string_view a_piece, std::string_view a_shape)
	{
		for (auto w : { "dragon", "bone", "chitin", "scale" })
			if (a_piece.find(w) != std::string_view::npos || a_shape.find(w) != std::string_view::npos)
				return true;
		return false;
	}

	// the way the boards run under each wooden triangle (in the part's own frame, as long as it is sure; 0: not seen). The picture
	// changes least along the grain
	template <class Tri, class P>
	std::vector<std::array<float, 3>> Grain(const std::vector<std::array<float, 2>>& a_uv, const std::vector<Tri>& a_tris, const std::vector<P>& a_pos, const std::vector<std::uint8_t>& a_material,
		const Dds::Image* a_colour)
	{
		std::vector<std::array<float, 3>> way;
		if (!a_colour)
			return way;
		way.assign(a_tris.size(), { 0.0f, 0.0f, 0.0f });
		auto   lum = [&](double u, double v) {
            const auto p = a_colour->At(static_cast<float>(u), static_cast<float>(v));
            return (0.30 * p[0] + 0.59 * p[1] + 0.11 * p[2]) / 255.0;
		};
		const double du = 1.0 / a_colour->w, dv = 1.0 / a_colour->h;
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			if (a_material[t] != kWood)
				continue;
			const auto& T = a_tris[t];
			const auto &a = a_uv[T[0]], &b = a_uv[T[1]], &c = a_uv[T[2]];
			const double u1 = b[0] - a[0], v1 = b[1] - a[1], u2 = c[0] - a[0], v2 = c[1] - a[1], det = u1 * v2 - u2 * v1;
			if (std::fabs(det) < 1e-9)
				continue;
			const double e1[3]{ a_pos[T[1]].x - a_pos[T[0]].x, a_pos[T[1]].y - a_pos[T[0]].y, a_pos[T[1]].z - a_pos[T[0]].z };
			const double e2[3]{ a_pos[T[2]].x - a_pos[T[0]].x, a_pos[T[2]].y - a_pos[T[0]].y, a_pos[T[2]].z - a_pos[T[0]].z };
			double       pu[3], pv[3];
			for (int k = 0; k < 3; ++k)
				pu[k] = (e1[k] * v2 - e2[k] * v1) / det, pv[k] = (e2[k] * u1 - e1[k] * u2) / det;
			double    xx = 0, xy = 0, yy = 0;
			const int n = 12;
			for (int i = 0; i < n; ++i)
				for (int j = 0; i + j < n; ++j) {
					const double wb = (i + 0.33) / n, wc = (j + 0.33) / n;
					const double u = a[0] + u1 * wb + u2 * wc, v = a[1] + v1 * wb + v2 * wc;
					const double gx = lum(u + du, v) - lum(u - du, v), gy = lum(u, v + dv) - lum(u, v - dv);
					xx += gx * gx, xy += gx * gy, yy += gy * gy;
				}
			const double both = xx + yy;
			if (both < 1e-9)
				continue;
			const double turn = 0.5 * std::atan2(2 * xy, xx - yy) + 1.5707963, clear = std::sqrt((xx - yy) * (xx - yy) + 4 * xy * xy) / both;  // across the changes
			// one dot of the picture along the grain, on the surface
			double g[3], len = 0;
			for (int k = 0; k < 3; ++k)
				g[k] = pu[k] * std::cos(turn) * du + pv[k] * std::sin(turn) * dv, len += g[k] * g[k];
			const double cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2], cz = e1[0] * e2[1] - e1[1] * e2[0];
			const double area = std::sqrt(cx * cx + cy * cy + cz * cz) / 2;
			if (len < 1e-18)
				continue;
			const double k1 = area * clear / std::sqrt(len);
			way[t] = { static_cast<float>(g[0] * k1), static_cast<float>(g[1] * k1), static_cast<float>(g[2] * k1) };
		}
		return way;
	}

	// corrections by hand: "words = material", the words looked for in the shape's name and its texture's path (lower case)
	struct Fix
	{
		std::string word;
		Kind        kind = kMetal;
	};
	inline std::vector<Fix> ReadFixes(std::string_view a_text)
	{
		std::vector<Fix> out;
		while (!a_text.empty()) {
			const auto  end = a_text.find('\n');
			std::string line(a_text.substr(0, end));
			a_text.remove_prefix(end == std::string_view::npos ? a_text.size() : end + 1);
			line = line.substr(0, line.find(';'));
			const auto eq = line.find('=');
			if (eq == std::string::npos)
				continue;
			auto trim = [](std::string s) {
				const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
				s = a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
				std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
				return s;
			};
			const std::string word = trim(line.substr(0, eq)), kind = trim(line.substr(eq + 1));
			for (int k = 0; k < kKinds; ++k)
				if (!word.empty() && kind == kNames[k])
					out.push_back({ word, static_cast<Kind>(k) });
		}
		return out;
	}
	// the material a correction gives to a whole 3D part, or -1 (the last line that fits wins)
	inline int Fixed(const std::vector<Fix>& a_fixes, std::string_view a_shape, std::string_view a_texture)
	{
		int k = -1;
		for (auto& f : a_fixes)
			if (a_shape.find(f.word) != std::string_view::npos || a_texture.find(f.word) != std::string_view::npos)
				k = f.kind;
		return k;
	}

	// what the piece itself says: a_piece = its words in lower case ("heavy", "light", "cloth", its material keywords)
	inline Scores Prior(std::string_view a_piece, std::string_view a_shape, std::string_view a_texture)
	{
		Scores s{ 0.0f, 0.0f, 0.0f, -0.4f, -3.0f, -3.0f, -99.0f };  // bone: never by its looks (Source::Ready); mail and wood only when something names them
		if (a_piece.find("heavy") != std::string_view::npos)
			s[kMetal] += 0.9f;
		if (a_piece.find("light") != std::string_view::npos)
			s[kLeather] += 0.7f;
		if (a_piece.find("clothing") != std::string_view::npos) {
			s[kCloth] += 1.6f;
			s[kMetal] -= 0.6f;
			s[kLeather] -= 0.7f;
		}
		if (a_piece.find("hide") != std::string_view::npos || a_piece.find("fur") != std::string_view::npos)
			s[kFur] += 0.5f, s[kLeather] += 0.4f;
		if (a_piece.find("shield") != std::string_view::npos && a_piece.find("hide") == std::string_view::npos && a_piece.find("leather") == std::string_view::npos)
			s[kWood] += 4.2f, s[kLeather] -= 0.4f, s[kCloth] -= 0.2f;  // what is brown and dull on a shield is its boards
		if (IsHard(a_piece, a_shape))
			s[kMetal] += 1.6f, s[kLeather] -= 0.8f;
		AddWords(a_shape, 0.8f, s);
		AddWords(a_texture.substr(a_texture.find_last_of("\\/") == std::string_view::npos ? 0 : a_texture.find_last_of("\\/") + 1), 0.8f, s);
		return s;
	}
}
