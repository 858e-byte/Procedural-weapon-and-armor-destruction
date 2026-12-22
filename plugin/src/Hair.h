// Procedural Armor Destruction - the hair under a split helmet (plan 2, points 47-48; [Pieces] bHelmetHair)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The game hides the hair under a helmet. Once a helmet has split (0.17.0) and one half has fallen, the head shows bare there.
// Two ways, chosen by what the game did with the hair (the log line "hair:" of 0.17.0 tells which):
//   A. it is still loaded under the face node, only hidden: shown again;
//   B. it is not loaded: the actor's hair head part model is loaded, bound to the actor's bones by name (as UnderBody does
//      for hands and feet), tinted with the actor's hair colour.
// 0.22.0: the whole hair shows on both sides, tucked under what is left of the helmet (HairFit.h: the rule, worked out on a thread of its own).
// Hair with physics keeps them where it is in the open; what the metal covers follows the head. A copy (way B) has no physics.
#pragma once

namespace PAD::Hair
{
	void Install();  // once, when the game's data are loaded
	// a_side: the half of a_helmet that is gone (-1 left, +1 right; 0: none, the helmet is whole: hide what we showed).
	// Main thread. Called again every second (Wear::Rebuild): it only acts when something changed
	void Sync(RE::Actor* a_actor, int a_side, RE::TESObjectARMO* a_helmet);
	void Tick();  // 0.20.1: every frame, main thread: what the game hides again is shown again
	// 0.30.5 (a player's picture: bald where the helmet had split): Dynamic Helmet Hair fits the hair under an open helmet when it is put on,
	// and again only when its 3D is another one: a helmet cut or holed by us keeps its 3D. It is told to look again.
	// a_open: what is open in the helmet now (0: whole); a_shown: the cut is on screen. Main thread, every second (Wear::Rebuild)
	struct Open
	{
		RE::Actor*    actor = nullptr;
		std::uint64_t open = 0;
		bool          shown = false;
	};
	bool OtherHandles(RE::Actor* a_actor);  // Dynamic Helmet Hair takes care of this actor's hair under open helmets
	// 0.32.6: an older Dynamic Helmet Hair, to be told. The one that exports DHH_IsHandlingActor sees our cuts and dents by itself
	bool OtherToTell();
	void TellOther(const std::vector<Open>& a_worn);
	void Housekeeping();
	void Clear();  // a save is loaded
}
