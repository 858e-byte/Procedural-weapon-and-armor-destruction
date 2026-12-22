// Procedural Armor Destruction - together with Armour Zones (0.30.6)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Armour Zones says what a weapon met: a worn piece, its edge, bare skin. It reads each piece of armour ONCE a session, per kind of armour and
// not per wearer. So, with pieces that we cut:
//   1. it must read them whole, or the holes of one wearer would count for everybody who wears the same (Learn);
//   2. it then knows nothing of our holes: a blow in one was judged "covered". The protection it counted is given back (the hit event);
//   3. its armour system does not look at the armour rating: the loss of a worn piece is counted on the blow (as with TrueArmor).
// And it knows better than us what was struck: its piece and its place are taken, and a blow on bare skin wears no armour.
#pragma once

namespace PAD::Zones
{
	void Connect();     // at kPostLoad
	void Announce();    // when the game's data are loaded: the log, the settings
	bool SystemOn();    // its armour system works (the game's armour rating protects nothing)
	// the hit about to be applied, before its armour system (a_before), then what we multiplied it by. Core Impact Framework's thread
	void NoteBefore(const RE::HitData& a_hit);
	void NoteOurs(const RE::HitData& a_hit, float a_mult);

	struct Struck
	{
		bool               bare = false;  // skin, between the pieces
		RE::FormID         piece = 0;
		RE::NiPoint3       at;
	};
	// what it said of the blow a_victim just took; nothing when it did not say, or cannot be trusted. Taken once
	std::optional<Struck> Take(RE::FormID a_victim);

	void Learn(RE::Actor* a_actor);  // main thread: a_actor wears a piece that we know: Armour Zones is to read it whole
	void Tick();                     // every frame, main thread
	void Clear();
}
