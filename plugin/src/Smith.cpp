// Procedural Armor Destruction - mending by hand at the armour table and the grindstone (0.27.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The improve menu (CraftingSubMenus::SmithingMenu) hands its buttons to the interface in Accept: a name and a function for each (the names are the
// interface's own: "ChooseItem" asks to improve the chosen item, seen in his log of the 0.27.0). Each one goes through a relay of ours. The relays
// of the names that improve first ask whether the chosen item is worn down: then it is mended (Wear / Weapons RepairAtBench, the mod's material)
// and the game's function is not called. Every name is written to the log the first times it is called, so that a log tells which one improves.
#include "Smith.h"

#include "Copies.h"
#include "Settings.h"
#include "Text.h"
#include "Weapons.h"
#include "Wear.h"

#include <utility>

namespace PAD::Smith
{
	namespace
	{
		using Fn = RE::FxDelegateHandler::CallbackFn;
		constexpr std::size_t kSlots = 32;
		struct Slot
		{
			std::string name;
			Fn*         game = nullptr;
			int         told = 0;
		};
		std::array<Slot, kSlots> g_slots;  // main thread (the interface calls its buttons there)

		// 0.27.1 (his log of the 0.27.0: the menu called SetSelectedItem and ShowItem3D on the line looked at, then ChooseItem on E or a click, which opens
		// "Do you want to improve this item?"; CraftSelectedItem never came): ChooseItem is where Improve begins. On a worn-down piece the mod mends it
		// there and the question is not asked
		bool Improves(std::string_view a_name) { return a_name == "ChooseItem" || a_name == "CraftSelectedItem" || a_name == "CraftButtonPress"; }

		// 0.27.2 (his test of the 0.27.1: Improve still improved; his log: ChooseItem came, on threads that are not the game's, and nothing was
		// mended). The interface calls its buttons on its own threads: the pieces to mend are worked out on the game's thread (Refresh) and only
		// read here; the mending itself is handed back to the game's thread
		std::mutex           g_lock;
		std::map<RE::FormID, std::set<std::uint64_t>> g_mendable;  // 0.30.1: and which copies

		// 0.27.3 (his log of the 0.27.2: every line chosen had no name): what CommonLib calls the line's TESForm is, in the improve menu, the
		// inventory's entry (InventoryEntryData: the object first, then its lists). Either is accepted, each checked against the game's own
		// table of forms before it is read further
		RE::TESForm* ItemAt(RE::CraftingSubMenus::SmithingMenu* a_menu, std::uint32_t a_at)
		{
			if (!a_menu || a_at >= a_menu->recipes.size())
				return nullptr;
			auto* raw = a_menu->recipes[a_at].item;
			if (!raw)
				return nullptr;
			if (RE::TESForm::LookupByID(raw->GetFormID()) == raw)
				return raw;
			auto* object = reinterpret_cast<RE::InventoryEntryData*>(raw)->object;
			if (object && RE::TESForm::LookupByID(object->GetFormID()) == object)
				return object;
			return nullptr;
		}

		// 0.30.1 (idea 27: with two of the same, the worn one was mended whatever the line chosen): the numbers of the copies a line holds
		std::vector<Copies::Id> CopiesAt(RE::CraftingSubMenus::SmithingMenu* a_menu, std::uint32_t a_at)
		{
			std::vector<Copies::Id> out;
			auto*                   item = ItemAt(a_menu, a_at);
			auto*                   raw = item ? a_menu->recipes[a_at].item : nullptr;
			if (!raw || static_cast<RE::TESForm*>(raw) == item)
				return out;  // the line is a kind of item, not an entry of the inventory: no copy to tell
			if (auto* lists = reinterpret_cast<RE::InventoryEntryData*>(raw)->extraLists)
				for (auto* l : *lists)
					if (const auto id = l ? Copies::Of(l) : 0)
						out.push_back(id);
			return out;
		}

