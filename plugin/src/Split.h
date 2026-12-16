// Procedural Armor Destruction - a rigid shield split in two (plan 2, point 23; 0.17.4). No game code: Rigid.cpp and
// tools\shield_split.py (the same rule, in Python, for the pictures) use it.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shield lies in the plane of its two longest sizes; the line of the split runs along the longest of them, through the
// middle of the shield, wavy (wood splits along its grain, metal tears unevenly). Each triangle goes to the side its middle
// is on.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace PAD::Split
{
	struct P
	{
		float x = 0, y = 0, z = 0;
	};

	// 0.29.2 (his wish: a glass shield flies in shards): a_n pieces round the middle of the shield, in the plane of its two longest
	// sizes; each edge runs out from near the middle, crooked, as glass breaks (radial cracks first). out: per triangle, 0 to a_n - 1
	template <class Tri>
	std::vector<std::vector<std::uint8_t>> Shards(const std::vector<std::vector<P>>& a_pos, const std::vector<std::vector<Tri>>& a_tris, float a_seed, int a_n)
	{
		float lo[3]{ 1e30f, 1e30f, 1e30f }, hi[3]{ -1e30f, -1e30f, -1e30f };
		for (auto& s : a_pos)
			for (auto& p : s) {
				const float c[3]{ p.x, p.y, p.z };
				for (int k = 0; k < 3; ++k) {
					lo[k] = (std::min)(lo[k], c[k]);
					hi[k] = (std::max)(hi[k], c[k]);
				}
			}
		int order[3]{ 0, 1, 2 };
		for (int a = 0; a < 3; ++a)
			for (int b = a + 1; b < 3; ++b)
				if (hi[order[b]] - lo[order[b]] > hi[order[a]] - lo[order[a]])
					std::swap(order[a], order[b]);
		const int   u_ = order[0], v_ = order[1];
		// the blow broke it a little off the middle
		const float cu = (lo[u_] + hi[u_]) * 0.5f + 0.12f * (hi[u_] - lo[u_]) * std::sin(a_seed * 3.1f);
		const float cv = (lo[v_] + hi[v_]) * 0.5f + 0.12f * (hi[v_] - lo[v_]) * std::cos(a_seed * 2.3f);
		const float su = (std::max)(1.0f, hi[u_] - lo[u_]), sv = (std::max)(1.0f, hi[v_] - lo[v_]);
		std::vector<std::vector<std::uint8_t>> out(a_pos.size());
		for (std::size_t i = 0; i < a_pos.size(); ++i) {
			out[i].assign(a_tris[i].size(), 0);
			for (std::size_t t = 0; t < a_tris[i].size(); ++t) {
				float c[3]{ 0, 0, 0 };
				for (auto v : a_tris[i][t]) {
					c[0] += a_pos[i][v].x / 3.0f;
					c[1] += a_pos[i][v].y / 3.0f;
					c[2] += a_pos[i][v].z / 3.0f;
				}
				const float x = (c[u_] - cu) / su, y = (c[v_] - cv) / sv, r = std::sqrt(x * x + y * y);
				float       a = std::atan2(y, x) / 6.2832f + 0.5f;  // 0 to 1 round the middle
				a += 0.045f * std::sin(r * 23.0f + a_seed) + 0.02f * std::sin(r * 61.0f + 2.0f * a_seed);  // crooked edges
				a += a_seed * 0.017f;
				a -= std::floor(a);
				out[i][t] = static_cast<std::uint8_t>((std::min)(a_n - 1, static_cast<int>(a * static_cast<float>(a_n))));
			}
		}
		return out;
	}

	// a_pos: every shape's vertices (one frame); out: per shape, per triangle, 0 or 1 (the two halves). a_seed: from the shield
	template <class Tri>
	std::vector<std::vector<std::uint8_t>> Halves(const std::vector<std::vector<P>>& a_pos, const std::vector<std::vector<Tri>>& a_tris, float a_seed)
	{
		float lo[3]{ 1e30f, 1e30f, 1e30f }, hi[3]{ -1e30f, -1e30f, -1e30f };
		for (auto& s : a_pos)
			for (auto& p : s) {
				const float c[3]{ p.x, p.y, p.z };
				for (int k = 0; k < 3; ++k) {
					lo[k] = (std::min)(lo[k], c[k]);
					hi[k] = (std::max)(hi[k], c[k]);
				}
			}
		// the axes by size: along = the longest (the split runs along it), across = the second (the halves lie either side)
		int order[3]{ 0, 1, 2 };
		for (int a = 0; a < 3; ++a)
			for (int b = a + 1; b < 3; ++b)
				if (hi[order[b]] - lo[order[b]] > hi[order[a]] - lo[order[a]])
					std::swap(order[a], order[b]);
		const int   along = order[0], across = order[1];
		const float mid = (lo[across] + hi[across]) * 0.5f, length = (std::max)(1.0f, hi[along] - lo[along]);
		const float width = hi[across] - lo[across];
		std::vector<std::vector<std::uint8_t>> out(a_pos.size());
		for (std::size_t i = 0; i < a_pos.size(); ++i) {
			out[i].assign(a_tris[i].size(), 0);
			for (std::size_t t = 0; t < a_tris[i].size(); ++t) {
				float c[3]{ 0, 0, 0 };
				for (auto v : a_tris[i][t]) {
					c[0] += a_pos[i][v].x / 3.0f;
					c[1] += a_pos[i][v].y / 3.0f;
					c[2] += a_pos[i][v].z / 3.0f;
				}
				const float u = (c[along] - lo[along]) / length;  // 0 to 1 along the split
				const float wave = width * (0.06f * std::sin(u * 9.0f + a_seed) + 0.035f * std::sin(u * 23.0f + 2.0f * a_seed));
				out[i][t] = c[across] - mid > wave ? 1 : 0;
			}
		}
		return out;
	}
}
