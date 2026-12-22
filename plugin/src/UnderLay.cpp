// Procedural Armor Destruction - the "equipped body" way of bOwnBody (0.32.0): see UnderLay.h
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Learned from Kagura Style Armor Break 1.4.1 by miyata0105 (GPL-3.0-or-later): the body as an equipped item the game attaches itself, its
// addon given the races of the human body at load, the outfit's own skin hidden while it is there and shown again after. Written anew here.
#include "UnderLay.h"

#include "Armor3D.h"
#include "Cut.h"
#include "Rule.h"
#include "Settings.h"

#include <set>
#include <unordered_set>

namespace PAD::UnderLay
{
	namespace
	{
		constexpr const char*   kPlugin = "ProceduralArmorDestruction.esp";
		constexpr RE::FormID    kAddonId = 0xFF0, kItemId = 0xFF1;
		constexpr std::uint32_t kSlot61 = 1u << 31;

		RE::TESObjectARMO* g_item = nullptr;
		RE::TESObjectARMA* g_addon = nullptr;
		bool               g_ksab = false;

		struct On
		{
			RE::FormID                                 piece = 0;
			std::vector<RE::NiPointer<RE::BSGeometry>> hidden;  // the piece's skin we hid
			bool                                       asked = false;  // this tick
			bool                                       ready = false;  // its 3D came: skin hidden, tint given
		};
		std::unordered_map<RE::FormID, On> g_on;  // actor -> while our body is put on

		bool Wears(RE::Actor* a_actor) { return g_item && a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(kSlot61)) == g_item; }

		void ShowSkin(On& a_on)
		{
			for (auto& g : a_on.hidden)
				if (g && g->GetAppCulled())
					g->SetAppCulled(false);
			a_on.hidden.clear();
		}

		void TakeOff(RE::Actor* a_actor, On& a_on, const char* a_why)
		{
			ShowSkin(a_on);
			if (a_actor && Wears(a_actor))
				if (auto* eq = RE::ActorEquipManager::GetSingleton()) {
					eq->UnequipObject(a_actor, g_item, nullptr, 1, nullptr, false, true, false, true);  // kept in the inventory (KSAB 1.2.2: removing it woke other mods)
					logger::info("under lay: {}: the body taken off ({})", a_actor->GetDisplayFullName(), a_why);
				}
		}
	}

	void Init()
	{
		auto* dh = RE::TESDataHandler::GetSingleton();
		g_ksab = GetModuleHandleA("KSAB.dll") != nullptr;
		g_item = dh ? dh->LookupForm<RE::TESObjectARMO>(kItemId, kPlugin) : nullptr;
		g_addon = dh ? dh->LookupForm<RE::TESObjectARMA>(kAddonId, kPlugin) : nullptr;
		if (!g_item || !g_addon) {
			logger::info("under lay: our body item is not there ({} older than 0.32.0, or not active): iOwnBodyWay=2 does nothing", kPlugin);
			g_item = nullptr;
			return;
		}
		// 0.32.5 (his tests: the equipped body stayed invisible on his UBE and 3BA characters): the way is removed. The item is only looked for,
		// so that one still worn from a save of 0.32.0 to 0.32.4 is taken off (Update)
		logger::info("under lay: the equipped body is no longer used (0.32.5); one still worn is taken off");
	}

	void Update(RE::Actor* a_actor, RE::TESObjectARMO*)
	{
		// 0.32.5: the way is removed: the item, if still worn (a save of 0.32.0 to 0.32.4), is taken off and the skin it hid shown again
		if (!g_item || !a_actor)
			return;
		if (auto found = g_on.find(a_actor->GetFormID()); found != g_on.end()) {
			TakeOff(a_actor, found->second, "removed in 0.32.5");
			g_on.erase(found);
		} else if (Wears(a_actor)) {
			On none;
			TakeOff(a_actor, none, "removed in 0.32.5");
		}
	}

	void EndOfTick()
	{
		for (auto it = g_on.begin(); it != g_on.end();) {
			if (it->second.asked) {
				it->second.asked = false;
				++it;
				continue;
			}
			TakeOff(RE::TESForm::LookupByID<RE::Actor>(it->first), it->second, "not asked any more");
			it = g_on.erase(it);
		}
	}

	bool Covers(RE::Actor* a_actor, RE::TESObjectARMO* a_piece)
	{
		if (!a_actor || !a_piece)
			return false;
		auto it = g_on.find(a_actor->GetFormID());
		return it != g_on.end() && it->second.piece == a_piece->GetFormID() && Wears(a_actor);
	}

	void Clear()
	{
		for (auto& [id, on] : g_on)
			ShowSkin(on);
		g_on.clear();
	}
}
