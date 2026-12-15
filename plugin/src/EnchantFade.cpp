// Procedural Armor Destruction - a worn piece's enchantment gives less (0.18.0, trial). See EnchantFade.h.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A "fortify" effect keeps how much it has added to its actor value (ValueModifierEffect::value) and takes that same number
// away when it ends. Changing its magnitude alone does nothing (found in 0.8.7). Here the difference is put on the actor value
// through the effect's own ModifyActorValue, and its "value" is changed by the same amount: when the piece is taken off, or
// the mod removed, the effect still takes away exactly what it added. "magnitude" is never touched: it is the whole bonus.
#include "EnchantFade.h"

#include "Settings.h"
#include "Wear.h"

namespace PAD::EnchantFade
{
	namespace
	{
		bool g_was = false;  // something may have faded: to be given back when the option goes off

		void Follow(RE::Actor* a_actor, float a_share)
		{
			if (!a_actor || !a_actor->Is3DLoaded() || a_actor->IsDead())
				return;
			auto* list = a_actor->AsMagicTarget() ? a_actor->AsMagicTarget()->GetActiveEffectList() : nullptr;
			if (!list)
				return;
			const auto worn = Wear::WornWear(a_actor);
			for (auto* e : *list) {
				auto* piece = e && e->source ? e->source->As<RE::TESObjectARMO>() : nullptr;
				if (!piece || !e->spell || e->spell->GetFormType() != RE::FormType::Enchantment || e->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled))
					continue;
				auto* mod = skyrim_cast<RE::ValueModifierEffect*>(e);
				if (!mod || mod->actorValue == RE::ActorValue::kNone || e->magnitude == 0.0f || mod->value == 0.0f)
					continue;
				const float whole = std::copysign(std::fabs(e->magnitude), mod->value);
				if (std::fabs(mod->value) > std::fabs(whole) * 1.001f + 0.001f)
					continue;  // it has added more than its magnitude: not the plain case, left alone
				float wear = 0.0f;
				for (auto& [a, w] : worn)
					if (a == piece)
						wear = w;
				const float want = whole * (1.0f - std::clamp(a_share * wear / 100.0f, 0.0f, 1.0f) * 0.999f);
				const float d = want - mod->value;
				if (std::fabs(d) < (std::max)(0.02f * std::fabs(whole), 0.001f) && !(want == whole && d != 0.0f))
					continue;
				mod->ModifyActorValue(a_actor, d, mod->actorValue);
				if (Settings::Get().debugLog)
					logger::info("enchantment: {} / {}: '{}' {:.1f} -> {:.1f} (whole {:.1f}, wear {:.0f})", a_actor->GetDisplayFullName(), piece->GetName(),
						e->GetBaseObject() ? e->GetBaseObject()->GetFullName() : "", mod->value, want, whole, wear);
				mod->value = want;
			}
		}
	}

	void Tick()
	{
		const auto& s = Settings::Get();
		if (!s.enchantFades && !g_was)
			return;
		const float share = s.enchantFades ? s.enchantFade : 0.0f;
		Follow(RE::PlayerCharacter::GetSingleton(), share);
		if (auto pl = RE::ProcessLists::GetSingleton())
			for (auto& h : pl->highActorHandles)
				if (auto a = h.get(); a && a->IsPlayerTeammate())
					Follow(a.get(), share);
		g_was = s.enchantFades;
	}
}
