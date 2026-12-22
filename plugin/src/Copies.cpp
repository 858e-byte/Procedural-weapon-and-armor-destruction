// Procedural Armor Destruction - one copy of an item: its number in the game, its price, and Simple Degradation. See Copies.h.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The number is the game's own (ExtraUniqueID), taken from the owner's own counter (InventoryChanges::GetNextUniqueID); the game
// keeps it in the save, and says when it changes (TESUniqueIDChangeEvent).
//
// The price: InventoryEntryData::GetValue is what menus ask. Its answer is scaled for a worn copy; nothing is written on the item
// (Simple Degradation and the game's tempering use ExtraHealth: it is never touched). The function cannot be read outside the
// game (the executable is packed), so its first instructions are checked when the game runs (Prologue.h): if they are not
// plain ones, it is left alone and prices stay whole.
#include "Copies.h"

#include "Prologue.h"
#include "Settings.h"

#include <shared_mutex>

namespace PAD::Copies
{
	namespace
	{
		std::shared_mutex             g_lock;
		std::unordered_map<Id, Worth> g_worth[2];
		std::atomic<bool>             g_any{ false }, g_priceWorks{ false };
		RE::TESGlobal*                g_simple = nullptr;
		bool                          g_simpleFound = false;
		bool                          g_durability = false;  // 0.30.1: Equipment Durability System NG

		float LeftOf(const RE::InventoryEntryData* a_entry)
		{
			if (!a_entry->extraLists || !a_entry->object)
				return 1.0f;
			const RE::ExtraDataList* only = nullptr;
			for (auto* l : *a_entry->extraLists) {
				if (!l)
					continue;
				if (only)
					return 1.0f;  // several copies in one line: not the price of one
				only = l;
			}
			const Id id = Of(only);
			if (!id)
				return 1.0f;
			std::shared_lock l(g_lock);
			for (auto& part : g_worth)
				if (auto it = part.find(id); it != part.end() && it->second.form == a_entry->object->GetFormID())
					return it->second.left;
			return 1.0f;
		}

		struct ValueHook
		{
			static std::int32_t thunk(const RE::InventoryEntryData* a_this)
			{
				const std::int32_t whole = func(a_this);
				if (whole <= 0 || !a_this || !g_any.load(std::memory_order_relaxed))
					return whole;
				const float left = LeftOf(a_this);
				if (static int told = 0; left < 1.0f && told < 8 && ++told)
					logger::info("price: {}: {} instead of {}", a_this->object->GetName(), std::lround(static_cast<float>(whole) * left), whole);
				return left >= 1.0f ? whole : (std::max)(1, static_cast<std::int32_t>(std::lround(static_cast<float>(whole) * left)));
			}
			static inline std::int32_t (*func)(const RE::InventoryEntryData*) = nullptr;
		};
	}

	RE::ExtraDataList* Worn(RE::Actor* a_actor, const RE::TESForm* a_item, bool a_left)
	{
		auto inv = a_actor && a_item ? a_actor->GetInventoryChanges() : nullptr;
		if (!inv || !inv->entryList)
			return nullptr;
		const auto want = a_left ? RE::ExtraDataType::kWornLeft : RE::ExtraDataType::kWorn;
		for (auto* entry : *inv->entryList)
			if (entry && entry->object == a_item && entry->extraLists)
				for (auto* list : *entry->extraLists)
					if (list && list->HasType(want))
						return list;
		return nullptr;
	}

	Id Of(const RE::ExtraDataList* a_list)
	{
		auto* x = a_list ? a_list->GetByType<RE::ExtraUniqueID>() : nullptr;
		return x ? CopyBook::Make(x->baseID, x->uniqueID) : 0;
	}

	Id Ensure(RE::Actor* a_owner, RE::ExtraDataList* a_list)
	{
		if (!a_owner || !a_list || !Settings::Get().perCopy)
			return 0;
		if (const Id id = Of(a_list))
			return id;
		auto inv = a_owner->GetInventoryChanges();
		if (!inv || a_list->HasType(RE::ExtraDataType::kUniqueID))
			return 0;
		const auto number = inv->GetNextUniqueID();
		if (!number)
			return 0;
		a_list->Add(new RE::ExtraUniqueID(a_owner->GetFormID(), number));
		inv->changed = true;
		return Of(a_list);
	}

