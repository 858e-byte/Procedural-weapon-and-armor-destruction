// Procedural Armor Destruction - the hair under what is left of a split helmet (0.22.0, plan 2, point 48), with no game code:
// compiled into the plugin (Hair.cpp) AND into the desk test tools\hair_test.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// His rule (12/12): the whole hair shows, on both sides; what the helmet still covers is tucked under it. So, in the space of the head's bone:
//   1. a ray from the middle of the skull through each vertex: the shell it meets is how far that vertex may go;
//   2. next to the shell (its rim, the broken edge, a hole) that limit opens little by little, so the hair leaves it without a step;
//   3. hair past its limit is pressed under it, its layers kept in order, never into the skull;
//   4. a triangle that would still come through the metal is not drawn;
//   5. hair with physics: what is covered follows the head only, and gets its physics back little by little away from the shell.
// The idea of the rays from the skull, of hiding what still shows through and of giving covered hair to the head's bone was learned from
// Dynamic Helmet Hair by hasaryo (GPL-3.0-or-later, https://github.com/hasaryo/DynamicHelmetHair). Written anew here.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <queue>
#include <unordered_map>
#include <vector>

namespace PAD::HairFit
{
	struct V
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
		V     operator+(const V& o) const { return { x + o.x, y + o.y, z + o.z }; }
		V     operator-(const V& o) const { return { x - o.x, y - o.y, z - o.z }; }
		V     operator*(float f) const { return { x * f, y * f, z * f }; }
		float Dot(const V& o) const { return x * o.x + y * o.y + z * o.z; }
		V     Cross(const V& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
		float Len() const { return std::sqrt(Dot(*this)); }
		float At(int i) const { return i == 0 ? x : i == 1 ? y : z; }
		bool  Finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
	};
	using Tri = std::array<std::uint16_t, 3>;

	constexpr float kFar = 1e9f;

	// triangles in a tree of boxes: the nearest and the farthest one a ray meets
	class Surface
	{
	public:
		void Add(const std::vector<V>& a_pos, const std::vector<Tri>& a_tris)
		{
			for (auto& t : a_tris) {
				if (t[0] >= a_pos.size() || t[1] >= a_pos.size() || t[2] >= a_pos.size())
					continue;
				const V &a = a_pos[t[0]], &b = a_pos[t[1]], &c = a_pos[t[2]];
				if (!a.Finite() || !b.Finite() || !c.Finite() || (b - a).Cross(c - a).Len() < 1e-6f)
					continue;  // the empty triangles of an emptied partition
				_t.push_back({ a, b - a, c - a });
			}
		}
		void Build()
		{
			_n.clear();
			if (_t.empty())
				return;
			_n.reserve(_t.size());
			Split(0, static_cast<std::uint32_t>(_t.size()));
		}
		bool        Empty() const { return _t.empty(); }
		std::size_t Size() const { return _t.size(); }
		V           Low() const { return _n.empty() ? V{} : _n[0].lo; }
		V           High() const { return _n.empty() ? V{} : _n[0].hi; }

		// a_d: of length 1. The distance of the nearest triangle met past a_from, kFar for none
		float Nearest(const V& a_o, const V& a_d, float a_from = 0.05f, float a_to = kFar) const { return Cast<false>(a_o, a_d, a_from, a_to); }
		// ... of the farthest, -1 for none
		float Farthest(const V& a_o, const V& a_d, float a_from = 0.05f) const { return Cast<true>(a_o, a_d, a_from, kFar); }

		// 0.23.0: along a_d, the farthest face within a_most whose front looks back at a_o (the order of its corners says which side is its front); 0: none
		float Outward(const V& a_o, const V& a_d, float a_most) const
		{
			float best = 0.0f;
			Visit(a_o, a_d, 0.0f, a_most, [&](const T& t, float d) {
				const V     f = t.e1.Cross(t.e2);
				const float l = f.Len();
				if (l > 1e-9f && f.Dot(a_d) / l < -0.35f)
					best = (std::max)(best, d);
			});
			return best;
		}

