// Procedural Armor Destruction - the 3D parts an armour shows on an actor
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Rule.h"

#include <unordered_set>

namespace PAD
{
	// 0.31.1: whether a mark kept on a_name belongs to this bone (FSMP gives its own bones another number each time a piece is put on)
	inline bool OnBone(const RE::NiAVObject* a_bone, const RE::BSFixedString& a_name)
	{
		return a_bone->name == a_name || (a_bone->name.c_str() && a_name.c_str() && Rule::SameBone(a_bone->name.c_str(), a_name.c_str()));
	}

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

	// 0.23.0 (his captures of the 0.22.0: a lent forearm or hand hanging beside the real one): the actor's own bones by name. The game's search by name goes
	// through all its 3D, and worn models bring still copies of the bones they use: it could give one of those. Worn models and ours are left out
	class Bones
	{
	public:
		Bones(RE::Actor* a_actor, RE::NiAVObject* a_root, bool a_first = false)
		{
			if (!a_actor || !a_root)
				return;
			if (const auto& biped = a_actor->GetBiped(a_first))
				for (auto& o : biped->objects)
					if (o.partClone)
						_worn.insert(o.partClone.get());
			Walk(a_root, 0);
		}
		RE::NiAVObject* operator[](const RE::BSFixedString& a_name) const
		{
			auto it = _by.find(a_name.c_str());
			return it == _by.end() ? nullptr : it->second;
		}

	private:
		std::unordered_set<const RE::NiAVObject*>              _worn;
		std::unordered_map<std::string_view, RE::NiAVObject*> _by;

		void Walk(RE::NiAVObject* a_o, int a_depth)
		{
			const std::string_view name = a_o->name.c_str() ? a_o->name.c_str() : "";
			if (a_depth > 60 || _worn.contains(a_o) || name.starts_with("PAD "))
				return;
			if (!name.empty())
				_by.try_emplace(name, a_o);
			if (auto* n = a_o->AsNode())
				for (auto& c : n->GetChildren())
					if (c)
						Walk(c.get(), a_depth + 1);
		}
	};

	// 0.25.0 (his log: "Bandit Chief has no bone 'VaginaB1' - the part stays on"; a woman's body of 3BA has bones that not every skeleton has): what hangs on
	// a bone that is missing follows the nearest one that is there, at its place of rest. Null: none is there at all
	inline RE::NiAVObject* RestBone(const Bones& a_bones, RE::NiSkinInstance* a_skin, std::uint32_t a_which)
	{
		auto* lost = a_skin->bones[a_which];
		auto* data = a_skin->skinData->GetBoneData();
		if (!lost)
			return nullptr;
		const RE::NiPoint3 at = data[a_which].skinToBone.Invert().translate;
		RE::NiAVObject*    best = nullptr;
		std::uint32_t      of = 0;
		float              d = 1e9f;
		for (std::uint32_t i = 0; i < a_skin->skinData->GetBoneCount(); ++i) {
			const std::string_view n = a_skin->bones[i] && a_skin->bones[i]->name.c_str() ? a_skin->bones[i]->name.c_str() : "";
			if (!n.starts_with("NPC "))
				continue;
			auto* real = a_bones[a_skin->bones[i]->name];
			if (const float x = data[i].skinToBone.Invert().translate.GetDistance(at); real && real->AsNode() && x < d)
				d = x, best = real, of = i;
		}
		if (!best)
			return nullptr;
		const RE::BSFixedString name = std::string("PAD rest ") + lost->name.c_str();
		auto*                   node = best->AsNode();
		for (auto& c : node->GetChildren())
			if (c && c->name == name)
				return c.get();
		auto* made = RE::NiNode::Create(0);
		if (!made)
			return nullptr;
		made->name = name;
		made->local = data[of].skinToBone * data[a_which].skinToBone.Invert();
		node->AttachChild(made, true);
		RE::NiUpdateData ud{};
		made->Update(ud);
		return made;
	}

	// 0.30.8 (his captures: a gap at the wrist, though the forearm was there): the parts of a skin carry a body slot, and the game switches off, at each
	// change of equipment, those whose slot another piece wears: the lent forearm (slot 32, the body's) under a gauntlet. Ours get a slot that no
	// piece has, and stay drawn. a_of: the loaded model's own, never written. How many had been switched off
	inline int StayDrawn(RE::NiSkinInstance* a_skin, const RE::NiSkinInstance* a_of)
	{
		constexpr std::uint16_t kNoSlot = 0xFFFE;
		auto*                   parts = netimmerse_cast<RE::BSDismemberSkinInstance*>(a_skin);
		if (!parts)
			return 0;
		auto& rd = parts->GetRuntimeData();
		if (auto* of = netimmerse_cast<const RE::BSDismemberSkinInstance*>(a_of); !rd.partitions || (of && of->GetRuntimeData().partitions == rd.partitions)) {
			static bool told = false;
			if (rd.partitions && !std::exchange(told, true))
				logger::warn("own body: its parts are the loaded model's own - the game may switch them off");
			return 0;
		}
		int off = 0;
		for (std::int32_t j = 0; j < rd.numPartitions && j < 64; ++j) {
			off += rd.partitions[j].visible ? 0 : 1;
			rd.partitions[j].visible = true;
			rd.partitions[j].slot = kNoSlot;
		}
		return off;
	}

	// 0.23.0: of a model bound to the actor's bones, only its shapes: its own bones would be found in the actor's place
	inline void OnlyShapes(RE::NiNode* a_model)
	{
		std::vector<RE::NiPointer<RE::BSGeometry>> shapes;
		RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* g) {
			shapes.emplace_back(g);
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		for (auto& g : shapes)
			if (g->parent)
				g->parent->DetachChild2(g.get());
		std::vector<RE::NiPointer<RE::NiAVObject>> rest;
		for (auto& c : a_model->GetChildren())
			if (c)
				rest.push_back(c);
		for (auto& c : rest)
			a_model->DetachChild2(c.get());
		for (auto& g : shapes) {
			g->local = RE::NiTransform();  // skinned: where it hangs does not matter
			a_model->AttachChild(g.get(), true);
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
		if (mask == 0 || (mask & ~kOnly) != 0)
			return false;
		// 0.21.0 (his test of the 0.20.1: "the iron or the dragon helmet could not be broken"): the game's open helmets sit on the hair's and
		// the circlet's places only, as a wig does, and were taken for hair since the 0.7.9. A helmet, or a hood by its name, is not
		if (!(mask & (static_cast<std::uint32_t>(S::kHair) | static_cast<std::uint32_t>(S::kCirclet))))
			return true;
		std::string n = a_armor->GetName() ? a_armor->GetName() : "";
		std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const auto says = [&](std::initializer_list<std::string_view> a_words) { return std::ranges::any_of(a_words, [&](auto w) { return n.find(w) != std::string::npos; }); };
		if (says({ "wig", "hair", "ponytail", "circlet", "diadem", "tiara", "earring" }))
			return true;
		if (a_armor->HasKeywordString("ArmorHelmet"))
			return false;
		if (a_armor->HasKeywordString("ClothingCirclet") || a_armor->HasKeywordString("ArmorJewelry") || a_armor->HasKeywordString("VendorItemJewelry"))
			return true;
		if (!a_armor->IsClothing() && a_armor->armorRating > 0)
			return false;
		return !(a_armor->HasKeywordString("ClothingHead") && says({ "hood", "hat", "cap", "cowl", "coif", "helm", "mask" }));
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
