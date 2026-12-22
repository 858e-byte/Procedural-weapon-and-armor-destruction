// Procedural Armor Destruction - the people around react to the state of the player's armour (0.30.0)
// Guards, blacksmiths, merchants, followers and others say a line when they see it battered, torn or in ruins: shown as a
// message with their name, and spoken with the voice pack (ProceduralArmorDestruction.bsa). 0.31.0: 1 675 lines in 71 situations since the 0.34.0
// (ReactCore.h), read in a file; enemies and followers speak in combat too. A blacksmith the player looks at offers to mend everything (SkyPrompt shows the key when installed).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::React
{
	void Init();               // at kDataLoaded (SkyPrompt asked for its client number)
	RE::BSTEventSink<RE::TESTopicInfoEvent>* TopicSink();  // 0.30.1: the blacksmith answers the player's line: mend
	void Tick();               // from the player's update: about once a second it looks around
	bool OnKey(std::uint32_t a_key);  // the blacksmith key pressed: true if it was used (only without SkyPrompt)

	// 0.31.0: what happened, told by Wear and Weapons (main thread); used at the next Tick
	enum class Broke
	{
		kPart,  // a part came off, a helmet split
		kRuin,  // the piece stays on, in ruins
		kGone   // the piece is destroyed and no longer worn
	};
	void OnBroke(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, int a_kind, Broke a_how, int a_zone = -1);  // a_kind: PieceKind; a_zone: the index of the Cut::Zone that came off
	void OnSnapped(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon);
	void OnElement(RE::Actor* a_victim, int a_element, bool a_dragon);  // Element::Kind
	void OnShifted();              // the player's armour was torn by a change into a beast
	void OnMended(bool a_powder);  // something of the player's was mended
	void Clear();                  // new game, before a load
}
