// Procedural Armor Destruction - desk test of src\BodyShape.h (0.21.0): BodySlide's .tri files, whole and cut short.
// Usage: shape_test <file.tri> [...]
// SPDX-License-Identifier: GPL-3.0-or-later
#define PAD_STANDALONE_SHAPE
#include "../../src/BodyShape.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

using namespace PAD::BodyShape;

int main(int argc, char** argv)
{
	int bad = 0, files = 0;
	for (int i = 1; i < argc; ++i) {
		std::ifstream             in(argv[i], std::ios::binary);
		std::vector<std::uint8_t> raw{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		File                      f;
		if (raw.empty() || !Parse(raw, f)) {
			std::printf("NOT READ: %s\n", argv[i]);
			++bad;
			continue;
		}
		++files;
		for (auto& [name, sliders] : f) {
			std::size_t n = 0, most = 0;
			float       far_ = 0;
			for (auto& s : sliders)
				for (auto& d : s.deltas) {
					++n;
					most = (std::max)(most, static_cast<std::size_t>(d.v));
					far_ = (std::max)(far_, std::fabs(s.scale) * static_cast<float>((std::max)({ std::abs(d.x), std::abs(d.y), std::abs(d.z) })));
				}
			std::printf("%s: %zu sliders, %zu moves, last vertex %zu, farthest %.1f units\n", name.c_str(), sliders.size(), n, most, far_);
			bad += !std::isfinite(far_) || far_ > 200.0f;
		}
		// cut short anywhere: refused, never read past its end
		for (std::size_t k = 1; k < 400; ++k) {
			auto part = raw;
			part.resize(raw.size() * k / 400);
			File g;
			const auto same = [&]() {  // all its moves read: only the texture sliders after them are cut, which we never look at
				if (g.size() != f.size())
					return false;
				for (auto& [name, s] : f)
					if (!g.contains(name) || g[name].size() != s.size() || (!s.empty() && g[name].back().deltas.size() != s.back().deltas.size()))
						return false;
				return true;
			};
			if (Parse(part, g) && !same()) {
				std::printf("a file cut at %zu was taken for a whole one\n", part.size());
				++bad;
				break;
			}
		}
	}
	std::printf(!bad && files ? "ALL OK\n" : "FAILED\n");
	return bad || !files;
}
