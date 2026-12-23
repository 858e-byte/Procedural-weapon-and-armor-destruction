// Procedural Armor Destruction - ProceduralArmorDestructionENB.dll
// Copyright (C) 2026 nozarashi001
// Licensed under the GNU General Public License, version 3 or (at your option) any later version.
//
// 0.2: blows on a shoulder wear its pauldron down; at 100 its plates are taken off the worn mesh (triangles removed,
// no Community Shaders needed) and fall to the ground. With Community Shaders, optional fine marks where blows land
// (our code put into its Lighting.hlsl). Blows come from Core Impact Framework; F8 = test blow on a shoulder of the
// player, Shift + F8 = repair.
// 0.3: the state of the player's (and followers') pieces is kept in the SKSE co-save; blows on a bare shoulder do more
// damage (CIF pre-hit); the armour table or the forge mends the pieces with their own material.
// 0.4: every piece (cuirass, helmet, gauntlets, boots) is worn down by the blows it takes; at 100 it is destroyed: it
// falls off and cannot be worn until repaired (an enemy's is gone). In-game menu with SKSE Menu Framework.
// 0.5: shields wear down as they block; a worn-down piece protects less where it covers.
// 0.6: every part can break off, left and right (pauldrons, arm plates, tassets, knee/leg plates) when something is
// under it; dents pressed into the mesh where blows land (no Community Shaders).
#include "Menu.h"
#include "Exclusions.h"
#include "BodyShape.h"
#include "Hair.h"
#include "Kit.h"
#include "Piece.h"
#include "Armor3D.h"
#include <fstream>
#include "Element.h"
#include "Rating.h"
#include "React.h"
#include "UnderLay.h"
#include "Rigid.h"
#include "Weapons.h"
#include "Render.h"
#include "Settings.h"
#include "Text.h"
#include "ShaderHook.h"
#include "Smith.h"
#include "Watch.h"
#include "Copies.h"
#include "Wear.h"
#include "Zones.h"

// 0.16.0: Core Impact Framework's interface header is GPL-3; the plugin is built without it (PAD_WITH_CIF undefined):
// blows are read from the game itself (TESHitEvent, step 15). CIF can still be installed next to it.
#ifdef PAD_WITH_CIF
#	include "CoreImpactFramework/ModAPI.h"
#endif

namespace
{
#ifdef PAD_WITH_CIF
	CIF_API::Interface_V1* g_cif = nullptr;
#else
	const void* g_cif = nullptr;  // never: blows come from the game
#endif

	// 0.12.0: what a blow does to the weapon that gave it, and to the one that parried it
	enum class Parry
	{
		kNo,
		kShield,
		kWeapon
	};
	// 0.18.0: the way the attacker's weapon moves at the moment of the blow (world, unit), zero when it cannot be told. The game
	// keeps where each node was the frame before: the weapon's point that touches moved from there. When that says nothing (two
	// updates in one frame), a swing is across the weapon's length and across the way in.
	RE::NiPoint3 SwingOf(RE::FormID a_attacker, bool a_left, const RE::NiPoint3& a_at, RE::NiPoint3 a_in, const char** o_how = nullptr)
	{
		auto  attacker = RE::TESForm::LookupByID<RE::Actor>(a_attacker);
		auto* root = attacker ? attacker->Get3D(false) : nullptr;
		if (o_how)
			*o_how = "no 3D";
		if (!root)
			return {};
		RE::NiAVObject* node = nullptr;
		bool            weapon = false;
		if (auto held = attacker->GetEquippedObject(a_left); held && held->As<RE::TESObjectWEAP>()) {
			node = root->GetObjectByName(a_left ? "SHIELD" : "WEAPON");
			weapon = node != nullptr;
		}
		if (!node)
			node = root->GetObjectByName(a_left ? "NPC L Hand [LHnd]" : "NPC R Hand [RHnd]");
		if (!node)
			return {};
		if (a_in.Length() > 1e-3f)
			a_in.Unitize();
		// the point of the weapon nearest to the blow: on its length, never farther than 120 units
		RE::NiPoint3 on = node->world.Invert() * a_at;
		if (const float l = on.Length(); l > 120.0f)
			on = on * (120.0f / l);
		RE::NiPoint3 moved = node->world * on - node->previousWorld * on;
		const float  far_ = moved.Length();
		if (std::isfinite(far_) && far_ > 0.8f && far_ < 250.0f) {
			if (o_how)
				*o_how = "measured";
			return moved / far_;
		}
		if (weapon) {
			const RE::NiPoint3 blade(node->world.rotate.entry[0][1], node->world.rotate.entry[1][1], node->world.rotate.entry[2][1]);
			RE::NiPoint3       side = blade.Cross(a_in);
			if (side.Length() > 0.35f) {
				side.Unitize();
				if (o_how)
					*o_how = "from the blade";
				return side.z > 0.0f ? side * -1.0f : side;  // most blows come down
			}
		}
		if (o_how)
			*o_how = "not known";
		return {};
	}

	// the attack under way is the left hand's (the game's own attack data), whatever else says
	bool LeftAttack(RE::FormID a_attacker)
	{
		auto  attacker = RE::TESForm::LookupByID<RE::Actor>(a_attacker);
		auto* process = attacker ? attacker->GetActorRuntimeData().currentProcess : nullptr;
		return process && process->high && process->high->attackData && process->high->attackData->IsLeftAttack();
	}

