// Procedural Armor Destruction - the in-game menu (SKSE Menu Framework, optional: without it, the INI does the same)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two pages: "Status" (the player's pieces, test and repair buttons) and "Settings" (every setting of the INI, live,
// with a button to write them back). The menu draws on the render thread: it only reads copies (Wear::PlayerView) and
// hands actions to the main thread (SKSE tasks).
#include <mutex>
#include "Cut.h"
#include "Diagnostic.h"
#include "Exclusions.h"
#include "Menu.h"

#include "Settings.h"
#include "Text.h"
#include "Weapons.h"
#include "Wear.h"

#define _SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING
#include <filesystem>
#pragma warning(push, 0)
#include "SKSEMenuFramework/SKSEMenuFramework.h"
#pragma warning(pop)

namespace PAD::Menu
{
	namespace
	{
		namespace UI = ImGuiMCP;

		std::string g_saveNote;

		std::mutex               g_analysisLock;
		std::vector<std::string> g_analysis;  // step 14: filled by a task, shown by the menu

		void Help(const char* a_text)
		{
			if (a_text && a_text[0] && UI::IsItemHovered())
				UI::SetTooltip("%s", a_text);
		}

		void Bar(float a_value, const char* a_label, bool a_gone, const char* a_goneText)
		{
			if (a_gone) {
				UI::TextColored(UI::ImVec4{ 0.95f, 0.35f, 0.3f, 1.0f }, "%s: %s", a_label, a_goneText);
				return;
			}
			const std::string over = std::format("{}: {:.0f} / 100{}", a_label, a_value, a_value >= 50.0f ? Text::Get("MenuDamaged") : std::string());
			UI::ProgressBar(std::clamp(a_value / 100.0f, 0.0f, 1.0f), UI::ImVec2{ -1.0f, 0.0f }, over.c_str());
		}