		// 0.24.0: whether the first face met along a_d within a_most is seen from its back: a_o is inside of it
		bool Inside(const V& a_o, const V& a_d, float a_most) const
		{
			float best = a_most;
			bool  back = false;
			Visit(a_o, a_d, 0.0f, a_most, [&](const T& t, float d) {
				if (d < best)
					best = d, back = t.e1.Cross(t.e2).Dot(a_d) > 0.0f;
			});
			return back;
		}

		// 0.30.8: whether a face hides a_o from someone out there along a_d, looking back at it: one whose front looks the same way (the game does not
		// draw the back of a face)
		bool Hides(const V& a_o, const V& a_d, float a_most) const
		{
			bool hit = false;
			Visit(a_o, a_d, 0.0f, a_most, [&](const T& t, float) { return hit = hit || t.e1.Cross(t.e2).Dot(a_d) > 0.0f; });
			return hit;
		}

	private:
		struct T
		{
			V a, e1, e2;
		};
		struct N
		{
			V             lo, hi;
			std::uint32_t from = 0, count = 0, right = 0;  // count 0: the left child is the next node
		};
		std::vector<T> _t;
		std::vector<N> _n;

		void Split(std::uint32_t a_from, std::uint32_t a_to)
		{
			const auto me = _n.size();
			_n.emplace_back();
			V lo{ kFar, kFar, kFar }, hi{ -kFar, -kFar, -kFar }, cl = lo, ch = hi;
			for (auto i = a_from; i < a_to; ++i) {
				const T& t = _t[i];
				for (const V& p : { t.a, t.a + t.e1, t.a + t.e2 }) {
					lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
					hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				}
				const V c = t.a + (t.e1 + t.e2) * (1.0f / 3.0f);
				cl = { (std::min)(cl.x, c.x), (std::min)(cl.y, c.y), (std::min)(cl.z, c.z) };
				ch = { (std::max)(ch.x, c.x), (std::max)(ch.y, c.y), (std::max)(ch.z, c.z) };
			}
			_n[me].lo = lo, _n[me].hi = hi;
			const V   s = ch - cl;
			const int k = s.x >= s.y && s.x >= s.z ? 0 : s.y >= s.z ? 1 : 2;
			if (a_to - a_from <= 4 || s.At(k) < 1e-5f) {
				_n[me].from = a_from, _n[me].count = a_to - a_from;
				return;
			}
			const auto mid = a_from + (a_to - a_from) / 2;
			std::nth_element(_t.begin() + a_from, _t.begin() + mid, _t.begin() + a_to, [k](const T& a, const T& b) {
				return 3 * a.a.At(k) + a.e1.At(k) + a.e2.At(k) < 3 * b.a.At(k) + b.e1.At(k) + b.e2.At(k);
			});
			Split(a_from, mid);
			_n[me].right = static_cast<std::uint32_t>(_n.size());
			Split(mid, a_to);
		}

