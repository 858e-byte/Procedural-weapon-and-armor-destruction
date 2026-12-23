// Procedural Armor Destruction - wear of each worn piece, from the blows it takes
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "KitCore.h"
#include "ReactCore.h"

namespace PAD::Wear
{
	struct Blow
	{
		RE::Actor*          victim = nullptr;
		RE::TESObjectARMO*  armor = nullptr;
		RE::NiPoint3        position;   // world
		RE::NiPoint3        direction;  // world
		RE::NiPoint3        swing;      // 0.18.0: the way the weapon moved (world, unit); zero: not known
		const char*         swingHow = "";  // how it was found, for the log
		float               force = 1.0f;  // 0.19.0: x its strength (a spell that strikes as a blow)
		float look = 1.0f;  // 0.20.1: x what is seen of it, not the wear (spells that strike as blows)
		bool                placed = false;  // 0.23.0: its place was found again (it was given far from the piece)
		bool                power = false;
		bool                blocked = false;
		const char*         source = "";
		bool                test = false;  // 0.10.0: the test key or the menu: skill, rating and level do not soften it
		RE::FormID          weapon = 0;  // the attacker's weapon, if known (for the game's own impact marks)
		std::uint32_t       zone = 0;    // the zone aimed at (the test key); 0: the nearest bone decides
		int                 weaponKind = 0;  // step 12: 0 unknown, 1 blunt (maces, hammers, fists), 2 blade (swords, axes, daggers, claws), 3 piercing (arrows, bolts)
		int                 edge = 0;        // 0.32.0 (idea 1): a blade's: 0 a sword's (or not known), 1 an axe's, 2 a dagger's
		RE::FormID          attacker = 0;    // 0.32.0 (idea 2): who struck, if known: a creature's blow is shaped by what it is
		bool                claws = false;   // 0.32.0: set by Wear from the attacker: three or four cuts side by side (bear, troll, werewolf...)
	};

	// 0.25.0: whether a_actor's armour and weapons wear down at all (iWho)
	bool Counts(RE::Actor* a_actor);
	// main thread only
	void OnBlow(const Blow& a_blow);
	// step 12: the player raised the guard now (animation events blockStart / blockStartOut, read in the game's
	// behaviour files); a blow blocked within fParryWindow seconds of it is a perfect parry: no wear
	void NoteBlockStart();
	bool IsPerfectParry(RE::Actor* a_victim);
	// step 15: the worn piece with a bone nearest a_at (hair and jewellery left out), or null - what CIF tells otherwise
	RE::TESObjectARMO* PieceAt(RE::Actor* a_actor, const RE::NiPoint3& a_at);
	// 0.17.0 (plan 2, points 1-2): a place on a_actor's body where the game did not say (a hit with no place, a spell), drawn
	// by the surface of each part (Spots.h), on the side turned to a_toward (unit, toward the attacker or caster), 3 units
	// out of the skin. a_noHead: never the head. False: the 3D or the bones are not there
	bool SpotOnBody(RE::Actor* a_actor, const RE::NiPoint3& a_toward, bool a_noHead, RE::NiPoint3& o_at, const char** o_part = nullptr, std::uint32_t* io_draw = nullptr);  // 0.33.0: io_draw: the caller's own chance (the same places each time)
	void TestBlowOnPlayer();
	void TestBlowOnPiece(int a_kind);  // menu: a power blow on the player's chest (0), helmet (1), gauntlets (2), boots (3), shield block (4)
	void List(std::vector<KitCore::Item>& o_items);  // 0.37.0: the player's pieces the kit can mend, worn or carried
	bool MakeWhole(RE::FormID a_armor, std::uint64_t a_copy);  // 0.37.0: that one is as new. False: they have it no more
	void RepairPlayer();  // test key: everything the player wears made whole
	// 0.15.0: a spell's fire, frost, lightning, acid or stone (Element::Kind) reached a_victim. Main thread
	void OnElement(RE::Actor* a_victim, RE::Actor* a_caster, int a_element, float a_magnitude);
	void OnLocalReady(RE::FormID a_actor, RE::FormID a_armor);  // 0.10.0: called by Cut when a piece's damage has been worked out
	int CountOfItem(RE::Actor* a_actor, RE::TESBoundObject* a_item);
	std::pair<RE::TESBoundObject*, int> MaterialOfItem(RE::TESForm* a_item);  // 0.12.0: what tempering (else forging) it takes
	void Rebuild();  // the render snapshot, from the state and the loaded 3D
	void RebuildDue();  // 0.27.8: Rebuild, unless one ran less than a quarter of a second ago (then it is asked again soon)
	void OnCopyRenamed(RE::FormID a_oldBase, std::uint16_t a_old, RE::FormID a_newBase, std::uint16_t a_new);  // 0.20.0: the game gave a copy another number. Main thread
	void Clear();
	bool Salvage();  // 0.18.0: the player picks up a broken piece lying in front of them. False: none there
	std::vector<std::pair<RE::TESObjectARMO*, float>> WornWear(RE::Actor* a_actor);  // 0.18.0: the pieces a_actor wears that have wear (0..100)
	bool HasPlates(RE::TESObjectARMO* a_armor);  // metal or leather: a welded pauldron may be cut out of it (0.9.2)
	void FieldRepair();  // step 11: half the material, destroyed -> damaged, damaged -> 25; no part put back
	// 0.30.1: a_smith, the one spoken to; nobody: the nearest
	void SmithRepair(RE::Actor* a_smith = nullptr);  // step 10: a blacksmith nearby mends everything the player carries, for gold
	bool IsSmith(RE::Actor* a_actor);  // 0.30.0
	int  SmithQuote();  // 0.30.0: the price SmithRepair would ask (0: nothing to mend)
	ReactCore::Scene PlayerScene();  // 0.31.0: what is seen of the player's armour (state, parts missing, matter, rust); intact: worn and without a mark
	int  LookOfActor(RE::Actor* a_actor);  // 0.30.0: 0 fine, 1 battered, 2 torn, 3 in ruins (the reactions of the people around)
	void OnBeastChange(RE::Actor* a_actor);  // 0.30.0: werewolf or vampire lord: the worn pieces torn to shreds
	std::string Describe();  // the player's and followers' pieces, for the diagnostic report    // new game / before a load

