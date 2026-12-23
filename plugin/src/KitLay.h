// Procedural Armor Destruction - the field repair kit: how the player's own shield or weapon lies on the anvil (0.35.4). No game code:
// shared with tools\kit_test, which tries it on every shield and blade of the game
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "KitCore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace PAD::KitLay
{
	using KitCore::Point;

	inline Point operator+(Point a, Point b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
	inline Point operator-(Point a, Point b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
	inline Point operator*(Point a, float k) { return { a.x * k, a.y * k, a.z * k }; }
	inline float Dot(Point a, Point b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
	inline Point Cross(Point a, Point b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
	inline float Long(Point a) { return std::sqrt(Dot(a, a)); }

	// from the model's frame to the anvil's: x right, y away from the one who kneels, z up; 0 the middle of the anvil's face
	struct Pose
	{
		Point r[3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };  // rows
		Point t;
		float cost = std::numeric_limits<float>::max();
		Point operator()(Point p) const { return Point{ Dot(r[0], p), Dot(r[1], p), Dot(r[2], p) } + t; }
	};

	struct Sample
	{
		Point at, normal;
	};
	// points spread evenly on the triangles (a_of(i): the three corners), with their normals
	template <class F>
	void Spread(std::size_t a_tris, F a_of, std::size_t a_want, std::vector<Sample>& o_s)
	{
		double area = 0;
		for (std::size_t i = 0; i < a_tris; ++i) {
			const auto t = a_of(i);
			area += 0.5 * Long(Cross(t[1] - t[0], t[2] - t[0]));
		}
		if (!(area > 0) || !std::isfinite(area))
			return;
		const double each = area / static_cast<double>(a_want);
		double       due = each * 0.5;
		std::uint32_t seed = 1;
		const auto    chance = [&]() { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
		for (std::size_t i = 0; i < a_tris; ++i) {
			const auto  t = a_of(i);
			const auto  n = Cross(t[1] - t[0], t[2] - t[0]);
			const float l = Long(n);
			for (due -= 0.5 * l; due < 0; due += each) {
				float u = chance(), v = chance();
				if (u + v > 1)
					u = 1 - u, v = 1 - v;
				o_s.push_back({ t[0] + (t[1] - t[0]) * u + (t[2] - t[0]) * v, l > 0 ? n * (1 / l) : Point{ 0, 0, 1 } });
			}
		}
	}

	// where the gestures of kit\gestures.py put things, from the middle of the anvil's face
	inline constexpr Point kHit{ 2.2f, 0, 1.6f };                                 // the hammer's face at the end of a blow
	inline constexpr Point kPalm{ -7.6f, -5.0f, 1.4f }, kTips{ -4.3f, -0.6f, 1.4f };  // the left hand, flat on the piece
	inline constexpr Point kFist{ 7.3f, -11.0f, 7.0f };                           // the right one, when the hammer is down
	inline constexpr float kFloor = -20.5f;                                       // the mat

	inline float Aside(Point p, Point a, Point b)  // how far from the line a-b, seen from above
	{
		const float dx = b.x - a.x, dy = b.y - a.y, k = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
		return std::hypot(p.x - a.x - k * dx, p.y - a.y - k * dy);
	}

	// what is wrong with a pose, the lower the better; o_*: for the test
	struct Faults
	{
		float hand = 0, low = 0, fist = 0, leg = 0, floor = 0, anvil = 0, bare = 0, off = 0;
	};
	inline Faults Judge(const std::vector<Sample>& a_s, const Pose& a_p)
	{
		Faults f;
		float  high = -1e9f;
		float  on[8]{ -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f };  // the highest of it over each stretch of the anvil; the last two: its horn
		Point  mid;
		for (const auto& s : a_s) {
			const Point p = a_p(s.at);
			mid = mid + p;
			if (std::fabs(p.y) < 2.4f && p.x > -8 && p.x < 11.1f)
				if (auto& o = on[static_cast<int>((p.x + 8) / 2.4f)]; p.z > o)
					o = p.z;
			if (Aside(p, kPalm, kTips) < 2.6f)
				high = (std::max)(high, p.z);
			if (Aside(p, kHit, kFist) < 2.5f && std::hypot(p.x - kHit.x, p.y - kHit.y) > 3.0f)
				f.fist = (std::max)(f.fist, p.z - (Aside(p, kFist, { kFist.x - 1, kFist.y - 2 }) < 4.0f ? 3.6f : 5.5f));
			if (p.x > -17 && p.x < 0)  // the shin and the knee before
				f.leg = (std::max)(f.leg, -13.5f - p.y);
			else if (p.x > -30 && p.x < 30)
				f.leg = (std::max)(f.leg, -25.0f - p.y);
			f.floor = (std::max)(f.floor, kFloor - p.z);
		}
		for (int i = 0; i < 8; ++i)
			if (const float o = on[i]; o < -6)
				f.bare += i < 6 ? 1.0f : 0.0f;  // nothing of it there
			else
				f.anvil = (std::max)(f.anvil, 0.3f - o);  // the anvil would show through
		if (!a_s.empty())  // it would tip over
			f.off = (std::max)(0.0f, std::hypot(mid.x, mid.y) / static_cast<float>(a_s.size()) - 9.0f);
		f.hand = high > -1e8f ? (std::max)(0.0f, high - 1.9f) : 12.0f;
		f.low = high > -1e8f ? (std::max)(0.0f, 1.0f - high) : 0.0f;
		return f;
	}

	// a shield: its hollow over the anvil, its face up, a place of it under the hammer
	inline Pose Shield(const std::vector<Sample>& a_s)
	{
		Pose best;
		if (a_s.size() < 40)
			return best;
		// the hand that carries it is at 0, behind it: the face is on the side where most of it lies
		double side = 0;
		for (const auto& s : a_s)
			side += s.at.z;
		const Point up{ 0, 0, side <= 0 ? -1.0f : 1.0f };
		// few points are enough to choose; all of them for the last ones
		std::vector<Sample> few;
		for (std::size_t i = 0, every = (std::max)(std::size_t(1), a_s.size() / 500); i < a_s.size(); i += every)
			few.push_back(a_s[i]);
		std::vector<Pose> kept;
		const auto        cost = [](const Faults& f, float a_tilt) { return f.hand * 6 + f.low * 1.5f + f.fist * 4 + f.leg * 3 + f.floor * 3 + f.anvil * 4 + f.bare * 2 + f.off * 0.6f + a_tilt * 4; };
		for (std::size_t i = 0, every = (std::max)(std::size_t(1), few.size() / 110); i < few.size(); i += every) {
			const Point at = few[i].at;
			// which way the face looks around there
			Point n;
			float top = -1e9f;
			for (const auto& s : few)
				if (std::hypot(s.at.x - at.x, s.at.y - at.y) < 7.0f) {
					n = n + s.normal * (Dot(s.normal, up) < 0 ? -1.0f : 1.0f);
					if (std::hypot(s.at.x - at.x, s.at.y - at.y) < 2.4f)
						top = (std::max)(top, Dot(s.at, up));
				}
			if (Long(n) < 1e-3f || Dot(at, up) < top - 1.5f)  // the back of it
				continue;
			n = n * (1 / Long(n));
			for (const float k : { 0.0f, 0.35f, 0.7f }) {
				Point z = up * (1 - k) + n * k;
				z = z * (1 / Long(z));
				Point x = Cross({ 0, 1, 0 }, z);
				x = x * (1 / Long(x));
				const Point y = Cross(z, x);
				const float tilt = std::acos(std::clamp(Dot(z, up), -1.0f, 1.0f));
				for (int a = 0; a < 20; ++a) {
					const float c = std::cos(0.314159f * a), s = std::sin(0.314159f * a);
					Pose        p;
					p.r[0] = x * c - y * s;
					p.r[1] = x * s + y * c;
					p.r[2] = z;
					const Point q = p(at);
					p.t = { kHit.x - q.x, kHit.y - q.y, kHit.z - q.z };
					p.cost = cost(Judge(few, p), tilt);
					if (kept.size() < 12 || p.cost < kept.back().cost) {
						kept.insert(std::ranges::upper_bound(kept, p.cost, {}, &Pose::cost), p);
						if (kept.size() > 12)
							kept.pop_back();
					}
				}
			}
		}
		for (auto p : kept) {
			// exactly under the hammer: the highest there
			float high = -1e9f;
			for (const auto& s : a_s)
				if (const Point q = p(s.at); std::hypot(q.x - kHit.x, q.y - kHit.y) < 1.8f)
					high = (std::max)(high, q.z);
			if (high < -1e8f)
				continue;
			p.t.z += kHit.z - high;
			p.cost = cost(Judge(a_s, p), std::acos(std::clamp(Dot(p.r[2], up), -1.0f, 1.0f)));
			if (p.cost < best.cost)
				best = p;
		}
		return best;
	}

	// a weapon: its length (Y of the model, the hand at 0) along the anvil, flat. a_snapped: the break under the hammer
	inline Pose Blade(const std::vector<Sample>& a_s, bool a_snapped, bool a_axe)
	{
		Pose p;
		if (a_s.size() < 20)
			return p;
		p.r[0] = { 0, 1, 0 };
		p.r[1] = { -1, 0, 0 };
		p.r[2] = { 0, 0, 1 };
		float reach = -1e9f;
		for (const auto& s : a_s)
			reach = (std::max)(reach, s.at.y);
		p.t.x = a_snapped ? kHit.x + 1.3f - reach : a_axe ? 12.0f - reach : (std::max)(-15.0f, 14.0f - reach);
		const float x0 = a_snapped ? kHit.x - 5.0f : -2.0f, x1 = a_snapped ? kHit.x + 1.3f : 12.0f;
		float       lo = 1e9f, hi = -1e9f, top = -1e9f;
		for (const auto& s : a_s)
			if (const Point q = p(s.at); q.x >= x0 && q.x <= x1)
				lo = (std::min)(lo, q.y), hi = (std::max)(hi, q.y);
		if (hi < lo)
			return Pose{};
		p.t.y = a_axe ? 0.0f : -0.5f * (lo + hi);
		for (const auto& s : a_s)
			if (const Point q = p(s.at); q.x >= x0 && q.x <= x1 && std::fabs(q.y) < 2.2f)
				top = (std::max)(top, q.z);
		if (top < -1e8f) {  // an axe whose head is all beside its shaft (the executioner's): the head under the stone
			p.t.y = -0.5f * (lo + hi);
			for (const auto& s : a_s)
				if (const Point q = p(s.at); q.x >= x0 && q.x <= x1)
					top = (std::max)(top, q.z);
		}
		p.t.z = (a_snapped ? 1.3f : 0.8f) - top;  // the hammer's face; the whetstone's
		p.cost = 0;
		return p;
	}
}
