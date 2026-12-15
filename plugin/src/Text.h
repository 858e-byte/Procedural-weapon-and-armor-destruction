// Procedural Armor Destruction - the words shown to the player, in the game's language
// Data\SKSE\Plugins\ProceduralArmorDestruction_<LANGUAGE>.ini, [Text] (LANGUAGE = the game's sLanguage, e.g. FRENCH);
// a missing file or key falls back to the English below. {} = a value filled in, in order.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Text
{
	namespace detail
	{
		inline std::unordered_map<std::string, std::string>& Table()
		{
			static std::unordered_map<std::string, std::string> t{
				{ "OwnerPlayer", "Your " },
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
	}

	// once, at kDataLoaded (the game's language is known by then)
	inline void Load()
	{
		std::string lang = "ENGLISH";
		if (auto ini = RE::INISettingCollection::GetSingleton())
			if (auto set = ini->GetSetting("sLanguage:General"); set && set->GetString() && set->GetString()[0])
				lang = set->GetString();
		std::ranges::transform(lang, lang.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		const std::string path = std::format("Data\\SKSE\\Plugins\\ProceduralArmorDestruction_{}.ini", lang);
		int               n = 0;
		// every key of [Text], also those with no English default here (the menu's settings: S_..., H_..., T_...)
		std::vector<char> buf(1 << 17, '\0');
		const DWORD       got = GetPrivateProfileSectionA("Text", buf.data(), static_cast<DWORD>(buf.size()), path.c_str());
		for (const char* p = buf.data(); p < buf.data() + got && *p; p += std::strlen(p) + 1) {
			std::string_view line(p);
			const auto       eq = line.find('=');
			if (eq == std::string_view::npos || line.starts_with(';'))
				continue;
			std::string key(line.substr(0, eq)), value(line.substr(eq + 1));
			while (!key.empty() && key.back() == ' ')
				key.pop_back();
			if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
				value = value.substr(1, value.size() - 2);  // quoted: keeps its spaces
			detail::Table()[key] = value;
			++n;
		}
		logger::info("text: language {}, {} line(s) from {}", lang, n, path);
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