		// every triangle a ray meets
		template <class F>
		void Visit(const V& a_o, const V& a_d, float a_from, float a_to, F&& a_met) const
		{
			if (_n.empty())
				return;
			const auto    inv = [](float d) { return 1.0f / (std::fabs(d) > 1e-12f ? d : (d < 0 ? -1e-12f : 1e-12f)); };
			const V       q{ inv(a_d.x), inv(a_d.y), inv(a_d.z) };
			std::uint32_t stack[64];
			int           top = 0;
			stack[top++] = 0;
			while (top > 0) {
				const auto  i = stack[--top];
				const N&    n = _n[i];
				const float x0 = (n.lo.x - a_o.x) * q.x, x1 = (n.hi.x - a_o.x) * q.x, y0 = (n.lo.y - a_o.y) * q.y, y1 = (n.hi.y - a_o.y) * q.y,
							z0 = (n.lo.z - a_o.z) * q.z, z1 = (n.hi.z - a_o.z) * q.z;
				if ((std::max)({ (std::min)(x0, x1), (std::min)(y0, y1), (std::min)(z0, z1), a_from }) > (std::min)({ (std::max)(x0, x1), (std::max)(y0, y1), (std::max)(z0, z1), a_to }) + 1e-4f)
					continue;
				if (n.count == 0) {
					if (top <= 62)
						stack[top++] = n.right, stack[top++] = i + 1;
					continue;
				}
				for (auto k = n.from; k < n.from + n.count; ++k) {
					const T&    t = _t[k];
					const V     p = a_d.Cross(t.e2);
					const float det = t.e1.Dot(p);
					if (std::fabs(det) < 1e-9f)
						continue;
					const V     s = a_o - t.a;
					const float u = s.Dot(p) / det;
					const V     r = s.Cross(t.e1);
					const float v = a_d.Dot(r) / det, d = t.e2.Dot(r) / det;
					if (u >= -1e-5f && v >= -1e-5f && u + v <= 1.00001f && d >= a_from && d <= a_to)
					{
						if constexpr (std::is_same_v<decltype(a_met(t, d)), bool>) {  // true: enough
							if (a_met(t, d))
								return;
						} else
							a_met(t, d);
					}
				}
			}
		}

		template <bool Far>
		float Cast(const V& a_o, const V& a_d, float a_from, float a_to) const
		{
			float best = Far ? -1.0f : kFar;
			if (_n.empty())
				return best;
			const auto    inv = [](float d) { return 1.0f / (std::fabs(d) > 1e-12f ? d : (d < 0 ? -1e-12f : 1e-12f)); };
			const V       q{ inv(a_d.x), inv(a_d.y), inv(a_d.z) };
			std::uint32_t stack[64];
			int           top = 0;
			stack[top++] = 0;
			while (top > 0) {
				const auto i = stack[--top];
				const N&   n = _n[i];
				const float x0 = (n.lo.x - a_o.x) * q.x, x1 = (n.hi.x - a_o.x) * q.x, y0 = (n.lo.y - a_o.y) * q.y, y1 = (n.hi.y - a_o.y) * q.y,
							z0 = (n.lo.z - a_o.z) * q.z, z1 = (n.hi.z - a_o.z) * q.z;
				const float in = (std::max)({ (std::min)(x0, x1), (std::min)(y0, y1), (std::min)(z0, z1), a_from });
				const float out = (std::min)({ (std::max)(x0, x1), (std::max)(y0, y1), (std::max)(z0, z1), a_to });
				if (in > out + 1e-4f || (Far ? out < best : in > best))
					continue;
				if (n.count == 0) {
					if (top <= 62) {
						stack[top++] = n.right;
						stack[top++] = i + 1;
					}
					continue;
				}
				for (auto k = n.from; k < n.from + n.count; ++k) {
					const T&    t = _t[k];
					const V     p = a_d.Cross(t.e2);
					const float det = t.e1.Dot(p);
					if (std::fabs(det) < 1e-9f)
						continue;
					const V     s = a_o - t.a;
					const float u = s.Dot(p) / det;
					if (u < -1e-5f || u > 1.00001f)
						continue;
					const V     r = s.Cross(t.e1);
					const float v = a_d.Dot(r) / det;
					if (v < -1e-5f || u + v > 1.00001f)
						continue;
					const float d = t.e2.Dot(r) / det;
					if (d >= a_from && d <= a_to && (Far ? d > best : d < best))
						best = d;
				}
			}
			return best;
		}
	};

	struct Params
	{
		float margin = 0.45f;  // how far under the metal the hair stays
		float slope = 0.8f;    // how fast its limit opens away from the shell (1: 45 degrees)
		float reach = 9.0f;    // past this distance from the shell, the hair is left as it was made
		float layer = 0.6f;    // the thickness its pressed layers share
		float blend = 3.0f;    // physics come back over this distance from what is covered
		float ease = 1.0f;     // 0.32.0: along the hair, two neighbours go in by amounts that differ by at most this x the way between them (0: off)
	};