		void __stdcall RenderStatus()
		{
			const auto view = Wear::PlayerView();
			UI::SeparatorText(Text::Get("MenuYourArmour").c_str());
			if (view.empty())
				UI::TextDisabled("%s", Text::Get("MenuNothingWorn").c_str());
			for (std::size_t i = 0; i < view.size(); ++i) {
				const auto& v = view[i];
				UI::PushID(static_cast<int>(i));
				if (v.destroyed)
					UI::TextColored(UI::ImVec4{ 0.95f, 0.35f, 0.3f, 1.0f }, "%s - %s%s", v.name.c_str(), Text::Get("MenuDestroyed").c_str(),
						v.worn ? "" : Text::Get("MenuCarried").c_str());
				else
					UI::Text("%s", v.name.c_str());
				if (!v.destroyed)
					Bar(v.damage, Text::Get("MenuPiece").c_str(), false, "");
				if (!v.destroyed) {
					for (int z = 0; z < 8; ++z) {
						const std::uint32_t bit = 1u << z;
						if (v.zone[z] <= 0.0f && !(v.broken & bit))
							continue;  // only the parts that took blows
						const std::string zn = Text::Zone(z);
						if (v.solid & bit)
							UI::TextDisabled("%s: %s", zn.c_str(), Text::Get("MenuSolid").c_str());
						else
							Bar(v.zone[z], zn.c_str(), (v.broken & bit) != 0, Text::Get("MenuBrokenOff").c_str());
					}
				}
				UI::Spacing();
				UI::PopID();
			}
			for (auto& l : Weapons::Lines())
				UI::TextUnformatted(l.c_str());
			UI::TextWrapped("%s", Text::Get("MenuRepairHint").c_str());

			UI::SeparatorText(Text::Get("MenuTests").c_str());
			if (UI::Button(Text::Get("MenuTestShoulder").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::TestBlowOnPlayer(); });
			Help(Text::GetOr("MenuTestShoulderHelp", "Same as the test key: one blow on a shoulder of your cuirass").c_str());
			UI::SameLine();
			if (UI::Button(Text::Get("MenuRepairFree").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::RepairPlayer(); });
			Help(Text::GetOr("MenuRepairFreeHelp", "Same as the repair key: no material taken").c_str());
			UI::SameLine();
			if (UI::Button(Text::GetOr("MenuDiagnostic", "Diagnostic report").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() {
					const auto p = Diagnostic::Write();
					RE::SendHUDMessage::ShowHUDMessage(p.empty() ? "Procedural Armor Destruction: diagnostic report could not be written" :
					                                               "Procedural Armor Destruction: diagnostic report written next to the log");
				});
			Help(Text::GetOr("MenuDiagnosticHelp", "Writes ProceduralArmorDestruction_diagnostic.txt next to the log, to join to a bug report").c_str());
			if (UI::Button(Text::GetOr("MenuFieldRepair", "Patch up in the field").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::FieldRepair(); });
			Help(Text::GetOr("MenuFieldRepairHelp", "Half the material: a destroyed piece becomes damaged (wearable), a damaged one 25. Parts that came off need a forge").c_str());
			UI::SameLine();
			if (UI::Button(Text::GetOr("MenuSmithRepair", "Have a blacksmith mend it").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::SmithRepair(); });
			Help(Text::GetOr("MenuSmithRepairHelp", "A blacksmith standing near you mends everything you carry, for gold").c_str());

			if (UI::Button(Text::GetOr("MenuTestWeapon", "Wear down my weapon").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::Rebuild(), Weapons::TestWear(); });
			Help(Text::GetOr("MenuTestWeaponHelp", "The melee weapon in your right hand: 12 more each time; it snaps at 100. The free repair mends it").c_str());

			// step 14: what can come off what you wear
			UI::SeparatorText(Text::GetOr("MenuBreakable", "What can break").c_str());
			if (UI::Button(Text::GetOr("MenuAnalyze", "Look at what I wear").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() {
					std::vector<std::string> lines;
					auto                     player = RE::PlayerCharacter::GetSingleton();
					std::uint32_t            seen = 0;
					for (std::uint32_t bit = 0; player && bit < 32; ++bit) {
						if (seen & (1u << bit))
							continue;
						auto armor = player->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
						if (!armor)
							continue;
						seen |= static_cast<std::uint32_t>(armor->GetSlotMask().underlying());
						lines.push_back(std::string(armor->GetName()));
						for (auto& l : Cut::Analyze(player, armor, Wear::HasPlates(armor)))
							lines.push_back("    " + l);
					}
					std::scoped_lock lk(g_analysisLock);
					g_analysis = std::move(lines);
				});
			{
				std::scoped_lock lk(g_analysisLock);
				for (auto& l : g_analysis)
					UI::TextUnformatted(l.c_str());
			}
			UI::TextDisabled("%s", Text::Get("MenuPowerBlows").c_str());
			static constexpr const char* kNames[]{ "MenuChest", "MenuHelmet", "MenuGauntlets", "MenuBoots", "MenuShield" };
			for (int k = 0; k < 5; ++k) {
				if (k)
					UI::SameLine();
				const std::string label = Text::Get(kNames[k]) + "##" + std::to_string(k);
				if (UI::Button(label.c_str()))
					SKSE::GetTaskInterface()->AddTask([k]() { Wear::TestBlowOnPiece(k); });
			}
		}

		void __stdcall RenderSettings()
		{
			auto&       s = Settings::Get();
			// step 23: profiles (then "Save to the INI" keeps them)
			UI::TextUnformatted(Text::GetOr("MenuProfiles", "Profile:").c_str());
			static constexpr std::pair<const char*, const char*> kProfiles[]{ { "MenuProfileLight", "Light" }, { "MenuProfileBalanced", "Balanced" },
				{ "MenuProfileBrutal", "Brutal" }, { "MenuProfileModest", "Modest PC" }, { "MenuProfileMore", "More damage" } };
			for (int p = 0; p < 5; ++p) {
				UI::SameLine();
				if (UI::Button((Text::GetOr(kProfiles[p].first, kProfiles[p].second) + "##profile" + std::to_string(p)).c_str())) {
					s.ApplyProfile(p);
					g_saveNote = Text::GetOr("MenuProfileApplied", "Profile applied (Save to the INI to keep it)");
				}
			}
			Help(Text::GetOr("MenuProfilesHelp", "Light: half the wear, no cuirass destroyed. Brutal: 1.6 x the wear, more damage on bare zones. Modest PC: fewer enemies cut, less work per second. More damage: 2.5 x the wear on every part, pieces come off in about 2 blows, bigger").c_str());
			UI::Separator();
			auto        table = s.Table();
			static constexpr std::pair<const char*, const char*> kTitles[]{
				{ "Pieces", "Pieces (helmet, cuirass, gauntlets, boots)" },
				{ "Break", "Parts (pauldrons, tassets, arm and leg plates)" },
				{ "Local", "Damage where the blow lands" },
				{ "Feel", "Hanging parts, sounds, sparks" },
				{ "WeaponWear", "Weapons wear down and snap" },
				{ "Dents", "Dents (no Community Shaders needed)" },
				{ "Tears", "Tears (cloth, leather)" },
				{ "Chips", "Chips (visor bands, horns, trims)" },
				{ "Protection", "Protection" },
				{ "Enchanted", "Enchanted armour" },
				{ "Magic", "Spells: fire, frost, lightning, acid, stone" },
				{ "Repair", "Repair" },
				{ "Wear", "Blows" },
				{ "Weapons", "Weapons" },
				{ "Legendary", "Legendary pieces" },
				{ "Marks", "Fine marks (Community Shaders only)" },
				{ "General", "General" },
			};
			for (auto& [sec, title] : kTitles) {
				const std::string titleText = Text::GetOr(std::string("T_") + sec, title) + "##" + sec;
				const bool        open = UI::CollapsingHeader(titleText.c_str(), sec == std::string_view("Pieces") ? 32 /* DefaultOpen */ : 0);
				if (!open)
					continue;
				for (auto& e : table) {
					if (std::string_view(e.section) != sec)
						continue;
					UI::PushID(e.key);
					const std::string id = std::string(e.section) + "_" + e.key;
					const std::string label = Text::GetOr("S_" + id, e.label);
					const std::string help = Text::GetOr("H_" + id, e.help);
					switch (e.type) {
					case Settings::Type::kBool:
						if (UI::Checkbox(label.c_str(), static_cast<bool*>(e.ptr)))  // 0.9.5: a box ticked is kept at once
							g_saveNote = s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestruction.ini") :
							                        Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)");
						break;
					case Settings::Type::kInt:
						UI::SliderInt(label.c_str(), static_cast<int*>(e.ptr), static_cast<int>(e.min), static_cast<int>(e.max));
						break;
					case Settings::Type::kKey:
						UI::InputInt(label.c_str(), static_cast<int*>(e.ptr));
						break;
					case Settings::Type::kFloat:
						UI::SliderFloat(label.c_str(), static_cast<float*>(e.ptr), e.min, e.max, "%.2f");
						break;
					}
					Help(help.c_str());
					UI::PopID();
				}
			}
			UI::Separator();
			if (UI::Button(Text::GetOr("MenuSave", "Save to the INI").c_str()))
				g_saveNote = s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestruction.ini") :
				                        Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)");
			Help(Text::GetOr("MenuSaveHelp", "Boxes are saved as you tick them; sliders last until the game is closed unless saved here").c_str());
			UI::SameLine();
			if (UI::Button(Text::GetOr("MenuReload", "Reload the INI").c_str())) {
				s.Load();
				Exclusions::Load();
				g_saveNote = Text::GetOr("MenuReloaded", "INI read again");
			}
			if (!g_saveNote.empty())
				UI::TextDisabled("%s", g_saveNote.c_str());
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			logger::info("menu: SKSE Menu Framework not installed - settings in the INI only");
			return;
		}
		SKSEMenuFramework::SetSection("Procedural Armor Destruction");
		SKSEMenuFramework::AddSectionItem("Status", RenderStatus);
		SKSEMenuFramework::AddSectionItem("Settings", RenderSettings);
		logger::info("menu: added to SKSE Menu Framework");
	}
}
