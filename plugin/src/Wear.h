// Procedural Armor Destruction - wear of each worn piece, from the blows it takes
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Wear
{
	struct Blow
	{
		RE::Actor*          victim = nullptr;
		RE::TESObjectARMO*  armor = nullptr;
		RE::NiPoint3        position;   // world
		RE::NiPoint3        direction;  // world
		bool                power = false;
		bool                blocked = false;
		const char*         source = "";
		bool                test = false;  // 0.10.0: the test key or the menu: skill, rating and level do not soften it
		RE::FormID          weapon = 0;  // the attacker's weapon, if known (for the game's own impact marks)
		std::uint32_t       zone = 0;    // the zone aimed at (the test key); 0: the nearest bone decides
		int                 weaponKind = 0;  // step 12: 0 unknown, 1 blunt (maces, hammers, fists), 2 blade (swords, axes, daggers, claws), 3 piercing (arrows, bolts)
	};

	// main thread only
	void OnBlow(const Blow& a_blow);
	// step 12: the player raised the guard now (animation events blockStart / blockStartOut, read in the game's
	// behaviour files); a blow blocked within fParryWindow seconds of it is a perfect parry: no wear
	void NoteBlockStart();
	bool IsPerfectParry(RE::Actor* a_victim);
	// step 15: the worn piece with a bone nearest a_at (hair and jewellery left out), or null - what CIF tells otherwise
	RE::TESObjectARMO* PieceAt(RE::Actor* a_actor, const RE::NiPoint3& a_at);
	void TestBlowOnPlayer();
	void TestBlowOnPiece(int a_kind);  // menu: a power blow on the player's chest (0), helmet (1), gauntlets (2), boots (3), shield block (4)
	void RepairPlayer();  // test key: everything the player wears made whole
	// 0.15.0: a spell's fire, frost, lightning, acid or stone (Element::Kind) reached a_victim. Main thread
	void OnElement(RE::Actor* a_victim, RE::Actor* a_caster, int a_element, float a_magnitude);
	void OnLocalReady(RE::FormID a_actor, RE::FormID a_armor);  // 0.10.0: called by Cut when a piece's damage has been worked out
	int CountOfItem(RE::Actor* a_actor, RE::TESBoundObject* a_item);
	std::pair<RE::TESBoundObject*, int> MaterialOfItem(RE::TESForm* a_item);  // 0.12.0: what tempering (else forging) it takes
	void Rebuild();  // the render snapshot, from the state and the loaded 3D
	void Clear();
	bool HasPlates(RE::TESObjectARMO* a_armor);  // metal or leather: a welded pauldron may be cut out of it (0.9.2)
	void FieldRepair();  // step 11: half the material, destroyed -> damaged, damaged -> 25; no part put back
	void SmithRepair();  // step 10: a blacksmith nearby mends everything the player carries, for gold
	std::string Describe();  // the player's and followers' pieces, for the diagnostic report    // new game / before a load

	// 0.3: the state of the player's and followers' pieces, kept in the SKSE co-save
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc);

	// damage multiplier for a blow landing at a_position (world) on a_victim: > 1 where a pauldron is broken off (0.3)
	// and where the piece covering that point is worn down (0.5). Any thread; reads only a table Rebuild fills.
	float ProtectionMult(RE::Actor* a_victim, const RE::NiPoint3& a_position);

	// 0.5: a blow blocked with a shield wears the shield down. Main thread.
	// a_at: where the blow landed (world), null when unknown (no mark then); a_weaponKind: as Blow::weaponKind
	void OnShieldBlock(RE::Actor* a_victim, bool a_power, const RE::NiPoint3& a_dir, const RE::NiPoint3* a_at = nullptr, int a_weaponKind = 0, bool a_test = false);
	void OnRigidFell(RE::FormID a_actor, RE::FormID a_armor, const RE::NiPoint3& a_at, int a_kind);  // 0.11.0: a piece of a shield came off

	// 0.3: the player sits at a smithing bench: mend what is damaged or broken, paying with the armour's own material.
	// a_forge: the forge (else the armour table). Main thread.
	void RepairAtBench(bool a_forge);

	// 0.4: a destroyed piece cannot be worn until repaired: put on again, it comes off at once. Main thread.
	void OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);

	// 0.4: what the menu shows: the player's worn pieces and the destroyed ones carried. Any thread (a copy).
	struct PieceView
	{
		std::string name;
		float       damage = 0.0f;
		float       zone[8]{};              // each part, Cut::Zone order (pauldrons, arm plates, tassets, leg plates)
		std::uint32_t broken = 0;           // taken off
		std::uint32_t solid = 0;            // at 100 but nothing that can come off
		bool        destroyed = false;
		bool        worn = false;
		bool        hasPauldrons = false;  // body armour
	};
	std::vector<PieceView> PlayerView();

	// 0.7: an item moved between containers (picking up a destroyed piece from the ground). Main thread.
	void OnContainerChanged(RE::FormID a_from, RE::FormID a_to, RE::FormID a_item, std::int32_t a_count);
}