	// 0.17.7: a_hand 0 = the weapon given, 1 = the left hand's, 2 = both
	// hands' (a dual blow). Core Impact Framework names the right hand's weapon for a left-hand blow
	void StrikeTask(RE::FormID a_attacker, RE::FormID a_weapon, RE::FormID a_victim, RE::FormID a_armor, Parry a_parry, bool a_power, int a_hand = 0)
	{
		if (!PAD::Settings::Get().weaponWear || !a_attacker || (!a_weapon && a_hand == 0))
			return;
		SKSE::GetTaskInterface()->AddTask([=]() {
			using M = PAD::Weapons::Met;
			auto victim = RE::TESForm::LookupByID<RE::Actor>(a_victim);
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_armor);
			M    met = M::kFlesh;
			if (a_parry != Parry::kNo)
				met = a_parry == Parry::kShield ? M::kShield : M::kWeapon;
			else if (victim && victim->HasKeywordString("ActorTypeDwarven"))
				met = M::kMachine;
			else if (armor && victim && PAD::IsWornPiece(victim, armor))
				met = armor->IsClothing() ? M::kCloth : armor->IsHeavyArmor() ? M::kPlate : M::kLeather;
			auto                            attacker = RE::TESForm::LookupByID<RE::Actor>(a_attacker);
			std::vector<std::pair<RE::TESObjectWEAP*, bool>> used;  // the weapon, in the left hand
			auto                            held = [&](bool a_left) -> RE::TESObjectWEAP* {
				auto o = attacker ? attacker->GetEquippedObject(a_left) : nullptr;
				return o ? o->As<RE::TESObjectWEAP>() : nullptr;
			};
			if (a_hand == 0)
				used.emplace_back(RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_weapon), false);
			if (a_hand >= 1)
				used.emplace_back(held(true), true);
			if (a_hand == 2 && (held(false) != held(true) || PAD::Settings::Get().perCopy))
				used.emplace_back(held(false), false);
			if (a_hand == 1 && !used.front().first)  // nothing in the left hand after all: the weapon given
				used.front() = { RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_weapon), false };
			// 0.20.1: the game says a two-handed weapon is in both hands: it was counted twice
			const auto twoHanded = [](RE::TESObjectWEAP* w) { return w && (w->GetWeaponType() == RE::WEAPON_TYPE::kTwoHandSword || w->GetWeaponType() == RE::WEAPON_TYPE::kTwoHandAxe); };
			if (used.size() > 1 && twoHanded(used[0].first) && used[0].first == used[1].first)
				used.pop_back();
			for (auto& [w, left] : used)
				left = left && !twoHanded(w);
			for (auto& [w, left] : used)
				if (w)
					PAD::Weapons::OnStrike(attacker, w, met, a_power, left);
			if (PAD::Settings::Get().debugLog && attacker && attacker->IsPlayerRef()) {
				// 0.18.0: which hand, which weapon: to settle "the left hand's weapon is not counted"
				auto name = [](RE::TESObjectWEAP* w) { return w ? w->GetName() : "-"; };
				std::string took;
				for (auto& [w, left] : used)
					took += std::string(took.empty() ? "" : " + ") + name(w);
				logger::info("strike: your {} hand{}; right '{}', left '{}'; counted: {}", a_hand == 2 ? "both" : a_hand == 1 ? "left" : "right", a_hand == 2 ? "s" : "",
					name(held(false)), name(held(true)), took);
			}
			if (a_parry == Parry::kWeapon)
				PAD::Weapons::OnParry(victim, a_power);
		});
	}

	// 0.16.3: an arrow hit: the bow that shot it wears a little
	void ShotTask(RE::FormID a_attacker, RE::FormID a_bow)
	{
		if (!PAD::Settings::Get().weaponWear || !PAD::Settings::Get().bowWear || !a_attacker || !a_bow)
			return;
		SKSE::GetTaskInterface()->AddTask([=]() {
			PAD::Weapons::OnShot(RE::TESForm::LookupByID<RE::Actor>(a_attacker), RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_bow));
		});
	}

