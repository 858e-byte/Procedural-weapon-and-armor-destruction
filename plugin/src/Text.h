// Procedural Armor Destruction - the words shown to the player, in the game's language
// Data\SKSE\Plugins\ProceduralArmorDestruction_<LANGUAGE>.ini, [Text] (LANGUAGE = the game's sLanguage, e.g. FRENCH);
// a missing file or key falls back to the English below. {} = a value filled in, in order.
// 0.29.4: the language can be chosen in our INI ([General] sLanguage) or the menu, instead of the game's.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "TextFile.h"

namespace PAD::Text
{
	namespace detail
	{
		// the English written here; a language file is laid over a copy of it (Table)
		inline const std::unordered_map<std::string, std::string>& Defaults()
		{
			static const std::unordered_map<std::string, std::string> t{
				{ "OwnerPlayer", "Your " },
				{ "Shredded", "{}{} is torn to shreds!" },  // 0.30.0
				{ "KitHands", "Strike the anvil with your hand or your weapon until the piece is mended" },  // VR edition
				{ "KitTitle", "Field Repair Kit" },  // 0.36.0: laid on the ground, activated
				{ "KitDoMend", "Mend a piece" },
				{ "KitDoMove", "Move it" },
				{ "KitDoTake", "Take it back" },
				{ "KitDoLeave", "Leave it" },
				{ "KitLaid", "The repair kit is laid out: activate it to mend a piece" },
				{ "KitMoving", "Look where it goes. Activate: put it there. Ready Weapon: leave it where it was" },
				{ "KitPlacing", "Look where it goes. Activate: put it there. Ready Weapon: back in your bag" },  // 0.36.2
				{ "KitTaken", "You take the repair kit back" },
				{ "KitOld", "The repair kit is now a thing to lay on the ground: use it or drop it (Misc)" },
				{ "KitWhat", "What do you want to mend?" },  // 0.37.0: the piece is chosen
				{ "KitKind0", "Armour" },
				{ "KitKind1", "Clothes" },
				{ "KitKind2", "Weapons" },
				{ "KitWear", "{}, {}%" },
				{ "KitWorn", "worn" },
				{ "KitDamaged", "damaged" },
				{ "KitGone", "destroyed" },
				{ "KitMarks", "marks only" },
				{ "KitCost", "Cost: {} {} (you carry {})" },
				{ "KitFree", "Cost: nothing" },
				{ "KitShort", "You do not have enough" },
				{ "KitMendIt", "Mend it" },
				{ "KitMore", "More" },
				{ "KitBack", "Back" },
				{ "KitNothing", "Nothing you carry needs mending" },
				{ "KitCombat", "You cannot mend anything in a fight" },
				{ "KitNotNow", "You cannot use the repair kit here" },
				{ "KitNoRoom", "Something is in the way: the repair kit does not fit there" },
				{ "KitSlope", "The ground is not flat enough there for the repair kit" },  // 0.35.5
				{ "KitStopped", "You are interrupted: nothing is mended" },
				{ "ReactSay", "{}: \"{}\"" },
				{ "SmithAsk", "Can you mend my armour? ({} gold)" },
				{ "SmithOffer", "Have {} mend your gear ({} gold)" },
				{ "SmithOfferKey", "{} - press {}" },
				{ "SmithKeyName", "G" },
				{ "FieldRepaired", "{} patched up in the field{}" },
				{ "NameDamaged", "{} (damaged)" },
				{ "NameDestroyed", "{} (destroyed)" },
				{ "NameBroken", "{} (broken)" },
				{ "HandedOver", "{}{} is destroyed: given to you to repair" },
				{ "FieldNothing", "Nothing to patch up (parts that came off need a forge)" },
				{ "SmithNone", "No blacksmith nearby" },
				{ "SmithPrice", "{} mends your armour for {} gold" },
				{ "SmithNoGold", "{} asks {} gold, you have {}" },
				{ "SmithNothing", "{}: nothing to mend" },
				{ "OwnerFollower", "{}'s " },
				{ "Damaged", "{}{} is damaged" },
				{ "BrokenOff", "{}{} has broken off!" },
				{ "Destroyed", "{}{} is destroyed and falls off!" },
				{ "Ruined", "{}{} is in ruins!" },
				{ "SalvagePiece", "A broken piece picked up: {} ({} of {})" },
				{ "SalvageUnit", "Enough pieces gathered: {} added" },
				{ "RestMended", "{}{}: patched up while you slept" },
				{ "Split", "{}{} splits in two!" },
				{ "Loose", "{}{} is coming loose" },
				{ "Chipped", "{}{}: a piece has come off!" },
				{ "Need", "{}: {} {} needed to repair ({} carried)" },
				{ "Repaired", "{} repaired{}" },
				{ "Paid", " ({} {})" },
				{ "Free", " (no recipe found: free)" },
				{ "EquipRefused", "{} is broken: repair it at an armour table or a forge" },
				{ "Zone0", "left pauldron" },
				{ "Zone1", "right pauldron" },
				{ "Zone2", "left arm plates" },
				{ "Zone3", "right arm plates" },
				{ "Zone4", "left tasset" },
				{ "Zone5", "right tasset" },
				{ "Zone6", "left leg plates" },
				{ "Zone7", "right leg plates" },
				{ "TestNoBody", "PAD test: no body armour worn" },
				{ "TestNoPiece", "PAD test: no {} worn" },
				{ "TestRepaired", "PAD test: armour repaired" },
				{ "MenuYourArmour", "Your armour" },
				{ "MenuNothingWorn", "Nothing worn." },
				{ "MenuDestroyed", "destroyed" },
				{ "MenuCarried", " (carried)" },
				{ "MenuPiece", "Piece" },
				{ "MenuDamaged", " (damaged)" },
				{ "MenuBrokenOff", "broken off" },
				{ "MenuSolid", "100 (nothing that can come off)" },
				{ "MenuRepairHint", "Repair: sit at an armour table or a forge with the armour's material (iron ingot for iron...)." },
				{ "MenuTests", "Tests" },
				{ "MenuTestShoulder", "Test blow on a shoulder" },
				{ "MenuRepairFree", "Repair everything (free)" },
				{ "MenuPowerBlows", "Power blows (no damage to you):" },
				{ "MenuChest", "Chest" },
				{ "MenuHelmet", "Helmet" },
				{ "MenuGauntlets", "Gauntlets" },
				{ "MenuBoots", "Boots" },
				{ "MenuShield", "Shield (block)" },
			};
			return t;
		}

