// Procedural Armor Destruction - weapons wear down with the blows they give, get nicked, then snap (0.12.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only a number is kept for each weapon of each person: its wear. The look comes from it (WeaponCore.h, shown by Rigid.cpp). A
// snapped weapon stays in hand and goes on striking, weaker, until a forge mends it: the item itself is never removed or changed.
#include "Weapons.h"

#include "Rigid.h"
#include "Settings.h"
#include "Text.h"
#include "Wear.h"

namespace PAD::Weapons
{
	namespace
	{
		struct State
		{
			float wear = 0.0f;
			bool  broken = false;
			bool  fresh = false;  // it has just snapped: its far end falls
		};
		std::map<std::pair<RE::FormID, RE::FormID>, State> g_state;  // actor, weapon; main thread

		std::mutex                                         g_lock;  // the two below
		std::map<std::pair<RE::FormID, RE::FormID>, float> g_mult;
		std::vector<std::string>                           g_lines;

		bool IsMelee(const RE::TESObjectWEAP* a_w)
		{
			switch (a_w->GetWeaponType()) {
			case RE::WEAPON_TYPE::kOneHandSword:
			case RE::WEAPON_TYPE::kOneHandDagger:
			case RE::WEAPON_TYPE::kOneHandAxe:
			case RE::WEAPON_TYPE::kOneHandMace:
			case RE::WEAPON_TYPE::kTwoHandSword:
			case RE::WEAPON_TYPE::kTwoHandAxe:
				return true;
			default:
				return false;
			}
		}

		int KindOf(const RE::TESObjectWEAP* a_w)
		{
			switch (a_w->GetWeaponType()) {
			case RE::WEAPON_TYPE::kOneHandAxe:
				return Weapon::kAxe;
			case RE::WEAPON_TYPE::kOneHandMace:
				return Weapon::kBlunt;
			case RE::WEAPON_TYPE::kTwoHandAxe:  // battleaxes and warhammers share it
				return a_w->HasKeywordString("WeapTypeWarhammer") ? Weapon::kBlunt : Weapon::kAxe;
			default:
				return Weapon::kEdged;
			}
		}

		// never worn down: bound, unplayable, artifacts, uniques (enchanted by hand: no template), quest items
		bool IsProtected(RE::Actor* a_actor, RE::TESObjectWEAP* a_w)
		{
			if (a_w->IsBound() || !a_w->GetPlayable() || !a_w->GetName() || !a_w->GetName()[0])
				return true;
			for (auto k : { "DaedricArtifact"sv, "VendorNoSale"sv, "MagicDisallowEnchanting"sv })
				if (a_w->HasKeywordString(k))
					return true;
			if (a_w->formEnchanting && !a_w->templateWeapon)
				return true;
			for (const bool left : { false, true })
				if (auto entry = a_actor->GetEquippedEntryData(left); entry && entry->object == a_w && entry->IsQuestObject())
					return true;
			return false;
		}

		// better metals last longer
		float Frailty(const RE::TESObjectWEAP* a_w)
		{
			static constexpr std::pair<std::string_view, float> kMetals[]{ { "WeapMaterialDaedric", 0.5f }, { "DLC1WeapMaterialDragonbone", 0.5f }, { "WeapMaterialEbony", 0.6f },
				{ "DLC2WeaponMaterialStalhrim", 0.6f }, { "WeapMaterialGlass", 0.75f }, { "WeapMaterialOrcish", 0.75f }, { "DLC2WeaponMaterialNordic", 0.8f }, { "WeapMaterialDwarven", 0.8f },
				{ "WeapMaterialElven", 0.85f }, { "WeapMaterialDraugr", 1.3f }, { "WeapMaterialIron", 1.15f }, { "WeapMaterialWood", 1.5f } };
			for (auto& [k, f] : kMetals)
				if (a_w->HasKeywordString(k))
					return f;
			return 1.0f;
		}

		bool Kept(RE::Actor* a_actor) { return a_actor && (a_actor->IsPlayerRef() || (Settings::Get().keepFollowers && a_actor->IsPlayerTeammate())); }

		void Tell(RE::Actor* a_actor, const char* a_key, const char* a_else, const RE::TESObjectWEAP* a_w)
		{
			if (!a_actor->IsPlayerRef() && !(Settings::Get().notifyFollowers && a_actor->IsPlayerTeammate()))
				return;
			const std::string pattern = Text::GetOr(a_key, a_else), owner = Text::Owner(a_actor), name = a_w->GetName();
			RE::SendHUDMessage::ShowHUDMessage((owner + name + pattern).c_str());
		}

