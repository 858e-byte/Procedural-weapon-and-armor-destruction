// Procedural Armor Destruction - how a piece that came off falls, strikes the ground, tumbles and lies down (0.18.0). No game
// code: the plugin (Piece.cpp) and tools\fall_test compile this file.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Up to the 0.17.7 a piece was a point thrown with a fixed spin: it stopped 4 units above the ground in whatever position it
// had then, so half a shield could stay upright or tilted in the air. Here it is a box (the piece's own, along its own axes)
// with a mass and an inertia, whose corners strike the ground: it bounces, tips over and comes to rest on a face. Not Havok: no
// body is added to the game's world, so nothing here can upset it; the ground and the walls come from the game's ray casts.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace PAD::Fall
{
	struct V
	{
		double x = 0, y = 0, z = 0;
		V      operator+(const V& o) const { return { x + o.x, y + o.y, z + o.z }; }
		V      operator-(const V& o) const { return { x - o.x, y - o.y, z - o.z }; }
		V      operator*(double s) const { return { x * s, y * s, z * s }; }
		double Dot(const V& o) const { return x * o.x + y * o.y + z * o.z; }
		V      Cross(const V& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
		double Len() const { return std::sqrt(Dot(*this)); }
	};
	inline V Unit(const V& a, const V& b = { 0, 0, 1 })
	{
		const double l = a.Len();
		return l > 1e-9 ? a * (1.0 / l) : b;
	}

	using Axes = std::array<V, 3>;  // three unit vectors, in the world

	struct Box
	{
		V      centre;
		Axes   axes{ V{ 1, 0, 0 }, V{ 0, 1, 0 }, V{ 0, 0, 1 } };
		double half[3]{ 5, 5, 1 };
	};

	// the box of some points along their own main directions
	inline Box BoxOf(const std::vector<V>& a_p)
	{
		Box b;
		if (a_p.size() < 3)
			return b;
		V mean;
		for (auto& p : a_p)
			mean = mean + p;
		mean = mean * (1.0 / static_cast<double>(a_p.size()));
		double m[3][3]{}, e[3][3]{ { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		for (auto& p : a_p) {
			const V      d = p - mean;
			const double c[3]{ d.x, d.y, d.z };
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					m[i][j] += c[i] * c[j];
		}
		for (int sweep = 0; sweep < 24; ++sweep)  // Jacobi
			for (int i = 0; i < 3; ++i)
				for (int j = i + 1; j < 3; ++j) {
					if (std::fabs(m[i][j]) < 1e-12)
						continue;
					const double t = 0.5 * std::atan2(2 * m[i][j], m[j][j] - m[i][i]), c = std::cos(t), s = std::sin(t);
					for (int k = 0; k < 3; ++k) {
						const double a = m[k][i], d = m[k][j];
						m[k][i] = c * a - s * d, m[k][j] = s * a + c * d;
					}
					for (int k = 0; k < 3; ++k) {
						const double a = m[i][k], d = m[j][k];
						m[i][k] = c * a - s * d, m[j][k] = s * a + c * d;
					}
					for (int k = 0; k < 3; ++k) {
						const double a = e[k][i], d = e[k][j];
						e[k][i] = c * a - s * d, e[k][j] = s * a + c * d;
					}
				}
		for (int i = 0; i < 3; ++i)
			b.axes[i] = Unit({ e[0][i], e[1][i], e[2][i] });
		b.axes[1] = Unit(b.axes[1] - b.axes[0] * b.axes[1].Dot(b.axes[0]), { 0, 1, 0 });
		b.axes[2] = b.axes[0].Cross(b.axes[1]);
		V at = mean;
		for (int i = 0; i < 3; ++i) {
			double lo = 1e300, hi = -1e300;
			for (auto& p : a_p) {
				const double d = (p - mean).Dot(b.axes[i]);
				lo = (std::min)(lo, d), hi = (std::max)(hi, d);
			}
			b.half[i] = std::clamp((hi - lo) / 2, 0.4, 80.0);
			at = at + b.axes[i] * ((lo + hi) / 2);
		}
		b.centre = at;
		return b;
	}

	struct Ground
	{
		V at, normal{ 0, 0, 1 };
	};

	struct Body
	{
		Box    box;
		V      pos, vel, spin;  // spin: the axis it turns around x how fast (rad/s)
		Axes   now;             // where the box's axes are now
		double age = 0, still = 0;
		double hardest = 0;     // the hardest blow on the ground so far (units/s), for the sound
		bool   resting = false;

		void Start(const Box& a_b, const V& a_vel, const V& a_spin)
		{
			box = a_b;
			pos = a_b.centre;
			now = a_b.axes;
			vel = a_vel;
			spin = a_spin;
		}
	};

	inline V Turned(const V& a_v, const V& a_axis, double a_t)
	{
		const double c = std::cos(a_t), s = std::sin(a_t);
		return a_v * c + a_axis.Cross(a_v) * s + a_axis * (a_axis.Dot(a_v) * (1 - c));
	}

	namespace Detail
	{
		// the inverse inertia of a box of mass 1, on a vector
		inline V Ease(const Body& b, const V& a_v)
		{
			const double *h = b.box.half, a = (std::max)(h[0], 1.2), c = (std::max)(h[1], 1.2), d = (std::max)(h[2], 1.2);
			const double  i[3]{ 3.0 / (c * c + d * d), 3.0 / (a * a + d * d), 3.0 / (a * a + c * c) };
			V             o;
			for (int k = 0; k < 3; ++k)
				o = o + b.now[k] * (b.now[k].Dot(a_v) * i[k]);
			return o;
		}

		inline double Energy(const Body& b)
		{
			const double *h = b.box.half, a = (std::max)(h[0], 1.2), c = (std::max)(h[1], 1.2), d = (std::max)(h[2], 1.2);
			const double  i[3]{ (c * c + d * d) / 3, (a * a + d * d) / 3, (a * a + c * c) / 3 };
			double        e = b.vel.Dot(b.vel);
			for (int k = 0; k < 3; ++k)
				e += i[k] * b.now[k].Dot(b.spin) * b.now[k].Dot(b.spin);
			return e;
		}

		inline void Once(Body& b, const Ground& g, double dt)
		{
			constexpr double kFall = 700.0, kBounce = 0.28, kGrip = 0.55;
			b.vel.z -= kFall * dt;
			std::array<V, 8> arm;
			std::array<bool, 8> in{};
			double deepest = 0;
			for (int i = 0; i < 8; ++i) {
				arm[i] = b.now[0] * (i & 1 ? b.box.half[0] : -b.box.half[0]) + b.now[1] * (i & 2 ? b.box.half[1] : -b.box.half[1]) + b.now[2] * (i & 4 ? b.box.half[2] : -b.box.half[2]);
				const double h = (b.pos + arm[i] - g.at).Dot(g.normal);
				in[i] = h <= 0.05;
				deepest = (std::min)(deepest, h);
			}
			std::array<double, 8> back{}, pushed{};
			for (int i = 0; i < 8; ++i)
				if (in[i]) {
					const double n = (b.vel + b.spin.Cross(arm[i])).Dot(g.normal);
					back[i] = n < -55.0 ? -n * kBounce : 0.0;  // a slow touch does not bounce
					b.hardest = (std::max)(b.hardest, -n);
				}
			const double before = Energy(b);
			for (int round = 0; round < 8; ++round)
				for (int i = 0; i < 8; ++i) {
					if (!in[i])
						continue;
					V            v = b.vel + b.spin.Cross(arm[i]);
					const V      rn = arm[i].Cross(g.normal);
					const double kn = 1.0 + rn.Dot(Ease(b, rn));
					double       j = (back[i] - v.Dot(g.normal)) / kn;
					const double was = pushed[i];
					pushed[i] = (std::max)(0.0, was + j);
					j = pushed[i] - was;
					b.vel = b.vel + g.normal * j;
					b.spin = b.spin + Ease(b, arm[i].Cross(g.normal * j));
					// friction, never more than what holds it down allows
					v = b.vel + b.spin.Cross(arm[i]);
					const V      slide = v - g.normal * v.Dot(g.normal);
					const double s = slide.Len();
					if (s < 1e-6)
						continue;
					const V      t = slide * (-1.0 / s), rt = arm[i].Cross(t);
					const double f = (std::min)(s / (1.0 + rt.Dot(Ease(b, rt))), kGrip * (std::max)(j, 0.0));
					b.vel = b.vel + t * f;
					b.spin = b.spin + Ease(b, arm[i].Cross(t * f));
				}
			if (const double after = Energy(b); after > before && after > 1e-9) {  // the ground never gives more than it took
				const double k = std::sqrt(before / after);
				b.vel = b.vel * k;
				b.spin = b.spin * k;
			}
			b.vel = b.vel * (1.0 - 0.12 * dt);
			b.spin = b.spin * (1.0 - 0.9 * dt);
			if (const double w = b.spin.Len(); w > 22.0)
				b.spin = b.spin * (22.0 / w);
			b.pos = b.pos + b.vel * dt;
			if (const double w = b.spin.Len(); w > 1e-9) {
				const V a = b.spin * (1.0 / w);
				for (auto& x : b.now)
					x = Turned(x, a, w * dt);
				b.now[0] = Unit(b.now[0]);
				b.now[1] = Unit(b.now[1] - b.now[0] * b.now[1].Dot(b.now[0]), { 0, 1, 0 });
				b.now[2] = b.now[0].Cross(b.now[1]);
			}
			if (deepest < -0.1)
				b.pos = b.pos + g.normal * (-deepest * 0.35);  // out of the ground, gently
		}
	}

	// how far the box stands above the ground at its lowest corner (below zero: in it)
	inline double Lowest(const Body& b, const Ground& g)
	{
		double low = (b.pos - g.at).Dot(g.normal);
		for (int k = 0; k < 3; ++k)
			low -= std::fabs(b.now[k].Dot(g.normal)) * b.box.half[k];
		return low;
	}

	inline void Step(Body& b, const Ground& g, double a_dt)
	{
		if (b.resting)
			return;
		const int n = std::clamp(static_cast<int>(std::ceil(a_dt / (1.0 / 240.0))), 1, 48);
		for (int i = 0; i < n; ++i)
			Detail::Once(b, g, a_dt / n);
		b.age += a_dt;
		const bool calm = b.vel.Len() < 9.0 && b.spin.Len() * (std::max)({ b.box.half[0], b.box.half[1], b.box.half[2] }) < 9.0 && Lowest(b, g) < 0.6;
		b.still = calm ? b.still + a_dt : 0.0;
		if (b.still > 0.35 || b.age > 12.0) {
			b.resting = true;
			b.vel = b.spin = {};
			b.pos = b.pos - g.normal * (Lowest(b, g) + 0.1);  // it touches: never floating, never sunk
		}
	}

	// a wall met on the way: thrown back, slower
	inline void Wall(Body& b, const V& a_normal)
	{
		const double n = b.vel.Dot(a_normal);
		if (n >= 0)
			return;
		b.vel = b.vel - a_normal * (1.35 * n);
		b.spin = b.spin * 0.7 + a_normal.Cross(b.vel) * 0.01;
	}

	// the turn from where the box was at first to now, as rows of a 3x3 matrix (world = turn * (p - centre) + pos)
	inline std::array<std::array<double, 3>, 3> TurnOf(const Body& b)
	{
		std::array<std::array<double, 3>, 3> m{};
		for (int k = 0; k < 3; ++k) {
			const double n[3]{ b.now[k].x, b.now[k].y, b.now[k].z }, o[3]{ b.box.axes[k].x, b.box.axes[k].y, b.box.axes[k].z };
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					m[i][j] += n[i] * o[j];
		}
		return m;
	}
}
