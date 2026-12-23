// Procedural Armor Destruction - step 25: the diagnostic report (menu button), for bug reports
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One text file next to the log: our version, the game's, the related mods found (by their DLL), the settings that differ
// from the defaults, the exclusions, the state of the pieces the player and followers have, and the last warnings of the log.
#include "Diagnostic.h"

#include "Armor3D.h"
#include "Cut.h"
#include "Exclusions.h"
#include "Rule.h"
#include "Settings.h"
#include "Vr.h"
#include "Wear.h"

#include <ctime>
#include <deque>
#include <fstream>
#include <set>

namespace PAD::Diagnostic
{
	namespace
	{
		// 0.32.0 (idea 15): what a player's report must tell for a body or an armour that goes wrong: the body (race, sex, its model, the one
		// chosen in the INI) and, for each worn piece, its models and what is in them: its own skin (a body inside), the physics bones of each
		// part (Codex's study of the Fur Kilt: an old CBBE outfit on a 3BA body showed only there)
		void Body(std::ofstream& a_out)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* base = player ? player->GetActorBase() : nullptr;
			auto* race = player ? player->GetRace() : nullptr;
			if (!base || !race) {
				a_out << "  not in a game\n";
				return;
			}
			const auto sex = base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
			a_out << "  race " << (race->GetFormEditorID() ? race->GetFormEditorID() : "?") << std::format(" ({:08X})", race->GetFormID()) << ", "
				  << (sex == RE::SEX::kFemale ? "female" : "male") << std::format(", weight {:.0f}", base->weight) << "\n";
			if (auto* skin = player->GetSkin())
				for (auto* arma : skin->armorAddons)
					if (arma && arma->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody) && arma->IsValidRace(race))
						a_out << "  skin's body model: " << (arma->bipedModels[sex].GetModel() ? arma->bipedModels[sex].GetModel() : "?") << "\n";
			const auto& s = Settings::Get();
			a_out << "  bOwnBody " << s.ownBody << ", bUnderBody " << s.underBody << ", sOwnBodyFemaleModel '" << s.ownBodyFemaleModel << "', sOwnBodyMaleModel '"
				  << s.ownBodyMaleModel << "', sLanguage '" << s.language << "'\n";
		}

		void Worn(std::ofstream& a_out)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player || !player->Is3DLoaded()) {
				a_out << "  no 3D\n";
				return;
			}
			std::set<RE::TESObjectARMO*> seen;
			for (std::uint32_t bit = 0; bit < 32; ++bit) {
				auto* armor = player->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
				if (!armor || armor == player->GetSkin() || !seen.insert(armor).second)
					continue;
				const auto* file = armor->GetFile(0);
				a_out << std::format("  {} ({:08X}, {})\n", armor->GetName(), armor->GetFormID(), file ? file->GetFilename() : "?");
				for (auto* arma : armor->armorAddons) {
					if (!arma)
						continue;
					player->VisitArmorAddon(armor, arma, [&](bool a_first, RE::NiAVObject& a_obj) {
						if (a_first)
							return;
						RE::BSVisit::TraverseScenegraphGeometries(&a_obj, [&](RE::BSGeometry* g) {
							auto*                 si = g->GetGeometryRuntimeData().skinInstance.get();
							std::set<std::string> soft;
							int                   bones = 0;
							if (si && si->bones && si->skinData) {
								bones = static_cast<int>(si->skinData->GetBoneCount());
								for (int k = 0; k < bones; ++k)
									if (auto* b = si->bones[k]; b && Rule::IsSoftBone(b->name.c_str())) {
										const std::string_view n = b->name.c_str(), was = Rule::NameBeforePhysics(n);
										soft.emplace(was.empty() ? n : was);
									}
							}
							a_out << "    '" << (g->name.c_str() ? g->name.c_str() : "") << "'" << (Cut::IsSkinShape(g) ? " [skin]" : "") << (g->GetAppCulled() ? " [hidden]" : "")
								  << ", " << bones << " bones";
							if (!soft.empty()) {
								a_out << ", physics:";
								for (auto& n : soft)
									a_out << " '" << n << "'";
							}
							a_out << "\n";
							return RE::BSVisit::BSVisitControl::kContinue;
						});
					});
				}
			}
			if (seen.empty())
				a_out << "  nothing\n";
		}

		void Tail(std::ofstream& a_out, const std::filesystem::path& a_log, std::size_t a_lines, bool a_warningsOnly)
		{
			std::ifstream           log(a_log);
			std::deque<std::string> last;
			for (std::string line; std::getline(log, line);) {
				if (a_warningsOnly && line.find("[warning]") == std::string::npos && line.find("[error]") == std::string::npos && line.find("safety:") == std::string::npos)
					continue;
				last.push_back(line);
				if (last.size() > a_lines)
					last.pop_front();
			}
			for (auto& l : last)
				a_out << "  " << l << "\n";
			if (last.empty())
				a_out << "  none\n";
		}
	}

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
		out << "Game " << REL::Module::get().version().string(".") << (Vr::Is() ? " (Skyrim VR)" : "") << "\n";
		if (Vr::Is())
			out << "VR: " << Vr::Describe() << "\n";
		{
			const auto now = std::time(nullptr);
			std::tm    tm{};
			localtime_s(&tm, &now);
			out << std::format("Written {:04}-{:02}-{:02} {:02}:{:02}\n\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
		}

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
			{ L"OBody.dll", "OBody NG (body shapes)" },
			{ L"cbp.dll", "CBPC (body physics)" },
			{ L"ArmourZones.dll", "Armour Zones" },
			{ L"KSAB.dll", "Kagura Style Armor Break (its own body under the clothes)" },
			{ L"DynamicHelmetHair.dll", "Dynamic Helmet Hair" },
			{ L"SkyPrompt.dll", "SkyPrompt" },
		};
		for (auto& [dll, what] : kMods)
			out << "  [" << (GetModuleHandleW(dll) ? "x" : " ") << "] " << what << "\n";

		out << "\nSettings that differ from the defaults:\n";
		Settings   defaults;  // a fresh object holds the built-in values
		defaults.ForVr();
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

		out << "\nBody (player):\n";
		Body(out);
		out << "\nWorn pieces (player), their parts:\n";
		Worn(out);

		out << "\nLast warnings and errors of the log:\n";
		Tail(out, *dir / "ProceduralArmorDestruction.log", 50, true);
		out << "\nLast 200 lines of the log:\n";
		Tail(out, *dir / "ProceduralArmorDestruction.log", 200, false);
		out << "\nWarnings and errors of the game before (ProceduralArmorDestruction.1.log):\n";
		Tail(out, *dir / "ProceduralArmorDestruction.1.log", 50, true);
		logger::info("diagnostic: written to {}", path.string());
		return path.string();
	}
}