	// 0.3: the state of the player's and followers' pieces, kept in the SKSE co-save
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc);

	// damage multiplier for a blow landing at a_position (world) on a_victim: > 1 where a pauldron is broken off (0.3)
	// and where the piece covering that point is worn down (0.5). Any thread; reads only a table Rebuild fills.
	float ProtectionMult(RE::Actor* a_victim, const RE::NiPoint3& a_position, bool a_arrow = false);  // a_arrow: Archery Locational Damage counts too

	// 0.30.6: whether a_piece, worn by a_victim, is open at that place: a hole, a part or a half that fell. Any thread, as ProtectionMult
	bool OpenAt(RE::Actor* a_victim, RE::FormID a_piece, const RE::NiPoint3& a_at, float a_slack);

	// 0.5: a blow blocked with a shield wears the shield down. Main thread.
	// a_at: where the blow landed (world), null when unknown (no mark then); a_weaponKind: as Blow::weaponKind
	void OnShieldBlock(RE::Actor* a_victim, bool a_power, const RE::NiPoint3& a_dir, const RE::NiPoint3* a_at = nullptr, int a_weaponKind = 0, bool a_test = false);
	void OnRigidFell(RE::FormID a_actor, RE::FormID a_armor, const RE::NiPoint3& a_at, int a_kind);  // 0.11.0: a piece of a shield came off

	// 0.3: the player sits at a smithing bench: mend what is damaged or broken, paying with the armour's own material.
	// a_forge: the forge (else the armour table). Main thread.
	// a_only (0.27.0): only that piece of the player's, the first worn down. Returns how many were
	// mended, -1 when the material was missing
	// 0.27.4: a_skip, the player's pieces the improve menu shows (Improve mends those); the others, and the followers', are mended at once
	// 0.30.1 (idea 27): a_copy, with a_only: that very copy (its number), not the first worn down
	int RepairAtBench(bool a_forge, RE::TESObjectARMO* a_only = nullptr, const std::set<RE::FormID>* a_skip = nullptr, std::uint64_t a_copy = 0);
	// 0.27.2: the player's pieces RepairAtBench would mend (main thread), for the improve menu (Smith.cpp)
	std::map<RE::FormID, std::set<std::uint64_t>> Mendable();  // 0.30.1: by kind, the numbers of the worn-down copies (0: a copy without one)

	// 0.4: a destroyed piece cannot be worn until repaired: put on again, it comes off at once. Main thread.
	void OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	// 0.17.2 (plan 2, point 27): the player woke up: followers nearby patch up their worn pieces a little, with their own material
	void OnWake();

	// 0.4: what the menu shows: the player's worn pieces and the destroyed ones carried. Any thread (a copy).
	struct PieceView
	{
		std::string name;
		float       damage = 0.0f;
		float       zone[8]{};              // each part, Cut::Zone order (pauldrons, arm plates, tassets, leg plates)
		std::uint32_t broken = 0;           // taken off
		std::uint32_t solid = 0;            // at 100 but nothing that can come off
		float       rust = 0.0f;  // 0.18.0, 0..1
		bool        destroyed = false;
		bool        ruined = false;  // 0.17.0: worn, in ruins
		int         kind = 0;        // 0.17.2: PieceKind (body, head, hands, feet, other, shield), for the silhouette
		int         cost = 0;        // 0.17.2: units of material a forge will take to mend it (0: nothing to mend, or free)
		std::string material;        // ... of what
		bool        worn = false;
		bool        hasPauldrons = false;  // body armour
	};
	std::vector<PieceView> PlayerView();

	// 0.7: an item moved between containers (picking up a destroyed piece from the ground). Main thread.
	void OnContainerChanged(RE::FormID a_from, RE::FormID a_to, RE::FormID a_item, std::int32_t a_count);
}
