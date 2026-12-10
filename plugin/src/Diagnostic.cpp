// Procedural Armor Destruction - step 25: the diagnostic report (menu button), for bug reports
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One text file next to the log: our version, the game's, the related mods found (by their DLL), the settings that differ
// from the defaults, the exclusions, the state of the pieces the player and followers have, and the last warnings of the log.
#include "Diagnostic.h"

#include "Cut.h"
#include "Exclusions.h"
#include "Settings.h"
#include "Wear.h"

#include <deque>
#include <fstream>

namespace PAD::Diagnostic
{
	std::string Write()
	{
		auto dir = SKSE::log::log_directory();
		if (!dir)
			return {};
		const auto    path = *dir / "ProceduralArmorDestruction_diagnostic.txt";
		std::ofstream out(path, std::ios::binary);
		if (!out)
			return {};
		const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
		out << "Procedural Armor Destruction " << (plugin ? plugin->GetVersion().string(".") : std::string("?")) << "\n";
		out << "Game " << REL::Module::get().version().string(".") << "\n\n";

		out << "Related mods (DLL loaded):\n";
		static constexpr std::pair<const wchar_t*, const char*> kMods[]{
			{ L"CoreImpactFramework.dll", "Core Impact Framework (blows in combat)" },
			{ L"Precision.dll", "Precision" },
			{ L"Dismemberment.dll", "Flesh and Steel (cuts corpses: we leave the dead alone)" },
			{ L"LocationalDamageAE.dll", "Locational Damage AE (stacks with our extra damage)" },
			{ L"ArcheryLocationalDamage.dll", "Archery Locational Damage" },
			{ L"SKSEMenuFramework.dll", "SKSE Menu Framework (this menu)" },
			{ L"CommunityShaders.dll", "Community Shaders (optional fine marks)" },
			{ L"skee64.dll", "RaceMenu / skee64 (body morphs)" },
			{ L"hdtsmp64.dll", "HDT-SMP / FSMP (physics)" },
			{ L"po3_Tweaks.dll", "powerofthree's Tweaks (editor IDs for exclusions)" },
		};
		for (auto& [dll, what] : kMods)
			out << "  [" << (GetModuleHandleW(dll) ? "x" : " ") << "] " << what << "\n";

		out << "\nSettings that differ from the defaults:\n";
		Settings   defaults;  // a fresh object holds the built-in values
		const auto mine = Settings::Get().Table();
		const auto base = defaults.Table();
		int        changed = 0;
		for (std::size_t i = 0; i < mine.size() && i < base.size(); ++i) {
			const auto& e = mine[i];
			std::string a, b;
			switch (e.type) {
			case Settings::Type::kBool:
				a = *static_cast<bool*>(e.ptr) ? "1" : "0";
				b = *static_cast<bool*>(base[i].ptr) ? "1" : "0";
				break;
			case Settings::Type::kInt:
			case Settings::Type::kKey:
				a = std::to_string(*static_cast<int*>(e.ptr));
				b = std::to_string(*static_cast<int*>(base[i].ptr));
				break;
			case Settings::Type::kFloat:
				a = std::format("{:g}", *static_cast<float*>(e.ptr));
				b = std::format("{:g}", *static_cast<float*>(base[i].ptr));
				break;
			}
			if (a != b) {
				out << "  [" << e.section << "] " << e.key << " = " << a << "  (default " << b << ")\n";
				++changed;
			}
		}
		if (!changed)
			out << "  none\n";

		out << "\nExclusions:\n  " << Exclusions::Describe() << "\n";
		out << "\nPieces (player and followers):\n" << Wear::Describe() << "\n";
		out << "Cutting switched off this session (safety): " << Cut::DescribeSafety() << "\n";

		out << "\nLast warnings and errors of the log:\n";
		std::ifstream           log(*dir / "ProceduralArmorDestruction.log");
		std::deque<std::string> last;
		for (std::string line; std::getline(log, line);) {
			if (line.find("[warning]") == std::string::npos && line.find("[error]") == std::string::npos && line.find("safety:") == std::string::npos)
				continue;
			last.push_back(line);
			if (last.size() > 50)
				last.pop_front();
		}
		for (auto& l : last)
			out << "  " << l << "\n";
		if (last.empty())
			out << "  none\n";
		logger::info("diagnostic: written to {}", path.string());
		return path.string();
	}
}