#ifdef PAD_WITH_CIF
	void OnPostHit(const std::string, const CIF_API::Interface_V1::RuntimeHitContext a_ctx)
	{
		if (!a_ctx.victimFormID || PAD::Settings::Get().hitSource == 1)
			return;  // iHitSource=1: the game's hit event counts the blows, not this (no blow counted twice)
		using F = CIF_API::Interface_V1::Filter;
		// 0.15.0: a spell is no blow (a fire bolt would have left a mace's dent): ElementSink sees to it
		if (a_ctx.weaponType == F::WeaponType::kMagic || (a_ctx.magicItemFormID && !a_ctx.weaponFormID))
			return;
		PAD::Wear::Blow b;
		b.position = a_ctx.hitPosition;
		b.direction = a_ctx.hitDirection;
		b.power = a_ctx.attack == F::AttackFilter::kPower;
		b.blocked = a_ctx.blocked != F::BlockedFilter::kNo && a_ctx.blocked != F::BlockedFilter::kAny;
		b.source = "CIF";
		b.weapon = a_ctx.weaponFormID;
		b.attacker = a_ctx.attackerFormID;  // 0.32.0: a creature's blow is shaped by what it is
		switch (a_ctx.weaponType) {  // step 12
		case F::WeaponType::kOneHandMace:
		case F::WeaponType::kTwoHandMace:
		case F::WeaponType::kHandToHand:
			b.weaponKind = 1;
			break;
		case F::WeaponType::kOneHandSword:
		case F::WeaponType::kTwoHandSword:
		case F::WeaponType::kOneHandAxe:
		case F::WeaponType::kTwoHandAxe:
		case F::WeaponType::kDagger:
		case F::WeaponType::kBeast:
			b.weaponKind = 2;
			// 0.32.0 (idea 1): the axe and the dagger mark otherwise
			b.edge = a_ctx.weaponType == F::WeaponType::kOneHandAxe || a_ctx.weaponType == F::WeaponType::kTwoHandAxe ? 1 : a_ctx.weaponType == F::WeaponType::kDagger ? 2 : 0;
			break;
		case F::WeaponType::kRanged:
			b.weaponKind = 3;
			break;
		default:
			break;
		}
		const auto victim = a_ctx.victimFormID;
		// 0.18.0: a creature struck on its own skin (trial, [Pieces] bCreatures)
		auto armor = a_ctx.armorFormID ? a_ctx.armorFormID : PAD::Settings::Get().creatures ? a_ctx.victimSkinFormID : RE::FormID{ 0 };
		// 0.18.0: the hand: both when Core Impact Framework says so; left when it or the game's own attack data does
		const int  hand = a_ctx.source == F::SourceFilter::kDualHand ? 2 : a_ctx.source == F::SourceFilter::kLeftHand || LeftAttack(a_ctx.attackerFormID) ? 1 : 0;
		if (a_ctx.weaponType != F::WeaponType::kRanged)
			b.swing = SwingOf(a_ctx.attackerFormID, hand == 1, b.position, b.direction, &b.swingHow);
		if (a_ctx.weaponType == F::WeaponType::kRanged)
			ShotTask(a_ctx.attackerFormID, a_ctx.weaponFormID);
		// 0.30.6: Armour Zones knows what was struck, and where
		const auto struck = b.blocked ? std::nullopt : PAD::Zones::Take(victim);
		if (struck) {
			b.position = struck->at;
			b.placed = true;
			armor = struck->bare ? 0 : struck->piece ? struck->piece : armor;
		}
		if (a_ctx.attack != F::AttackFilter::kBash && a_ctx.weaponType != F::WeaponType::kRanged && a_ctx.weaponType != F::WeaponType::kMagic)
			StrikeTask(a_ctx.attackerFormID, a_ctx.weaponFormID, victim, armor,
				a_ctx.blocked == F::BlockedFilter::kShieldHeavy || a_ctx.blocked == F::BlockedFilter::kShieldLight ? Parry::kShield :
				a_ctx.blocked == F::BlockedFilter::kWeapon                                                        ? Parry::kWeapon :
																												   Parry::kNo,
				b.power,
				hand);
		if (a_ctx.blocked == F::BlockedFilter::kShieldHeavy || a_ctx.blocked == F::BlockedFilter::kShieldLight) {
			// the shield takes the blow, not the armour behind it
			const bool         power = b.power;
			const RE::NiPoint3 dir = b.direction, at = b.position;
			const int          kind = b.weaponKind;
			SKSE::GetTaskInterface()->AddTask([victim, power, dir, at, kind]() {
				const bool known = at.x != 0.0f || at.y != 0.0f || at.z != 0.0f;
				PAD::Wear::OnShieldBlock(RE::TESForm::LookupByID<RE::Actor>(victim), power, dir, known ? &at : nullptr, kind);
			});
			return;
		}
		if (!armor)
			return;
		if (b.position.x == 0.0f && b.position.y == 0.0f && b.position.z == 0.0f)
			return;
		SKSE::GetTaskInterface()->AddTask([b, victim, armor]() mutable {
			b.victim = RE::TESForm::LookupByID<RE::Actor>(victim);
			b.armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(armor);
			PAD::Wear::OnBlow(b);
		});
	}

	void OnPreHit(const std::string, RE::HitData& a_hit)
	{
		auto victim = a_hit.target.get();
		if (!victim)
			return;
		// 0.30.1: an arrow or a bolt (not a blow with the bow itself)
		const auto kind = a_hit.weapon ? a_hit.weapon->GetWeaponType() : RE::WEAPON_TYPE::kHandToHandMelee;
		const bool arrow = (kind == RE::WEAPON_TYPE::kBow || kind == RE::WEAPON_TYPE::kCrossbow) && !a_hit.flags.any(RE::HitData::Flag::kBash);
		float      m = PAD::Wear::ProtectionMult(victim.get(), a_hit.hitPosition, arrow);
		if (auto attacker = a_hit.aggressor.get(); attacker && a_hit.weapon)
			m *= PAD::Weapons::DamageMult(attacker->GetFormID(), a_hit.weapon->GetFormID(), LeftAttack(attacker->GetFormID()));  // 0.12.0: a worn or snapped weapon
		if (m != 1.0f) {
			a_hit.totalDamage *= m;
			a_hit.physicalDamage *= m;
			PAD::Zones::NoteOurs(a_hit, m);
			if (PAD::Settings::Get().debugLog)
				logger::info("protection: {} takes x{:.2f} ({:.1f} damage)", victim->GetDisplayFullName(), m, a_hit.totalDamage);
		}
	}

	void ConnectCIF()
	{
		g_cif = static_cast<CIF_API::Interface_V1*>(CIF_API::GetAPI(CIF_API::InterfaceVersion::V2));
		if (!g_cif) {
			logger::warn("Core Impact Framework not found - blows are read from the game itself (step 15; no extra damage on bare zones)");
			return;
		}
		logger::info("Core Impact Framework API {}", g_cif->GetVersion().string("."));
		g_cif->RegisterPostHitCallback("ProceduralArmorDestructionENB_Wear", 0, OnPostHit);
		g_cif->RegisterPreHitCallback("ProceduralArmorDestructionENB_Bare", 0, OnPreHit);
		g_cif->RegisterPreHitCallback("ProceduralArmorDestructionENB_Before", 1, [](const std::string, RE::HitData& a_hit) { PAD::Zones::NoteBefore(a_hit); });  // 0.30.6: just before Armour Zones' armour system (0)
	}
#else
	void ConnectCIF()
	{
		logger::info("built without Core Impact Framework (no GPL code): blows are read from the game");
	}