	bool Forget(Id a_id)
	{
		if (Settings::Get().lootKeepsWear)
			return false;
		auto who = RE::TESForm::LookupByID<RE::Actor>(CopyBook::Base(a_id));
		return who && who->IsDead() && !who->IsPlayerRef() && !who->IsPlayerTeammate();
	}

	bool Has(RE::Actor* a_owner, const RE::TESForm* a_item, Id a_id)
	{
		auto inv = a_owner && a_item && a_id ? a_owner->GetInventoryChanges() : nullptr;
		if (!inv || !inv->entryList)
			return false;
		for (auto* entry : *inv->entryList)
			if (entry && entry->object == a_item && entry->extraLists)
				for (auto* list : *entry->extraLists)
					if (list && Of(list) == a_id)
						return true;
		return false;
	}

	void Publish(int a_part, std::unordered_map<Id, Worth> a_worth)
	{
		std::unique_lock l(g_lock);
		g_worth[a_part ? 1 : 0] = std::move(a_worth);
		g_any = !g_worth[0].empty() || !g_worth[1].empty();
	}

	void InstallPrice()
	{
		const REL::Relocation<std::uintptr_t> at{ RELOCATION_ID(15757, 15995) };
		const auto*                           code = reinterpret_cast<const std::uint8_t*>(at.address());
		auto&                                 trampoline = SKSE::GetTrampoline();
		std::string                           bytes;
		for (int i = 0; i < 16; ++i)
			bytes += std::format("{:02X} ", code[i]);
		if (trampoline.empty() || trampoline.free_size() < 96) {
			logger::warn("price: no room for a hook - prices stay whole");
			return;
		}
		if (code[0] == 0xE9) {
			// another mod is there already: after it
			std::int32_t far_ = 0;
			std::memcpy(&far_, code + 1, 4);
			ValueHook::func = reinterpret_cast<decltype(ValueHook::func)>(at.address() + 5 + far_);
			trampoline.write_branch<5>(at.address(), ValueHook::thunk, true);  // whole instructions only were moved: checked above
		} else {
			const std::size_t n = Prologue::Movable(code, 5);
			if (!n || n > 24) {
				logger::warn("price: the start of GetValue is not as expected ({}) - prices stay whole", bytes);
				return;
			}
			// its first instructions, then a jump to the rest
			auto* room = static_cast<std::uint8_t*>(trampoline.allocate(n + 14));
			std::memcpy(room, code, n);
			room[n] = 0xFF, room[n + 1] = 0x25;
			std::memset(room + n + 2, 0, 4);
			const std::uint64_t rest = at.address() + n;
			std::memcpy(room + n + 6, &rest, 8);
			ValueHook::func = reinterpret_cast<decltype(ValueHook::func)>(room);
			trampoline.write_branch<5>(at.address(), ValueHook::thunk, true);  // whole instructions only were moved: checked above
		}
		g_priceWorks = true;
		logger::info("price: worn copies are worth less ({})", bytes);
	}

	bool PriceWorks() { return g_priceWorks; }

	void FindSimple()
	{
		auto dh = RE::TESDataHandler::GetSingleton();
		g_simpleFound = dh && dh->LookupModByName("Simple Degradation.esp") != nullptr;
		g_simple = g_simpleFound ? dh->LookupForm<RE::TESGlobal>(0x804, "Simple Degradation.esp") : nullptr;  // eeeEnableDegradation
		logger::info("compat: Simple Degradation {}", !g_simpleFound ? "not found" : Settings::Get().leaveToSimple && (!g_simple || g_simple->value != 0.0f) ? "found and on: the player's armour rating and weapon damage are left to it" : "found");
		// 0.30.1 (a player's request): it wears the tempering of the gear down too; its switch is in its own menu and cannot be read from here
		g_durability = ::GetModuleHandleW(L"EquipmentDurabilitySystem-NG.dll") != nullptr;
		logger::info("compat: Equipment Durability System NG {}", !g_durability ? "not found" :
			Settings::Get().leaveToSimple ? "found: the player's armour rating and weapon damage are left to it ([Protection] bLeaveToSimple=0: both)" : "found, both lower them");
	}

	bool SimpleFound() { return g_simpleFound || g_durability; }
	bool SimpleRules() { return Settings::Get().leaveToSimple && (g_durability || (g_simpleFound && (!g_simple || g_simple->value != 0.0f))); }
	const char* RulerName() { return g_durability ? "Equipment Durability System NG" : "Simple Degradation"; }
}
