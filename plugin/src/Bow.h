// Procedural Armor Destruction - a bow's string, found in its mesh (0.16.3). No game code: the plugin (Cut.cpp BowString) and
// tools\bow_test compile this file. Same rule: tools\bow_check.py string_tris().
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Read in the author's 137 bow meshes (plugin\work\arcs\arcs.tsv, 10/12): every real bow has its string in the bow's own shape, its vertices
// weighted on the skeleton's "Bow_StringBone1" and "Bow_StringBone2". The middle of the string is on them; its ends are often on
// the limbs' bones. So: every separate piece holding a triangle on the string bones goes, when it is thin and long as a string;
// else only the triangles on the string bones (a string cut in the middle).
#pragma once

#include "Rule.h"

namespace PAD::Bow
{
	inline constexpr float  kStringMin = 0.5f;   // a corner on the string bones: at least this weight
	inline constexpr double kStringThin = 3.0;   // a string's piece: at most this thick across, at least 4 times as long

	// a_weight: per vertex, its weight on the string bones. Out: per triangle, 1 = the string
	template <class Tri>
	std::vector<std::uint8_t> StringTris(const std::vector<Rule::Vec3>& a_pos, const std::vector<Tri>& a_tris, const std::vector<float>& a_weight)
	{
		std::vector<std::uint8_t> out(a_tris.size(), 0);
		bool                      any = false;
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			out[t] = a_weight[a_tris[t][0]] >= kStringMin && a_weight[a_tris[t][1]] >= kStringMin && a_weight[a_tris[t][2]] >= kStringMin ? 1 : 0;
			any = any || out[t];
		}
		if (!any)
			return out;
		const auto      w = Rule::Weld(a_pos);
		Rule::UnionFind uf(a_pos.size());
		for (auto& t : a_tris) {
			uf.Join(w[t[0]], w[t[1]]);
			uf.Join(w[t[1]], w[t[2]]);
		}
		std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> pieces;
		for (std::uint32_t t = 0; t < a_tris.size(); ++t)
			pieces[uf.Find(w[a_tris[t][0]])].push_back(t);
		for (auto& [root, ts] : pieces) {
			if (std::ranges::none_of(ts, [&](auto t) { return out[t] != 0; }))
				continue;
			double lo[3]{ 1e30, 1e30, 1e30 }, hi[3]{ -1e30, -1e30, -1e30 };
			for (auto t : ts)
				for (auto v : a_tris[t]) {
					const double p[3]{ a_pos[v].x, a_pos[v].y, a_pos[v].z };
					for (int k = 0; k < 3; ++k) {
						lo[k] = (std::min)(lo[k], p[k]);
						hi[k] = (std::max)(hi[k], p[k]);
					}
				}
			double ext[3]{ hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] };
			std::sort(ext, ext + 3);
			if (ext[1] <= kStringThin && ext[2] >= 4.0 * (std::max)(ext[1], 0.5))
				for (auto t : ts)
					out[t] = 1;
		}
		return out;
	}
}
