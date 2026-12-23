// Procedural Armor Destruction - the field repair kit (0.35.0): laid on the ground and activated (0.36.0), the player kneels before its small anvil and
// mends what they carry, with a hammer, an awl or a whetstone
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Kit
{
	bool IsOld(RE::FormID a_item);   // the kit of the 0.35.x, kept with the food
	bool IsItem(RE::FormID a_item);  // the kit in the bag
	bool IsGround(const RE::TESObjectREFR* a_ref);
	void Renew(int a_used);  // old kits become new ones: those carried, and a_used just "eaten". Main thread
	void Take();   // 0.36.2: clicked in the inventory (as Campfire's things): in hand, to be put where the player looks. Main thread
	void Look();   // 0.36.2: a kit may have been dropped: looked for in the next moments. Any thread
	void Tick();   // each frame out of the menus, main thread
	void Ask(RE::ObjectRefHandle a_ref);  // the kit on the ground was activated: mend, move, take back. Main thread
	void OnButton(const RE::ButtonEvent& a_button);  // while it is being moved. Any thread
	void OnHit();          // the player was struck: the work stops, nothing is paid. Any thread
	void OnGraphEvent(const char* a_tag);  // the player's animation events. Any thread
	void Clear();          // new game, before a load
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc);
	void AfterLoad();      // a game saved in the middle of a repair: the controls are given back, the kit put away
}
