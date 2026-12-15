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
		kStone,  // a blow, as a mace's
		// 0.19.0 (his wish: "poison that corrodes", "abstract spells of some mods"): what most of his mods' spells are (1909 of
		// 3204 harmful effects did nothing to armour)
		kPoison,  // a slow acid
		kShadow,  // shadow, necrotic, void, abyss, plague: leather and cloth rot, metal tarnishes
		kArcane,  // arcane, astral, cosmic, gravity: a push, as a blow
		kWind,    // blades of air: cuts what is soft
		kWater,   // a push, and rust
		kSun,     // holy, sun, balefire: a weaker fire
		kCount
	};
	inline constexpr std::pair<std::string_view, int> kNames[]{ { "none", kNone }, { "fire", kFire }, { "frost", kFrost }, { "lightning", kShock }, { "acid", kAcid }, { "stone", kStone }, { "poison", kPoison }, { "shadow", kShadow },
		{ "arcane", kArcane }, { "wind", kWind }, { "water", kWater }, { "sun", kSun } };

	// what a kind does to the surface: which of Damage::Weapon, how strongly; weapon 1 and 2: a blow (a mace's, a blade's)
	struct Deed
	{
		int   weapon = 0;
		float force = 1.0f;
	};
	inline Deed DeedOf(int a_kind)
	{
		switch (a_kind) {
		case kFire: return { 4, 1.0f };
		case kFrost: return { 5, 1.0f };
		case kShock: return { 6, 1.0f };
		case kAcid: return { 7, 1.0f };
		case kStone: return { 1, 1.0f };
		case kPoison: return { 7, 0.60f };  // 0.40 up to the 0.20.0
		case kShadow: return { 8, 0.8f };
		case kArcane: return { 1, 0.7f };
		case kWind: return { 2, 0.6f };
		case kWater: return { 1, 0.4f };
		case kSun: return { 4, 0.55f };
		default: return { 0, 0.0f };
		}
	}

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
		if (words.find("magicdamagewater") != std::string::npos || words.find("destructionwater") != std::string::npos)
			return kWater;
		if (words.find("magicdamagewind") != std::string::npos || words.find("destructionwind") != std::string::npos)
			return kWind;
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
		// 0.19.0: what works inside the body, or only feeds the caster, does nothing to the armour over it
		for (auto w : { "magicvampiredrain", "vampiredrain", "magicalch", "weaponoil", "bleed" })
			if (words.find(w) != std::string::npos)
				return kNone;
		for (auto w : { "absorb", "drain", "bleed", "siphon", "leech", "bite", "fear", "fatigue", "stamina", "magicka", "lingering", "silence", "paralys" })
			if (Says(name, w))
				return kNone;
		static constexpr std::pair<std::string_view, int> kMods[]{ { "magicdamagesun", kSun }, { "magicdamageholy", kSun }, { "balefire", kSun }, { "light_keyword_damage", kSun }, { "lightspell", kSun },
			{ "magicdamageshadow", kShadow }, { "dark_keyword", kShadow }, { "abyss", kShadow }, { "desecration", kShadow }, { "magicdamagenecro", kShadow }, { "necrom", kShadow },
			{ "magicdamagedisease", kShadow }, { "bloodmoon", kShadow }, { "magicdamageastral", kArcane }, { "arcanedestruction", kArcane }, { "stellaris", kArcane }, { "lunaris", kArcane },
			{ "spaceeffect", kArcane }, { "unspecificmagicdamage", kArcane }, { "magicdamagepoison", kPoison }, { "restorationpoison", kPoison }, { "ispoisonspell", kPoison }, { "magictrappoison", kPoison } };
		for (auto& [w, k] : kMods)
			if (words.find(w) != std::string::npos)
				return k;
		static constexpr std::pair<std::string_view, int> kNamed[]{ { "poison", kPoison }, { "venom", kPoison }, { "toxic", kPoison }, { "sunlight", kSun }, { "sun damage", kSun }, { "radiant", kSun },
			{ "holy", kSun }, { "shadow", kShadow }, { "necrotic", kShadow }, { "umbral", kShadow }, { "void", kShadow }, { "blight", kShadow }, { "decay", kShadow }, { "wither", kShadow },
			{ "plague", kShadow }, { "arcane", kArcane }, { "astral", kArcane }, { "eldritch", kArcane }, { "cosmic", kArcane }, { "gravit", kArcane }, { "force", kArcane },
			{ "magic damage", kArcane }, { "shockwave", kStone }, { "meteor", kStone }, { "cyclone", kWind }, { "tempest", kWind }, { "gale", kWind } };
		for (auto& [w, k] : kNamed)
			if (Says(name, w))
				return k;
		if (a_resist == 40)
			return kPoison;
		// 0.20.1: no word says what it is, but it wounds and only the resistance to magic stops it: raw magic
		if (a_resist == 44 && !name.empty()) {  // no name: the workings of a mod (a knockback, a hidden drain)
			// what is done to the mind, the soul or the blood leaves the armour alone
			for (auto w : { "soul trap", "soultrap", "curse", "psych", "mind", "insult", "malpractice", "lesson", "wisdom", "meditation", "scapegoat", "memento", "torment", "pain", "betrayal", "tears",
					 "curdle", "boil", "extraction", "exsanguin", "woe", "gaze", "dragonrend", "attrition", "knockback", "abduct", "wench", "conqueror", "death for life", "kneel", "sting" })
				if (Says(name, w))
					return kNone;
			static constexpr std::pair<std::string_view, int> kPlain[]{ { "fire", kFire }, { "flam", kFire }, { "doomfire", kFire }, { "scorch", kFire }, { "mystic fire", kFire }, { "thunder", kShock },
				{ "lightning", kShock }, { "lighting", kShock }, { "spark", kShock }, { "ice", kFrost }, { "frost", kFrost }, { "blizzard", kFrost }, { "wind", kWind }, { "torrent", kWater },
				{ "whirlpool", kWater }, { "cloudkill", kPoison }, { "searing light", kSun }, { "penance", kSun }, { "absolution", kSun }, { "entropic", kShadow }, { "doom", kShadow } };
			for (auto& [w, k] : kPlain)
				if (Says(name, w))
					return k;
			return kArcane;
		}
		return kNone;
	}
}
