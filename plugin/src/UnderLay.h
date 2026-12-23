// Procedural Armor Destruction - the "equipped body" way of bOwnBody (0.32.0, iOwnBodyWay=2; idea of Kagura Style Armor Break)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Under a worn body piece that is broken or worn down, a non-playable item of our plugin (ProceduralArmorDestruction.esp 0xFF1, slot
// 61) is put on: its addon is the game's naked body, so the game itself attaches it, with RaceMenu / OBody's shape and the physics of the
// skeleton (CBPC). 0.32.3: under any broken body piece, as KSAB does (0.32.0 to 0.32.2: only under the pieces that follow the body's breast
// bones), and for every race of people: the races whose skin is not the game's human body (UBE, beast races) get an addon of their own, made
// at load from their skin's body. While it is on, the skin the piece carries is hidden (two skins would flicker), the feet of shoes
// excepted. Never when KSAB is installed (it puts its own body under the clothes).
// 0.32.5: removed (invisible in the author's game, UBE and 3BA): only takes off the item still worn from a save of 0.32.0 to 0.32.4.
#pragma once

namespace PAD::UnderLay
{
	void Init();  // kDataLoaded: our forms, the races and textures of the body
	// main thread, about once a second: a_piece = the worn body piece that wants a body under it (null: none)
	void Update(RE::Actor* a_actor, RE::TESObjectARMO* a_piece);
	void EndOfTick();  // after the Updates of a tick: those not asked again take it off
	bool Covers(RE::Actor* a_actor, RE::TESObjectARMO* a_piece);  // the equipped body is on under a_piece: no copy is lent there
	void Clear();  // new game, before a load
}
