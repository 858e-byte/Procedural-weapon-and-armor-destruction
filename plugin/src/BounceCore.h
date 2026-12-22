// Procedural Armor Destruction - how much of its own physics the body shown under a broken armour keeps, point by point (0.36.1), with no game
// code: compiled into the plugin (Cut.cpp) AND into the desk test tools\bounce_test.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A player: "when the chest armor is damaged, if the body is using SMP physics, it will clearly go through the armor". Before, one choice for the
// whole armour: the body stiff, or its whole swing under a plate that does not move. Here (iBodyBounce=3), in the armour's rest pose:
//   1. the nearest face of what is left of the armour, around each point of the body that physics moves;
//   2. under it, the point swings as much as that face does (a rigid plate: not at all);
//   3. away from it, its own physics come back little by little;
//   4. what it no longer takes from its soft bones goes to the firm bone they hang on. Nothing to work out at each frame.
#pragma once

#include "HairFit.h"

#include <string>
#include <string_view>

namespace PAD::Bounce
{
	using HairFit::Tri;
	using HairFit::V;

	constexpr float kReach = 8.0f;     // past this distance a face covers nothing
	constexpr float kBeside = 4.0f;    // beside the edge of a plate, the physics come back over this distance
	constexpr float kDeep = 4.0f;      // a face up to this far over the skin holds it whole
	constexpr float kLoose = 0.02f;    // a point with less than this on its soft bones is left as it is

	struct Plates
	{
		std::vector<V>     pos;
		std::vector<Tri>   tris;
		std::vector<float> soft;   // how much of each vertex follows body physics
		std::vector<float> loose;  // ... and bones that are no part of a body (a cape's, a skirt's): those hold nothing
	};
	struct Skin
	{
		std::vector<V>     pos;  // in the plates' rest pose
		std::vector<Tri>   tris;
		std::vector<float> soft;
	};

	// triangles in a tree of boxes: the nearest one to a point
	class Near
	{
	public:
		explicit Near(const std::vector<Plates>& a_all)
		{
			for (auto& p : a_all)
				for (auto& t : p.tris) {
					if (t[0] >= p.pos.size() || t[1] >= p.pos.size() || t[2] >= p.pos.size())
						continue;
					const V &a = p.pos[t[0]], &b = p.pos[t[1]], &c = p.pos[t[2]];
					if (!a.Finite() || !b.Finite() || !c.Finite() || (b - a).Cross(c - a).Len() < 1e-6f)
						continue;
					_t.push_back({ a, b, c, { p.soft[t[0]], p.soft[t[1]], p.soft[t[2]] }, { p.loose[t[0]], p.loose[t[1]], p.loose[t[2]] } });
				}
			if (!_t.empty())
				Split(0, static_cast<std::uint32_t>(_t.size()));
		}
		struct Hit
		{
			V     at;
			float d2 = kReach * kReach, soft = 0.0f, loose = 0.0f;
			bool  any = false;
		};
		Hit Find(const V& a_p) const
		{
			Hit h;
			if (!_n.empty())
				Look(0, a_p, h);
			return h;
		}
		bool Empty() const { return _t.empty(); }

	private:
		struct T
		{
			V                    a, b, c;
			std::array<float, 3> soft, loose;
		};
		struct N
		{
			V             lo, hi;
			std::uint32_t from = 0, count = 0, right = 0;
		};
		std::vector<T> _t;
		std::vector<N> _n;

