// Procedural Armor Destruction, VR edition - what is known, and not known, of Skyrim VR 1.4.15
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Rule of this edition: a place of the game whose VR value is not proven is not touched, and the log says so. The proofs are in
// PASSATION.md. Everything here asks the runtime (Is()), so the same sources still give the SE and AE behaviour there.
#pragma once

namespace PAD::Vr
{
	inline bool Is() { return REL::Module::IsVR(); }

	// the number of a virtual function: SE/AE, VR (CommonLibSSE-NG gives both: its RelocateVirtual calls)
	inline std::size_t Slot(std::size_t a_flat, std::size_t a_vr) { return Is() ? a_vr : a_flat; }

	// memory that may not be what we think: false instead of a crash
	bool Read(const void* a_from, void* a_to, std::size_t a_size);

	// the last blow the game kept for a victim
	struct Hit
	{
		RE::NiPoint3 position, direction;
		float        damage = 0.0f;
	};
	// In VR it is believed only if it names this very victim and this very attacker, near the body: where the game keeps it is not proven
	// there. Main thread
	std::optional<Hit> LastHit(RE::Actor* a_victim, RE::FormID a_attacker);

	// a blow handed over by Core Impact Framework: may its damage be changed? (always outside VR)
	bool MayWrite(const RE::HitData& a_hit, const RE::Actor* a_victim);

	// the vertices and triangles of a drawn shape are where we read them (always true outside VR)
	bool ListsFit(const RE::BSGraphics::TriShape* a_shape, std::uint32_t a_vertices);

	// the player's own armour is only cut on request in VR ([VR] bPlayerMesh)
	// 0.3.0: whether what RaceMenu keeps of a shape is made to fit ours at any moment (PAD 0.36.4). RaceMenu VR was not read: off there
	bool FitsKept();
	bool LeaveMesh(const RE::Actor* a_actor);

	// where the player's hand is, in the world: the controller's node (PlayerCharacter::LeftWandNode, RightWandNode: CommonLibSSE-NG; PLANCK reads
	// the same list of nodes). False: not in VR, or not where we think. o_name: the node's name, for the log
	bool HandAt(bool a_left, RE::NiPoint3& o_at, std::string* o_name = nullptr);
	bool HeadAt(RE::NiPoint3& o_at, float& o_heading);  // the headset: for the log only

	// a question box made by the game reads as CommonLibSSE-NG describes it (its table of functions is the right one)
	bool BoxFits(const RE::MessageBoxData* a_box);

	void NoteHitEvent(std::uint32_t a_flags);  // counts the blows, and those of PLANCK

	// the VR Address Library of this player has every id the mod can ask for (one that is missing would stop the game in the middle of
	// play). Read at the start; false: the mod does not load, and the log names them. Always true outside VR
	bool LibraryFits();

	void        LogStart();  // the table of the places touched, at the start
	std::string Describe();  // the counts, for the log and the diagnostic
}
