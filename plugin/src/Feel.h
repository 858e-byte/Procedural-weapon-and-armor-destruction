// Procedural Armor Destruction - sounds and flying bits by material (0.14.0), with the base game's own sounds and effects
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Feel
{
	enum class Event
	{
		kBreak,  // a piece comes off, a part falls, a strap gives
		kLand,   // it hits the ground
		kStruck,  // a blow met another material than the piece's own (a metal buckle on a robe)
		kCreak    // 0.32.0 (idea 12): it is about to break: its breaking sound, low
	};

	// a_kind: Material::Kind. Main thread. False: no sound of its own here (the caller plays another)
	bool Play(Event a_event, int a_kind, const RE::NiPoint3& a_at);
	// sparks, splinters, dust where a piece breaks
	void Bits(RE::Actor* a_actor, int a_kind, const RE::NiPoint3& a_at);
}