	// the head and what is left of the helmet, in the space of the head's bone
	class Scene
	{
	public:
		Scene(Surface a_shell, Surface a_head, const Params& a_p) :
			_shell(std::move(a_shell)), _head(std::move(a_head)), _p(a_p)
		{
			_shell.Build();
			_head.Build();
			const Surface& s = _head.Empty() ? _shell : _head;
			const V        lo = s.Low(), hi = s.High();
			_o = { 0.5f * (lo.x + hi.x), 0.5f * (lo.y + hi.y), lo.z + 0.55f * (hi.z - lo.z) };  // the middle of the skull (a head's mesh goes down the neck)
			Open();
		}

		const V& Middle() const { return _o; }

		// where the ray through a_v starts (below the middle of the skull, straight out from its axis), its direction and length
		float Ray(const V& a_v, V& o_from, V& o_dir) const
		{
			o_from = { _o.x, _o.y, (std::min)(_o.z, a_v.z) };
			const V     d = a_v - o_from;
			const float l = d.Len();
			o_dir = l > 1e-4f ? d * (1.0f / l) : V{ 0, 0, 1 };
			return l;
		}

		// under the shell, or through it: the metal is on its ray
		bool Covered(const V& a_v) const
		{
			V           o, d;
			const float l = Ray(a_v, o, d);
			return l > kAxis && Metal(o, d, _head.Farthest(o, d)) < kReach;
		}

		// past the metal, as seen from the skull: it shows through it
		bool Outside(const V& a_v) const
		{
			V           o, d;
			const float l = Ray(a_v, o, d);
			return l > kAxis && Metal(o, d, _head.Farthest(o, d)) < l - 0.02f;
		}

		V Fit(const V& a_v, bool& o_covered) const
		{
			o_covered = false;
			V           o, d;
			const float l = Ray(a_v, o, d);
			if (l <= kAxis)
				return a_v;
			const float skin = _head.Farthest(o, d), metal = Metal(o, d, skin);
			o_covered = metal < kReach;
			float       away = 0.0f;
			float       limit = o_covered ? metal - _p.margin : Limit(a_v, away);
			if (!o_covered && skin > 0.0f)
				limit = (std::max)(limit, skin + 2.0f * _p.layer);  // in the open, its layers always have room over the skin
			if (l <= limit - _p.layer || away >= _p.reach)
				return a_v;
			// never into the skull - unless the metal itself is in it
			float       floor = 0.5f;
			if (skin > 0.0f && l >= skin) {
				floor = skin + 0.05f;
				if (o_covered)
					floor = (std::min)(floor, (std::max)(metal - 0.08f, 0.5f));
			}
			// the layers keep their order: the last `layer` units under the limit hold all that was past it
			const float from = (std::max)(limit - _p.layer, floor), room = (std::max)(limit - from, 0.0f);
			if (l <= from)
				return a_v;
			const float at = room > 1e-3f ? from + room * (1.0f - std::exp(-(l - from) / room)) : from;
			const float s = away / _p.reach, hold = 1.0f - s * s * (3.0f - 2.0f * s);  // less and less, away from the shell
			return o + d * (l + ((std::min)(at, l) - l) * hold);
		}

