// Procedural Armor Destruction - when another mod (RaceMenu / OBody body morphs, weight changes) gives a part we have
// cut or dented a new partition, whose vertices should we keep? No game code: tested by tools\remorph_test.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// We do not know whether the other mod built its partition from OUR copy (holes and dents included) or from its own
// clean base. The triangles we always take from our own complete original. For the vertices: the morph moves a dented
// vertex by about as much as its undented neighbours; a dent does not. So, at each dented vertex v, with an undented
// neighbour u whose morph is m = fresh[u] - orig[u]:
//   fresh[v] - shown[v] close to m -> the newcomer started from our dented copy: take the dent back out (fresh - dent)
//   fresh[v] - orig[v]  close to m -> it started from a clean base: keep fresh as it is
// Decided by a vote over all dented vertices (one partition is built one way).
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace PAD::Remorph
{
	struct P3
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
	};
	inline P3    Sub(const P3& a, const P3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline float Len(const P3& a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }

	// 0.36.4 (his crash of 22/12, in skee64): RaceMenu copies the shape it keeps ("SHAPEDATA") into the vertices drawn, as many bytes as
	// those hold, and never looks at the size of what it keeps. One that is too short is read past its end. Bytes; 0: it keeps none
	inline bool KeptTooShort(std::size_t a_kept, std::size_t a_drawn) { return a_kept != 0 && a_kept < a_drawn; }
	// our lists take the place of others: may what it keeps stay as it is?
	inline bool KeptStays(std::size_t a_kept, std::size_t a_before, std::size_t a_now) { return a_before == a_now && (a_kept == 0 || a_kept == a_now); }

	// 0.36.4 (a player: three pieces "positions out of range", never cut again): may a shape another mod gave become the piece's own? Not with
	// more vertices than the piece ever had (a copy of ours, with its holes), nor with a vertex no body shape can give.
	// a_orig empty: nothing to compare with, only the positions themselves are judged
	inline bool Acceptable(const std::vector<P3>& a_orig, const std::vector<P3>& a_fresh, float a_most = 80.0f, float a_far = 2000.0f)
	{
		if (a_fresh.empty() || (!a_orig.empty() && a_fresh.size() > a_orig.size()))
			return false;
		const bool each = a_orig.size() == a_fresh.size();
		for (std::size_t v = 0; v < a_fresh.size(); ++v) {
			const P3& p = a_fresh[v];
			if (!(std::fabs(p.x) < a_far && std::fabs(p.y) < a_far && std::fabs(p.z) < a_far) || (each && !(Len(Sub(p, a_orig[v])) < a_most)))
				return false;  // not a number: refused too
		}
		return true;
	}

	enum class Mode
	{
		kNoDents,       // nothing of ours in the vertices: keep the newcomer's
		kFromOurCopy,   // it started from our dented copy: dents taken back out
		kFromCleanBase  // it started from a clean base: keep the newcomer's
	};

	struct Result
	{
		Mode                 mode = Mode::kNoDents;
		std::vector<P3>      pos;          // the vertices to keep (clean of our dents, with the newcomer's morph)
		std::vector<uint8_t> dented;       // 1 where we had dented (their normals go back to the original's)
		uint32_t             votesOurs = 0, votesClean = 0, undecided = 0;
	};

	// 0.31.1 (a player: "every few seconds the armour slightly changes shape and then changes back"): the newcomer brings nothing new: its
	// vertices are our original's, or those we show. Many mods have every shape made again at an interval
	inline bool Unchanged(const std::vector<P3>& a_orig, const std::vector<P3>& a_shown, const std::vector<P3>& a_fresh, float a_eps = 0.02f)
	{
		const auto same = [&](const std::vector<P3>& a_was) {
			if (a_was.size() != a_fresh.size())
				return false;
			for (std::size_t v = 0; v < a_was.size(); ++v)
				if (!(Len(Sub(a_fresh[v], a_was[v])) <= a_eps))
					return false;
			return !a_was.empty();
		};
		return same(a_orig) || same(a_shown);
	}

	// a_orig: our original (clean, full); a_shown: our copy that was shown (dented); a_fresh: the newcomer's.
	// Same vertex count. a_tris: the original's triangles (for the neighbours).
	inline Result Decide(const std::vector<P3>& a_orig, const std::vector<P3>& a_shown, const std::vector<P3>& a_fresh,
		const std::vector<std::array<std::uint16_t, 3>>& a_tris, float a_eps = 1e-4f)
	{
		Result     r;
		const auto n = a_orig.size();
		r.pos = a_fresh;
		r.dented.assign(n, 0);
		std::uint32_t nd = 0;
		for (std::size_t v = 0; v < n; ++v)
			if (Len(Sub(a_shown[v], a_orig[v])) > a_eps) {
				r.dented[v] = 1;
				++nd;
			}
		if (!nd)
			return r;
		// neighbours
		std::vector<std::vector<std::uint32_t>> adj(n);
		for (auto& t : a_tris)
			for (int k = 0; k < 3; ++k) {
				adj[t[k]].push_back(t[(k + 1) % 3]);
				adj[t[k]].push_back(t[(k + 2) % 3]);
			}
		std::vector<std::uint32_t> mark(n, 0);
		std::uint32_t              stamp = 0;
		for (std::size_t v = 0; v < n; ++v) {
			if (!r.dented[v])
				continue;
			// nearest undented vertex, up to 4 rings away
			++stamp;
			std::deque<std::pair<std::uint32_t, int>> q{ { static_cast<std::uint32_t>(v), 0 } };
			mark[v] = stamp;
			long found = -1;
			while (!q.empty() && found < 0) {
				auto [x, d] = q.front();
				q.pop_front();
				for (auto y : adj[x]) {
					if (mark[y] == stamp)
						continue;
					mark[y] = stamp;
					if (!r.dented[y]) {
						found = y;
						break;
					}
					if (d + 1 < 4)
						q.push_back({ y, d + 1 });
				}
			}
			if (found < 0) {
				++r.undecided;
				continue;
			}
			const P3    m = Sub(a_fresh[found], a_orig[found]);
			const float eOurs = Len(Sub(Sub(a_fresh[v], a_shown[v]), m));
			const float eClean = Len(Sub(Sub(a_fresh[v], a_orig[v]), m));
			if (std::fabs(eOurs - eClean) < 1e-3f)
				++r.undecided;
			else if (eOurs < eClean)
				++r.votesOurs;
			else
				++r.votesClean;
		}
		r.mode = r.votesOurs > r.votesClean ? Mode::kFromOurCopy : Mode::kFromCleanBase;
		if (r.mode == Mode::kFromOurCopy)
			for (std::size_t v = 0; v < n; ++v)
				if (r.dented[v]) {
					const P3 dent = Sub(a_shown[v], a_orig[v]);
					r.pos[v] = Sub(a_fresh[v], dent);
				}
		return r;
	}
}