		void Split(std::uint32_t a_from, std::uint32_t a_to)
		{
			const auto me = _n.size();
			_n.emplace_back();
			V lo{ 1e9f, 1e9f, 1e9f }, hi{ -1e9f, -1e9f, -1e9f };
			for (auto i = a_from; i < a_to; ++i)
				for (const V& p : { _t[i].a, _t[i].b, _t[i].c }) {
					lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
					hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				}
			_n[me].lo = lo, _n[me].hi = hi;
			if (a_to - a_from <= 4) {
				_n[me].from = a_from, _n[me].count = a_to - a_from;
				return;
			}
			const V    s = hi - lo;
			const int  k = s.x >= s.y && s.x >= s.z ? 0 : s.y >= s.z ? 1 : 2;
			const auto mid = a_from + (a_to - a_from) / 2;
			std::nth_element(_t.begin() + a_from, _t.begin() + mid, _t.begin() + a_to,
				[k](const T& a, const T& b) { return a.a.At(k) + a.b.At(k) + a.c.At(k) < b.a.At(k) + b.b.At(k) + b.c.At(k); });
			Split(a_from, mid);
			const auto right = static_cast<std::uint32_t>(_n.size());
			_n[me].right = right;
			Split(mid, a_to);
		}
		static float Box(const N& n, const V& p)
		{
			const auto out = [](float a_v, float a_lo, float a_hi) { return a_v < a_lo ? a_lo - a_v : a_v > a_hi ? a_v - a_hi : 0.0f; };
			const V    d{ out(p.x, n.lo.x, n.hi.x), out(p.y, n.lo.y, n.hi.y), out(p.z, n.lo.z, n.hi.z) };
			return d.Dot(d);
		}
		// the nearest point of a triangle, as shares of its corners (Ericson, Real-Time Collision Detection, 5.1.5)
		static std::array<float, 3> Closest(const T& t, const V& p)
		{
			const V     ab = t.b - t.a, ac = t.c - t.a, ap = p - t.a;
			const float d1 = ab.Dot(ap), d2 = ac.Dot(ap);
			if (d1 <= 0 && d2 <= 0)
				return { 1, 0, 0 };
			const V     bp = p - t.b;
			const float d3 = ab.Dot(bp), d4 = ac.Dot(bp);
			if (d3 >= 0 && d4 <= d3)
				return { 0, 1, 0 };
			const float vc = d1 * d4 - d3 * d2;
			if (vc <= 0 && d1 >= 0 && d3 <= 0) {
				const float v = d1 / (d1 - d3);
				return { 1 - v, v, 0 };
			}
			const V     cp = p - t.c;
			const float d5 = ab.Dot(cp), d6 = ac.Dot(cp);
			if (d6 >= 0 && d5 <= d6)
				return { 0, 0, 1 };
			const float vb = d5 * d2 - d1 * d6;
			if (vb <= 0 && d2 >= 0 && d6 <= 0) {
				const float w = d2 / (d2 - d6);
				return { 1 - w, 0, w };
			}
			const float va = d3 * d6 - d5 * d4;
			if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
				const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
				return { 0, 1 - w, w };
			}
			const float k = 1.0f / (va + vb + vc), v = vb * k, w = vc * k;
			return { 1 - v - w, v, w };
		}
		void Look(std::uint32_t a_i, const V& a_p, Hit& h) const
		{
			const N& n = _n[a_i];
			if (n.count) {
				for (auto i = n.from; i < n.from + n.count; ++i) {
					const T&    t = _t[i];
					const auto  s = Closest(t, a_p);
					const V     q = t.a * s[0] + t.b * s[1] + t.c * s[2], d = q - a_p;
					const float d2 = d.Dot(d);
					if (d2 < h.d2)
						h = { q, d2, t.soft[0] * s[0] + t.soft[1] * s[1] + t.soft[2] * s[2], t.loose[0] * s[0] + t.loose[1] * s[1] + t.loose[2] * s[2], true };
				}
				return;
			}
			const auto  l = a_i + 1, r = n.right;
			const float dl = Box(_n[l], a_p), dr = Box(_n[r], a_p);
			for (const auto& [i, d] : { std::pair{ dl <= dr ? l : r, (std::min)(dl, dr) }, std::pair{ dl <= dr ? r : l, (std::max)(dl, dr) } })
				if (d < h.d2)
					Look(i, a_p, h);
		}
	};

	inline float Fade(float a_v, float a_from, float a_to)  // 1 up to a_from, 0 from a_to
	{
		const float s = std::clamp((a_v - a_from) / (a_to - a_from), 0.0f, 1.0f);
		return 1.0f - s * s * (3.0f - 2.0f * s);
	}

	// how much of its soft bones each point of the body keeps: 1 all, 0 nothing
	inline std::vector<float> Keep(const Skin& a_body, const std::vector<Plates>& a_left)
	{
		const auto         n = a_body.pos.size();
		std::vector<float> keep(n, 1.0f);
		const Near         near_(a_left);
		if (near_.Empty() || a_body.soft.size() != n)
			return keep;
		// the points that share a place (the seams of the texture) are one: the same answer, no crack
		struct Key
		{
			std::int32_t x, y, z;
			bool         operator==(const Key&) const = default;
		};
		struct Hash
		{
			std::size_t operator()(const Key& k) const { return static_cast<std::size_t>(k.x) * 73856093u ^ static_cast<std::size_t>(k.y) * 19349663u ^ static_cast<std::size_t>(k.z) * 83492791u; }
		};
		std::unordered_map<Key, std::uint32_t, Hash> places;
		std::vector<std::uint32_t>                   one(n);
		for (std::uint32_t v = 0; v < n; ++v) {
			const V& p = a_body.pos[v];
			if (!p.Finite())
				return keep;
			one[v] = places.try_emplace({ static_cast<std::int32_t>(std::lround(p.x * 500)), static_cast<std::int32_t>(std::lround(p.y * 500)), static_cast<std::int32_t>(std::lround(p.z * 500)) }, v).first->second;
		}
		std::vector<V> normal(n);
		for (auto& t : a_body.tris) {
			if (t[0] >= n || t[1] >= n || t[2] >= n)
				continue;
			const V f = (a_body.pos[t[1]] - a_body.pos[t[0]]).Cross(a_body.pos[t[2]] - a_body.pos[t[0]]);
			for (auto c : t)
				normal[one[c]] = normal[one[c]] + f;
		}
		for (std::uint32_t v = 0; v < n; ++v) {
			if (one[v] != v || a_body.soft[v] < kLoose)
				continue;
			const auto h = near_.Find(a_body.pos[v]);
			if (!h.any)
				continue;
			const float l = normal[v].Len();
			const V     out = l > 1e-9f ? normal[v] * (1.0f / l) : V{ 0, 0, 1 }, d = h.at - a_body.pos[v];
			const float up = d.Dot(out), beside = (d - out * up).Len();
			const float hold = Fade(beside, 0.5f, kBeside) * (up >= 0 ? Fade(up, kDeep, kReach) : Fade(-up, 1.0f, 3.0f)) * (1.0f - std::clamp(h.loose, 0.0f, 1.0f));
			keep[v] = 1.0f + ((std::min)(1.0f, h.soft / a_body.soft[v]) - 1.0f) * hold;
		}
		// eased over the neighbours, only ever down: what is held stays held
		for (int pass = 0; pass < 2; ++pass) {
			std::vector<float> sum(n, 0.0f), num(n, 0.0f);
			for (auto& t : a_body.tris)
				if (t[0] < n && t[1] < n && t[2] < n)
					for (int k = 0; k < 3; ++k) {
						const auto a = one[t[k]], b = one[t[(k + 1) % 3]];
						sum[a] += keep[b], sum[b] += keep[a], num[a] += 1, num[b] += 1;
					}
			for (std::uint32_t v = 0; v < n; ++v)
				if (one[v] == v && num[v] > 0 && a_body.soft[v] >= kLoose)
					keep[v] = (std::min)(keep[v], 0.5f * keep[v] + 0.5f * sum[v] / num[v]);
		}
		for (std::uint32_t v = 0; v < n; ++v)
			keep[v] = keep[one[v]];
		return keep;
	}

	// a_firm: for each bone, the firm one it hangs on (-1: this one is not soft, or hangs on none: left as it is)
	inline void Hold(std::array<float, 4>& a_w, std::array<std::uint8_t, 4>& a_b, const std::vector<int>& a_firm, float a_keep)
	{
		if (a_keep >= 0.999f)
			return;
		for (int k = 0; k < 4; ++k) {
			const int firm = a_w[k] > 0.0f && a_b[k] < a_firm.size() ? a_firm[a_b[k]] : -1;
			if (firm < 0)
				continue;
			const float give = a_w[k] * (1.0f - a_keep);
			int         to = -1, strong = -1;
			for (int j = 0; j < 4; ++j) {
				if (a_w[j] > 0.0f && a_b[j] == firm)
					to = j;
				if (a_w[j] > 0.0f && a_b[j] < a_firm.size() && a_firm[a_b[j]] < 0 && (strong < 0 || a_w[j] > a_w[strong]))
					strong = j;
			}
			for (int j = 0; j < 4 && to < 0; ++j)
				if (a_w[j] <= 0.0f)
					to = j, a_w[j] = 0.0f, a_b[j] = static_cast<std::uint8_t>(firm);
			if (to < 0)
				to = strong;  // no room: the strongest of its firm ones
			if (to < 0) {     // four soft bones: the weakest gives its room
				int weak = 0;
				for (int j = 1; j < 4; ++j)
					if (a_w[j] < a_w[weak])
						weak = j;
				const float was = a_w[weak];
				a_b[weak] = static_cast<std::uint8_t>(firm);
				if (weak == k)
					continue;  // all of it is firm now
				a_w[k] += was;  // its share goes to the one looked at, then is shared as asked
				a_w[weak] = a_w[k] * (1.0f - a_keep);
				a_w[k] *= a_keep;
				continue;
			}
			a_w[k] -= give;
			a_w[to] += give;
		}
	}

	// the firm bone a soft one hangs on, by name, when the skeleton itself does not say
	inline std::string FirmName(std::string_view a_soft)
	{
		std::string l(a_soft);
		std::ranges::transform(l, l.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
		const auto has = [&](const char* w) { return l.find(w) != std::string::npos; };
		const bool right = has("npc r ") || l.starts_with("r ");
		if (has("breast"))
			return "NPC Spine2 [Spn2]";
		if (has("belly"))
			return "NPC Spine [Spn0]";
		if (has("thigh"))
			return right ? "NPC R Thigh [RThg]" : "NPC L Thigh [LThg]";
		if (has("calf"))
			return right ? "NPC R Calf [RClf]" : "NPC L Calf [LClf]";
		return "NPC Pelvis [Pelv]";
	}
}
