// Procedural Armor Destruction - desk test of src\CompatCore.h: which models have physics, and when a worn piece's loss is counted
// on the blow. Arguments: a list of model files, one per line, "1|path" (physics) or "0|path" (none).
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "../../src/CompatCore.h"
using namespace PAD::Compat;

int main(int argc, char** argv)
{
	int  fails = 0;
	auto check = [&](const char* a, bool ok) { std::printf("%-70s %s\n", a, ok ? "OK" : "FAIL"); fails += ok ? 0 : 1; };
	const auto bytes = [](std::string_view s) { return std::vector<std::uint8_t>(s.begin(), s.end()); };
	check("the mark alone", HasPhysicsMark(bytes(kPhysicsMark)));
	check("the mark in the middle", HasPhysicsMark(bytes("abcHDT HDT Skinned Mesh Physics Objectxyz")));
	check("cut short: no", !HasPhysicsMark(bytes("HDT Skinned Mesh Physics Objec")));
	check("empty: no", !HasPhysicsMark({}));
	// against the condition of the 0.36.2: the same everywhere but with TrueArmor and the numbers left to another mod
	int changed = 0, wrong = 0;
	for (int k = 0; k < 16; ++k) {
		const bool rating = k & 1, ta = k & 2, zones = k & 4, left = k & 8;
		const bool was = !((rating && !ta && !zones) || left), now = LossOnBlow(rating, ta, zones, left);
		if (was != now)
			++changed, wrong += ta && left && now ? 0 : 1;
	}
	check("the loss: only TrueArmor with the numbers left changes (4 cases)", changed == 4 && wrong == 0);
	if (argc > 1) {
		std::ifstream list(argv[1]);
		std::string   line;
		int           with = 0, without = 0, bad = 0;
		while (std::getline(list, line)) {
			if (line.size() < 3)
				continue;
			if (line.back() == '\r')
				line.pop_back();
			std::ifstream                   f(line.substr(2), std::ios::binary);
			const std::vector<std::uint8_t> raw{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
			const bool                      is = HasPhysicsMark(raw);
			(is ? with : without) += 1;
			if (raw.empty() || is != (line[0] == '1'))
				++bad, std::printf("BAD %s\n", line.c_str());
		}
		std::printf("%d model(s) with physics, %d without, %d wrong\n", with, without, bad);
		check("the models", bad == 0 && with > 0 && without > 0);
	}
	std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails ? 1 : 0;
}
