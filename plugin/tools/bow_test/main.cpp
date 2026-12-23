// Procedural Armor Destruction 0.16.3 - the plugin's string rule (src\Bow.h) against the Python one (tools\bow_check.py), on the
// shapes of the bows that bow_check.py --dump wrote. Usage: bow_test <dump.bin>. "ALL OK" when every triangle has the same answer.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <numeric>
#include <string>
#include <unordered_map>
#include <vector>

#define PAD_RULE_STANDALONE
#include "../../src/Bow.h"

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	std::ifstream in(argv[1], std::ios::binary);
	std::size_t   shapes = 0, strings = 0, bad = 0, tris = 0;
	for (;;) {
		std::uint32_t nv = 0, nt = 0;
		if (!in.read(reinterpret_cast<char*>(&nv), 4) || !in.read(reinterpret_cast<char*>(&nt), 4))
			break;
		std::vector<float> p(static_cast<std::size_t>(nv) * 3), w(nv);
		std::vector<std::array<std::uint16_t, 3>> t(nt);
		std::vector<std::uint8_t>                 py(nt);
		in.read(reinterpret_cast<char*>(p.data()), static_cast<std::streamsize>(p.size()) * 4);
		in.read(reinterpret_cast<char*>(t.data()), static_cast<std::streamsize>(nt) * 6);
		in.read(reinterpret_cast<char*>(w.data()), static_cast<std::streamsize>(nv) * 4);
		in.read(reinterpret_cast<char*>(py.data()), nt);
		if (!in)
			return std::printf("FAILED: the file is cut short\n"), 1;
		std::vector<PAD::Rule::Vec3> pos(nv);
		for (std::uint32_t v = 0; v < nv; ++v)
			pos[v] = { p[3 * v], p[3 * v + 1], p[3 * v + 2] };
		const auto cpp = PAD::Bow::StringTris(pos, t, w);
		++shapes;
		tris += nt;
		strings += std::ranges::any_of(cpp, [](auto b) { return b != 0; }) ? 1 : 0;
		for (std::uint32_t k = 0; k < nt; ++k)
			bad += (cpp[k] != 0) != (py[k] != 0);
	}
	std::printf("%zu shapes, %zu triangles, string found on %zu shapes, %zu triangles judged otherwise\n", shapes, tris, strings, bad);
	std::printf(bad == 0 && shapes > 0 ? "ALL OK\n" : "NOT OK\n");
	return bad == 0 && shapes > 0 ? 0 : 1;
}

