// Procedural Armor Destruction - weapons wear down with the blows they give, get nicked, then snap (0.12.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Render.h"
#include "CopyBook.h"
#include "KitCore.h"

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
	// a_left (0.20.0): the one in the left hand struck
	void OnStrike(RE::Actor* a_attacker, RE::TESObjectWEAP* a_weapon, Met a_met, bool a_power, bool a_left = false);
	// 0.17.5 (plan 2, point 20): a_caster cast a_spell: a staff in hand whose enchantment it is wears a little. Main thread
	void OnCast(RE::Actor* a_caster, RE::FormID a_spell);
	// 0.17.1 (plan 2, point 16): the player let an arrow go (animation event arrowRelease): the bow or crossbow in hand wears
	void OnRelease(RE::Actor* a_shooter);
	// 0.16.3: an arrow of a_bow hit someone: the bow wears a little (its string goes at 100). 0.17.1: not the player's when
	// fBowPerShot > 0 (OnRelease counts their shots)
	void OnShot(RE::Actor* a_attacker, RE::TESObjectWEAP* a_bow);
	// 0.17.1: a snapped weapon cannot be taken up again until a forge mends it (bSnappedUnusable). Main thread
	void OnEquip(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon);
	// the weapon a_victim parried with takes its share too
	void OnParry(RE::Actor* a_victim, bool a_power);
	// 0.21.0: a spell a_victim stopped with its weapon (a_element: 4 fire, 5 frost, 6 lightning, 7 acid and poison, 8 decay). False: no
	// weapon in its hands. Main thread
	bool OnElement(RE::Actor* a_victim, int a_element, float a_force);
	void Paint(Render::Snapshot& io_snap);  // what those spells left, for the shader (Community Shaders)
	// what a worn or broken weapon still does (1 = all of it). Any thread
	float DamageMult(RE::FormID a_attacker, RE::FormID a_weapon, bool a_left = false);

	void Refresh();  // once a second (Wear::Rebuild): shows it on what is in hand
	void SyncNames();  // 0.27.5 (his test: no "(damaged)" on weapons): "(damaged)" from 10, "(broken)" when snapped, as on armour (bStateInName). Main thread
	// the forge mends everything; the grindstone, what has not snapped. a_only (0.27.0): only that weapon of the player's, snapped or not.
	// Returns how many were mended, -1 when the material was missing
	// 0.27.4: a_skip, the player's weapons the improve menu shows (Improve mends those); the others, and the followers', are mended at once
	// 0.30.1 (idea 27): a_copy, with a_only: that very copy (its number)
	int RepairAtBench(bool a_forge, RE::TESObjectWEAP* a_only = nullptr, const std::set<RE::FormID>* a_skip = nullptr, std::uint64_t a_copy = 0);
	std::map<RE::FormID, std::set<std::uint64_t>> Mendable();  // 0.27.2: the player's weapons RepairAtBench would mend (main thread)
	void List(std::vector<KitCore::Item>& o_items);  // 0.37.0: the player's weapons the kit can mend
	bool MakeWhole(RE::FormID a_weapon, std::uint64_t a_copy);  // 0.37.0: that one is as new. False: they have it no more
	void RepairFree();  // Shift + the test key
	void TestWear();    // menu: the weapon in the player's right hand, 12 more; it snaps at 100
	std::vector<std::string> Lines();  // the menu's status page. Any thread (a copy)
	struct Bar  // 0.17.1: one of the player's weapons, for the menu's bars
	{
		std::string name;
		float       wear = 0.0f;
		bool        snapped = false;
	};
	std::vector<Bar> Bars();  // any thread (a copy)
	void OnCopyRenamed(CopyBook::Id a_old, CopyBook::Id a_new);  // 0.20.0: the game gave a copy another number. Main thread
	void Clear();
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version);
}
