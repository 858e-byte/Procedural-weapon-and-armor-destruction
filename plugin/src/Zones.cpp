// Procedural Armor Destruction - together with Armour Zones (0.30.6). See Zones.h.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Zones.h"

#include "Cut.h"
#include "Settings.h"
#include "Wear.h"
#include "ZonesCore.h"

#include "ArmourZonesAPI/ArmourZonesAPI.h"

#include <deque>
#include <mutex>
#include <set>

namespace PAD::Zones
{
	namespace
	{
		namespace AZ = ArmourZones;

		bool              g_there = false;  // its DLL is loaded
		ZonesCore::Rules  g_rules;

		struct Before
		{
			const RE::HitData* hit = nullptr;
			RE::FormID         target = 0;
			float              total = 0.0f;
		};
		struct Said
		{
			Struck                                struck;
			std::chrono::steady_clock::time_point at;
		};
		std::mutex                           g_lock;
		Before                               g_before;
		std::unordered_map<RE::FormID, Said> g_said;

		bool On() { return g_there && Settings::Get().withArmourZones; }

		void ReadRules()
		{
			const auto num = [](const char* a_key) {
				char text[64]{};
				::GetPrivateProfileStringA("Rules", a_key, "1", text, sizeof(text), ".\\Data\\SKSE\\Plugins\\MaterialSystemArmory.ini");
				const float v = std::strtof(text, nullptr);
				return std::isfinite(v) && v >= 0.0f && v <= 100.0f ? v : 1.0f;
			};
			g_rules = { num("DamageGap"), num("DamageCovered"), num("DamageHalf") };
		}

		void OnHit(AZ::HitEvent& a_hit)
		{
			if (!On() || !a_hit.target)
				return;
			const auto& w = a_hit.location;
			const auto  id = a_hit.target->GetFormID();
			// Precision's contact, or an arrow's: the true place. The game's own place of a melee hit is only near it
			const bool         sure = w.contact == AZ::Contact::kPrecision || w.contact == AZ::Contact::kProjectile;
			const RE::NiPoint3 at(w.point[0], w.point[1], w.point[2]);
			const bool         covered = w.verdict == AZ::Verdict::kCovered, half = w.verdict == AZ::Verdict::kHalf;
			if (sure && !(w.flags & AZ::kFlag_Blocked) && (covered || half || w.verdict == AZ::Verdict::kGap)) {
				std::scoped_lock l(g_lock);
				if (g_said.size() > 256)
					g_said.clear();
				g_said[id] = { { w.verdict == AZ::Verdict::kGap, w.piece ? w.piece->GetFormID() : 0, at }, std::chrono::steady_clock::now() };
			}
			if (!covered && !half)
				return;
			if (!w.piece || !Wear::OpenAt(a_hit.target, w.piece->GetFormID(), at, sure ? 0.0f : 3.0f))
				return;
			float before = 0.0f;
			{
				std::scoped_lock l(g_lock);
				if (g_before.hit == a_hit.hitData && g_before.target == id)
					before = g_before.total;
			}
			const float m = ZonesCore::GiveBack(g_rules, half, (w.flags & AZ::kFlag_ArmourSystem) != 0, before, a_hit.damage);
			a_hit.damageMult *= m;
			if (Settings::Get().debugLog)
				logger::info("armour zones: {} struck in a hole of {} (it said {}): x{:.2f} ({:.1f} damage before)", a_hit.target->GetDisplayFullName(), w.piece->GetName(),
					AZ::VerdictName(w.verdict), m, a_hit.damage);
		}

		void Listen(SKSE::MessagingInterface::Message* a_msg)
		{
			if (!a_msg)
				return;
			AZ::TakeInterface(a_msg->type, a_msg->data, a_msg->dataLen);
			if (auto* hit = AZ::AsHitEvent(a_msg->type, a_msg->data, a_msg->dataLen))
				OnHit(*hit);
		}

		// ---------- 1: every piece read whole, one bone a frame
		constexpr const char* kBones[]{ "NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]", "NPC Spine [Spn0]", "NPC Pelvis [Pelv]", "NPC Head [Head]", "NPC Neck [Neck]",
			"NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]", "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]", "NPC L Forearm [LLar]", "NPC R Forearm [RLar]",
			"NPC L Hand [LHnd]", "NPC R Hand [RHnd]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC L Foot [Lft ]", "NPC R Foot [Rft ]" };
		using Key = std::pair<RE::FormID, bool>;  // the armour, a woman's
		struct Lesson
		{
			RE::ActorHandle  who;
			std::vector<Key> worn;
			std::size_t      bone = 0;
			double           ms = 0.0, most = 0.0;
		};
		std::deque<Lesson> g_lessons;  // main thread
		std::set<Key>      g_known;    // read, or about to be

		bool Female(RE::Actor* a_actor)
		{
			auto* base = a_actor->GetActorBase();
			return base && base->GetSex() == RE::SEX::kFemale;
		}

		std::vector<Key> Worn(RE::Actor* a_actor)
		{
			std::vector<Key> out;
			const auto&      biped = a_actor->GetBiped(false);
			const bool       female = Female(a_actor);
			for (std::uint32_t i = 0; biped && i < RE::BIPED_OBJECTS::kEditorTotal; ++i) {
				const auto& o = biped->objects[i];
				auto*       armor = o.item && i != RE::BIPED_OBJECTS::kShield ? o.item->As<RE::TESObjectARMO>() : nullptr;
				if (armor && o.partClone && std::ranges::find(out, Key{ armor->GetFormID(), female }) == out.end())
					out.emplace_back(armor->GetFormID(), female);
			}
			return out;
		}
	}