		// 0.27.4: the improve menu open now (main thread), or nothing
		RE::CraftingSubMenus::SmithingMenu* Open()
		{
			auto ui = RE::UI::GetSingleton();
			auto crafting = ui ? ui->GetMenu<RE::CraftingMenu>() : nullptr;
			auto sub = crafting ? crafting->GetCraftingSubMenu() : nullptr;
			if (!sub || *reinterpret_cast<std::uintptr_t*>(sub) != RE::VTABLE_CraftingSubMenus__SmithingMenu[0].address())
				return nullptr;
			return static_cast<RE::CraftingSubMenus::SmithingMenu*>(sub);
		}

		// 0.27.4 (the name stayed "(damaged)" in the list after a mending): the game's own redrawing of the list, as after an improvement
		void Redraw()
		{
			if (auto* menu = Open()) {
				menu->UpdateSmithingList();
				logger::info("smith: the list of the improve menu redrawn");
			}
		}

		// true: the chosen item is worn down: it is mended instead (or its material is missing), and the game must not ask to improve it
		bool Mend(const RE::FxDelegateArgs& a_args, std::string_view a_name)
		{
			if (!Settings::Get().repairByImprove)
				return false;
			auto* menu = static_cast<RE::CraftingSubMenus::SmithingMenu*>(static_cast<RE::CraftingSubMenus::CraftingSubMenu*>(a_args.GetHandler()));
			if (!menu)
				return false;
			// the line asked: the button's own number when it gives one, else the line looked at
			std::uint32_t at = menu->currentIndex;
			if (a_args.GetArgCount() > 0 && a_args[0].IsNumber())
				if (const double n = a_args[0].GetNumber(); n >= 0 && n < static_cast<double>(menu->recipes.size()))
					at = static_cast<std::uint32_t>(n);
			if (at >= menu->recipes.size())
				return false;
			auto* item = ItemAt(menu, at);
			if (!item) {
				logger::info("smith: {} on line {}: not read (neither a form nor an inventory entry)", a_name, at);
				return false;
			}
			std::set<std::uint64_t> copies;
			{
				std::scoped_lock l(g_lock);
				if (auto it = g_mendable.find(item->GetFormID()); it != g_mendable.end())
					copies = it->second;
			}
			bool worn = !copies.empty();
			// 0.30.1: which copy. The line's own when it is worn down; when it is not and another line of the same item holds a worn-down
			// one, this one is whole: the game improves it. Where the lines do not tell, as before (the one worn first)
			Copies::Id copy = 0;
			if (worn) {
				auto wornAt = [&](std::uint32_t a_line) -> Copies::Id {
					for (const auto id : CopiesAt(menu, a_line))
						if (copies.contains(id))
							return id;
					return 0;
				};
				copy = wornAt(at);
				for (std::uint32_t i = 0; !copy && worn && i < menu->recipes.size(); ++i)
					if (i != at && ItemAt(menu, i) == item && wornAt(i))
						worn = false;
			}
			logger::info("smith: {} on line {} of {} (looked at {}): {} (copy {:X}) - {}", a_name, at, menu->recipes.size(), menu->currentIndex, item->GetName(), copy,
				worn ? "worn down, mended instead of improved" : "whole, improved as the game does");
			if (!worn)
				return false;
			const RE::FormID id = item->GetFormID();
			SKSE::GetTaskInterface()->AddTask([id, copy]() {
				auto* form = RE::TESForm::LookupByID(id);
				int   done = 0;
				if (auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr)
					done = Wear::RepairAtBench(false, armor, nullptr, copy);
				else if (auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr)
					done = Weapons::RepairAtBench(false, weapon, nullptr, copy);
				logger::info("smith: {} {}", form ? form->GetName() : "?", done > 0 ? "mended" : done < 0 ? "not mended: material missing" : "nothing to mend after all");
				if (done > 0)
					RE::SendHUDMessage::ShowHUDMessage(Text::GetOr("SmithMended", "Mended. Improve it again to improve it").c_str());
				Refresh();
				if (done > 0)
					Redraw();
			});
			return true;
		}