		// 0.32.0 (Codex's review: BascinetNasalF_1.nif cut in half, two hairs stretched at the broken edge): a strand pressed deep under the metal
		// next to one left free made a step, its edges drawn out. How far each vertex went in along its own ray is bounded by its neighbours':
		// at most a_slope x the way between them (a cone over the hair). Only further in, never into the skull: nothing comes through the metal
		// that did not before (a ray with metal on it only gets shorter)
		void Ease(const std::vector<V>& a_pos, const std::vector<Tri>& a_tris, std::vector<V>& io_fit, float a_slope) const
		{
			const std::size_t n = a_pos.size();
			if (a_slope <= 0.0f || io_fit.size() != n || _shell.Empty())
				return;
			std::vector<V>     from(n), dir(n);
			std::vector<float> len(n, 0.0f), in(n, 0.0f), least(n, 0.0f);
			std::vector<std::uint8_t> ok(n, 0);
			bool any = false;
			for (std::size_t v = 0; v < n; ++v) {
				if (!a_pos[v].Finite() || !io_fit[v].Finite())
					continue;
				len[v] = Ray(a_pos[v], from[v], dir[v]);
				if (len[v] <= kAxis)
					continue;
				ok[v] = 1;
				in[v] = (std::min)((io_fit[v] - from[v]).Dot(dir[v]) - len[v], 0.0f);
				const float skin = _head.Farthest(from[v], dir[v]);
				least[v] = (skin > 0.0f && len[v] >= skin ? skin + 0.05f : 0.5f) - len[v];  // the most it may go in
				any = any || in[v] < -1e-3f;
			}
			if (!any)
				return;
			// neighbours by the triangles
			std::vector<std::vector<std::uint32_t>> next(n);
			for (const auto& t : a_tris)
				for (int e = 0; e < 3; ++e) {
					const std::uint32_t a = t[e], b = t[(e + 1) % 3];
					if (a < n && b < n && a != b && ok[a] && ok[b])
						next[a].push_back(b), next[b].push_back(a);
				}
			using E = std::pair<float, std::uint32_t>;
			std::priority_queue<E, std::vector<E>, std::greater<>> q;
			for (std::size_t v = 0; v < n; ++v)
				if (ok[v] && in[v] < -1e-3f)
					q.push({ in[v], static_cast<std::uint32_t>(v) });
			std::vector<std::uint8_t> changed(n, 0);
			while (!q.empty()) {
				const auto [d, u] = q.top();
				q.pop();
				if (d > in[u] + 1e-6f)
					continue;
				for (const auto w : next[u]) {
					const float want = (std::max)(in[u] + a_slope * (a_pos[u] - a_pos[w]).Len(), least[w]);
					if (want < in[w] - 1e-4f) {
						in[w] = want;
						changed[w] = 1;
						q.push({ want, w });
					}
				}
			}
			for (std::size_t v = 0; v < n; ++v)
				if (changed[v])
					io_fit[v] = from[v] + dir[v] * (len[v] + in[v]);
		}

	private:
		// the metal on a ray. What lies deep in the skull (a lining, a strap, the other end of a visor) covers nothing
		float Metal(const V& a_o, const V& a_d, float a_skin) const { return _shell.Nearest(a_o, a_d, (std::max)(a_skin - 2.5f, 0.05f)); }

		static constexpr float kAxis = 0.5f, kReach = 64.0f;
		static constexpr int   kAround = 180, kUp = 37;  // 2 degrees around; above the middle of the skull, 2.5 degrees a row up to straight up
		static constexpr float kPi = 3.14159265f, kRow = 0.5f;

		Surface            _shell, _head;
		Params             _p;
		V                  _o;
		int                _down = 0;  // rows below the middle of the skull, kRow apart; row _down is at its height
		std::vector<float> _limit, _away;  // per cell; _away: the way to the nearest shell

		std::size_t At(int a_row, int a_col) const { return static_cast<std::size_t>(a_row) * kAround + static_cast<std::size_t>((a_col % kAround + kAround) % kAround); }

