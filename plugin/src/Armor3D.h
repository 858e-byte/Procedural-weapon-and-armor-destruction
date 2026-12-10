// Procedural Armor Destruction - the 3D parts an armour shows on an actor
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD
{
	// the piece of the actor's own body shown where a part came off (0.9.4): hung under the armour's 3D, never part of it
	inline constexpr const char* kOwnBodyName = "PAD own body";

	// every geometry of a_armor's third-person 3D on a_actor (none when the piece is not worn or not loaded);
	// a_firstPerson: the player's first-person 3D instead
	template <class F>
	void ForEachArmorGeometry(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, F&& a_func, bool a_firstPerson = false)
	{
		if (!a_actor || !a_armor)
			return;
		for (auto arma : a_armor->armorAddons) {
			if (!arma)
				continue;
			a_actor->VisitArmorAddon(a_armor, arma, [&](bool a_isFirstPerson, RE::NiAVObject& a_obj) {
				if (a_isFirstPerson != a_firstPerson)
					return;
				RE::BSVisit::TraverseScenegraphGeometries(&a_obj, [&](RE::BSGeometry* a_geom) {
					if (a_geom->name != kOwnBodyName && a_geom->name != "PAD rigid")
						a_func(a_geom);
					return RE::BSVisit::BSVisitControl::kContinue;
				});
			});
		}
	}

	// whether a_armor's 3D on a_actor carries HDT-SMP / FSMP physics (the "HDT Skinned Mesh Physics Object" mark on the
	// armour's root, as FSMP reads it)
	inline bool IsPhysicsArmor(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return false;
		static const RE::BSFixedString kMark{ "HDT Skinned Mesh Physics Object" };
		bool found = false;
		for (auto arma : a_armor->armorAddons) {
			if (!arma || found)
				continue;
			a_actor->VisitArmorAddon(a_armor, arma, [&](bool a_firstPerson, RE::NiAVObject& a_obj) {
				if (!a_firstPerson && a_obj.GetExtraData(kMark))
					found = true;
			});
		}
		return found;
	}

	// hair, long hair, amulet, ring, circlet, ears only: never worn down, cut, torn or chipped (step 16: a wig's strands
	// on the shoulders made "pauldrons", hair counted as cloth got torn, amulets got chipped)
	inline bool IsHairOrJewellery(const RE::TESObjectARMO* a_armor)
	{
		if (!a_armor)
			return false;
		using S = RE::BGSBipedObjectForm::BipedObjectSlot;
		constexpr auto kOnly = static_cast<std::uint32_t>(S::kHair) | static_cast<std::uint32_t>(S::kLongHair) | static_cast<std::uint32_t>(S::kAmulet) |
		                       static_cast<std::uint32_t>(S::kRing) | static_cast<std::uint32_t>(S::kCirclet) | static_cast<std::uint32_t>(S::kEars);
		const auto mask = static_cast<std::uint32_t>(a_armor->GetSlotMask().underlying());
		return mask != 0 && (mask & ~kOnly) == 0;
	}

	// 0.15.4 (seen in his game, 10/12): an object worn for the body, not an armour - GT Softbody's invisible
	// "HDTSMPObjectBase" (HDT SMP Object - Simple.esp: the body's soft physics), The New Gentleman's "TNG GenitalCover"...
	// It was worn down and "destroyed", which took the body's physics off. Never worn down, cut, listed or destroyed:
	// a non-playable object, one with no name, or one whose name or plugin says it is a body object.
	inline bool IsBodyObject(const RE::TESObjectARMO* a_armor)
	{
		if (!a_armor)
			return false;
		// non-playable or nameless, on none of the slots an armour piece uses (a Dremora's non-playable cuirass, on the
		// body slot, stays an armour)
		using S = RE::BGSBipedObjectForm::BipedObjectSlot;
		constexpr auto kArmourSlots = static_cast<std::uint32_t>(S::kHead) | static_cast<std::uint32_t>(S::kBody) | static_cast<std::uint32_t>(S::kHands) |
		                              static_cast<std::uint32_t>(S::kForearms) | static_cast<std::uint32_t>(S::kFeet) | static_cast<std::uint32_t>(S::kCalves) |
		                              static_cast<std::uint32_t>(S::kShield);
		const bool  onArmourSlot = (static_cast<std::uint32_t>(a_armor->GetSlotMask().underlying()) & kArmourSlots) != 0;
		const char* name = a_armor->GetName();
		if (!onArmourSlot && ((a_armor->formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable) || !name || !*name))
			return true;
		if (!name)
			return false;
		auto lower = [](std::string_view a_s) {
			std::string out(a_s);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		};
		const std::string n = lower(name);
		static constexpr std::string_view kNames[]{ "hdtsmp", "hdt smp", "smp object", "softbody", "genital", "schlong", "tng " };
		for (auto k : kNames)
			if (n.find(k) != std::string::npos || n.starts_with("tng"))
				return true;
		if (auto file = a_armor->GetFile(0)) {
			const std::string f = lower(file->GetFilename());
			static constexpr std::string_view kFiles[]{ "hdt smp object", "thenewgentleman", "tng_", "schlongs of skyrim", "softbody" };
			for (auto k : kFiles)
				if (f.find(k) != std::string::npos)
					return true;
		}
		return false;
	}

	// a_armor is a piece a_actor wears from its inventory: never a race's or an NPC's skin (a creature, a werewolf, a
	// vampire lord, someone naked), which is not in the inventory (step 20), never a body object (0.15.4)
	inline bool IsWornPiece(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor || IsBodyObject(a_armor))
			return false;
		const auto mask = static_cast<std::uint32_t>(a_armor->GetSlotMask().underlying());
		for (std::uint32_t bit = 0; bit < 32; ++bit)
			if (mask & (1u << bit))
				return a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit)) == a_armor;
		return false;
	}
}
