// Procedural Armor Destruction - the body under a broken gauntlet or boot (option, off by default)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::UnderBody
{
	// shows the actor's own hands (a_feet false) or feet (a_feet true), from its skin, under a_armor; once per piece.
	// Main thread. False when it could not be done (the caller then keeps the piece whole).
	bool Show(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_feet);
	void Hide(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	bool Shown(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	void Housekeeping();  // forgets what went with a 3D reload
	void Clear();
}
