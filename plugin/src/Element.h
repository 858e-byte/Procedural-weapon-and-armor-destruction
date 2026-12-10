// Procedural Armor Destruction - what a harmful magic effect does to armour (0.15.1). No game code: the plugin and
// tools\damage_lab\element.cpp compile this file
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace PAD::Element
{
	enum Kind : int  // 4 to 7 as Damage::Weapon
	{
		kNone = 0,
		kFire = 4,
		kFrost,
		kShock,
		kAcid,
		kStone  // a blow, as a mace's
	};
	inline constexpr std::pair<std::string_view, int> kNames[]{ { "none", kNone }, { "fire", kFire }, { "frost", kFrost }, { "lightning", kShock }, { "acid", kAcid }, { "stone", kStone } };

	inline std::string Lower(std::string_view a_s)
	{
		std::string s(a_s);
		std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	// corrections by hand: "words = element", looked for in the effect's name, its keywords and its plugin's name
	struct Fix
	{
		std::string word;
		int         kind = kNone;
	};
	inline std::vector<Fix> ReadFixes(std::string_view a_text)
	{
		std::vector<Fix> out;
		while (!a_text.empty()) {
			const auto  end = a_text.find('\n');
			std::string line = Lower(a_text.substr(0, end));
			a_text.remove_prefix(end == std::string_view::npos ? a_text.size() : end + 1);
			line = line.substr(0, line.find(';'));
			const auto eq = line.find('=');
			if (eq == std::string::npos)
				continue;
			auto trim = [](const std::string& s) {
				const auto a = s.find_first_not_of(" \t\r"), b = s.find_last_not_of(" \t\r");
				return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
			};
			const auto word = trim(line.substr(0, eq)), kind = trim(line.substr(eq + 1));
			for (auto& [n, k] : kNames)
				if (!word.empty() && kind == n)
					out.push_back({ word, k });
		}
		return out;
	}

	// a word at the start of a word ("acid" in "Acidbolt", not "ice" in "voice")
	inline bool Says(std::string_view a_name, std::string_view a_word)
	{
		for (auto at = a_name.find(a_word); at != std::string_view::npos; at = a_name.find(a_word, at + 1))
			if (at == 0 || !std::isalnum(static_cast<unsigned char>(a_name[at - 1])))
				return true;
		return false;
	}

	// a_resist: the actor value that resists it (41 fire, 42 shock, 43 frost); the texts in any case
	inline int Of(int a_resist, std::string_view a_name, std::string_view a_keywords, std::string_view a_plugin, const std::vector<Fix>& a_fixes)
	{
		const std::string name = Lower(a_name), words = Lower(a_keywords), plugin = Lower(a_plugin);
		for (auto it = a_fixes.rbegin(); it != a_fixes.rend(); ++it)  // the last line that fits wins
			if (name.find(it->word) != std::string::npos || words.find(it->word) != std::string::npos || plugin == it->word)
				return it->kind;
		// it only changes a resistance
		if (Says(name, "weakness") || Says(name, "resist"))
			return kNone;
		// earth, water and wind say so before all: their mods also give them the fire's, frost's and shock's label or resistance
		if (words.find("magicdamageearth") != std::string::npos)
			return kStone;
		if (words.find("magicdamagewater") != std::string::npos || words.find("magicdamagewind") != std::string::npos)
			return kNone;
		if (a_resist == 41)
			return kFire;
		if (a_resist == 42)
			return kShock;
		if (a_resist == 43)
			return kFrost;
		// the game's own labels, and those mods use for stone
		static constexpr std::pair<std::string_view, int> kWords[]{ { "magicdamagefire", kFire }, { "magicdamagefrost", kFrost }, { "magicdamageshock", kShock },
			{ "destructionstone", kStone }, { "magicdamagekinetic", kStone } };
		for (auto& [w, k] : kWords)
			if (words.find(w) != std::string::npos)
				return k;
		static constexpr std::pair<std::string_view, int> kSaid[]{ { "acid", kAcid }, { "corrosi", kAcid }, { "caustic", kAcid }, { "plasma", kFire }, { "lava", kFire }, { "magma", kFire },
			{ "molten", kFire }, { "fire damage", kFire }, { "frost damage", kFrost }, { "shock damage", kShock }, { "stone damage", kStone }, { "boulder", kStone } };
		for (auto& [w, k] : kSaid)
			if (Says(name, w))
				return k;
		return kNone;
	}
}
