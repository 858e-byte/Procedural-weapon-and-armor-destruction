// Procedural Armor Destruction - one copy of an item: its number in the game, its price, and Simple Degradation (0.20.0)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CopyBook.h"

namespace PAD::Copies
{
	using Id = CopyBook::Id;

	// the extra data of the copy a_actor wears or holds (a_left: in the left hand; armour: false), or null. Main thread
	RE::ExtraDataList* Worn(RE::Actor* a_actor, const RE::TESForm* a_item, bool a_left = false);
	Id                 Of(const RE::ExtraDataList* a_list);  // its number, 0: none
	// its number, given by the game's own counter if it has none yet. 0: it could not be. Main thread
	Id   Ensure(RE::Actor* a_owner, RE::ExtraDataList* a_list);
	bool Forget(Id a_id);  // [Pieces] bLootKeepsWear off: the copy is (or was) on a dead enemy, it is taken whole
	bool Has(RE::Actor* a_owner, const RE::TESForm* a_item, Id a_id);  // a_owner carries that very copy

	// what each worn copy is worth: a_part 0 armour, 1 weapons; the share of its price left
	struct Worth
	{
		RE::FormID form = 0;
		float      left = 1.0f;
	};
	void Publish(int a_part, std::unordered_map<Id, Worth> a_worth);
	void InstallPrice();  // once, at kDataLoaded
	bool PriceWorks();

	// Simple Degradation (0.30.1: or Equipment Durability System NG) is there and switched on, and [Protection] bLeaveToSimple: the numbers of the player's gear are its own
	void FindSimple();  // once, at kDataLoaded
	bool SimpleFound();
	const char* RulerName();  // 0.30.1: which of the two mods that wear gear down was found
	bool SimpleRules();
}
