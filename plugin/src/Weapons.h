// Procedural Armor Destruction - weapons wear down with the blows they give, get nicked, then snap (0.12.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Weapons
{
	enum class Met : int  // what the weapon struck
	{
		kFlesh,    // bare skin, a beast
		kCloth,
		kLeather,
		kPlate,
		kShield,
		kWeapon,   // parried with a weapon
		kMachine   // Dwemer automatons
	};

	// a_weapon of a_attacker struck something. Main thread. Melee weapons only; never a unique, quest, bound or artifact weapon
	void OnStrike(RE::Actor* a_attacker, RE::TESObjectWEAP* a_weapon, Met a_met, bool a_power);
	// the weapon a_victim parried with takes its share too
	void OnParry(RE::Actor* a_victim, bool a_power);
	// what a worn or broken weapon still does (1 = all of it). Any thread
	float DamageMult(RE::FormID a_attacker, RE::FormID a_weapon);

	void Refresh();  // once a second (Wear::Rebuild): shows it on what is in hand
	void RepairAtBench(bool a_forge);  // the forge mends everything; the grindstone, what has not snapped
	void RepairFree();  // Shift + the test key
	void TestWear();    // menu: the weapon in the player's right hand, 12 more; it snaps at 100
	std::vector<std::string> Lines();  // the menu's status page. Any thread (a copy)
	void Clear();
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
}
