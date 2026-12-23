// Procedural Armor Destruction - the in-game menu (SKSE Menu Framework, optional: without it, the INI does the same)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Two pages: "Status" (the player's pieces, test and repair buttons) and "Settings" (every setting of the INI, live,
// with a button to write them back). The menu draws on the render thread: it only reads copies (Wear::PlayerView) and
// hands actions to the main thread (SKSE tasks).
#include <mutex>
#include "Copies.h"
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

		// 0.17.2 (plan 2, point 33): the body seen from the front, each part coloured by the wear of what covers it: green new,
		// yellow at 50, red at 100; dark grey with a red edge: come off; an outline only: nothing worn there
		void Silhouette(const std::vector<Wear::PieceView>& a_view)
		{
			struct Box
			{
				float       x0, y0, x1, y1;
				int         kind;  // PieceKind of the piece that covers it
				int         zone;  // its part (Cut::Zone index), -1: the piece itself
			};
			// the player's left is on the right of the picture (seen from the front)
			static constexpr Box kBoxes[]{
				{ 64, 2, 96, 34, 1, -1 },                                                // head: helmet
				{ 52, 38, 108, 112, 0, -1 },                                             // trunk: cuirass
				{ 108, 38, 126, 56, 0, 0 }, { 34, 38, 52, 56, 0, 1 },                    // pauldrons (left, right)
				{ 112, 58, 126, 92, 0, 2 }, { 34, 58, 48, 92, 0, 3 },                    // arm plates
				{ 114, 94, 128, 128, 2, 2 }, { 32, 94, 46, 128, 2, 3 },                  // gauntlets, by side
				{ 82, 114, 106, 162, 0, 4 }, { 54, 114, 78, 162, 0, 5 },                 // tassets, thighs
				{ 84, 166, 104, 214, 3, 6 }, { 56, 166, 76, 214, 3, 7 },                 // boots, by side
			};
			auto  pos = UI::GetCursorScreenPos();
			auto* dl = UI::GetWindowDrawList();
			auto  colour = [](float a_v) {
				const float t = std::clamp(a_v / 100.0f, 0.0f, 1.0f);
				const int   r = static_cast<int>(t < 0.5f ? 90 + 330 * t : 245), g = static_cast<int>(t < 0.5f ? 200 : 200 - 300 * (t - 0.5f));
				return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255), 70, 230);
			};
			for (auto& b : kBoxes) {
				const Wear::PieceView* p = nullptr;
				for (auto& v : a_view)
					if (v.worn && v.kind == b.kind)
						p = &v;
				const UI::ImVec2 lo{ pos.x + b.x0, pos.y + b.y0 }, hi{ pos.x + b.x1, pos.y + b.y1 };
				if (!p) {
					UI::ImDrawListManager::AddRect(dl, lo, hi, IM_COL32(150, 150, 150, 160), 3.0f, 0, 1.0f);
					continue;
				}
				const bool  gone = b.zone >= 0 && (p->broken & (1u << b.zone));
				const float v = p->destroyed || p->ruined ? 100.0f : b.zone >= 0 ? (std::max)(p->zone[b.zone], p->damage * 0.5f) : p->damage;
				UI::ImDrawListManager::AddRectFilled(dl, lo, hi, gone ? IM_COL32(45, 45, 48, 230) : colour(v), 3.0f, 0);
				if (gone || p->ruined)
					UI::ImDrawListManager::AddRect(dl, lo, hi, IM_COL32(240, 70, 60, 255), 3.0f, 0, 2.0f);
			}
			UI::Dummy(UI::ImVec2{ 160.0f, 220.0f });
		}

		void __stdcall RenderStatus()
		{
			const auto view = Wear::PlayerView();
			Silhouette(view);
			if (Copies::SimpleFound())  // 0.20.0
				UI::TextDisabled("%s: %s", Copies::RulerName(), Copies::SimpleRules() ? Text::GetOr("MenuSimpleOn", "it is on: your armour rating and weapon damage are left to it").c_str() :
																Text::GetOr("MenuSimpleOff", "it is off, or told to share: this mod lowers your armour rating and weapon damage").c_str());
			UI::SeparatorText(Text::Get("MenuYourArmour").c_str());
			if (view.empty())
				UI::TextDisabled("%s", Text::Get("MenuNothingWorn").c_str());
			for (std::size_t i = 0; i < view.size(); ++i) {
				const auto& v = view[i];
				UI::PushID(static_cast<int>(i));
				if (v.destroyed)
					UI::TextColored(UI::ImVec4{ 0.95f, 0.35f, 0.3f, 1.0f }, "%s - %s%s", v.name.c_str(), Text::Get("MenuDestroyed").c_str(),
						v.worn ? "" : Text::Get("MenuCarried").c_str());
				else if (v.ruined)
					UI::TextColored(UI::ImVec4{ 0.95f, 0.55f, 0.25f, 1.0f }, "%s - %s", v.name.c_str(), Text::GetOr("MenuRuined", "in ruins (a forge mends it)").c_str());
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
				if (v.rust >= 0.05f)  // 0.18.0
					UI::TextDisabled("%s", std::format("{} {:.0f} %", Text::GetOr("MenuRust", "Rust:"), v.rust * 100.0f).c_str());
				if (v.cost > 0)  // 0.17.2 (plan 2, point 28)
					UI::TextDisabled("%s", std::format("{} {} x {}", Text::GetOr("MenuForgeCost", "At a forge:"), v.cost, v.material).c_str());
				UI::Spacing();
				UI::PopID();
			}
			for (auto& b : Weapons::Bars())  // 0.17.1 (plan 2, point 21): a bar per weapon, as for the pieces
				Bar(b.wear, b.name.c_str(), b.snapped, Text::GetOr("MenuSnappedShort", "snapped (a forge mends it)").c_str());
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
			Help(Text::GetOr("MenuDiagnosticHelp", "Writes ProceduralArmorDestructionENB_diagnostic.txt next to the log, to join to a bug report").c_str());
			if (UI::Button(Text::GetOr("MenuFieldRepair", "Patch up in the field").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::FieldRepair(); });
			Help(Text::GetOr("MenuFieldRepairHelp", "Half the material: a destroyed piece becomes damaged (wearable), a damaged one 25. Parts that came off need a forge").c_str());
			UI::SameLine();
			if (UI::Button(Text::GetOr("MenuSmithRepair", "Have a blacksmith mend it").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::SmithRepair(); });
			Help(Text::GetOr("MenuSmithRepairHelp", "A blacksmith standing near you mends everything you carry, for gold").c_str());

			if (UI::Button(Text::GetOr("MenuTestWeapon", "Wear down my weapon").c_str()))
				SKSE::GetTaskInterface()->AddTask([]() { Wear::Rebuild(), Weapons::TestWear(); });
			Help(Text::GetOr("MenuTestWeaponHelp", "The melee weapons in both your hands: 12 more each time; they snap at 100. The free repair mends them").c_str());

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

		// one setting drawn as the menu draws them all
		void Entry(Settings& s, const Settings::Entry& e)
		{
			UI::PushID(e.key);
			const std::string id = std::string(e.section) + "_" + e.key;
			const std::string label = Text::GetOr("S_" + id, e.label);
			const std::string help = Text::GetOr("H_" + id, e.help);
			switch (e.type) {
			case Settings::Type::kBool:
				if (UI::Checkbox(label.c_str(), static_cast<bool*>(e.ptr)))  // 0.9.5: a box ticked is kept at once
					g_saveNote = s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestructionENB.ini") :
					                        Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)");
				break;
			case Settings::Type::kInt:
				if (const bool under = std::string_view(e.key) == "iBodyUnder"; under || std::string_view(e.key) == "iBodyBounce") {  // 0.32.7: a choice by name, kept at once
					auto&                          v = *static_cast<int*>(e.ptr);
					const std::vector<std::string> names = under ?
					                                           std::vector{ Text::GetOr("MenuBody1", "1 - where a part is gone"), Text::GetOr("MenuBody2", "2 - the whole body") } :
					                                           std::vector{ Text::GetOr("MenuBounce1", "1 - as the armour is"), Text::GetOr("MenuBounce2", "2 - free everywhere"), Text::GetOr("MenuBounce3", "3 - plate by plate") };
					const int                      count = static_cast<int>(names.size());
					if (UI::BeginCombo(label.c_str(), names[v >= 1 && v <= count ? v - 1 : 0].c_str())) {
						for (int i = 1; i <= count; ++i)
							if (UI::Selectable(names[i - 1].c_str(), v == i) && v != i) {
								v = i;
								g_saveNote = s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestructionENB.ini") :
								                        Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)");
							}
						UI::EndCombo();
					}
					break;
				}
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

		void Bottom(Settings& s)
		{
			UI::Separator();
			if (UI::Button(Text::GetOr("MenuSave", "Save to the INI").c_str()))
				g_saveNote = s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestructionENB.ini") :
				                        Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)");
			Help(Text::GetOr("MenuSaveHelp", "Boxes are saved as you tick them; sliders last until the game is closed unless saved here").c_str());
			UI::SameLine();
			if (UI::Button(Text::GetOr("MenuReload", "Reload the INI").c_str())) {
				const std::string before = s.language;
				s.Load();
				if (s.language != before)
					Text::Load(s.language);
				Exclusions::Load();
				g_saveNote = Text::GetOr("MenuReloaded", "INI read again");
			}
			if (!g_saveNote.empty())
				UI::TextDisabled("%s", g_saveNote.c_str());
		}

		// 0.27.1
		// one page per subject instead of one long page; the settings asked for most, on the first one
		struct Page
		{
			const char*                                   name;   // SKSE Menu Framework's, and the key of its French title
			std::vector<std::pair<const char*, const char*>> sections;  // INI section, its title
		};
		const std::vector<Page>& Pages()
		{
			static const std::vector<Page> pages{
				{ "Settings: armour", { { "Pieces", "Pieces (helmet, cuirass, gauntlets, boots)" }, { "Break", "Parts (pauldrons, tassets, arm and leg plates)" },
										{ "Protection", "Protection" }, { "Enchanted", "Enchanted armour" }, { "Legendary", "Legendary pieces" } } },
				{ "Settings: look of the damage", { { "Local", "Damage where the blow lands" }, { "Dents", "Dents" }, { "Tears", "Tears (cloth, leather)" },
													{ "Chips", "Chips (visor bands, horns, trims)" }, { "Feel", "Hanging parts, sounds, sparks" }, { "Marks", "Fine marks" }, { "ENB", "Marks: textures and video memory" } } },
				{ "Settings: weapons", { { "WeaponWear", "Weapons wear down and snap" }, { "Weapons", "Weapons" } } },
				{ "Settings: spells", { { "Magic", "Spells: fire, frost, lightning, acid, stone" } } },
				{ "Settings: repair and wear", { { "Repair", "Repair" }, { "Wear", "Blows" } } },
				{ "Settings: general", { { "General", "General" }, { "React", "Reactions of the people around" } } },
			};
			return pages;
		}

		// 0.29.4: the language of the mod's texts, the game's or one there is a file for. Asked for by a player: most Chinese
		// players keep the game in English and add translation patches.
		void LanguageChoice(Settings& s)
		{
			static std::vector<std::string> langs;
			static bool                     listed = false;
			if (!listed) {
				langs = Text::Languages();
				listed = true;
			}
			const std::string game = Text::GetOr("MenuLanguageGame", "The game's ({})");
			std::string       gameLabel;
			const std::string gameLang = Text::GameLanguage();
			try {
				gameLabel = std::vformat(game, std::make_format_args(gameLang));
			} catch (...) {
				gameLabel = game;
			}
			const std::string preview = s.language.empty() ? gameLabel : s.language;
			if (UI::BeginCombo(Text::GetOr("MenuLanguage", "Language of the texts").c_str(), preview.c_str())) {
				std::string pick;
				bool        picked = false;
				if (UI::Selectable(gameLabel.c_str(), s.language.empty())) {
					pick.clear();
					picked = true;
				}
				for (auto& l : langs)
					if (UI::Selectable(l.c_str(), s.language == l)) {
						pick = l;
						picked = true;
					}
				UI::EndCombo();
				if (picked && pick != s.language) {
					s.language = pick;
					Text::Load(s.language);
					g_saveNote = (s.Save() ? Text::GetOr("MenuSaved", "Saved to ProceduralArmorDestructionENB.ini") :
					                         Text::GetOr("MenuSaveFailed", "Could not write the INI (read-only?)")) +
					             " - " + Text::GetOr("MenuLanguageNext", "the menu's page names change at the next start");
				}
			}
			Help(Text::GetOr("MenuLanguageHelp", "Which ProceduralArmorDestructionENB_<LANGUAGE>.ini the texts come from. Choose one if your game stays in English with a translation patch. A text missing from the file stays in English").c_str());
			UI::Separator();
		}

		void RenderPage(std::size_t a_page)
		{
			auto&       s = Settings::Get();
			auto        table = s.Table();
			const auto& page = Pages()[a_page];
			if (a_page + 1 == Pages().size())  // "Settings: general"
				LanguageChoice(s);
			if (a_page == 0) {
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
				// the ones asked for most
				UI::SeparatorText(Text::GetOr("MenuMostUsed", "Most used").c_str());
				static constexpr std::pair<const char*, const char*> kMost[]{ { "Pieces", "iWho" }, { "Break", "fCutDistance" }, { "Break", "iMaxCutActors" },
					{ "Pieces", "bStateInName" }, { "Repair", "bByImprove" }, { "Pieces", "fEnemyMult" } };
				for (auto& [sec, key] : kMost)
					for (auto& e : table)
						if (std::string_view(e.section) == sec && std::string_view(e.key) == key)
							Entry(s, e);
				UI::Separator();
			}
			for (auto& [sec, title] : page.sections) {
				const std::string titleText = Text::GetOr(std::string("T_") + sec, title) + "##" + sec;
				if (!UI::CollapsingHeader(titleText.c_str(), page.sections.size() == 1 ? 32 /* DefaultOpen */ : 0))
					continue;
				for (auto& e : table)
					if (std::string_view(e.section) == sec)
						Entry(s, e);
			}
			Bottom(s);
		}
		template <std::size_t K>
		void __stdcall RenderPageK()
		{
			RenderPage(K);
		}
	}

	void Register()
	{
		if (!SKSEMenuFramework::IsInstalled()) {
			logger::info("menu: SKSE Menu Framework not installed - settings in the INI only");
			return;
		}
		SKSEMenuFramework::SetSection("Procedural Armor Destruction ENB");
		static std::string status = Text::GetOr("MenuPageStatus", "Status");  // 0.29.4: translated too (kept: the menu may keep the pointer)
		std::ranges::replace(status, '/', '-');
		SKSEMenuFramework::AddSectionItem(status.c_str(), RenderStatus);
		// 0.27.1: one page per subject (Pages)
		static constexpr void(__stdcall* kRender[])() = { RenderPageK<0>, RenderPageK<1>, RenderPageK<2>, RenderPageK<3>, RenderPageK<4>, RenderPageK<5> };
		static_assert(std::size(kRender) == 6);
		static std::vector<std::string> names;  // kept: the menu may keep the pointer
		static constexpr const char* kKeys[]{ "MenuPage0", "MenuPage1", "MenuPage2", "MenuPage3", "MenuPage4", "MenuPage5" };  // their French titles
		// 0.29.4 (seen in game with a test language): SKSE Menu Framework takes a "/" in a page's name for a sub-menu
		const auto page = [](std::string a_name) {
			std::ranges::replace(a_name, '/', '-');
			return a_name;
		};
		for (std::size_t k = 0; k < Pages().size() && k < std::size(kRender); ++k)
			names.push_back(page(Text::GetOr(kKeys[k], Pages()[k].name)));
		for (std::size_t k = 0; k < names.size(); ++k)
			SKSEMenuFramework::AddSectionItem(names[k].c_str(), kRender[k]);
		logger::info("menu: added to SKSE Menu Framework");
	}
}
