// Procedural Armor Destruction - the body under a broken gauntlet or boot (option bUnderBody, off by default)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A gauntlet or boot of one layer IS the hand or foot: the game hides the body's own hands/feet under it, so taking a
// side of it off would leave nothing. Here the actor's own skin model for that slot (its race's and sex's ArmorAddon of
// the skin) is loaded, cloned, bound to the actor's real bones by name and hung under its 3D: the hand shows again.
// Both hands (or feet) come with the model; the whole side stays inside the gauntlet. Idea seen in KSAB (its "body
// under" the clothes); the code is ours. The actor's skin tone is put on it (NiAVObject::UpdateBodyTint, as the game does
// for the body). Never seen in the game yet: hence off by default.
#include "UnderBody.h"

#include "Armor3D.h"

#include "Settings.h"

namespace PAD::UnderBody
{
	namespace
	{
		struct Shown_
		{
			RE::NiPointer<RE::NiAVObject> node;
			RE::NiPointer<RE::NiNode>     parent;
		};
		std::map<std::pair<RE::FormID, RE::FormID>, Shown_> g_shown;

		RE::TESObjectARMA* SkinAddon(RE::Actor* a_actor, bool a_feet)
		{
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			const S slot = a_feet ? S::kFeet : S::kHands;
			auto    skin = a_actor->GetSkin();  // never GetSkin(slot): that is what is worn in the slot
			auto race = a_actor->GetRace();
			if (!skin || !race)
				return nullptr;
			for (auto arma : skin->armorAddons)
				if (arma && arma->HasPartOf(slot) && arma->IsValidRace(race))
					return arma;
			return nullptr;
		}

		// as Cut.cpp: a material whose table is the game's own (never Community Shaders' PBR)
		bool IsGameMaterial(const RE::BSShaderMaterial* a_mat)
		{
			static const auto range = []() {
				const auto base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
				const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
				const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
				return std::pair(base, base + nt->OptionalHeader.SizeOfImage);
			}();
			if (!a_mat)
				return false;
			const auto vtable = *reinterpret_cast<const std::uintptr_t*>(a_mat);
			return vtable >= range.first && vtable < range.second;
		}

		RE::NiPointer<RE::NiNode> Load(const char* a_model)
		{
			RE::NiPointer<RE::NiNode>        node;
			RE::BSModelDB::DBTraits::ArgsType args{};
			if (RE::BSModelDB::Demand(a_model, node, args) == RE::BSResource::ErrorCode::kNone && node)
				return node;
			const std::string withRoot = std::string("Meshes\\") + a_model;
			if (RE::BSModelDB::Demand(withRoot.c_str(), node, args) == RE::BSResource::ErrorCode::kNone && node)
				return node;
			return nullptr;
		}
	}

	bool Shown(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return false;
		auto it = g_shown.find({ a_actor->GetFormID(), a_armor->GetFormID() });
		return it != g_shown.end() && it->second.node && it->second.node->parent;
	}

