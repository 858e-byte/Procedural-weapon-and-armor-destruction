// Procedural Armor Destruction - worn armour counts for less: the game's own armour rating goes down (0.15.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Actor::CalcArmorRating adds up what the worn pieces protect; the actor keeps the sum until its equipment changes. Its answer is
// scaled here, and the kept sum worked out again when our share changes. No actor value is modified and nothing goes into the
// save: without the mod, the rating is whole again.
#include "Rating.h"

#include "Settings.h"
#include "Vr.h"

#include <shared_mutex>

namespace PAD::Rating
{
	namespace
	{
		std::shared_mutex                     g_lock;
		std::unordered_map<RE::FormID, float> g_left;
		std::atomic<bool>                     g_works{ false };

		float LeftOf(RE::FormID a_id)
		{
			std::shared_lock l(g_lock);
			auto             it = g_left.find(a_id);
			return it == g_left.end() ? 1.0f : it->second;
		}

		template <class T>
		struct Hook
		{
			static float thunk(RE::Actor* a_this) { return func(a_this) * (a_this ? LeftOf(a_this->GetFormID()) : 1.0f); }
			static inline REL::Relocation<decltype(thunk)> func;
		};
		struct Npc;
		struct Player;

		void Again(RE::FormID a_id)
		{
			auto actor = RE::TESForm::LookupByID<RE::Actor>(a_id);
			if (!actor || !actor->Is3DLoaded())
				return;
			auto*       values = actor->AsActorValueOwner();
			const float before = values->GetActorValue(RE::ActorValue::kDamageResist);
			auto&       kept = actor->GetActorRuntimeData().armorRating;
			const float was = kept;
			kept = actor->CalcArmorRating();
			// 0.33.0: the
			// game keeps the last value it worked out for each actor value; that one is asked again
			// VR: where that is kept is not proven, and this writes there: left alone, the number follows when the game asks again by itself
			if (auto* process = Vr::Is() ? nullptr : actor->GetActorRuntimeData().currentProcess; process && process->cachedValues)
				if (auto& cache = process->cachedValues->actorValueCache; cache.size() > static_cast<std::uint32_t>(RE::ActorValue::kDamageResist))
					cache[static_cast<std::uint32_t>(RE::ActorValue::kDamageResist)].invalid = true;
			const float after = values->GetActorValue(RE::ActorValue::kDamageResist);
			// 0.33.0: the number itself must have moved (a change of 0.6 with nothing moved counted as followed)
			if (std::fabs(kept - was) > 0.5f && std::fabs(after - before) > 0.4f && (after - before) * (kept - was) > 0.0f && !g_works.exchange(true))
				logger::info("rating: the game's armour rating follows");
			if (Settings::Get().debugLog && std::fabs(kept - was) > 0.5f)
				logger::info("rating: {}: worn pieces {:.1f} -> {:.1f}, armour rating {:.1f} -> {:.1f}", actor->GetDisplayFullName(), was, kept, before, after);
		}
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> npc{ RE::VTABLE_Character[0] }, player{ RE::VTABLE_PlayerCharacter[0] };
		Hook<Npc>::func = npc.write_vfunc(Vr::Slot(0xE6, 0xE8), Hook<Npc>::thunk);
		Hook<Player>::func = player.write_vfunc(Vr::Slot(0xE6, 0xE8), Hook<Player>::thunk);
	}

	void Publish(std::unordered_map<RE::FormID, float> a_left)
	{
		std::vector<RE::FormID> changed;
		{
			std::unique_lock l(g_lock);
			for (auto& [id, left] : a_left)
				if (auto it = g_left.find(id); std::fabs((it == g_left.end() ? 1.0f : it->second) - left) > 0.004f)
					changed.push_back(id);
				else if (it != g_left.end())
					left = it->second;  // too little to count: no work every second
			for (auto& [id, left] : g_left)
				if (!a_left.contains(id))
					changed.push_back(id);
			g_left = std::move(a_left);
		}
		for (auto id : changed)
			Again(id);
	}

	bool Works() { return g_works.load(); }

	void Clear() { Publish({}); }  // 0.15.3: and the sums kept by the actors still there worked out again
}
