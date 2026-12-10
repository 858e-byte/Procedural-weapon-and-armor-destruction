// Procedural Armor Destruction - step 18: pieces, mods and races left alone ([Exclusions] in the INI)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace PAD::Exclusions
{
	// "a, b ,c" -> {"a","b","c"}, lower case, blanks trimmed (no game code: easy to check)
	inline std::vector<std::string> ParseList(std::string_view a_text)
	{
		std::vector<std::string> out;
		std::string              cur;
		auto flush = [&]() {
			const auto b = cur.find_first_not_of(" \t\"");
			const auto e = cur.find_last_not_of(" \t\"");
			if (b != std::string::npos)
				out.push_back(cur.substr(b, e - b + 1));
			cur.clear();
		};
		for (char c : a_text) {
			if (c == ',' || c == ';') {
				flush();
				continue;
			}
			cur.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}
		flush();
		return out;
	}

	void Load();  // from the INI; also when the menu reloads it
	// whether a_armor (worn by a_actor) is excluded: from cutting, dents, tears and chips; o_noWear: from wear too
	bool IsExcluded(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool* o_noWear = nullptr);
	std::string Describe();  // for the diagnostic report
	// step 13: a legendary piece (a Daedric artifact, a quest item, or one listed in [Legendary]) wears down slowly and
	// is never destroyed
	bool IsLegendary(const RE::TESObjectARMO* a_armor);
}
