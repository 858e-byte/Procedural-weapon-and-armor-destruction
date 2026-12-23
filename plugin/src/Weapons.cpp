// Procedural Armor Destruction - weapons wear down with the blows they give, get nicked, then snap (0.12.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only a number is kept for each weapon of each person: its wear. The look comes from it (WeaponCore.h, shown by Rigid.cpp). A
// snapped weapon stays in hand and goes on striking, weaker, until a forge mends it: the item itself is never removed or changed.
#include "Weapons.h"

#include "Copies.h"
#include "Cut.h"
#include "Grade.h"
#include "React.h"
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
			// 0.21.0: what the spells it stopped left (30 at most), and until when the cold makes it brittle
			float        heat = 0.0f, eaten = 0.0f, arc = 0.0f;
			std::int64_t hotMs = 0, coldMs = 0;
			std::int64_t snapMs = 0;  // 0.17.1: when it snapped (0: before this session) - it leaves the hand a moment later
			float        blood = 0.0f;  // 0.26.0 (idea 25): 0..1, the blood dried on it; the grindstone or the forge cleans it
		};

		std::int64_t NowMs() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

		bool Held(RE::Actor* a_actor, const RE::TESObjectWEAP* a_w)
		{
			for (const bool left : { false, true })
				if (auto o = a_actor->GetEquippedObject(left); o && o == a_w)
					return true;
			return false;
		}
		// 0.20.0: one state for each copy: owner (or the inventory it went to), weapon, the copy's number (0: none). Main thread
		using Key = std::tuple<RE::FormID, RE::FormID, Copies::Id>;
		std::map<Key, State> g_state;
		std::set<Copies::Id> g_fresh;  // 0.23.0: numbers given just now, to a copy nothing is known of yet

		// the state of the weapon a_actor holds; a_make: made if there is none (the copy gets its number then)
		State* At(RE::Actor* a_actor, const RE::TESObjectWEAP* a_w, bool a_left, bool a_make)
		{
			const auto who = a_actor->GetFormID(), what = a_w->GetFormID();
			Copies::Id id = 0;
			if (Settings::Get().perCopy) {
				auto* list = Copies::Worn(a_actor, a_w, a_left);
				id = Copies::Of(list);
				if (!id && a_make && (id = Copies::Ensure(a_actor, list)) != 0)
					g_fresh.insert(id);
				if (id) {
					if (auto it = g_state.find({ who, what, id }); it != g_state.end())
						return &it->second;
					// its number did not change hands with it, or a state of before without a number
					for (auto it = g_state.begin(); it != g_state.end(); ++it)
						if (std::get<1>(it->first) == what && (std::get<2>(it->first) == id || (std::get<0>(it->first) == who && !std::get<2>(it->first)))) {
							const State st = it->second;
							g_state.erase(it);
							return &(g_state[{ who, what, id }] = st);
						}
				}
			}
			// 0.23.0 (his test: a worn weapon put in a chest or dropped came back as new): the game dropped its number on the way. A worn copy of
			// the same weapon he no longer carries is that one
			if (Settings::Get().perCopy && a_actor->IsPlayerRef())
				if (auto* list = Copies::Worn(a_actor, a_w, a_left))
					for (auto it = g_state.begin(); it != g_state.end(); ++it) {
						const auto [owner, form, copy] = it->first;
						const bool his = owner == who || !RE::TESForm::LookupByID<RE::Actor>(owner);  // or left in a chest
						if (!his || form != what || !copy || copy == id || it->second.wear <= 0.0f || Copies::Has(a_actor, a_w, copy) || (id && !g_fresh.contains(id)))
							continue;
						const auto now = Copies::Ensure(a_actor, list);
						if (!now)
							break;
						const State st = it->second;
						g_state.erase(it);
						g_fresh.erase(now);
						logger::info("weapon: {} came back without its number: {} is now {}, wear {:.0f}", a_w->GetName(), CopyBook::Number(copy), CopyBook::Number(now), st.wear);
						return &(g_state[{ who, what, now }] = st);
					}
			if (auto it = g_state.find({ who, what, id }); it != g_state.end())
				return &it->second;
			return a_make ? &g_state[{ who, what, id }] : nullptr;
		}

		std::mutex                                         g_lock;  // the two below
		std::map<std::tuple<RE::FormID, RE::FormID, bool>, float> g_mult;  // who, weapon, left hand
		std::vector<std::string>                           g_lines;
		std::vector<Bar>                                   g_bars;  // 0.17.1: the player's, for the menu's bars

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

		// 0.16.3: bows wear down with the arrows that hit; at 100 the string goes (Cut.cpp BowString). 0.17.1: crossbows too
		bool IsBow(const RE::TESObjectWEAP* a_w) { return a_w->GetWeaponType() == RE::WEAPON_TYPE::kBow || a_w->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow; }
		// 0.17.5 (plan 2, point 20): staves wear with the spells they cast; at 100 the shaft snaps
		bool IsStaff(const RE::TESObjectWEAP* a_w) { return a_w->GetWeaponType() == RE::WEAPON_TYPE::kStaff; }

		int KindOf(const RE::TESObjectWEAP* a_w)
		{
			switch (a_w->GetWeaponType()) {
			case RE::WEAPON_TYPE::kStaff:  // 0.17.5: no edge to nick; the shaft snaps as a mace's handle does (work\lab\batons.py)
				return Weapon::kShaft;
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
			if (a_w->formEnchanting && !a_w->templateWeapon && !IsStaff(a_w))  // 0.17.5: every staff is enchanted with no template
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
			std::map<std::tuple<RE::FormID, RE::FormID, bool>, float> mult;
			std::vector<std::string>                                  lines;
			std::vector<Bar>                                          bars;
			std::unordered_map<Copies::Id, Copies::Worth>             worth;
			for (auto& [key, st] : g_state) {
				const auto [who, what, id] = key;
				if (id && s.perCopy && s.priceByWear && st.wear > 1.0f)
					worth[id] = { what, 1.0f - std::clamp(st.broken ? s.priceBroken : s.priceLoss * st.wear / 100.0f, 0.0f, 1.0f) };
				auto actor = RE::TESForm::LookupByID<RE::Actor>(who);
				auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(what);
				if (!actor || !w)
					continue;
				// Simple Degradation lowers the weapon's tempering as it is used: the loss of a worn edge is already its own (the
				// player's weapons only; 0.20.0: when it is switched on, and the menu says so)
				const bool  simple = who == 0x14 && Copies::SimpleRules();
				const float left = st.broken ? s.weaponBrokenDamage : 1.0f - (simple ? 0.0f : s.weaponWornLoss) * st.wear / 100.0f;
				if (s.weaponWear && actor->Is3DLoaded())
					for (const bool hand : { false, true })
						if (auto o = actor->GetEquippedObject(hand); o == w && (!id || Copies::Of(Copies::Worn(actor, w, hand)) == id))
							mult[{ who, what, hand }] = left;
				if (who == 0x14 && st.wear > 0.0f && (!id || Copies::Has(actor, w, id))) {
					lines.push_back(std::format("{}: {:.0f}{}", w->GetName(), st.wear, st.broken ? Text::GetOr("MenuSnapped", " (snapped: a forge can mend it)") : std::string()));
					bars.push_back({ w->GetName(), st.wear, st.broken });
				}
			}
			Copies::Publish(1, std::move(worth));
			std::scoped_lock l(g_lock);
			g_mult = std::move(mult);
			g_lines = std::move(lines);
			g_bars = std::move(bars);
		}

		void Show(RE::Actor* a_actor, RE::TESObjectWEAP* a_w, State& a_st, bool a_left)
		{
			if (IsBow(a_w)) {
				// a bow: no nicks, its string only (the Rigid path is for meshes without bones)
				if (Cut::BowString(a_actor, a_w, Settings::Get().weaponWear && Settings::Get().bowString && a_st.broken))
					a_st.fresh = false;
				return;
			}
			Weapon::Ask ask;
			ask.wear = Settings::Get().weaponWear ? a_st.wear : 0.0f;
			ask.broken = Settings::Get().weaponWear && a_st.broken;
			ask.seed = (a_w->GetFormID() & 0xFFFFFF) * 31u + a_actor->GetFormID() % 1009u + 1u;
			ask.kind = KindOf(a_w);
			{
				// 0.29.2: how its matter breaks
				static std::unordered_map<RE::FormID, int> known;
				auto [t, fresh] = known.try_emplace(a_w->GetFormID(), Weapon::kTough);
				if (fresh) {
					const int g = Grade::OfForm(a_w, 0);
					t->second = g == Grade::kGlass || g == Grade::kStalhrim || g == Grade::kBone ? Weapon::kBrittle : g == Grade::kWood ? Weapon::kWoody :
					            g == Grade::kEbony || g == Grade::kDaedric                         ? Weapon::kHard :
					            g == Grade::kElven || g == Grade::kSilver                          ? Weapon::kSoft :
					                                                                                 Weapon::kTough;
				}
				ask.temper = t->second;
			}
			if (Settings::Get().weaponWear)
				ask.heat = a_st.heat, ask.eaten = a_st.eaten, ask.arc = a_st.arc;
			if (Rigid::ShowWeapon(a_actor, a_w, ask, a_st.fresh, a_left))
				a_st.fresh = false;
		}

		// the wear after it
		float Wear(RE::Actor* a_actor, RE::TESObjectWEAP* a_w, float a_amount, bool a_left)
		{
			const auto& s = Settings::Get();
			auto&       st = *At(a_actor, a_w, a_left, true);
			if (st.broken)
				return st.wear;
			if (st.coldMs > NowMs())
				a_amount *= Settings::Get().weaponBrittle;  // 0.21.0: frozen: each blow given or stopped tells more
			const float before = st.wear;
			st.wear = (std::min)(s.weaponBreak ? 100.0f : 95.0f, st.wear + a_amount);
			const bool bow = IsBow(a_w);
			// 0.20.1 (his wish: one hardly sees that a weapon wears): a word at 30 and at 85 too
			if (before < 30.0f && st.wear >= 30.0f)
				Tell(a_actor, bow ? "BowTired" : "WeaponTired", bow ? "'s string is wearing thin" : " shows its first damage", a_w);
			if (before < 85.0f && st.wear >= 85.0f && st.wear < 100.0f && s.weaponBreak)
				Tell(a_actor, bow ? "BowLast" : "WeaponLast", bow ? "'s string is about to snap!" : " is about to snap!", a_w);
			if (before < 60.0f && st.wear >= 60.0f)
				Tell(a_actor, bow ? "BowWorn" : "WeaponNicked", bow ? "'s string is fraying" : " is badly worn", a_w);
			if (st.wear >= 100.0f) {
				st.broken = true;
				st.fresh = true;
				st.snapMs = NowMs();
				{
					const bool cross = a_w->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow;
					Tell(a_actor, cross ? "CrossbowSnapped" : bow ? "BowSnapped" : "WeaponSnapped", cross ? ": its prod has broken off!" : bow ? "'s string has snapped!" : " has snapped!", a_w);
				}
				if (auto audio = RE::BSAudioManager::GetSingleton(); audio && s.breakSound && a_w->putdownSound) {
					RE::BSSoundHandle h;
					if (audio->GetSoundHandle(h, static_cast<RE::BSISoundDescriptor*>(a_w->putdownSound))) {
						h.SetPosition(a_actor->GetPosition() + RE::NiPoint3(0, 0, 80.0f));
						h.Play();
					}
				}
				React::OnSnapped(a_actor, a_w);
				logger::info("weapon: {} of {} has snapped", a_w->GetName(), a_actor->GetDisplayFullName());
			}
			// the look changes every 4 of wear only (6 up to the 0.20.0)
			if (st.broken || static_cast<int>(before / 4.0f) != static_cast<int>(st.wear / 4.0f))
				Show(a_actor, a_w, st, a_left);
			Publish();
			return st.wear;
		}

		// the hand a_actor holds a_w in: the right one if both
		bool InLeft(RE::Actor* a_actor, const RE::TESObjectWEAP* a_w) { return a_actor->GetEquippedObject(false) != a_w && a_actor->GetEquippedObject(true) == a_w; }
	}

	void OnStrike(RE::Actor* a_attacker, RE::TESObjectWEAP* a_weapon, Met a_met, bool a_power, bool a_left)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !a_attacker || !a_weapon || !a_attacker->Is3DLoaded() || a_attacker->IsDead() || !IsMelee(a_weapon))
			return;
		const bool kept = a_attacker->IsPlayerRef() || a_attacker->IsPlayerTeammate();
		if (!Wear::Counts(a_attacker) || (!kept && !s.weaponEnemies))
			return;
		if (IsProtected(a_attacker, a_weapon)) {
			// 0.18.0: said once per weapon, so that "it is not counted" has its reason in the log
			static std::unordered_set<RE::FormID> told;
			if (a_attacker->IsPlayerRef() && told.insert(a_weapon->GetFormID()).second)
				logger::info("weapon: {} never wears down (an artifact, a quest, bound or unique enchanted weapon)", a_weapon->GetName());
			return;
		}
		static constexpr float kHard[]{ 0.15f, 0.2f, 0.5f, 1.5f, 1.8f, 1.8f, 2.2f };
		float                  d = s.weaponPerHit * kHard[static_cast<int>(a_met)] * Frailty(a_weapon) * (a_power ? s.powerMult : 1.0f) * (kept ? 1.0f : s.weaponEnemyMult);
		d *= 1.0f - 0.4f * std::clamp(a_attacker->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSmithing) / 100.0f, 0.0f, 1.0f);
		const bool  left = a_left ? a_attacker->GetEquippedObject(true) == a_weapon : InLeft(a_attacker, a_weapon);
		const float now = Wear(a_attacker, a_weapon, d, left);
		// 0.26.0 (idea 25): what struck flesh, or through leather and cloth, keeps its blood (more with a power attack): about ten blows cover it
		if (s.weaponBlood && (a_met == Met::kFlesh || a_met == Met::kLeather || a_met == Met::kCloth))
			if (auto* st = At(a_attacker, a_weapon, left, false))
				st->blood = (std::min)(1.0f, st->blood + (a_power ? 0.14f : 0.09f) * (a_met == Met::kFlesh ? 1.0f : 0.6f));
		if (s.debugLog)
			logger::info("weapon: {} of {}{}: +{:.2f} -> {:.1f}", a_weapon->GetName(), a_attacker->GetDisplayFullName(), left ? " (left hand)" : "", d, now);
	}

	bool OnElement(RE::Actor* a_victim, int a_element, float a_force)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !s.weaponSpells || !a_victim || a_element < 4 || a_element > 8)
			return false;
		bool left = false;
		auto held = [&](bool a_left) {
			auto o = a_victim->GetEquippedObject(a_left);
			auto w = o ? o->As<RE::TESObjectWEAP>() : nullptr;
			return w && IsMelee(w) ? w : nullptr;
		};
		auto* w = held(false);
		if (!w)
			w = held(true), left = true;
		if (!w)
			return false;
		const bool kept = a_victim->IsPlayerRef() || a_victim->IsPlayerTeammate();
		if (!Wear::Counts(a_victim) || IsProtected(a_victim, w) || (!kept && !s.weaponEnemies))
			return true;  // it stops the spell, unharmed
		// what its metal stands: fire, frost, lightning, acid, decay
		struct Row
		{
			std::string_view word;
			float            by[5];
		};
		static constexpr Row kRows[]{ { "stalhrim", { 1.8f, 0.0f, 0.6f, 0.6f, 0.4f } }, { "daedric", { 0.2f, 0.5f, 0.6f, 0.2f, 0.2f } }, { "dragonbone", { 0.3f, 0.7f, 0.3f, 0.4f, 0.6f } },
			{ "ebony", { 0.4f, 0.6f, 0.5f, 0.3f, 0.3f } }, { "glass", { 1.0f, 1.6f, 0.3f, 0.2f, 0.5f } }, { "dwarven", { 0.6f, 0.8f, 1.6f, 0.6f, 0.3f } }, { "orcish", { 0.7f, 0.8f, 1.0f, 0.7f, 0.5f } },
			{ "elven", { 1.1f, 0.9f, 1.3f, 0.8f, 0.5f } }, { "silver", { 1.3f, 0.8f, 1.7f, 0.8f, 0.6f } }, { "draugr", { 1.0f, 0.5f, 1.2f, 1.5f, 1.0f } }, { "wood", { 1.8f, 0.5f, 0.3f, 1.0f, 1.3f } },
			{ "iron", { 1.0f, 1.1f, 1.2f, 1.5f, 0.8f } }, { "steel", { 0.9f, 1.0f, 1.3f, 1.1f, 0.7f } } };
		float share = kRows[12].by[a_element - 4];
		if (s.elementByMaterial) {
			std::string words;
			w->ForEachKeyword([&](RE::BGSKeyword* k) {
				std::string id = k ? k->GetFormEditorID() : "";
				std::ranges::transform(id, id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (id.find("material") != std::string::npos)
					words += id + " ";
				return RE::BSContainer::ForEachResult::kContinue;
			});
			for (auto& r : kRows)
				if (words.find(r.word) != std::string::npos) {
					share = r.by[a_element - 4];
					break;
				}
		} else {
			share = 1.0f;
		}
		const float force = a_force * share * s.weaponSpellWear * (kept ? 1.0f : s.weaponEnemyMult);
		if (force <= 0.01f)
			return true;
		auto* st = At(a_victim, w, left, true);
		if (st->broken)
			return true;
		static constexpr float kWears[5]{ 0.8f, 0.6f, 1.8f, 1.4f, 0.4f };
		const auto grow = [&](float& a_v) { a_v = (std::min)(30.0f, a_v + force); };
		const bool was = st->coldMs > NowMs();
		if (a_element == 4)
			grow(st->heat), st->hotMs = NowMs() + 8000, st->coldMs = 0;
		else if (a_element == 5)
			st->hotMs = 0, st->coldMs = 0;  // brittle after this spell, not for its own sake
		else if (a_element == 6)
			grow(st->arc);
		else
			grow(st->eaten);
		const float now = Wear(a_victim, w, force * kWears[a_element - 4], left);
		st = At(a_victim, w, left, false);
		if (st && a_element == 5)
			st->coldMs = NowMs() + 8000;
		if (st)
			Show(a_victim, w, *st, left);
		if (a_victim->IsPlayerRef() && a_element == 5 && !was && st && !st->broken)
			Tell(a_victim, "WeaponFrozen", " is frozen and brittle", w);
		static constexpr const char* kNames[]{ "fire", "frost", "lightning", "acid", "decay" };
		if (s.debugLog)
			logger::info("weapon: {} of {} stopped {}: force {:.2f} (metal x{:.2f}) -> {:.1f}{}", w->GetName(), a_victim->GetDisplayFullName(), kNames[a_element - 4], force, share, now,
				st ? std::format("; heat {:.1f}, eaten {:.1f}, burnt {:.1f}", st->heat, st->eaten, st->arc) : std::string());
		return true;
	}

	void Paint(Render::Snapshot& io_snap)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !(s.weaponSpells || s.weaponLook || s.weaponBlood))
			return;
		// 0.27.1 (his test of the 0.26.0: the blood seen only after a reload, and gone once the weapon was put away and taken again): the copy in hand
		// often had no number yet, or had lost it, and was not matched to its state. What is in each hand now is asked to At, which finds its state
		// as the wear does
		std::set<RE::FormID> who;
		for (auto& [key, st] : g_state)
			who.insert(std::get<0>(key));
		for (const auto person : who) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(person);
			if (!actor || !actor->Is3DLoaded())
				continue;
			for (const bool left : { false, true }) {
				auto* held = actor->GetEquippedObject(left);
				auto* w = held ? held->As<RE::TESObjectWEAP>() : nullptr;
				if (!w || IsBow(w))
					continue;
				auto* found = At(actor, w, left, false);
				if (!found)
					continue;
				const auto& st = *found;
				const auto  now = NowMs();
				// 0.26.0 (ideas 24, 25): its wear and its blood too, not only what spells left
				const bool spells = s.weaponSpells && (st.heat >= 0.5f || st.eaten >= 0.5f || st.arc >= 0.5f || st.coldMs >= now);
				const bool look = s.weaponLook && st.wear >= 20.0f, blood = s.weaponBlood && st.blood >= 0.02f;
				if (!spells && !look && !blood)
					continue;
				Render::WearData d{};
				// the shader's own wear: scuffs, then a flaking finish (Wear.hlsli). 0.27.1 (his test: nothing seen on staves, halberds, javelins at 36):
				// the flaking begins at 0.30 and was 2 % of itself there; a weapon is seen close and small, it shows its wear sooner
				d[0] = look ? std::clamp(0.25f + 1.1f * st.wear / 100.0f, 0.001f, 1.0f) : 0.001f;
				d[2] = static_cast<float>(w->GetFormID() % 997) * 0.731f;
				{
					// 0.29.0 (his wish: dragon bone weapons are not steel): its finer matter, the class stays metal
					static std::unordered_map<RE::FormID, int> known;
					auto [g_, fresh] = known.try_emplace(w->GetFormID(), 0);
					if (fresh) {
						g_->second = Grade::OfForm(w, 0);
						if (s.debugLog)
							logger::info("matter: {}: {}", w->GetName(), Grade::Name(0, g_->second));
					}
					d[1] = Grade::kStep * static_cast<float>(g_->second);
				}
				d[4] = s.noiseScale;
				d[5] = s.dentDepth;
				d[6] = look ? s.scratch : 0.0f;
				d[7] = look ? s.grime : 0.0f;
				if (spells) {
					d[8] = std::clamp(st.eaten / 14.0f, 0.0f, 1.0f);
					d[9] = std::clamp(static_cast<float>(st.hotMs - now) / 8000.0f, 0.0f, 1.0f);
					d[10] = std::clamp(static_cast<float>(st.coldMs - now) / 8000.0f, 0.0f, 1.0f);
					d[11] = std::clamp((st.heat + st.arc) / 16.0f, 0.0f, 1.0f);
				}
				d[12] = blood ? st.blood : 0.0f;  // PADWear[3].x: no blow is listed for a weapon (d[3] = 0), the place is free
				Rigid::EachShown(actor, w, left, [&](RE::BSGeometry* g) {
					io_snap.map[g] = d;
					io_snap.keep.emplace_back(g);
				});
			}
		}
	}

	void OnRelease(RE::Actor* a_shooter)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !s.bowWear || s.bowPerShot <= 0.0f || !a_shooter || !a_shooter->Is3DLoaded() || a_shooter->IsDead())
			return;
		for (const bool left : { false, true }) {
			auto o = a_shooter->GetEquippedObject(left);
			auto w = o ? o->As<RE::TESObjectWEAP>() : nullptr;
			if (!w || !IsBow(w) || IsProtected(a_shooter, w))
				continue;
			float d = s.bowPerShot * Frailty(w);
			d *= 1.0f - 0.4f * std::clamp(a_shooter->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSmithing) / 100.0f, 0.0f, 1.0f);
			const float now = Wear(a_shooter, w, d, left);
			if (s.debugLog)
				logger::info("weapon: shot with {}: +{:.2f} -> {:.1f}", w->GetName(), d, now);
			return;
		}
	}

	void OnCast(RE::Actor* a_caster, RE::FormID a_spell)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !s.staffWear || !a_caster || !a_spell || !a_caster->Is3DLoaded() || a_caster->IsDead())
			return;
		const bool kept = a_caster->IsPlayerRef() || a_caster->IsPlayerTeammate();
		if (!Wear::Counts(a_caster) || (!kept && !s.weaponEnemies))
			return;
		for (const bool left : { false, true }) {
			auto o = a_caster->GetEquippedObject(left);
			auto w = o ? o->As<RE::TESObjectWEAP>() : nullptr;
			if (!w || !IsStaff(w) || IsProtected(a_caster, w))
				continue;
			const auto* ench = w->formEnchanting ? w->formEnchanting : (w->templateWeapon ? w->templateWeapon->formEnchanting : nullptr);
			if (!ench || ench->GetFormID() != a_spell)
				continue;  // the spell is not this staff's (cast by hand, or by the other staff)
			float d = s.staffPerCast * Frailty(w) * (kept ? 1.0f : s.weaponEnemyMult);
			d *= 1.0f - 0.4f * std::clamp(a_caster->AsActorValueOwner()->GetActorValue(RE::ActorValue::kEnchanting) / 100.0f, 0.0f, 1.0f);
			const float now = Wear(a_caster, w, d, left);
			if (s.debugLog)
				logger::info("weapon: staff {} of {}: +{:.2f} -> {:.1f}", w->GetName(), a_caster->GetDisplayFullName(), d, now);
			return;
		}
	}

	void OnShot(RE::Actor* a_attacker, RE::TESObjectWEAP* a_bow)
	{
		const auto& s = Settings::Get();
		if (!s.weaponWear || !s.bowWear || !a_attacker || !a_bow || !IsBow(a_bow) || !a_attacker->Is3DLoaded() || a_attacker->IsDead())
			return;
		if (a_attacker->IsPlayerRef() && s.bowPerShot > 0.0f)
			return;  // 0.17.1: the player's bow wears at every shot (OnRelease), not at every hit
		const bool kept = a_attacker->IsPlayerRef() || a_attacker->IsPlayerTeammate();
		if (!Wear::Counts(a_attacker) || (!kept && !s.weaponEnemies) || IsProtected(a_attacker, a_bow))
			return;
		float d = s.bowPerHit * Frailty(a_bow) * (kept ? 1.0f : s.weaponEnemyMult);
		d *= 1.0f - 0.4f * std::clamp(a_attacker->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSmithing) / 100.0f, 0.0f, 1.0f);
		const float now = Wear(a_attacker, a_bow, d, InLeft(a_attacker, a_bow));
		if (s.debugLog)
			logger::info("weapon: bow {} of {}: +{:.2f} -> {:.1f}", a_bow->GetName(), a_attacker->GetDisplayFullName(), d, now);
	}

	void OnEquip(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon)
	{
		const auto& s = Settings::Get();
		if (!a_actor || !a_weapon || !s.weaponWear || !s.snappedUnusable || !a_actor->IsPlayerRef())
			return;  // 0.20.1: the player only (see Refresh)
		bool refused = false;
		for (const bool left : { false, true }) {
			if (a_actor->GetEquippedObject(left) != a_weapon)
				continue;
			auto* st = At(a_actor, a_weapon, left, false);
			if (!st || !st->broken)
				continue;
			refused = true;
			if (auto eq = RE::ActorEquipManager::GetSingleton())
				eq->UnequipObject(a_actor, a_weapon, Copies::Worn(a_actor, a_weapon, left));
		}
		if (!refused)
			return;
		if (a_actor->IsPlayerRef())
			RE::SendHUDMessage::ShowHUDMessage((std::string(a_weapon->GetName()) + Text::GetOr("WeaponUnusable", ": snapped, it cannot be used until a forge mends it")).c_str());
		if (s.debugLog || a_actor->IsPlayerRef())  // an NPC's AI may take it up again and again: not one line each time
			logger::info("equip refused: {} / {} is snapped", a_actor->GetDisplayFullName(), a_weapon->GetName());
	}

	void OnParry(RE::Actor* a_victim, bool a_power)
	{
		auto held = a_victim ? a_victim->GetEquippedObject(false) : nullptr;
		if (auto w = held ? held->As<RE::TESObjectWEAP>() : nullptr)
			OnStrike(a_victim, w, Met::kWeapon, a_power);
	}

	float DamageMult(RE::FormID a_attacker, RE::FormID a_weapon, bool a_left)
	{
		std::scoped_lock l(g_lock);
		auto             it = g_mult.find({ a_attacker, a_weapon, a_left });
		if (it == g_mult.end())
			it = g_mult.find({ a_attacker, a_weapon, !a_left });
		return it == g_mult.end() ? 1.0f : it->second;
	}

	void SyncNames()
	{
		const auto&          s = Settings::Get();
		std::set<RE::FormID> who{ 0x14 };
		for (auto& [key, st] : g_state)
			who.insert(std::get<0>(key));
		for (auto id : who) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
			if (!actor || !(actor->IsPlayerRef() || actor->IsPlayerTeammate()))
				continue;
			auto inv = actor->GetInventoryChanges();
			if (!inv || !inv->entryList)
				continue;
			for (auto* entry : *inv->entryList) {
				auto* w = entry && entry->object && entry->extraLists ? entry->object->As<RE::TESObjectWEAP>() : nullptr;
				if (!w)
					continue;
				const std::string plain = w->GetName() ? w->GetName() : "";
				const std::string ours[2]{ Text::F("NameDamaged", plain), Text::F("NameBroken", plain) };
				for (auto* list : *entry->extraLists) {
					if (!list)
						continue;
					const auto   copy = Copies::Of(list);
					const State* st = nullptr;
					if (auto it = g_state.find({ id, w->GetFormID(), copy }); it != g_state.end() &&
						(copy || list->HasType(RE::ExtraDataType::kWorn) || list->HasType(RE::ExtraDataType::kWornLeft)))
						st = &it->second;
					const std::string want = !s.showStateInName || !s.weaponWear || !st ? "" : st->broken ? ours[1] : st->wear >= 10.0f ? ours[0] : "";
					auto*                  text = list->GetByType<RE::ExtraTextDisplayData>();
					const std::string_view now = text && text->displayName.c_str() ? text->displayName.c_str() : "";
					const bool             mine = !plain.empty() && std::ranges::any_of(ours, [&](auto& n) { return now.starts_with(n); });
					if (want.empty()) {
						if (mine)
							list->RemoveByType(RE::ExtraDataType::kTextDisplayData);
					} else if (!now.starts_with(want) && (!text || now.empty() || mine || now.starts_with(plain + " ("))) {
						if (text)
							list->RemoveByType(RE::ExtraDataType::kTextDisplayData);
						list->SetOverrideName(want.c_str());
					}
				}
			}
		}
	}

	void Refresh()
	{
		g_fresh.clear();
		if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded())
			for (const bool left : { false, true })
				if (auto* o = player->GetEquippedObject(left))
					if (auto* w = o->As<RE::TESObjectWEAP>())
						At(player, w, left, false);  // 0.23.0: one just taken back finds its wear
		const auto& s = Settings::Get();
		std::size_t others = 0;
		for (auto it = g_state.begin(); it != g_state.end();) {
			const auto [who, what, id] = it->first;
			auto actor = RE::TESForm::LookupByID<RE::Actor>(who);
			auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(what);
			const bool here = actor && actor->Is3DLoaded() && !actor->IsDead();
			if (!w || (!Kept(actor) && !here)) {
				// 0.20.0: a numbered copy is remembered: on a body, in a chest, at a merchant's. An enemy gone alive is forgotten
				if (!w || !id || Copies::Forget(id) || (actor && !actor->IsDead() && !here) || ++others > 400) {
					it = g_state.erase(it);
					continue;
				}
				++it;
				continue;
			}
			if (here)
				for (const bool left : { false, true }) {
					const bool held = actor->GetEquippedObject(left) == w;
					if (id ? !held || Copies::Of(Copies::Worn(actor, w, left)) != id : left || !Held(actor, w))
						continue;
					const bool hand = id ? left : InLeft(actor, w);
					Show(actor, w, it->second, hand);
					// 0.17.1 (plan 2, point 19; his wish: "once broken it becomes unusable, like Wuuthrad"): it leaves the hand and
					// cannot be taken up again until a forge mends it (OnEquip)
					// 0.20.1 (his test: draugr that no longer attack): the player's only. An NPC took it up again at once, we took it away again,
					// every second, and it did nothing else. NPCs go on striking with what is left of it, weaker
					if (auto& st = it->second; st.broken && actor->IsPlayerRef() && s.weaponWear && s.snappedUnusable && NowMs() - st.snapMs > 1500)
						if (auto eq = RE::ActorEquipManager::GetSingleton()) {
							eq->UnequipObject(actor, w, Copies::Worn(actor, w, hand));
							if (actor->IsPlayerRef())
								RE::SendHUDMessage::ShowHUDMessage((std::string(w->GetName()) + Text::GetOr("WeaponUnusable", ": snapped, it cannot be used until a forge mends it")).c_str());
							if (s.debugLog || actor->IsPlayerRef())
								logger::info("weapon: {} of {} put away: snapped", w->GetName(), actor->GetDisplayFullName());
						}
				}
			++it;
		}
		Publish();
	}

	std::map<RE::FormID, std::set<std::uint64_t>> Mendable()
	{
		std::map<RE::FormID, std::set<std::uint64_t>> out;
		for (auto& [key, st] : g_state)
			if (std::get<0>(key) == 0x14 && (st.wear >= 1.0f || st.broken || st.heat + st.eaten + st.arc >= 0.5f || st.blood >= 0.02f))
				out[std::get<1>(key)].insert(std::get<2>(key));
		return out;
	}

	int RepairAtBench(bool a_forge, RE::TESObjectWEAP* a_only, const std::set<RE::FormID>* a_skip, std::uint64_t a_copy)
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || !s.weaponWear)
			return 0;
		int mended = 0;
		for (auto& [key, st] : g_state) {
			auto       owner = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key));
			auto       w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(std::get<1>(key));
			const auto id = std::get<2>(key);
			const bool mine = owner == player;
			if (a_only && (!mine || w != a_only || mended))
				continue;
			if (a_only && a_copy && id != a_copy)
				continue;  // 0.30.1: another copy than the line chosen
			if (a_skip && mine && w && a_skip->contains(w->GetFormID()))
				continue;  // 0.27.4: shown in the improve menu: Improve mends it
			if (!owner || !w || (st.wear < 1.0f && st.heat + st.eaten + st.arc < 0.5f && st.blood < 0.02f) ||
				(!mine && !(s.repairFollowers && owner->IsPlayerTeammate() && owner->Is3DLoaded() && owner->GetPosition().GetDistance(player->GetPosition()) <= s.repairFollowerRange)))
				continue;
			if (id ? !Copies::Has(owner, w, id) : PAD::Wear::CountOfItem(owner, w) <= 0)
				continue;
			const std::string whose = mine ? std::string(w->GetName()) : Text::Owner(owner) + w->GetName();
			if (st.broken && !a_forge && !a_only && !a_skip) {  // 0.27.4: nor when the grindstone mends what Improve cannot reach  // 0.27.0: improved at the grindstone by the player, a snapped one is mended too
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
					if (a_only)
						return -1;
					continue;
				}
				player->RemoveItem(mat, need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				paid = Text::F("Paid", need, name);
			}
			st = State{};
			if (owner->Is3DLoaded() && Held(owner, w) && (!id || Copies::Of(Copies::Worn(owner, w, InLeft(owner, w))) == id))
				Show(owner, w, st, InLeft(owner, w));
			RE::SendHUDMessage::ShowHUDMessage(Text::F("Repaired", whose, paid).c_str());
			logger::info("weapon: {} mended at the {}{}", whose, a_forge ? "forge" : "grindstone", paid);
			++mended;
		}
		Publish();
		return mended;
	}

	namespace
	{
		bool Has(RE::Actor* a_who, RE::TESObjectWEAP* a_w, std::uint64_t a_copy) { return a_copy ? Copies::Has(a_who, a_w, a_copy) : Wear::CountOfItem(a_who, a_w) > 0; }
	}

	void List(std::vector<KitCore::Item>& o_items)
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || !s.weaponWear)
			return;
		for (auto& [key, st] : g_state) {
			auto w = std::get<0>(key) == 0x14 ? RE::TESForm::LookupByID<RE::TESObjectWEAP>(std::get<1>(key)) : nullptr;
			if (!w || (st.wear < 1.0f && !st.broken && st.heat + st.eaten + st.arc < 0.5f && st.blood < 0.02f) || !Has(player, w, std::get<2>(key)))
				continue;
			KitCore::Item i;
			i.kind = KitCore::Kind::kWeapon;
			i.gone = i.worst.snapped = st.broken;
			i.worst.how = st.broken ? 230.0f : 1.0f + st.wear;
			const auto t = w->GetWeaponType();
			i.worst.bladed = t == RE::WEAPON_TYPE::kOneHandSword || t == RE::WEAPON_TYPE::kOneHandDagger || t == RE::WEAPON_TYPE::kOneHandAxe || t == RE::WEAPON_TYPE::kTwoHandSword ||
			                 (t == RE::WEAPON_TYPE::kTwoHandAxe && !w->HasKeywordString("WeapTypeWarhammer"));
			i.form = std::get<1>(key);
			i.copy = std::get<2>(key);
			i.name = w->GetName();
			i.percent = st.broken ? 100 : std::clamp(static_cast<int>(std::lround(st.wear)), 0, 100);
			i.units = st.broken ? s.weaponMaterialBroken : st.wear >= 50.0f ? s.weaponMaterialWorn : 0;
			o_items.push_back(std::move(i));
		}
	}

	bool MakeWhole(RE::FormID a_weapon, std::uint64_t a_copy)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_weapon);
		auto it = std::ranges::find_if(g_state, [&](const auto& a_p) { return std::get<0>(a_p.first) == 0x14 && std::get<1>(a_p.first) == a_weapon && std::get<2>(a_p.first) == a_copy; });
		if (!player || !w || it == g_state.end() || !Has(player, w, a_copy))
			return false;
		it->second = State{};
		if (player->Is3DLoaded())
			for (const bool left : { false, true })
				if (player->GetEquippedObject(left) == w && (!a_copy || Copies::Of(Copies::Worn(player, w, left)) == a_copy))
					Show(player, w, it->second, left);
		Publish();
		return true;
	}

	void RepairFree()
	{
		for (auto& [key, st] : g_state)
			if (std::get<0>(key) == 0x14) {
				st = State{};
				auto player = RE::PlayerCharacter::GetSingleton();
				if (auto w = RE::TESForm::LookupByID<RE::TESObjectWEAP>(std::get<1>(key)); w && player && player->Is3DLoaded())
					for (const bool left : { false, true })
						if (player->GetEquippedObject(left) == w)
							Show(player, w, st, left);
			}
		Publish();
	}

	void TestWear()
	{
		const auto s_perCopy = []() { return Settings::Get().perCopy; };  // two of the same: each its own
		// 0.18.0 (his test: "the weapon in my left hand is ignored"): both hands, not the right one only
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		RE::TESObjectWEAP* did = nullptr;
		bool               any = false;
		for (const bool left : { false, true }) {
			auto held = player->GetEquippedObject(left);
			auto w = held ? held->As<RE::TESObjectWEAP>() : nullptr;
			const bool both = w && (w->GetWeaponType() == RE::WEAPON_TYPE::kTwoHandSword || w->GetWeaponType() == RE::WEAPON_TYPE::kTwoHandAxe);
			if (!w || (w == did && (both || !s_perCopy())) || !(IsMelee(w) || IsBow(w) || IsStaff(w)))
				continue;
			any = true;
			did = w;
			if (IsProtected(player, w)) {
				RE::SendHUDMessage::ShowHUDMessage((std::string(w->GetName()) + Text::GetOr("TestProtected", ": unique or quest weapon, it never wears down")).c_str());
				continue;
			}
			logger::info("weapon: test on {} ({} hand): {:.0f}", w->GetName(), left ? "left" : "right", Wear(player, w, 12.0f, left));
		}
		if (!any)
			RE::SendHUDMessage::ShowHUDMessage(Text::GetOr("TestNoWeapon", "PAD test: no melee weapon or bow in your hands").c_str());
	}

	std::vector<std::string> Lines()
	{
		std::scoped_lock l(g_lock);
		return g_lines;
	}

	std::vector<Bar> Bars()
	{
		std::scoped_lock l(g_lock);
		return g_bars;
	}

	void OnCopyRenamed(CopyBook::Id a_old, CopyBook::Id a_new)
	{
		if (!a_old || !a_new || a_old == a_new)
			return;
		for (auto it = g_state.begin(); it != g_state.end(); ++it)
			if (std::get<2>(it->first) == a_old) {
				const auto  what = std::get<1>(it->first);
				const State st = it->second;
				if (Settings::Get().debugLog)
					logger::info("weapon: {:08X}: number {} of {:08X} is now {} of {:08X}", what, CopyBook::Number(a_old), CopyBook::Base(a_old), CopyBook::Number(a_new), CopyBook::Base(a_new));
				g_state.erase(it);
				if (!Copies::Forget(a_old))
					g_state[{ CopyBook::Base(a_new), what, a_new }] = st;
				return;
			}
	}

	void Clear()
	{
		g_state.clear();
		Cut::ClearBows();
		std::scoped_lock l(g_lock);
		g_mult.clear();
		g_lines.clear();
		g_bars.clear();
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		std::vector<std::pair<Key, State>> out;
		for (auto& [key, st] : g_state)
			if ((st.wear > 0.0f || st.heat + st.eaten + st.arc > 0.0f || st.blood > 0.0f) && (std::get<2>(key) || Kept(RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key)))))
				out.emplace_back(key, st);
		if (!a_intfc->OpenRecord('PADW', 4))  // 2 (0.20.0): + the copy's number; 3 (0.21.0): + what spells left; 4 (0.26.0): + its blood
			return;
		a_intfc->WriteRecordData(static_cast<std::uint32_t>(out.size()));
		for (auto& [key, st] : out) {
			a_intfc->WriteRecordData(std::get<0>(key));
			a_intfc->WriteRecordData(std::get<1>(key));
			a_intfc->WriteRecordData(st.wear);
			a_intfc->WriteRecordData(st.broken ? 1u : 0u);
			a_intfc->WriteRecordData(CopyBook::Base(std::get<2>(key)));
			a_intfc->WriteRecordData(static_cast<std::uint32_t>(CopyBook::Number(std::get<2>(key))));
			a_intfc->WriteRecordData(st.heat);
			a_intfc->WriteRecordData(st.eaten);
			a_intfc->WriteRecordData(st.arc);
			a_intfc->WriteRecordData(st.blood);
		}
	}

	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version)
	{
		std::uint32_t n = 0;
		if (a_version < 1 || a_version > 4 || a_intfc->ReadRecordData(n) != sizeof(n))
			return;
		for (std::uint32_t k = 0; k < n && k < 100000; ++k) {
			RE::FormID    actor = 0, weapon = 0, a = 0, w = 0;
			float         wear = 0.0f;
			std::uint32_t broken = 0;
			if (a_intfc->ReadRecordData(actor) != 4 || a_intfc->ReadRecordData(weapon) != 4 || a_intfc->ReadRecordData(wear) != 4 || a_intfc->ReadRecordData(broken) != 4)
				return;
			std::uint32_t base = 0, number = 0;
			if (a_version >= 2 && (a_intfc->ReadRecordData(base) != 4 || a_intfc->ReadRecordData(number) != 4))
				return;
			float left[3]{};
			if (a_version >= 3)
				for (auto& f : left)
					if (a_intfc->ReadRecordData(f) != 4)
						return;
			float blood = 0.0f;
			if (a_version >= 4 && a_intfc->ReadRecordData(blood) != 4)
				return;
			if (!std::isfinite(wear) || !a_intfc->ResolveFormID(actor, a) || !a_intfc->ResolveFormID(weapon, w))
				continue;
			RE::FormID from = 0;
			const auto id = number && number <= 0xFFFF && a_intfc->ResolveFormID(base, from) ? CopyBook::Make(from, static_cast<std::uint16_t>(number)) : 0;
			auto&      st = g_state[{ a, w, id }];
			st.wear = std::clamp(wear, 0.0f, 100.0f);
			st.broken = broken != 0;
			for (auto [to, f] : { std::pair(&st.heat, left[0]), std::pair(&st.eaten, left[1]), std::pair(&st.arc, left[2]) })
				*to = std::isfinite(f) ? std::clamp(f, 0.0f, 30.0f) : 0.0f;
			st.blood = std::isfinite(blood) ? std::clamp(blood, 0.0f, 1.0f) : 0.0f;
		}
		logger::info("load: {} weapon(s)", g_state.size());
	}
}