		template <std::size_t K>
		void Relay(const RE::FxDelegateArgs& a_args)
		{
			auto& s = g_slots[K];
			if (s.told < 3) {
				++s.told;
				logger::info("smith: the menu called '{}' ({} argument(s))", s.name, a_args.GetArgCount());
			}
			if (Improves(s.name) && Mend(a_args, s.name))
				return;
			if (s.game)
				s.game(a_args);
		}
		template <std::size_t... K>
		constexpr std::array<Fn*, kSlots> Relays(std::index_sequence<K...>)
		{
			return { &Relay<K>... };
		}
		constexpr auto kRelays = Relays(std::make_index_sequence<kSlots>{});

		struct Proxy : RE::FxDelegateHandler::CallbackProcessor
		{
			RE::FxDelegateHandler::CallbackProcessor* real = nullptr;

			void Process(const RE::GString& a_name, Fn* a_method) override
			{
				const std::string name = a_name.c_str() ? a_name.c_str() : "";
				std::size_t       k = 0;
				while (k < kSlots && !g_slots[k].name.empty() && g_slots[k].name != name)
					++k;
				if (k == kSlots || !a_method) {  // no room left: the game's own, untouched
					real->Process(a_name, a_method);
					return;
				}
				g_slots[k].name = name;
				g_slots[k].game = a_method;
				real->Process(a_name, kRelays[k]);
			}
		};

		struct AcceptHook
		{
			static void thunk(RE::CraftingSubMenus::SmithingMenu* a_this, RE::FxDelegateHandler::CallbackProcessor* a_cb)
			{
				if (!a_cb) {
					func(a_this, a_cb);
					return;
				}
				Proxy p;
				p.real = a_cb;
				func(a_this, &p);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void Refresh()
	{
		auto armour = Wear::Mendable();
		auto weapons = Weapons::Mendable();
		armour.merge(weapons);
		std::scoped_lock l(g_lock);
		g_mendable = std::move(armour);
	}

	// 0.27.4 (0.27.3 reread: what the improve menu does not show could never be mended any more: the followers' pieces, enchanted ones without
	// Arcane Blacksmith, modded ones with no improving recipe). When the menu opens, every worn-down piece not on its list is mended at once,
	// as before 0.27.0 (the mod's material, paid by the player); those on the list wait for Improve
	void OnBench(int a_try)
	{
		auto* menu = Open();
		if (!menu) {
			if (a_try < 10)  // the menu is not up yet: next frame
				SKSE::GetTaskInterface()->AddTask([a_try]() { OnBench(a_try + 1); });
			else
				Refresh();
			return;
		}
		if (menu->recipes.empty() && a_try < 10) {  // its list not filled yet
			SKSE::GetTaskInterface()->AddTask([a_try]() { OnBench(a_try + 1); });
			return;
		}
		std::set<RE::FormID> listed;
		for (std::uint32_t i = 0; i < menu->recipes.size(); ++i)
			if (auto* item = ItemAt(menu, i))
				listed.insert(item->GetFormID());
		const bool armour = menu->smithingType == RE::FormType::Armor;
		const bool weapon = menu->smithingType == RE::FormType::Weapon;
		const int  done = armour ? Wear::RepairAtBench(false, nullptr, &listed) : weapon ? Weapons::RepairAtBench(false, nullptr, &listed) : 0;
		logger::info("smith: the improve menu opened ({}, {} line(s), after {} frame(s)): {} piece(s) it does not show mended at once", armour ? "armour" : weapon ? "weapons" : "other", menu->recipes.size(), a_try, done);
		Refresh();
		if (done > 0)
			Redraw();
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_CraftingSubMenus__SmithingMenu[0] };
		AcceptHook::func = vtbl.write_vfunc(1, AcceptHook::thunk);
		logger::info("smith: the improve menu goes through the mod ({})", Settings::Get().repairByImprove ? "Improve mends a worn-down piece first" : "off");
	}
}
