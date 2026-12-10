// Procedural Armor Destruction - local damage on models without bones: shields (0.11.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Cut.h"
#include "WeaponCore.h"

namespace PAD::Rigid
{
	inline constexpr const char* kName = "PAD rigid";      // a damaged copy shown in place of the original
	inline constexpr const char* kFrame = "PAD the piece";  // Dent::bone of a blow kept in the frame of the piece's own 3D

	// the 3D of a piece worn without bones (a shield in hand or on the back), or null
	RE::NiAVObject* RootOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_firstPerson);
	// a blow on it, kept in its own frame. a_at: where the blow landed (world; the shield may be beside it: the nearest place of it)
	bool ToFrame(RE::NiAVObject* a_root, const RE::NiPoint3& a_at, const RE::NiPoint3& a_dir, Cut::Dent& o_blow);

	// shows a_look's blows on a_armor (third person, and first person for the player); no blows: whole again. Worked out on
	// Local's thread; what comes off with the last blow falls. Main thread.
	void Show(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Cut::Look& a_look);
	// 0.12.0: a weapon in hand or sheathed, as worn as a_ask says (little wear, not broken: the original). a_snapped: it has just
	// broken, its far end falls. False: its 3D is not there, or still being worked out (ask again)
	bool ShowWeapon(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, Weapon::Ask a_ask, bool a_snapped);
	// called once when a piece has come off the third-person 3D (a sound, a message)
	void OnFell(std::function<void(RE::FormID a_actor, RE::FormID a_armor, const RE::NiPoint3& a_at, int a_kind)> a_call);
	void Housekeeping();
	void Clear();
}