		void Publish()
		{
			const auto&                                        s = Settings::Get();
			std::map<std::pair<RE::FormID, RE::FormID>, float> mult;
			std::vector<std::string>                           lines;
			// Simple Degradation lowers the weapon's tempering as it is used: the loss of a worn edge is already its own
			static const bool simple = []() {
				auto dh = RE::TESDataHandler::GetSingleton();
				return dh && dh->LookupModByName("Simple Degradation.esp") != nullptr;
			}();
			for (auto& [key, st] : g_state) {
				if (s.weaponWear)
					mult[key] = st.broken ? s.weaponBrokenDamage : 1.0f - (simple ? 0.0f : s.weaponWornLoss) * st.wear / 100.0f;
				if (auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(key.second); w && key.first == 0x14 && st.wear > 0.0f)
					lines.push_back(std::format("{}: {:.0f}{}", w->GetName(), st.wear, st.broken ? Text::GetOr("MenuSnapped", " (snapped: a forge can mend it)") : std::string()));
			}
			std::scoped_lock l(g_lock);
			g_mult = std::move(mult);
			g_lines = std::move(lines);
		}

		void Show(RE::Actor* a_actor, RE::TESObjectWEAP* a_w, State& a_st)
		{
			Weapon::Ask ask;
			ask.wear = Settings::Get().weaponWear ? a_st.wear : 0.0f;
			ask.broken = Settings::Get().weaponWear && a_st.broken;
			ask.seed = (a_w->GetFormID() & 0xFFFFFF) * 31u + a_actor->GetFormID() % 1009u + 1u;
			ask.kind = KindOf(a_w);
			if (Rigid::ShowWeapon(a_actor, a_w, ask, a_st.fresh))
				a_st.fresh = false;
		}

		void Wear(RE::Actor* a_actor, RE::TESObjectWEAP* a_w, float a_amount)
		{
			const auto& s = Settings::Get();
			auto&       st = g_state[{ a_actor->GetFormID(), a_w->GetFormID() }];
			if (st.broken)
				return;
			const float before = st.wear;
			st.wear = (std::min)(s.weaponBreak ? 100.0f : 95.0f, st.wear + a_amount);
			if (before < 60.0f && st.wear >= 60.0f)
				Tell(a_actor, "WeaponNicked", " is badly worn", a_w);
			if (st.wear >= 100.0f) {
				st.broken = true;
				st.fresh = true;
				Tell(a_actor, "WeaponSnapped", " has snapped!", a_w);
				if (auto audio = RE::BSAudioManager::GetSingleton(); audio && s.breakSound && a_w->putdownSound) {
					RE::BSSoundHandle h;
					if (audio->GetSoundHandle(h, static_cast<RE::BSISoundDescriptor*>(a_w->putdownSound))) {
						h.SetPosition(a_actor->GetPosition() + RE::NiPoint3(0, 0, 80.0f));
						h.Play();
					}
				}
				logger::info("weapon: {} of {} has snapped", a_w->GetName(), a_actor->GetDisplayFullName());
			}
			// the look changes every 6 of wear only
			if (st.broken || static_cast<int>(before / 6.0f) != static_cast<int>(st.wear / 6.0f))
				Show(a_actor, a_w, st);
			Publish();
		}
	}