		// the limit off the shell: from each place of the shell it grows with the distance, and the nearest shell wins
		void Open()
		{
			if (_shell.Empty())
				return;
			_down = std::clamp(static_cast<int>((_o.z - _shell.Low().z) / kRow) + 60, 1, 200);  // thirty units below the shell
			const int rows = _down + kUp;
			_limit.assign(static_cast<std::size_t>(rows) * kAround, kFar);
			_away.assign(_limit.size(), _p.reach);
			using E = std::pair<float, std::uint32_t>;
			std::priority_queue<E, std::vector<E>, std::greater<>> next;
			for (int r = 0; r < rows; ++r) {
				const float up = r <= _down ? 0.0f : (r - _down) * 2.5f * kPi / 180.0f;
				const V     o{ _o.x, _o.y, r <= _down ? _o.z - (_down - r) * kRow : _o.z };
				for (int c = 0; c < kAround; ++c) {
					const float a = (c + 0.5f) * 2.0f * kPi / kAround;
					const V     d{ std::cos(a) * std::cos(up), std::sin(a) * std::cos(up), std::sin(up) };
					const float m = Metal(o, d, _head.Farthest(o, d));
					if (m < kReach) {
						_limit[At(r, c)] = (std::max)(m - _p.margin, 0.5f);
						_away[At(r, c)] = 0.0f;
						next.push({ _limit[At(r, c)], static_cast<std::uint32_t>(At(r, c)) });
					}
				}
			}
			while (!next.empty()) {
				const auto [v, i] = next.top();
				next.pop();
				if (v > _limit[i] || _away[i] >= _p.reach)
					continue;
				const int   r = static_cast<int>(i / kAround), c = static_cast<int>(i % kAround);
				const float wide = v * (r <= _down ? 1.0f : std::cos((r - _down) * 2.5f * kPi / 180.0f)) * 2.0f * kPi / kAround;
				for (int dr = -1; dr <= 1; ++dr)
					for (int dc = -1; dc <= 1; ++dc) {
						const int q = r + dr;
						if ((!dr && !dc) || q < 0 || q >= rows)
							continue;
						const float high = !dr ? 0.0f : (std::max)(r, q) <= _down ? kRow : v * 2.5f * kPi / 180.0f;
						const float step = std::sqrt(high * high + (dc ? wide * wide : 0.0f)), w = v + _p.slope * step;
						if (auto& to = _limit[At(q, c + dc)]; w < to - 1e-4f) {
							to = w;
							_away[At(q, c + dc)] = (std::min)(_away[i] + step, _p.reach);
							next.push({ w, static_cast<std::uint32_t>(At(q, c + dc)) });
						}
					}
			}
		}

		// between the four cells around the ray; a cell nothing reached leaves the hair alone
		float Limit(const V& a_v, float& o_away) const
		{
			o_away = _p.reach;
			if (_limit.empty())
				return kFar;
			const float dx = a_v.x - _o.x, dy = a_v.y - _o.y;
			const float row = a_v.z <= _o.z ? _down - (_o.z - a_v.z) / kRow : _down + std::atan2(a_v.z - _o.z, std::sqrt(dx * dx + dy * dy)) * 180.0f / kPi / 2.5f;
			const int   last = _down + kUp - 1;
			if (row < 0.0f)
				return kFar;
			const float col = std::atan2(dy, dx) / (2.0f * kPi) * kAround - 0.5f;
			const int   r = (std::min)(static_cast<int>(row), last), c = static_cast<int>(std::floor(col)), r1 = (std::min)(r + 1, last);
			const float fr = row - r, fc = col - c;
			const std::size_t at[4]{ At(r, c), At(r, c + 1), At(r1, c), At(r1, c + 1) };
			const float       w[4]{ (1 - fr) * (1 - fc), (1 - fr) * fc, fr * (1 - fc), fr * fc };
			float             limit = 0.0f, away = 0.0f, sum = 0.0f;
			for (int k = 0; k < 4; ++k) {
				away += w[k] * _away[at[k]];
				if (_limit[at[k]] < kFar)
					limit += w[k] * _limit[at[k]], sum += w[k];
			}
			if (sum < 1e-4f)
				return kFar;
			o_away = away;
			return limit / sum;
		}
	};

