// Procedural Armor Destruction 0.29.0 (his wish: "the marks on shields are all the same, steel, iron, leather or dragon bone"): the
// finer matter of a piece or a weapon, from its material keywords and its name. The shader gets it with the matter's class
// (PADWear[0].y = class + 0.03 * grade, class 0 metal, 1 leather, 2 cloth: every older test on the class still holds)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace PAD::Grade
{
	enum : int
	{
		kSteel = 0,  // and every metal not named below
		kIron,
		kEbony,
		kDaedric,
		kGlass,
		kDwarven,
		kBone,  // dragon bone and scales, bonemold, chitin, Falmer
		kStalhrim,
		kWood,
		kElven,  // and gold, gilded
		kSilver,
		kOrcish,
		kAncient,  // draugr, ancient Nord: old dark iron
		kCount
	};
	// leather's own: 0 leather, kFur fur and hide, kScaled studded and scaled
	enum : int
	{
		kFur = 1,
		kScaled = 2
	};
	inline constexpr float kStep = 0.03f;  // 13 grades stay under 0.5

	inline const char* Name(int a_class, int a_grade)
	{
		static constexpr const char* kMetal[kCount]{ "steel", "iron", "ebony", "daedric", "glass", "dwarven", "bone", "stalhrim", "wood", "elven", "silver", "orcish", "ancient" };
		if (a_class == 1)
			return a_grade == kFur ? "fur" : a_grade == kScaled ? "scaled leather" : "leather";
		if (a_class == 2)
			return "cloth";
		return a_grade >= 0 && a_grade < kCount ? kMetal[a_grade] : "steel";
	}

	// a_words: the material keywords' editor ids and the name, any case
	inline int Of(std::string a_words, int a_class)
	{
		std::ranges::transform(a_words, a_words.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto has = [&](std::string_view w) { return a_words.find(w) != std::string::npos; };
		if (a_class == 1)
			return has("fur") || has("hide") || has("wolf") || has("bear") ? kFur : has("studded") || has("scale") || has("chitin") ? kScaled : 0;
		if (a_class != 0)
			return 0;
		if (has("stalhrim"))
			return kStalhrim;
		if (has("dragonbone") || has("dragonplate") || has("dragonscale") || has("dragon bone") || has("bonemold") || has("chitin") || has("falmer") ||
			has("bone"))
			return kBone;
		if (has("daedric"))
			return kDaedric;
		if (has("ebony") || has("nightingale"))
			return kEbony;
		if (has("glass"))
			return kGlass;
		if (has("dwarven") || has("dwemer"))
			return kDwarven;
		if (has("elven") || has("gilded") || has("golden") || has("gold"))
			return kElven;
		if (has("silver"))
			return kSilver;
		if (has("orcish") || has("orc "))
			return kOrcish;
		if (has("draugr") || has("ancientnord") || has("ancient nord"))
			return kAncient;
		if (has("wood") || has("staff"))
			return kWood;
		if (has("iron") || has("banded") || has("imperial"))
			return kIron;
		return kSteel;
	}

	// a form with keywords (an armour, a weapon): its material keywords and its name
	template <class Form>
	inline int OfForm(Form* a_form, int a_class)
	{
		if (!a_form)
			return 0;
		std::string words;
		a_form->ForEachKeyword([&](RE::BGSKeyword* k) {
			std::string id = k ? k->GetFormEditorID() : "";
			std::string low = id;
			std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			// 0.29.1: as Cut.cpp WordsOf: authors give a steel armour the keyword of dragon plate for its tempering. Bone is told by the name
			if (low.find("material") != std::string::npos &&
				std::ranges::none_of(std::array<std::string_view, 5>{ "dragon", "bone", "chitin", "falmer", "scale" }, [&](auto k) { return low.find(k) != std::string::npos; }))
				words += low + " ";
			return RE::BSContainer::ForEachResult::kContinue;
		});
		if (const char* n = a_form->GetName())
			words += n;
		return Of(words, a_class);
	}
}