	void OnStrike(RE::Actor* a_attacker, RE::TESObjectWEAP* a_weapon, Met a_met, bool a_power)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !a_attacker || !a_weapon || !a_attacker->Is3DLoaded() || a_attacker->IsDead() || !IsMelee(a_weapon))
			return;
		const bool kept = a_attacker->IsPlayerRef() || a_attacker->IsPlayerTeammate();
		if ((!kept && !s.weaponEnemies) || IsProtected(a_attacker, a_weapon))
			return;
		static constexpr float kHard[]{ 0.15f, 0.2f, 0.5f, 1.5f, 1.8f, 1.8f, 2.2f };
		float                  d = s.weaponPerHit * kHard[static_cast<int>(a_met)] * Frailty(a_weapon) * (a_power ? s.powerMult : 1.0f) * (kept ? 1.0f : s.weaponEnemyMult);
		d *= 1.0f - 0.4f * std::clamp(a_attacker->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSmithing) / 100.0f, 0.0f, 1.0f);
		Wear(a_attacker, a_weapon, d);
		if (s.debugLog)
			logger::info("weapon: {} of {}: +{:.2f} -> {:.1f}", a_weapon->GetName(), a_attacker->GetDisplayFullName(), d, g_state[{ a_attacker->GetFormID(), a_weapon->GetFormID() }].wear);
	}

	void OnParry(RE::Actor* a_victim, bool a_power)
	{
		auto held = a_victim ? a_victim->GetEquippedObject(false) : nullptr;
		if (auto w = held ? held->As<RE::TESObjectWEAP>() : nullptr)
			OnStrike(a_victim, w, Met::kWeapon, a_power);
	}

	float DamageMult(RE::FormID a_attacker, RE::FormID a_weapon)
	{
		std::scoped_lock l(g_lock);
		auto             it = g_mult.find({ a_attacker, a_weapon });
		return it == g_mult.end() ? 1.0f : it->second;
	}

	void Refresh()
	{
		for (auto it = g_state.begin(); it != g_state.end();) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(it->first.first);
			auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(it->first.second);
			if (!actor || !w || (!Kept(actor) && (!actor->Is3DLoaded() || actor->IsDead()))) {
				it = g_state.erase(it);  // an enemy gone or dead: forgotten (its weapon is looted whole)
				continue;
			}
			if (actor->Is3DLoaded() && !actor->IsDead())
				Show(actor, w, it->second);
			++it;
		}
		Publish();
	}

	void RepairAtBench(bool a_forge)
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || !s.weaponWear)
			return;
		for (auto& [key, st] : g_state) {
			auto       owner = RE::TESForm::LookupByID<RE::Actor>(key.first);
			auto       w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(key.second);
			const bool mine = owner == player;
			if (!owner || !w || st.wear < 1.0f ||
				(!mine && !(s.repairFollowers && owner->IsPlayerTeammate() && owner->Is3DLoaded() && owner->GetPosition().GetDistance(player->GetPosition()) <= s.repairFollowerRange)))
				continue;
			if (PAD::Wear::CountOfItem(owner, w) <= 0)
				continue;
			const std::string whose = mine ? std::string(w->GetName()) : Text::Owner(owner) + w->GetName();
			if (st.broken && !a_forge) {
				RE::SendHUDMessage::ShowHUDMessage((whose + Text::GetOr("WeaponNeedsForge", " has snapped: only a forge can mend it")).c_str());
				continue;
			}
			const auto [mat, per] = PAD::Wear::MaterialOfItem(w);
			const int need = mat ? per * (st.broken ? s.weaponMaterialBroken : st.wear >= 50.0f ? s.weaponMaterialWorn : 0) : 0;
			std::string paid;
			if (need > 0) {
				const std::string name = mat->GetName();
				if (const int have = PAD::Wear::CountOfItem(player, mat); have < need) {
					RE::SendHUDMessage::ShowHUDMessage(Text::F("Need", whose, need, name, have).c_str());
					continue;
				}
				player->RemoveItem(mat, need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				paid = Text::F("Paid", need, name);
			}
			st = State{};
			if (owner->Is3DLoaded())
				Show(owner, w, st);
			RE::SendHUDMessage::ShowHUDMessage(Text::F("Repaired", whose, paid).c_str());
			logger::info("weapon: {} mended at the {}{}", whose, a_forge ? "forge" : "grindstone", paid);
		}
		Publish();
	}

	void RepairFree()
	{
		for (auto& [key, st] : g_state)
			if (key.first == 0x14) {
				st = State{};
				auto player = RE::PlayerCharacter::GetSingleton();
				if (auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(key.second); w && player && player->Is3DLoaded())
					Show(player, w, st);
			}
		Publish();
	}

	void TestWear()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto held = player ? player->GetEquippedObject(false) : nullptr;
		auto w = held ? held->As<RE::TESObjectWEAP>() : nullptr;
		if (!w || !IsMelee(w)) {
			RE::SendHUDMessage::ShowHUDMessage(Text::GetOr("TestNoWeapon", "PAD test: no melee weapon in the right hand").c_str());
			return;
		}
		if (IsProtected(player, w)) {
			RE::SendHUDMessage::ShowHUDMessage((std::string(w->GetName()) + Text::GetOr("TestProtected", ": unique or quest weapon, it never wears down")).c_str());
			return;
		}
		Wear(player, w, 12.0f);
	}

	std::vector<std::string> Lines()
	{
		std::scoped_lock l(g_lock);
		return g_lines;
	}

	void Clear()
	{
		g_state.clear();
		std::scoped_lock l(g_lock);
		g_mult.clear();
		g_lines.clear();
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		std::vector<std::tuple<RE::FormID, RE::FormID, float, std::uint32_t>> out;
		for (auto& [key, st] : g_state)
			if (st.wear > 0.0f && Kept(RE::TESForm::LookupByID<RE::Actor>(key.first)))
				out.emplace_back(key.first, key.second, st.wear, st.broken ? 1u : 0u);
		if (!a_intfc->OpenRecord('PADW', 1))
			return;
		a_intfc->WriteRecordData(static_cast<std::uint32_t>(out.size()));
		for (auto& [actor, weapon, wear, broken] : out) {
			a_intfc->WriteRecordData(actor);
			a_intfc->WriteRecordData(weapon);
			a_intfc->WriteRecordData(wear);
			a_intfc->WriteRecordData(broken);
		}
	}

	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
	{
		std::uint32_t n = 0;
		if (a_version != 1 || a_intfc->ReadRecordData(n) != sizeof(n))
			return;
		for (std::uint32_t k = 0; k < n && k < 100000; ++k) {
			RE::FormID    actor = 0, weapon = 0, a = 0, w = 0;
			float         wear = 0.0f;
			std::uint32_t broken = 0;
			if (a_intfc->ReadRecordData(actor) != 4 || a_intfc->ReadRecordData(weapon) != 4 || a_intfc->ReadRecordData(wear) != 4 || a_intfc->ReadRecordData(broken) != 4)
				return;
			if (!std::isfinite(wear) || !a_intfc->ResolveFormID(actor, a) || !a_intfc->ResolveFormID(weapon, w))
				continue;
			auto& st = g_state[{ a, w }];
			st.wear = std::clamp(wear, 0.0f, 100.0f);
			st.broken = broken != 0;
		}
		logger::info("load: {} weapon(s)", g_state.size());
	}
}