	struct Result
	{
		std::vector<V>            pos;   // where each vertex goes
		std::vector<float>        keep;  // share of its own bones each vertex keeps (1: all); empty when not asked or nothing is covered
		std::vector<std::uint8_t> hide;  // triangles that would still come through the metal
		std::size_t               covered = 0, moved = 0, hidden = 0;
		float                     most = 0.0f;  // the longest way a vertex went
		std::size_t               mostAt = 0;
	};

	// how much of its physics each vertex keeps: none when covered, all past a_blend from the nearest covered one
	inline std::vector<float> KeepOf(const std::vector<V>& a_pos, const std::vector<std::uint8_t>& a_covered, float a_blend)
	{
		std::vector<float> keep(a_pos.size(), 1.0f);
		const float        cell = (std::max)(a_blend, 0.01f);
		const auto         key = [](std::int64_t x, std::int64_t y, std::int64_t z) { return ((x & 0x1FFFFF) << 42) | ((y & 0x1FFFFF) << 21) | (z & 0x1FFFFF); };
		const auto         in = [cell](float f) { return static_cast<std::int64_t>(std::floor(f / cell)); };
		std::unordered_map<std::int64_t, std::vector<std::uint32_t>> cells;
		for (std::size_t v = 0; v < a_pos.size(); ++v)
			if (a_covered[v] && a_pos[v].Finite()) {
				keep[v] = 0.0f;
				cells[key(in(a_pos[v].x), in(a_pos[v].y), in(a_pos[v].z))].push_back(static_cast<std::uint32_t>(v));
			}
		for (std::size_t v = 0; v < a_pos.size(); ++v) {
			if (a_covered[v] || !a_pos[v].Finite())
				continue;
			float near2 = cell * cell;
			for (int i = -1; i <= 1; ++i)
				for (int j = -1; j <= 1; ++j)
					for (int k = -1; k <= 1; ++k)
						if (auto it = cells.find(key(in(a_pos[v].x) + i, in(a_pos[v].y) + j, in(a_pos[v].z) + k)); it != cells.end())
							for (auto o : it->second) {
								const V d = a_pos[o] - a_pos[v];
								near2 = (std::min)(near2, d.Dot(d));
							}
			const float s = std::sqrt(near2) / cell;
			keep[v] = s >= 1.0f ? 1.0f : s * s * (3.0f - 2.0f * s);
		}
		return keep;
	}

