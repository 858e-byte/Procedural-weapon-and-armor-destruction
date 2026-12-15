// Procedural Armor Destruction - desk test of src\Fall.h: thousands of pieces thrown on flat and sloping ground must come to
// rest on it, lying on a face, at any frame rate; the box and the turn must be right.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <random>

#include "../../src/Fall.h"
using namespace PAD::Fall;

int main()
{
	std::mt19937                           rng(7);
	std::uniform_real_distribution<double> u(-1, 1);
	int fails = 0, thrown = 0, restless = 0, upright = 0, off = 0, turned = 0, away = 0, odd = 0;
	double longest = 0, sum = 0;
	for (double slope : { 0.0, 12.0, 25.0 })
		for (double fps : { 20.0, 60.0, 144.0 })
			for (int k = 0; k < 700; ++k) {
				Box b;
				b.half[0] = 6 + 18 * std::fabs(u(rng)), b.half[1] = 4 + 12 * std::fabs(u(rng)), b.half[2] = 0.4 + 3.0 * std::fabs(u(rng));
				const V a = Unit({ u(rng), u(rng), u(rng) });
				const double by = 3.1 * u(rng);
				for (auto& x : b.axes)
					x = Turned(x, a, by);
				b.axes[2] = b.axes[0].Cross(b.axes[1]);
				b.centre = { 10 * u(rng), 10 * u(rng), 60 + 50 * std::fabs(u(rng)) };
				Ground g;
				g.normal = Unit({ std::sin(slope * 0.0174533), 0, std::cos(slope * 0.0174533) });
				Body m;
				m.Start(b, { 120 * u(rng), 120 * u(rng), 110 }, { 6 * u(rng), 6 * u(rng), 6 * u(rng) });
				for (int f = 0; f < fps * 14 && !m.resting; ++f)
					Step(m, g, 1.0 / fps);
				++thrown;
				restless += m.age > 11.9 ? 1 : 0;
				longest = (std::max)(longest, m.age), sum += m.age;
				off += std::fabs(Lowest(m, g) + 0.1) > 0.01 ? 1 : 0;  // neither floating nor sunk
				// lying on a face: one of its axes along the ground's normal
				double best = 0;
				for (auto& x : m.now)
					best = (std::max)(best, std::fabs(x.Dot(g.normal)));
				upright += best < 0.97 ? 1 : 0;
				away += slope < 20 && (m.pos - b.centre).Len() > 500 ? 1 : 0;  // (on 25 degrees a round piece may well roll far)
				odd += std::isfinite(m.pos.x + m.pos.y + m.pos.z) ? 0 : 1;
				const auto t = TurnOf(m);
				for (int i = 0; i < 3; ++i)
					for (int j = 0; j < 3; ++j) {
						double d = 0;
						for (int q = 0; q < 3; ++q)
							d += t[i][q] * t[j][q];
						turned += std::fabs(d - (i == j)) > 1e-6 ? 1 : 0;
					}
			}
	// a box found again from its points
	int boxes = 0;
	for (int k = 0; k < 300; ++k) {
		const V a = Unit({ u(rng), u(rng), u(rng) }), c{ 50 * u(rng), 50 * u(rng), 50 * u(rng) };
		std::vector<V> p;
		for (int i = -6; i <= 6; ++i)
			for (int j = -4; j <= 4; ++j)
				for (int l = -1; l <= 1; ++l)
					p.push_back(c + Turned({ i * 2.0, j * 1.5, l * 0.8 }, a, 2.0));
		const auto b = BoxOf(p);
		double     h[3]{ b.half[0], b.half[1], b.half[2] };
		std::sort(h, h + 3);
		boxes += std::fabs(h[2] - 12) > 0.05 || std::fabs(h[1] - 6) > 0.05 || std::fabs(h[0] - 0.8) > 0.05 || (b.centre - c).Len() > 0.05 ? 1 : 0;
	}
	std::printf("%d pieces thrown: at rest in %.1f s on average, %.1f s at most\n", thrown, sum / thrown, longest);
	std::printf("still moving after 12 s %d, floating or sunk %d, not on a face %d, far away %d, not a number %d, bad turn %d, bad box %d\n", restless, off, upright, away, odd, turned, boxes);
	fails = off + odd + turned + boxes + away + (restless * 50 > thrown ? 1 : 0) + (upright * 25 > thrown ? 1 : 0);
	std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails ? 1 : 0;
}
