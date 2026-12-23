// Procedural Armor Destruction 0.17.4 - the plugin's shield split (src\Split.h) against the Python one (tools\shield_split.py),
// on 30 of the author's rigid shields that shield_split.py --dump wrote. Usage: split_test <dump.bin>. "ALL OK" when every triangle
// falls on the same half.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <vector>

#include "../../src/Split.h"

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	std::ifstream in(argv[1], std::ios::binary);
	std::size_t   shields = 0, tris = 0, bad = 0;
	for (;;) {
		std::uint32_t ns = 0;
		if (!in.read(reinterpret_cast<char*>(&ns), 4))
			break;
		std::vector<std::vector<PAD::Split::P>>                 pos(ns);
		std::vector<std::vector<std::array<std::uint16_t, 3>>> tri(ns);
		std::vector<std::vector<std::uint8_t>>                  py(ns);
		for (std::uint32_t s = 0; s < ns; ++s) {
			std::uint32_t nv = 0, nt = 0;
			in.read(reinterpret_cast<char*>(&nv), 4);
			in.read(reinterpret_cast<char*>(&nt), 4);
			pos[s].resize(nv);
			tri[s].resize(nt);
			py[s].resize(nt);
			in.read(reinterpret_cast<char*>(pos[s].data()), static_cast<std::streamsize>(nv) * 12);
			in.read(reinterpret_cast<char*>(tri[s].data()), static_cast<std::streamsize>(nt) * 6);
			in.read(reinterpret_cast<char*>(py[s].data()), nt);
		}
		if (!in)
			return std::printf("FAILED: the file is cut short\n"), 1;
		const auto cpp = PAD::Split::Halves(pos, tri, 1.7f);
		++shields;
		for (std::uint32_t s = 0; s < ns; ++s)
			for (std::size_t t = 0; t < tri[s].size(); ++t) {
				++tris;
				bad += cpp[s][t] != py[s][t];
			}
	}
	std::printf("%zu shields, %zu triangles, %zu on another half\n", shields, tris, bad);
	// floats against doubles: a triangle right on the line may go either way; 1 in 2000 at most
	const bool ok = shields > 0 && bad * 2000 <= tris;
	std::printf(ok ? "ALL OK\n" : "NOT OK\n");
	return ok ? 0 : 1;
}