#endif

	// step 15: blows read from the game itself, without Core Impact Framework (its interface is what ties the plugin to
	// the GPL). The game says who hit whom, with what, power attack or blocked; the target's last hit data gives the place
	// and the direction; which piece was hit is ours to find (PieceAt). Without CIF there is no "before the blow"
	// callback: the extra damage on bare or worn zones is not applied in that mode.
	bool UseGameHits()
	{
#ifndef PAD_WITH_CIF
		return true;  // built without CIF: the game is the only source, whatever iHitSource says
#else
		const int src = PAD::Settings::Get().hitSource;
		return src == 1 || (src == 0 && !g_cif);
#endif
	}

	class HitSink : public RE::BSTEventSink<RE::TESHitEvent>
	{
	public:
		static HitSink* Get()
		{
			static HitSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent* a_event, RE::BSTEventSource<RE::TESHitEvent>*) override
		{
			if (a_event && a_event->target && a_event->target->IsPlayerRef() && a_event->cause && !a_event->cause->IsPlayerRef())
				PAD::Kit::OnHit();  // 0.35.0: the work is interrupted
			if (!a_event || !a_event->target || !UseGameHits())
				return RE::BSEventNotifyControl::kContinue;
			auto victim = a_event->target->As<RE::Actor>();
			if (!victim)
				return RE::BSEventNotifyControl::kContinue;
			auto weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_event->source);
			// 0.8.9 (code review): only blows of weapons and arrows. A spell's bolt also has a projectile (a fire bolt would have
			// counted as an arrow), and a staff's spell has the staff as its source (it would have counted as a mace).
			auto proj = a_event->projectile ? RE::TESForm::LookupByID<RE::BGSProjectile>(a_event->projectile) : nullptr;
			if (weapon && weapon->GetWeaponType() == RE::WEAPON_TYPE::kStaff)
				return RE::BSEventNotifyControl::kContinue;
			if (proj ? !proj->IsArrow() : !weapon)
				return RE::BSEventNotifyControl::kContinue;  // a spell, a trap: not a blow on armour
			{
				// the game sends one hit event per thing a blow applies (the weapon, its enchantment, a poison): one blow
				// counts once (same victim, same source, within 0.1 s)
				static std::mutex                                                            lock;
				static std::unordered_map<RE::FormID, std::pair<RE::FormID, std::int64_t>> last;
				const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
				std::scoped_lock l(lock);
				auto& prev = last[victim->GetFormID()];
				if (prev.first == a_event->source && now - prev.second < 100)
					return RE::BSEventNotifyControl::kContinue;
				prev = { a_event->source, now };
				if (last.size() > 512)
					last.clear();
			}
			PAD::Wear::Blow b;
			b.power = a_event->flags.any(RE::TESHitEvent::Flag::kPowerAttack);
			b.blocked = a_event->flags.any(RE::TESHitEvent::Flag::kHitBlocked);
			b.source = "game";
			b.weapon = a_event->source;
			if (weapon) {
				switch (weapon->GetWeaponType()) {
				case RE::WEAPON_TYPE::kHandToHandMelee:
				case RE::WEAPON_TYPE::kOneHandMace:
					b.weaponKind = 1;
					break;
				case RE::WEAPON_TYPE::kTwoHandAxe:
					b.weaponKind = weapon->HasKeywordString("WeapTypeWarhammer") ? 1 : 2;
					b.edge = b.weaponKind == 2 ? 1 : 0;  // 0.32.0: a battleaxe
					break;
				case RE::WEAPON_TYPE::kOneHandAxe:
					b.weaponKind = 2;
					b.edge = 1;
					break;
				case RE::WEAPON_TYPE::kOneHandDagger:
					b.weaponKind = 2;
					b.edge = 2;
					break;
				case RE::WEAPON_TYPE::kBow:
				case RE::WEAPON_TYPE::kCrossbow:
					b.weaponKind = 3;
					break;
				case RE::WEAPON_TYPE::kStaff:
					b.weaponKind = 1;
					break;
				default:
					b.weaponKind = 2;
					break;
				}
			} else {
				b.weaponKind = 3;  // a projectile with no weapon form: an arrow or a bolt
			}
			const auto id = victim->GetFormID();
			const auto attacker = a_event->cause ? a_event->cause->GetFormID() : RE::FormID{ 0 };
			const bool arrow = proj != nullptr;
			if (arrow && weapon && (weapon->GetWeaponType() == RE::WEAPON_TYPE::kBow || weapon->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow))
				ShotTask(attacker, weapon->GetFormID());
			if (b.blocked && !arrow)
				StrikeTask(attacker, b.weapon, id, 0, victim->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kShield) ? Parry::kShield : Parry::kWeapon, b.power);
			if (b.blocked) {
				// blocked with a shield: the shield takes it (as on the CIF side)
				const bool power = b.power;
				const int  kind = b.weaponKind;
				SKSE::GetTaskInterface()->AddTask([id, power, kind]() {
					auto v = RE::TESForm::LookupByID<RE::Actor>(id);
					auto shield = v ? v->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kShield) : nullptr;
					if (shield) {
						auto process = v->GetActorRuntimeData().currentProcess;
						auto hit = process && process->middleHigh ? process->middleHigh->lastHitData : nullptr;
						PAD::Wear::OnShieldBlock(v, power, hit ? hit->hitDirection : RE::NiPoint3(), hit ? &hit->hitPosition : nullptr, kind);
					}
				});
				if (victim->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kShield))
					return RE::BSEventNotifyControl::kContinue;
			}
			const bool left = LeftAttack(attacker);
			const auto struck = b.blocked ? std::nullopt : PAD::Zones::Take(id);  // 0.30.6
			SKSE::GetTaskInterface()->AddTask([b, id, attacker, arrow, left, struck]() mutable {
				auto v = RE::TESForm::LookupByID<RE::Actor>(id);
				auto process = v ? v->GetActorRuntimeData().currentProcess : nullptr;
				auto hit = process && process->middleHigh ? process->middleHigh->lastHitData : nullptr;
				const bool placed = hit && !(hit->hitPosition.x == 0.0f && hit->hitPosition.y == 0.0f && hit->hitPosition.z == 0.0f);
				if (!v || !v->Is3DLoaded())
					return;
				b.victim = v;
				b.attacker = attacker;  // 0.32.0
				if (placed) {
					b.position = hit->hitPosition;
					b.direction = hit->hitDirection;
				} else {
					// 0.16.1: the game kept no place for
					// the hit. 0.17.0 (plan 2, point 1): the blow lands anywhere on the side facing the attacker, every part of the
					// body by its surface (Spots.h: trunk, thighs, calves, arms, forearms, hands, feet, head); before, only the
					// trunk, shoulders, upper arms and thighs could be hit.
					auto         a = RE::TESForm::LookupByID<RE::Actor>(attacker);
					RE::NiPoint3 toward = a ? a->GetPosition() - v->GetPosition() : RE::NiPoint3(0, 1, 0);
					toward.z = 0.0f;
					if (toward.Length() < 1e-3f)
						toward = RE::NiPoint3(0, 1, 0);
					toward.Unitize();
					const char* part = "?";
					if (!PAD::Wear::SpotOnBody(v, toward, false, b.position, &part))
						return;
					b.direction = toward * -1.0f;
					static int told = 0;
					if (PAD::Settings::Get().debugLog && told++ < 5)
						logger::info("hits: the game kept no place for a hit on {} - placed on the {} facing the attacker", v->GetDisplayFullName(), part);
				}
				// step 15: without CIF's "before the blow", the extra damage on bare or worn zones is taken right after it
				if (placed && PAD::Settings::Get().gameHitsExtraDamage && hit->totalDamage > 0.0f && !v->IsDead()) {
					const float m = PAD::Wear::ProtectionMult(v, b.position, arrow);
					// 0.8.9 (code review): our extra never kills. Health taken by a plugin has no killer: no kill credit, no
					// bounty, an essential actor not sent to bleed out. The game's own blow does the killing.
					const float health = v->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
					if (m > 1.0f && health > 1.0f) {
						const float extra = (std::min)(hit->totalDamage * (m - 1.0f), health - 1.0f);
						v->AsActorValueOwner()->DamageActorValue(RE::ActorValue::kHealth, extra);
						if (PAD::Settings::Get().debugLog)
							logger::info("protection (game hits): {} takes {:.1f} more (x{:.2f})", v->GetDisplayFullName(), extra, m);
					}
				}
				if (!arrow)
					b.swing = SwingOf(attacker, left, b.position, b.direction, &b.swingHow);
				if (struck) {
					b.position = struck->at;
					b.placed = true;
				}
				b.armor = struck && struck->bare ? nullptr : struck && struck->piece ? RE::TESForm::LookupByID<RE::TESObjectARMO>(struck->piece) : PAD::Wear::PieceAt(v, b.position);
				if (!b.blocked && !arrow)
					StrikeTask(attacker, b.weapon, id, b.armor ? b.armor->GetFormID() : 0, Parry::kNo, b.power, left ? 1 : 0);
				if (!b.armor)
					return;  // nothing worn there
				PAD::Wear::OnBlow(b);
			});
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.15.1: Element.h's answer for an effect, asked once; corrections in ProceduralArmorDestructionENB_Spells.ini. Any thread
	int ElementOf(RE::EffectSetting* a_effect)
	{
		static std::mutex                          lock;
		static std::unordered_map<RE::FormID, int> known;
		static const auto                          fixes = []() {
            std::ifstream     f("Data\\SKSE\\Plugins\\ProceduralArmorDestructionENB_Spells.ini", std::ios::binary);
            const std::string text{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
            auto              out = PAD::Element::ReadFixes(text);
            logger::info("spells: {} correction(s) by hand", out.size());
            return out;
		}();
		std::scoped_lock l(lock);
		auto [it, fresh] = known.try_emplace(a_effect->GetFormID(), 0);
		if (fresh) {
			std::string words;
			a_effect->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
				const char* id = a_kw ? a_kw->GetFormEditorID() : nullptr;
				words += std::string(id ? id : "") + " ";
				return RE::BSContainer::ForEachResult::kContinue;
			});
			const auto* file = a_effect->GetFile(0);
			const char* name = a_effect->GetFullName();
			it->second = PAD::Element::Of(static_cast<int>(a_effect->data.resistVariable), name ? name : "", words, file ? file->GetFilename() : "", fixes);
			if (PAD::Settings::Get().debugLog)
				logger::info("spells: '{}' of {} [{}]: {}", name ? name : "", file ? file->GetFilename() : "?", words,
					std::ranges::find(PAD::Element::kNames, it->second, [](auto& p) { return p.second; })->first);
		}
		return it->second;
	}

	// 0.15.0: fire, frost and lightning, from any spell, shout, breath or enchantment
	class ElementSink : public RE::BSTEventSink<RE::TESMagicEffectApplyEvent>
	{
	public:
		static ElementSink* Get()
		{
			static ElementSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
		{
			if (!a_event || !a_event->target)
				return RE::BSEventNotifyControl::kContinue;
			auto effect = RE::TESForm::LookupByID<RE::EffectSetting>(a_event->magicEffect);
			// 0.30.0: the change into a werewolf or a vampire lord begins (its effect, while the armour is still worn)
			if (effect && (effect->GetArchetype() == RE::EffectSetting::Archetype::kWerewolf || effect->GetArchetype() == RE::EffectSetting::Archetype::kVampireLord))
				if (auto who = a_event->target->As<RE::Actor>()) {
					const auto id = who->GetFormID();
					SKSE::GetTaskInterface()->AddTask([id]() { PAD::Wear::OnBeastChange(RE::TESForm::LookupByID<RE::Actor>(id)); });
					return RE::BSEventNotifyControl::kContinue;
				}
			if (!PAD::Settings::Get().spells)
				return RE::BSEventNotifyControl::kContinue;
			auto victim = a_event->target->As<RE::Actor>();
			if (!effect || !victim || !effect->IsHostile() ||
				(effect->data.primaryAV != RE::ActorValue::kHealth && effect->data.secondaryAV != RE::ActorValue::kHealth))
				return RE::BSEventNotifyControl::kContinue;  // only what wounds
			const int element = ElementOf(effect);
			if (!element)
				return RE::BSEventNotifyControl::kContinue;
			const auto id = victim->GetFormID(), by = a_event->caster ? a_event->caster->GetFormID() : RE::FormID{ 0 }, what = a_event->magicEffect;
			SKSE::GetTaskInterface()->AddTask([id, by, what, element]() {
				auto v = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!v)
					return;
				float force = 15.0f;  // when the effect is already over
				if (auto list = v->AsMagicTarget()->GetActiveEffectList())
					for (auto* e : *list)
						if (e && e->GetBaseObject() && e->GetBaseObject()->GetFormID() == what)
							// as it was cast: what is resisted is worked out for the piece, not for the body (0.15.2)
						{
							// 0.19.0: one that lasts (a poison, a burn) does its work over its time
							const float lasts = e->effect ? static_cast<float>(e->effect->effectItem.duration) : e->duration;
							force = (std::max)(force, std::fabs(e->effect ? e->effect->effectItem.magnitude : e->magnitude) * std::sqrt(std::clamp(lasts, 1.0f, 12.0f)));
						}
				PAD::Wear::OnElement(v, RE::TESForm::LookupByID<RE::Actor>(by), element, force);
			});
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// step 12: the player's guard going up
	class GuardSink : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
	{
	public:
		static GuardSink* Get()
		{
			static GuardSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* a_event, RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
		{
			if (a_event && (a_event->tag == "blockStart" || a_event->tag == "blockStartOut"))
				PAD::Wear::NoteBlockStart();
			if (a_event)
				PAD::Kit::OnGraphEvent(a_event->tag.c_str());  // 0.35.0
			// 0.17.1 (plan 2, point 16): an arrow or bolt let go (in the game's behaviour files: plugin\work\vanilla_behaviors)
			if (a_event && a_event->tag == "arrowRelease")
				SKSE::GetTaskInterface()->AddTask([]() { PAD::Weapons::OnRelease(RE::PlayerCharacter::GetSingleton()); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};
	void WatchGuard()
	{
		if (auto player = RE::PlayerCharacter::GetSingleton()) {
			player->RemoveAnimationGraphEventSink(GuardSink::Get());
			player->AddAnimationGraphEventSink(GuardSink::Get());
		}
	}

	class InputSink : public RE::BSTEventSink<RE::InputEvent*>
	{
	public:
		static InputSink* Get()
		{
			static InputSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			const int key = PAD::Settings::Get().testKey;
			const int repair = PAD::Settings::Get().repairKey;
			if (!a_events)
				return RE::BSEventNotifyControl::kContinue;
			for (auto e = *a_events; e; e = e->next) {
				auto button = e->AsButtonEvent();
				if (button && button->IsDown())
					PAD::Kit::OnButton(*button);  // 0.36.0
				// 0.18.0: Activate with nothing under the crosshair: a broken piece lying there
				if (button && button->IsDown() && PAD::Settings::Get().salvage) {
					static const RE::BSFixedString kActivate{ "Activate" };
					if (button->QUserEvent() == kActivate) {
						auto* pick = RE::CrosshairPickData::GetSingleton();
						auto* screen = RE::UI::GetSingleton();
						if (pick && !pick->GetActiveTarget().get() && screen && !screen->GameIsPaused() && !screen->IsMenuOpen(RE::Console::MENU_NAME) && !screen->IsMenuOpen(RE::DialogueMenu::MENU_NAME))
							SKSE::GetTaskInterface()->AddTask([]() { PAD::Wear::Salvage(); });
					}
				}
				if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !button->IsDown())
					continue;
				const int code = static_cast<int>(button->GetIDCode());
				if (auto ui0 = RE::UI::GetSingleton(); ui0 && !ui0->GameIsPaused() && !ui0->IsMenuOpen(RE::Console::MENU_NAME) && PAD::React::OnKey(static_cast<std::uint32_t>(code)))
					continue;  // 0.30.0: the blacksmith's offer (without SkyPrompt)
				const int field = PAD::Settings::Get().fieldRepairKey;
				if ((key <= 0 || code != key) && (repair <= 0 || code != repair) && (field <= 0 || code != field))
					continue;
				auto ui = RE::UI::GetSingleton();
				if (ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME)))
					continue;
				if (field > 0 && code == field) {
					SKSE::GetTaskInterface()->AddTask([]() { PAD::Wear::FieldRepair(); });
					continue;
				}
				// 0.9.3: Shift + the test key repairs (F7, the old repair key, was taken by another mod)
				const bool shift = (::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
				if (code == key && !shift)
					SKSE::GetTaskInterface()->AddTask([]() { PAD::Wear::TestBlowOnPlayer(); });
				else
					SKSE::GetTaskInterface()->AddTask([]() { PAD::Wear::RepairPlayer(); });
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.33.0: the player is not updated behind that menu, so nobody put back what the game switches off.
	// While it is open, a clock of its own asks for it ten times a second, on the game's thread
	void WatchRaceMenu(bool a_open)
	{
		static std::atomic<bool> open{ false }, running{ false }, asked{ false };
		open = a_open;
		if (!a_open || running.exchange(true))
			return;
		std::thread([]() {
			while (open) {
				std::this_thread::sleep_for(100ms);
				if (!asked.exchange(true))  // never two waiting
					SKSE::GetTaskInterface()->AddTask([]() {
						asked = false;
						if (auto* player = RE::PlayerCharacter::GetSingleton(); open && player && player->Is3DLoaded())
							PAD::Cut::KeepDrawn(6);
					});
			}
			running = false;
		}).detach();
	}

	// the player sits at the armour table or the forge
	class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
	{
	public:
		static MenuSink* Get()
		{
			static MenuSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (a_event && a_event->menuName == RE::RaceSexMenu::MENU_NAME) {  // 0.32.7
				SKSE::GetTaskInterface()->AddTask([]() { PAD::Cut::EquipmentChanged(0x14); });
				WatchRaceMenu(a_event->opening);
			}
			if (a_event && !a_event->opening && a_event->menuName == RE::InventoryMenu::MENU_NAME)
				PAD::Kit::Look();  // 0.36.2
			if (!a_event || !a_event->opening || a_event->menuName != RE::CraftingMenu::MENU_NAME)
				return RE::BSEventNotifyControl::kContinue;
			SKSE::GetTaskInterface()->AddTask([]() {
				auto player = RE::PlayerCharacter::GetSingleton();
				if (!player)
					return;
				auto ref = player->GetOccupiedFurniture().get();
				auto base = ref ? ref->GetBaseObject() : nullptr;
				auto furn = base ? base->As<RE::TESFurniture>() : nullptr;
				if (!furn)
					return;
				using B = RE::TESFurniture::WorkBenchData::BenchType;
				if (PAD::Settings::Get().repairByImprove) {
					PAD::Smith::OnBench();  // 0.27.4: what the improve menu does not show is mended at once; then what Improve will mend first
					return;  // 0.27.0: mended by hand, with Improve (Smith.cpp)
				}
				if (furn->workBenchData.benchType == B::kSmithingArmor) {
					PAD::Wear::RepairAtBench(false);
				} else if (furn->HasKeywordString("CraftingSmithingForge")) {
					PAD::Wear::RepairAtBench(true);
					PAD::Weapons::RepairAtBench(true);
				} else if (furn->HasKeywordString("CraftingSmithingSharpeningWheel")) {
					PAD::Weapons::RepairAtBench(false);
				}
			});
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.32.7: SKSE says that someone's 3D was made again (RaceMenu, a mod's QueueNiNodeUpdate): the bodies lent to it are made again too
	class NodeSink : public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>
	{
	public:
		static NodeSink* Get()
		{
			static NodeSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const SKSE::NiNodeUpdateEvent* a_event, RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*) override
		{
			if (a_event && a_event->reference)
				SKSE::GetTaskInterface()->AddTask([id = a_event->reference->GetFormID()]() { PAD::Cut::EquipmentChanged(id); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// a destroyed piece put on again comes off at once
	class EquipSink : public RE::BSTEventSink<RE::TESEquipEvent>
	{
	public:
		static EquipSink* Get()
		{
			static EquipSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override
		{
			if (!a_event || !a_event->actor)
				return RE::BSEventNotifyControl::kContinue;
			const auto actor = a_event->actor->GetFormID();
			const auto item = a_event->baseObject;
			SKSE::GetTaskInterface()->AddTask([actor, item]() {  // 0.32.7
				if (RE::TESForm::LookupByID<RE::TESObjectARMO>(item))
					PAD::Cut::EquipmentChanged(actor);
			});
			if (!a_event->equipped) {  // 0.30.10: taken off: the body lent under it goes with it
				SKSE::GetTaskInterface()->AddTask([actor, item]() { PAD::Cut::TakenOff(RE::TESForm::LookupByID<RE::Actor>(actor), RE::TESForm::LookupByID<RE::TESObjectARMO>(item)); });
				return RE::BSEventNotifyControl::kContinue;
			}
			// 0.36.0: the old kit, kept with the food, turns into the one that is laid on the ground
			// 0.35.0: the field repair kit, in place of the repair powder of the 0.30.0 (the same item: those of a saved game become kits; optional ProceduralArmorDestruction.esp, ESL): used from the inventory, it mends everything
			if (PAD::Kit::IsItem(item) && a_event->actor->IsPlayerRef()) {  // 0.36.2: clicked in the inventory
				SKSE::GetTaskInterface()->AddTask([]() { PAD::Kit::Take(); });
				return RE::BSEventNotifyControl::kContinue;
			}
			if (PAD::Kit::IsOld(item) && a_event->actor->IsPlayerRef()) {
				SKSE::GetTaskInterface()->AddTask([]() { PAD::Kit::Renew(1); });
				return RE::BSEventNotifyControl::kContinue;
			}
			SKSE::GetTaskInterface()->AddTask([actor, item]() {
				PAD::Wear::OnEquip(RE::TESForm::LookupByID<RE::Actor>(actor), RE::TESForm::LookupByID<RE::TESObjectARMO>(item));
				PAD::Weapons::OnEquip(RE::TESForm::LookupByID<RE::Actor>(actor), RE::TESForm::LookupByID<RE::TESObjectWEAP>(item));  // 0.17.1
			});
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.17.5 (plan 2, point 20): a spell cast (a staff's spell is its enchantment)
	class CastSink : public RE::BSTEventSink<RE::TESSpellCastEvent>
	{
	public:
		static CastSink* Get()
		{
			static CastSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* a_event, RE::BSTEventSource<RE::TESSpellCastEvent>*) override
		{
			if (!a_event || !a_event->object || !a_event->spell || !PAD::Settings::Get().staffWear)
				return RE::BSEventNotifyControl::kContinue;
			const auto who = a_event->object->GetFormID();
			const auto spell = a_event->spell;
			SKSE::GetTaskInterface()->AddTask([who, spell]() { PAD::Weapons::OnCast(RE::TESForm::LookupByID<RE::Actor>(who), spell); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.17.2 (plan 2, point 27): the player woke up
	class SleepSink : public RE::BSTEventSink<RE::TESSleepStopEvent>
	{
	public:
		static SleepSink* Get()
		{
			static SleepSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const RE::TESSleepStopEvent*, RE::BSTEventSource<RE::TESSleepStopEvent>*) override
		{
			SKSE::GetTaskInterface()->AddTask([]() { PAD::Wear::OnWake(); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.36.0: the repair kit on the ground
	class ActivateSink : public RE::BSTEventSink<RE::TESActivateEvent>
	{
	public:
		static ActivateSink* Get()
		{
			static ActivateSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
		{
			if (a_event && a_event->actionRef && a_event->actionRef->IsPlayerRef() && PAD::Kit::IsGround(a_event->objectActivated.get()))
				SKSE::GetTaskInterface()->AddTask([ref = a_event->objectActivated->CreateRefHandle()]() { PAD::Kit::Ask(ref); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// a destroyed piece picked up from the ground
	class ContainerSink : public RE::BSTEventSink<RE::TESContainerChangedEvent>
	{
	public:
		static ContainerSink* Get()
		{
			static ContainerSink s;
			return &s;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
		{
			if (a_event && a_event->oldContainer == 0x14 && a_event->newContainer == 0 && PAD::Kit::IsItem(a_event->baseObj))  // 0.36.0; 0.36.2: looked for, whatever the event says of it
				PAD::Kit::Look();
			if (a_event && a_event->newContainer == 0x14 && PAD::Kit::IsOld(a_event->baseObj))
				SKSE::GetTaskInterface()->AddTask([]() { PAD::Kit::Renew(0); });
			if (!a_event || a_event->oldContainer != 0 || a_event->newContainer == 0)
				return RE::BSEventNotifyControl::kContinue;
			const auto from = a_event->oldContainer, to = a_event->newContainer, item = a_event->baseObj;
			const auto count = a_event->itemCount;
			SKSE::GetTaskInterface()->AddTask([from, to, item, count]() { PAD::Wear::OnContainerChanged(from, to, item, count); });
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// 0.20.0: the game gave a copy of an item another number (it went to another inventory)
	class NumberSink : public RE::BSTEventSink<RE::TESUniqueIDChangeEvent>
	{
	public:
		static NumberSink* Get()
		{
			static NumberSink s;
			return &s;
		}
		RE::BSEventNotifyControl ProcessEvent(const RE::TESUniqueIDChangeEvent* a_event, RE::BSTEventSource<RE::TESUniqueIDChangeEvent>*) override
		{
			if (a_event && a_event->oldUniqueID) {
				const auto e = *a_event;
				SKSE::GetTaskInterface()->AddTask([e]() {
					PAD::Wear::OnCopyRenamed(e.oldBaseID, e.oldUniqueID, e.newBaseID, e.newUniqueID);
					PAD::Weapons::OnCopyRenamed(PAD::CopyBook::Make(e.oldBaseID, e.oldUniqueID), PAD::CopyBook::Make(e.newBaseID, e.newUniqueID));
				});
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// every frame on the main thread: the falling plates
	struct PlayerUpdateHook
	{
		static void thunk(RE::PlayerCharacter* a_this, float a_delta)
		{
			func(a_this, a_delta);
			PAD::Piece::Tick(a_delta);
			PAD::Hair::Tick();
			PAD::Watch::Tick();  // 0.26.0 (idea 22)
			PAD::React::Tick();  // 0.30.0
			PAD::Zones::Tick();  // 0.30.6
			PAD::Cut::KeepDrawn();  // 0.30.10
			PAD::Kit::Tick();  // 0.36.2
		}
		static inline REL::Relocation<decltype(thunk)> func;
	};

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			PAD::ShaderHook::Install(true);
			PAD::Zones::Connect();
			break;
		case SKSE::MessagingInterface::kPostPostLoad:
			PAD::BodyShape::Connect();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			PAD::Text::Load(PAD::Settings::Get().language);
			PAD::React::Init();  // 0.30.0
			PAD::UnderLay::Init();  // 0.32.0
			PAD::Render::InstallHooks();
			{
				REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
				PlayerUpdateHook::func = vtbl.write_vfunc(0xAD, PlayerUpdateHook::thunk);
			}
			PAD::Hair::Install();
			PAD::Smith::Install();  // 0.27.0
			PAD::Rating::Install();
			PAD::Copies::FindSimple();
			PAD::Copies::InstallPrice();
			PAD::Cut::OnLocalReady(PAD::Wear::OnLocalReady);
			PAD::Rigid::OnFell(PAD::Wear::OnRigidFell);
			PAD::Render::SetRefreshTask([]() { PAD::Wear::RebuildDue(); });  // 0.27.8
			ConnectCIF();
			// other mods that work on the same blows or meshes
			{
				// 0.30.1 (a player's list of mods)
				const bool locational = GetModuleHandleA("LocationalDamageAE.dll") != nullptr, accuracy = GetModuleHandleA("Accuracy.dll") != nullptr;
				PAD::Settings::Get().locationalDamageFound = locational || accuracy;
				PAD::Settings::Get().trueArmorFound = GetModuleHandleA("TrueArmorSKSE.dll") != nullptr;
				PAD::Settings::Get().archeryDamageFound = GetModuleHandleA("ArcheryLocationalDamage.dll") != nullptr;
				logger::info("compat: Archery Locational Damage {}", PAD::Settings::Get().archeryDamageFound ? std::format("found (our extra damage x{:.2f} for arrows and bolts)", PAD::Settings::Get().withLocationalDamage) : "not found");
				logger::info("compat: Accuracy {}; TrueArmor {}; Accurate Projectile Collision {}", accuracy ? "found (its damage by zone: fWithLocationalDamage)" : "not found",
					!PAD::Settings::Get().trueArmorFound ? "not found" : PAD::Settings::Get().withTrueArmor ? "found: the loss of worn pieces is counted on the blow" : "found (bWithTrueArmor=0)",
					GetModuleHandleA("AccurateProjectileCollision.dll") ? "found (nothing to change)" : "not found");
			}
			PAD::Zones::Announce();
			logger::info("compat: Locational Damage AE or Accuracy {} (our extra damage x{:.2f}); Flesh and Steel {} (the dead are left to it)",
				PAD::Settings::Get().locationalDamageFound ? "found" : "not found", PAD::Settings::Get().withLocationalDamage,
				GetModuleHandleA("Dismemberment.dll") ? "found" : "not found");
			if (auto input = RE::BSInputDeviceManager::GetSingleton())
				input->AddEventSink(InputSink::Get());
			if (auto ui = RE::UI::GetSingleton())
				ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
			if (auto* nodes = SKSE::GetNiNodeUpdateEventSource())  // 0.32.7
				nodes->AddEventSink(NodeSink::Get());
			if (auto events = RE::ScriptEventSourceHolder::GetSingleton()) {
				events->AddEventSink<RE::TESEquipEvent>(EquipSink::Get());
				events->AddEventSink<RE::TESActivateEvent>(ActivateSink::Get());
				events->AddEventSink<RE::TESTopicInfoEvent>(PAD::React::TopicSink());  // 0.30.1
				events->AddEventSink<RE::TESUniqueIDChangeEvent>(NumberSink::Get());
				events->AddEventSink<RE::TESSleepStopEvent>(SleepSink::Get());
				events->AddEventSink<RE::TESSpellCastEvent>(CastSink::Get());
				events->AddEventSink<RE::TESMagicEffectApplyEvent>(ElementSink::Get());
				events->AddEventSink<RE::TESHitEvent>(HitSink::Get());  // step 15 (used per iHitSource)
			}
			logger::info("hits: {}", UseGameHits() ? "read from the game (TESHitEvent), not from Core Impact Framework" : "from Core Impact Framework");
			if (auto events = RE::ScriptEventSourceHolder::GetSingleton())
				events->AddEventSink<RE::TESContainerChangedEvent>(ContainerSink::Get());
			PAD::Menu::Register();
			PAD::ShaderHook::LogSummary();
			break;
		case SKSE::MessagingInterface::kNewGame:
			PAD::Kit::Clear();
			PAD::Wear::Clear();
			WatchGuard();
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			PAD::Kit::Clear();
			PAD::Wear::Clear();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			PAD::Kit::AfterLoad();  // 0.35.0
			WatchGuard();  // the player's animation graph is rebuilt on load
			PAD::ShaderHook::LogSummary();
			// 0.17.7: once a session
			if (static bool told = false; !told && PAD::ShaderHook::CacheKept()) {
				told = true;
				RE::SendHUDMessage::ShowHUDMessage(PAD::Text::GetOr("ShaderCacheKept",
					"PAD: Community Shaders kept its shader cache, so no wear marks show: clear it (its menu: Clear Shader Cache, or delete Data\\ShaderCache) and restart the game").c_str());
			}
			PAD::Render::LogStats();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	// 0.20.0: Copies.cpp InstallPrice. 0.32.0 (idea 16): the four logs before this one are kept (ProceduralArmorDestructionENB.1.log is the
	// last game's, up to .4.log): the one written before a crash was lost at the next start
	SKSE::Init(a_skse, { .logRotate = 4, .trampoline = true, .trampolineSize = 128 });
	PAD::Settings::Get().Load();
	PAD::Exclusions::Load();
	logger::info("Procedural Armor Destruction ENB 0.3.1 loaded (made from Procedural Armor Destruction 0.37.1)");
	// both editions at once would each cut the same meshes and write the same record in the save: this one stands aside, wholly
	if (GetModuleHandleW(L"ProceduralArmorDestruction.dll") || GetFileAttributesW(L"Data\\SKSE\\Plugins\\ProceduralArmorDestruction.dll") != INVALID_FILE_ATTRIBUTES) {
		logger::error("Procedural Armor Destruction (the Community Shaders edition) is installed too: this ENB edition does NOTHING. Keep only one of the two");
		SKSE::GetMessagingInterface()->RegisterListener([](SKSE::MessagingInterface::Message* a_msg) {
			static bool told = false;
			if ((a_msg->type == SKSE::MessagingInterface::kPostLoadGame || a_msg->type == SKSE::MessagingInterface::kNewGame) && !std::exchange(told, true)) {
				PAD::Text::Load(PAD::Settings::Get().language);
				RE::DebugMessageBox(PAD::Text::GetOr("BothEditions",
					"Procedural Armor Destruction: both editions are installed (Community Shaders and ENB). The ENB one does nothing. Keep only one: ENB's if you play with an ENB.").c_str());
			}
		});
		return true;
	}
	PAD::ShaderHook::Install(false);  // again at kPostLoad if Community Shaders loads after us
	SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
	if (auto ser = SKSE::GetSerializationInterface()) {
		ser->SetUniqueID('PADx');
		ser->SetSaveCallback(PAD::Wear::Save);
		ser->SetLoadCallback(PAD::Wear::Load);
		ser->SetRevertCallback([](SKSE::SerializationInterface*) { PAD::Wear::Clear(); });
	}
	return true;
}