	inline Result Fit(const Scene& a_s, const std::vector<V>& a_pos, const std::vector<Tri>& a_tris, bool a_physics, float a_blend, float a_ease = 1.0f)
	{
		Result r;
		r.pos = a_pos;
		r.hide.assign(a_tris.size(), 0);
		std::vector<std::uint8_t> covered(a_pos.size(), 0), out(a_pos.size(), 0);
		for (std::size_t v = 0; v < a_pos.size(); ++v) {
			if (!a_pos[v].Finite())
				continue;
			bool c = false;
			r.pos[v] = a_s.Fit(a_pos[v], c);
			covered[v] = c ? 1 : 0;
			r.covered += c ? 1 : 0;
		}
		a_s.Ease(a_pos, a_tris, r.pos, a_ease);  // 0.32.0
		for (std::size_t v = 0; v < a_pos.size(); ++v) {
			if (!a_pos[v].Finite())
				continue;
			out[v] = a_s.Outside(r.pos[v]) ? 1 : 0;
			if (const float way = (r.pos[v] - a_pos[v]).Len(); way > 1e-4f) {
				++r.moved;
				if (way > r.most)
					r.most = way, r.mostAt = v;
			}
		}
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			const auto& i = a_tris[t];
			if (i[0] >= a_pos.size() || i[1] >= a_pos.size() || i[2] >= a_pos.size() || (i[0] == i[1] && i[1] == i[2]))
				continue;
			const V &a = r.pos[i[0]], &b = r.pos[i[1]], &c = r.pos[i[2]];
			bool     through = out[i[0]] || out[i[1]] || out[i[2]];
			// (a strand that goes on into the open may lie over the broken edge: hidden, it left the scalp bare beside it)
			if (!through && covered[i[0]] && covered[i[1]] && covered[i[2]])
				for (const V& p : { (a + b) * 0.5f, (b + c) * 0.5f, (c + a) * 0.5f, (a + b + c) * (1.0f / 3.0f) })
					through = through || (p.Finite() && a_s.Outside(p));
			r.hide[t] = through ? 1 : 0;
			r.hidden += through ? 1 : 0;
		}
		if (a_physics && r.covered)
			r.keep = KeepOf(a_pos, covered, a_blend);
		return r;
	}

	// the skin itself: a closed helmet may be narrower than the skull, since the game hides the face under it. A triangle wholly under the
	// shell with a corner past it is not drawn (one that goes on into the open stays: no gap at the broken edge)
	inline std::vector<std::uint8_t> SkinThrough(const Scene& a_s, const std::vector<V>& a_pos, const std::vector<Tri>& a_tris)
	{
		std::vector<std::uint8_t> at(a_pos.size(), 0), hide(a_tris.size(), 0);  // 0 in the open, 1 under the metal, 2 past it
		for (std::size_t v = 0; v < a_pos.size(); ++v)
			at[v] = !a_pos[v].Finite() || !a_s.Covered(a_pos[v]) ? 0 : a_s.Outside(a_pos[v]) ? 2 : 1;
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			const auto& i = a_tris[t];
			if (i[0] < at.size() && i[1] < at.size() && i[2] < at.size())
				hide[t] = at[i[0]] && at[i[1]] && at[i[2]] && (at[i[0]] == 2 || at[i[1]] == 2 || at[i[2]] == 2) ? 1 : 0;
		}
		return hide;
	}

	// 0.23.0 (his capture: the gums seen in the middle of a helmet): the mouth, the eyes, the brows: what the metal covers is not drawn at all
	inline std::vector<std::uint8_t> Covered(const Scene& a_s, const std::vector<V>& a_pos, const std::vector<Tri>& a_tris)
	{
		std::vector<std::uint8_t> in(a_pos.size(), 0), hide(a_tris.size(), 0);
		for (std::size_t v = 0; v < a_pos.size(); ++v)
			in[v] = a_pos[v].Finite() && a_s.Covered(a_pos[v]) ? 1 : 0;
		for (std::size_t t = 0; t < a_tris.size(); ++t) {
			const auto& i = a_tris[t];
			hide[t] = i[0] < in.size() && i[1] < in.size() && i[2] < in.size() && in[i[0]] + in[i[1]] + in[i[2]] >= 2 ? 1 : 0;
		}
		return hide;
	}

	// one vertex's four weights and bones (as numbers), so that it keeps a_keep of its own and gives the rest to a_head
	inline void Lock(std::array<float, 4>& io_w, std::array<std::uint8_t, 4>& io_b, std::uint8_t a_head, float a_keep)
	{
		const float sum = io_w[0] + io_w[1] + io_w[2] + io_w[3];
		if (a_keep >= 0.999f || !(sum > 1e-3f))
			return;
		int slot = -1;
		for (int k = 0; k < 4 && slot < 0; ++k)
			if (io_w[k] > 0.0f && io_b[k] == a_head)
				slot = k;
		for (int k = 0; k < 4 && slot < 0; ++k)
			if (io_w[k] <= 0.0f)
				slot = k;
		if (slot < 0)  // four other bones: the weakest gives its place, and its share
			slot = static_cast<int>(std::min_element(io_w.begin(), io_w.end()) - io_w.begin());
		for (int k = 0; k < 4; ++k)
			io_w[k] *= a_keep;
		io_b[slot] = a_head;
		io_w[slot] += (1.0f - a_keep) * sum;
	}
}