		inline std::unordered_map<std::string, std::string>& Table()
		{
			static std::unordered_map<std::string, std::string> t = Defaults();
			return t;
		}

		inline std::string& Loaded()
		{
			static std::string l;
			return l;
		}

		constexpr auto kPrefix = "ProceduralArmorDestruction_";
		constexpr auto kFolder = "Data\\SKSE\\Plugins\\";
	}

	// the game's own language (sLanguage of Skyrim.ini), in capitals
	inline std::string GameLanguage()
	{
		std::string lang = "ENGLISH";
		if (auto ini = RE::INISettingCollection::GetSingleton())
			if (auto set = ini->GetSetting("sLanguage:General"); set && set->GetString() && set->GetString()[0])
				lang = set->GetString();
		std::ranges::transform(lang, lang.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		return lang;
	}

	// the language whose file was read last ("" before Load)
	inline const std::string& Language() { return detail::Loaded(); }

	// 0.29.4: the languages there is a file for (ProceduralArmorDestruction_<LANGUAGE>.ini with a [Text] section, so not
	// _Materials or _Spells), in capitals
	inline std::vector<std::string> Languages()
	{
		std::vector<std::string> out;
		std::error_code          ec;
		for (const auto& e : std::filesystem::directory_iterator(detail::kFolder, ec)) {
			const std::string name = e.path().filename().string();
			const std::string pre = detail::kPrefix;
			if (name.size() <= pre.size() + 4 || !name.starts_with(pre) || !(name.ends_with(".ini") || name.ends_with(".INI")))
				continue;
			bool found = false;
			TextFile::Section(e.path().string(), "Text", &found);
			if (!found)
				continue;
			std::string lang = name.substr(pre.size(), name.size() - pre.size() - 4);
			std::ranges::transform(lang, lang.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
			out.push_back(lang);
		}
		std::ranges::sort(out);
		return out;
	}

	// at kDataLoaded (the game's language is known by then), and again when the menu changes the language.
	// a_choice: [General] sLanguage of our INI (0.29.4), "" = the game's. Asked for by a player: most Chinese players keep the
	// game in English and add translation patches, so the game's language does not say which file they want.
	inline void Load(std::string a_choice = {})
	{
		std::ranges::transform(a_choice, a_choice.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		const std::string lang = a_choice.empty() ? GameLanguage() : a_choice;
		const std::string path = std::format("{}{}{}.ini", detail::kFolder, detail::kPrefix, lang);
		detail::Table() = detail::Defaults();  // a key the new file leaves out is English again, not the last language's
		detail::Loaded() = lang;
		// every key of [Text], also those with no English default here (the menu's settings: S_..., H_..., T_...)
		bool       found = false;
		const auto lines = TextFile::Section(path, "Text", &found);
		for (auto& [key, value] : lines)
			detail::Table()[key] = value;
		logger::info("text: language {} ({}), {} line(s) from {}{}", lang, a_choice.empty() ? "the game's" : "chosen in the INI", lines.size(), path,
			found ? "" : " - no such file or no [Text] in it: English");
	}

	inline const std::string& Get(const std::string& a_key)
	{
		static const std::string none;
		auto&                    t = detail::Table();
		auto                     it = t.find(a_key);
		return it == t.end() ? none : it->second;
	}

	// the language file's words for a_key, else a_fallback (the English written in the code)
	inline std::string GetOr(const std::string& a_key, const char* a_fallback)
	{
		auto& t = detail::Table();
		auto  it = t.find(a_key);
		return it == t.end() || it->second.empty() ? std::string(a_fallback ? a_fallback : "") : it->second;
	}

	template <class... Args>
	std::string F(const std::string& a_key, Args&&... a_args)
	{
		try {
			return std::vformat(Get(a_key), std::make_format_args(a_args...));
		} catch (...) {
			return Get(a_key);  // a translation with the wrong number of {}: shown as it is rather than crash
		}
	}

	// "Your " / "Lydia's " (or the language's own way)
	inline std::string Owner(RE::Actor* a_actor)
	{
		if (!a_actor || a_actor->IsPlayerRef())
			return Get("OwnerPlayer");
		const std::string name = a_actor->GetDisplayFullName();
		return F("OwnerFollower", name);
	}

	inline std::string Zone(int a_index) { return a_index >= 0 && a_index < 8 ? Get(std::format("Zone{}", a_index)) : std::string(); }
}
