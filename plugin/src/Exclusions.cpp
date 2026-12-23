// Procedural Armor Destruction - step 18: pieces, mods and races left alone
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// [Exclusions] in ProceduralArmorDestructionENB.ini, lists separated by commas:
//   sPlugins = Foo.esp, Bar.esl               every piece from these files
//   sArmors  = ArmorIronCuirass, Foo.esp|0x812 a piece by its EditorID (powerofthree's Tweaks keeps them) or file|local FormID
//   sRaces   = DremoraRace                      every piece worn by an actor of these races
//   bNoWear  = 1                                excluded pieces do not wear down either (0: they wear, they just never break)
#include "Exclusions.h"

#include "Settings.h"

#include <format>

namespace PAD::Exclusions
{
	namespace
	{
		std::vector<std::string> g_plugins, g_armors, g_races;
		bool                     g_noWear = true;
		std::vector<std::string> g_legendKeywords, g_legendArmors;

		std::string Lower(std::string_view a)
		{
			std::string s(a);
			std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		std::string Read(const char* a_key)
		{
			std::string buf(8192, '\0');
			const auto  n = GetPrivateProfileStringA("Exclusions", a_key, "", buf.data(), static_cast<DWORD>(buf.size()), Settings::kPath);
			buf.resize(n);
			return buf;
		}

		bool Has(const std::vector<std::string>& a_list, const std::string& a_value)
		{
			return !a_value.empty() && std::ranges::find(a_list, a_value) != a_list.end();
		}
	}

	void Load()
	{
		g_plugins = ParseList(Read("sPlugins"));
		g_armors = ParseList(Read("sArmors"));
		g_races = ParseList(Read("sRaces"));
		g_noWear = GetPrivateProfileIntA("Exclusions", "bNoWear", 1, Settings::kPath) != 0;
		{
			std::string buf(4096, '\0');
			auto        n = GetPrivateProfileStringA("Legendary", "sKeywords", "DaedricArtifact, VendorNoSale", buf.data(), 4096, Settings::kPath);
			g_legendKeywords = ParseList(std::string_view(buf.data(), n));
			// the dragon priest masks and Miraak's carry no keyword that says unique (read in the game's files, 09/12):
			// listed by file|FormID (no editor IDs needed). "No forge recipe" was measured as a poor sign (Dremora armour...)
			n = GetPrivateProfileStringA("Legendary", "sArmors", "skyrim.esm|0x61cd6, skyrim.esm|0x61cca, skyrim.esm|0x61cc9, skyrim.esm|0x61cc2, skyrim.esm|0x61cc1, skyrim.esm|0x61cc0, skyrim.esm|0x61cb9, skyrim.esm|0x61cab, skyrim.esm|0x61ca5, skyrim.esm|0x61c8b, dragonborn.esm|0x39fa3, dragonborn.esm|0x39fa2, dragonborn.esm|0x39fa1, dragonborn.esm|0x39d2f, dragonborn.esm|0x39d2e, dragonborn.esm|0x39d2b, dragonborn.esm|0x29a62", buf.data(), 4096, Settings::kPath);
			g_legendArmors = ParseList(std::string_view(buf.data(), n));
		}
		if (!g_plugins.empty() || !g_armors.empty() || !g_races.empty())
			logger::info("exclusions: {} plugin(s), {} piece(s), {} race(s){}", g_plugins.size(), g_armors.size(), g_races.size(),
				g_noWear ? " (no wear either)" : " (they still wear down)");
	}

	bool IsExcluded(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool* o_noWear)
	{
		if (o_noWear)
			*o_noWear = false;
		if (!a_armor || (g_plugins.empty() && g_armors.empty() && g_races.empty()))
			return false;
		bool excluded = false;
		if (auto file = a_armor->GetFile(0)) {
			const std::string plugin = Lower(file->GetFilename());
			excluded = Has(g_plugins, plugin) || Has(g_armors, std::format("{}|0x{:x}", plugin, a_armor->GetLocalFormID()));
		}
		if (!excluded) {
			const char* id = a_armor->GetFormEditorID();
			excluded = id && *id && Has(g_armors, Lower(id));
		}
		if (!excluded && a_actor)
			if (auto race = a_actor->GetRace()) {
				const char* id = race->GetFormEditorID();
				excluded = id && *id && Has(g_races, Lower(id));
			}
		if (excluded && o_noWear)
			*o_noWear = g_noWear;
		return excluded;
	}

	bool IsLegendary(const RE::TESObjectARMO* a_armor)
	{
		if (!a_armor)
			return false;
		bool found = false;
		a_armor->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
			const char* id = a_kw ? a_kw->GetFormEditorID() : nullptr;
			if (id && *id && Has(g_legendKeywords, Lower(id))) {
				found = true;
				return RE::BSContainer::ForEachResult::kStop;
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		if (found)
			return true;
		const char* id = a_armor->GetFormEditorID();
		if (id && *id && Has(g_legendArmors, Lower(id)))
			return true;
		if (auto file = a_armor->GetFile(0))
			return Has(g_legendArmors, std::format("{}|0x{:x}", Lower(file->GetFilename()), a_armor->GetLocalFormID()));
		return false;
	}

	std::string Describe()
	{
		auto join = [](const std::vector<std::string>& a) {
			std::string s;
			for (auto& x : a)
				s += (s.empty() ? "" : ", ") + x;
			return s.empty() ? std::string("-") : s;
		};
		return std::format("plugins: {}\n  pieces: {}\n  races: {}\n  no wear either: {}", join(g_plugins), join(g_armors), join(g_races), g_noWear);
	}
}