	bool Show(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_feet)
	{
		if (!a_actor || !a_armor)
			return false;
		if (Shown(a_actor, a_armor))
			return true;
		auto root = a_actor->Get3D(false) ? a_actor->Get3D(false)->AsNode() : nullptr;
		auto arma = root ? SkinAddon(a_actor, a_feet) : nullptr;
		if (!arma)
			return false;
		auto base = a_actor->GetActorBase();
		const auto sex = base && base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
		const char* model = arma->bipedModels[sex].GetModel();
		if (!model || !model[0])
			model = arma->bipedModels[RE::SEX::kMale].GetModel();
		if (!model || !model[0])
			return false;
		auto loaded = Load(model);
		if (!loaded) {
			logger::warn("under body: could not load '{}'", model);
			return false;
		}
		RE::NiPointer<RE::NiObject> made(loaded->Clone());
		auto* clone = made ? netimmerse_cast<RE::NiNode*>(made.get()) : nullptr;
		if (!clone || clone == loaded.get())
			return false;
		// bind every skinned part to the actor's own bones, by name
		bool ok = true, any = false;
		const Bones mineOf(a_actor, root);
		RE::BSVisit::TraverseScenegraphGeometries(clone, [&](RE::BSGeometry* g) {
			auto skin = g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones || !skin->boneWorldTransforms) {
				g->GetFlags().set(RE::NiAVObject::Flag::kHidden);  // nothing unskinned from that model
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			const auto nb = skin->skinData->GetBoneCount();
			for (std::uint32_t i = 0; i < nb; ++i) {
				auto* mine = skin->bones[i];
				auto* real = mine ? mineOf[mine->name] : nullptr;
				if (!real && mine)
					real = RestBone(mineOf, skin, i);  // 0.25.0
				if (!real) {
					ok = false;
					return RE::BSVisit::BSVisitControl::kStop;
				}
				skin->bones[i] = real;
				skin->boneWorldTransforms[i] = &real->world;
			}
			skin->rootParent = root;
			any = true;
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		if (!ok || !any) {
			logger::warn("under body: '{}' does not fit {}'s skeleton", model, a_actor->GetDisplayFullName());
			return false;
		}
		OnlyShapes(clone);
		// 0.27.2 (his capture: a follower's hand and forearm orange, not her skin): the model's own file names the race's usual textures; the game
		// gives the skin's addon its texture set (a follower's own skin), as Cut.cpp ShowBody does for the lent body
		if (auto* txst = arma->skinTextures[sex]) {
			int given = 0;
			RE::BSVisit::TraverseScenegraphGeometries(clone, [&](RE::BSGeometry* g) {
				auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(g->GetGeometryRuntimeData().shaderProperty.get());
				if (!lsp || !IsGameMaterial(lsp->material) || g->GetFlags().any(RE::NiAVObject::Flag::kHidden))
					return RE::BSVisit::BSVisitControl::kContinue;
				auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
				if (auto* fresh = static_cast<RE::BSLightingShaderMaterialBase*>(own->Create())) {
					fresh->CopyMembers(own);
					fresh->ClearTextures();
					fresh->OnLoadTextureSet(0, txst);
					lsp->SetMaterial(fresh, true);
					fresh->~BSLightingShaderMaterialBase();
					RE::free(fresh);
					++given;
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (Settings::Get().debugLog)
				logger::info("under body: {}'s skin textures put on {} shape(s)", a_actor->GetDisplayFullName(), given);
		}
		clone->name = "PAD under body";
		clone->local = RE::NiTransform();
		root->AttachChild(clone, true);
		RE::NiUpdateData ud{};
		clone->Update(ud);
		// the actor's own skin tone, as the game gives it to its body (Actor::UpdateSkinColor does the same on its 3D)
		if (base) {
			RE::NiColor tint;
			tint.red = base->bodyTintColor.red / 255.0f;
			tint.green = base->bodyTintColor.green / 255.0f;
			tint.blue = base->bodyTintColor.blue / 255.0f;
			clone->UpdateBodyTint(tint);
		}
		g_shown[{ a_actor->GetFormID(), a_armor->GetFormID() }] = { RE::NiPointer<RE::NiAVObject>(clone), RE::NiPointer<RE::NiNode>(root) };
		if (Settings::Get().debugLog)
			logger::info("under body: {} shows its own {} ('{}') under {}", a_actor->GetDisplayFullName(), a_feet ? "feet" : "hands", model,
				a_armor->GetName());
		return true;
	}

	void Hide(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return;
		auto it = g_shown.find({ a_actor->GetFormID(), a_armor->GetFormID() });
		if (it == g_shown.end())
			return;
		if (it->second.node && it->second.node->parent)
			it->second.node->parent->DetachChild2(it->second.node.get());
		g_shown.erase(it);
	}

	void Housekeeping()
	{
		std::erase_if(g_shown, [](const auto& e) {
			const auto& s = e.second;
			if (!s.node || !s.node->parent || !s.parent || !s.parent->parent)
				return true;  // the actor's 3D went
			// 0.31.3 (Codex's review: Wind Ruler a minute after broken Black Hellebore Gloves): the hand hangs on the actor, not on the
			// piece. Whatever way the piece left (taken off, dropped, given, its state forgotten), its hand or foot goes with it
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(e.first.first);
			auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(e.first.second);
			if (actor && armor && IsWornPiece(actor, armor))
				return false;
			s.node->parent->DetachChild2(s.node.get());
			if (Settings::Get().debugLog)
				logger::info("under body: {:08X} no longer wears {:08X} - its hand or foot taken away", e.first.first, e.first.second);
			return true;
		});
	}

	void Clear()
	{
		for (auto& [key, s] : g_shown)
			if (s.node && s.node->parent)
				s.node->parent->DetachChild2(s.node.get());
		g_shown.clear();
	}
}