	void Connect()
	{
		g_there = ::GetModuleHandleA(AZ::kDllName) != nullptr;
		if (g_there && !SKSE::GetMessagingInterface()->RegisterListener(AZ::kPluginName, Listen))
			logger::warn("compat: Armour Zones is loaded but cannot be listened to");
	}

	void Announce()
	{
		Settings::Get().armourZonesFound = g_there;
		if (!g_there) {
			logger::info("compat: Armour Zones not found");
			return;
		}
		ReadRules();
		if (!AZ::GetInterface())  // announced before us: asked for
			if (auto* dll = ::GetModuleHandleA(AZ::kDllName))
				if (auto* ask = reinterpret_cast<const AZ::Interface*(__cdecl*)(std::uint32_t)>(::GetProcAddress(dll, "ArmourZones_GetInterface"))) {
					const AZ::Interface* api = ask(AZ::kApiVersion);
					AZ::TakeInterface(AZ::kMessage_Interface, &api, sizeof(api));
				}
		const auto* api = AZ::GetInterface();
		logger::info("compat: Armour Zones found ({}{}), armour system {}, its rules: gap x{:.2f}, covered x{:.2f}, half x{:.2f}",
			api ? "its interface answers" : "older than 2.0.4: no interface, only the loss of worn pieces is counted on the blow", Settings::Get().withArmourZones ? "" : "; bWithArmourZones=0",
			SystemOn() ? "on" : "off", g_rules.gap, g_rules.covered, g_rules.half);
	}

	bool SystemOn()
	{
		if (!On())
			return false;
		const auto* api = AZ::GetInterface();
		return api ? api->IsArmourSystemOn() : true;  // before 2.0.4 it was the whole of the mod
	}

	void NoteBefore(const RE::HitData& a_hit)
	{
		if (!On())
			return;
		const auto       target = a_hit.target.get();
		std::scoped_lock l(g_lock);
		g_before = { &a_hit, target ? target->GetFormID() : 0, a_hit.totalDamage };
	}

	void NoteOurs(const RE::HitData& a_hit, float a_mult)
	{
		if (!On())
			return;
		std::scoped_lock l(g_lock);
		if (g_before.hit == &a_hit)
			g_before.total *= a_mult;  // ours may come before or after its own: what we did is not its doing
	}

	std::optional<Struck> Take(RE::FormID a_victim)
	{
		if (!On())
			return std::nullopt;
		std::scoped_lock l(g_lock);
		const auto       it = g_said.find(a_victim);
		if (it == g_said.end())
			return std::nullopt;
		const auto said = it->second;
		g_said.erase(it);
		if (std::chrono::steady_clock::now() - said.at > std::chrono::milliseconds(250))
			return std::nullopt;  // another blow's
		return said.struck;
	}

	void Learn(RE::Actor* a_actor)
	{
		if (!On() || !AZ::GetInterface() || !a_actor || !a_actor->Is3DLoaded() || !a_actor->HasKeywordString("ActorTypeNPC") || g_lessons.size() >= 64)
			return;
		Lesson l;
		for (auto& k : Worn(a_actor))
			if (!g_known.contains(k))
				l.worn.push_back(k);
		if (l.worn.empty())
			return;
		l.who = a_actor->GetHandle();
		g_known.insert(l.worn.begin(), l.worn.end());
		g_lessons.push_back(std::move(l));
	}

	void Tick()
	{
		if (g_lessons.empty())
			return;
		auto&       l = g_lessons.front();
		const auto* api = AZ::GetInterface();
		const auto  who = l.who.get();
		const auto  giveUp = [&]() {
            for (auto& k : l.worn)
                g_known.erase(k);  // another time, or on somebody else
            g_lessons.pop_front();
		};
		if (!api || !On() || !who || !who->Is3DLoaded())
			return giveUp();
		const auto now = Worn(who.get());
		if (!std::ranges::all_of(l.worn, [&](const Key& k) { return std::ranges::find(now, k) != now.end(); }))
			return giveUp();  // dressed otherwise since
		const auto t0 = std::chrono::steady_clock::now();
		Cut::WithOriginals(who.get(), [&]() {
			AZ::Location where{};
			float        share = 0.0f;
			api->QueryBone(who.get(), kBones[l.bone], &where, &share);
		});
		const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		l.ms += ms;
		l.most = (std::max)(l.most, ms);
		if (++l.bone < std::size(kBones))
			return;
		logger::info("armour zones: {} piece(s) of {} read whole by it ({:.1f} ms over {} frames, at most {:.1f})", l.worn.size(), who->GetDisplayFullName(), l.ms, std::size(kBones), l.most);
		g_lessons.pop_front();
	}

	void Clear()
	{
		for (auto& l : g_lessons)
			for (auto& k : l.worn)
				g_known.erase(k);
		g_lessons.clear();  // what it has read it keeps for the session
		if (g_there)
			ReadRules();  // as it does, on every load
		std::scoped_lock l(g_lock);
		g_said.clear();
		g_before = {};
	}
}
