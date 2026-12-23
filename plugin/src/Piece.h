// Procedural Armor Destruction - the plate that comes off and falls to the ground
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Cut.h"

namespace PAD::Piece
{
	// 0.35.0: the game's ray casts, for the repair kit: the height of the ground under a place (a_feet if not found); a wall between two places
	float GroundUnder(RE::Actor* a_actor, const RE::NiPoint3& a_at, float a_feet, const RE::TESObjectREFR* a_not);  // through every body and a_not; far below when there is none
	bool  Wall(RE::Actor* a_actor, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to);
	// main thread. a_centre: where the plate was (world), a_push: the blow's direction (world)
	void Drop(RE::Actor* a_actor, const std::vector<Cut::FallenPart>& a_parts, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_push, int a_kind = -1, RE::FormID a_of = 0);  // a_kind: its material, heard when it lands (0.14.0); a_of: the piece or weapon it comes from (0.18.0, to pick it up)
	// a rigid piece (a shield): a plain clone of its 3D. Main thread, before the piece is unequipped
	void DropRigid(RE::Actor* a_actor, RE::NiAVObject* a_source, const RE::NiPoint3& a_push, const RE::NiPoint3* a_centre = nullptr, int a_kind = -1, RE::FormID a_of = 0);
	void Tick(float a_delta);  // every frame, main thread
	// 0.18.0: the piece lying on the ground nearest to a_at, at most a_far away and in front (a_look): taken away. False: none
	bool PickUp(const RE::NiPoint3& a_at, const RE::NiPoint3& a_look, float a_far, RE::FormID& o_of, int& o_kind);
	void Clear();
}
