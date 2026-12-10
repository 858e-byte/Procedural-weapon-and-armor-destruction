// Procedural Armor Destruction - the plate that comes off and falls to the ground
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Cut.h"

namespace PAD::Piece
{
	// main thread. a_centre: where the plate was (world), a_push: the blow's direction (world)
	void Drop(RE::Actor* a_actor, const std::vector<Cut::FallenPart>& a_parts, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_push, int a_kind = -1);  // a_kind: its material, heard when it lands (0.14.0)
	// a rigid piece (a shield): a plain clone of its 3D. Main thread, before the piece is unequipped
	void DropRigid(RE::Actor* a_actor, RE::NiAVObject* a_source, const RE::NiPoint3& a_push, const RE::NiPoint3* a_centre = nullptr, int a_kind = -1);
	void Tick(float a_delta);  // every frame, main thread
	void Clear();
}
