// Procedural Armor Destruction - sounds and flying bits by material (0.14.0), with the base game's own sounds and effects
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The blow itself already has its sound (the game, or a mod such as Dynamic Impact): only what breaks, falls and lands is heard
// here. The forms were read in Skyrim.esm (work\esm_impacts.py).
#include "Feel.h"

#include "Settings.h"

namespace PAD::Feel
{
	namespace
	{
		struct Row
		{
			RE::FormID  breaks, lands;  // sound descriptors of Skyrim.esm
			const char* bits;           // the effect of the game's own impacts
			float       scale;
		};
		// Material::Kind: metal, leather, cloth, fur, mail, wood, bone
		constexpr Row kRows[]{
			{ 0x03F2D3, 0x05CEF5, "Effects\\ImpactEffects\\FXMetalSparkImpactBlunt.nif", 0.8f },  // PHYArmorHeavyH, PHYGenericMetalMediumH
			{ 0x03F2D9, 0x03F2DC, "Effects\\ImpactEffects\\FootImpactDust01.nif", 0.4f },         // PHYArmorLightH, PHYArmorLightL
			{ 0x0624AA, 0x0624AB, "Effects\\ImpactEffects\\FootImpactDust01.nif", 0.4f },         // PHYGenericClothH, PHYGenericClothL
			{ 0x0624AA, 0x0624AB, "Effects\\ImpactEffects\\FootImpactDust01.nif", 0.4f },
			{ 0x03CE5A, 0x03CEC2, "Effects\\ImpactEffects\\FXMetalSparkImpact01.nif", 0.7f },     // PHYGenericMetalLightH, PHYGenericMetalLightL
			{ 0x03F3E5, 0x03F3EA, "Effects\\ImpactEffects\\ImpactArrowWood.nif", 1.0f },          // PHYGenericWoodMediumH, PHYGenericWoodMediumL
			{ 0x0F75AB, 0x0F75AA, "Effects\\ImpactEffects\\FootImpactDust01.nif", 0.6f },         // PHYBonesH, PHYBonesL
		};
		const Row* RowOf(int a_kind) { return a_kind >= 0 && a_kind < static_cast<int>(std::size(kRows)) ? &kRows[a_kind] : nullptr; }
	}

	bool Play(Event a_event, int a_kind, const RE::NiPoint3& a_at)
	{
		const auto& s = Settings::Get();
		const auto* row = RowOf(a_kind);
		if (!s.materialSounds || !row)
			return false;
		auto dh = RE::TESDataHandler::GetSingleton();
		auto form = dh ? dh->LookupForm<RE::BGSSoundDescriptorForm>(a_event == Event::kLand ? row->lands : row->breaks, "Skyrim.esm") : nullptr;
		auto audio = RE::BSAudioManager::GetSingleton();
		if (!form || !audio)
			return false;
		RE::BSSoundHandle h;
		if (!audio->GetSoundHandle(h, static_cast<RE::BSISoundDescriptor*>(form)))
			return false;
		h.SetPosition(a_at);
		if (a_event == Event::kStruck)
			h.SetVolume(0.6f);
		else if (a_event == Event::kCreak)
			h.SetVolume(0.3f);
		return h.Play();
	}

	void Bits(RE::Actor* a_actor, int a_kind, const RE::NiPoint3& a_at)
	{
		const auto* row = RowOf(a_kind);
		auto        cell = a_actor ? a_actor->GetParentCell() : nullptr;
		if (!Settings::Get().flyingBits || !row || !cell)
			return;
		RE::BSTempEffectParticle::Spawn(cell, 1.5f, row->bits, RE::NiPoint3(0.0f, 0.0f, 0.0f), a_at, row->scale, 7, nullptr);
	}
}
