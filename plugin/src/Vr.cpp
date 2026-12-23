// Procedural Armor Destruction, VR edition - see Vr.h
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Vr.h"
#include "LibraryCore.h"

#include "Settings.h"

namespace PAD::Vr
{
	namespace
	{
		std::atomic<std::uint32_t> g_events{ 0 }, g_planck{ 0 }, g_hitGood{ 0 }, g_hitNone{ 0 }, g_hitBad{ 0 };
		std::atomic<std::uint32_t> g_cifGood{ 0 }, g_cifBad{ 0 }, g_listGood{ 0 }, g_listBad{ 0 };

		// at most a_most lines of each kind: the log stays readable
		template <class... A>
		void Say(std::atomic<int>& io_told, int a_most, std::format_string<A...> a_text, A&&... a_args)
		{
			if (io_told.fetch_add(1) < a_most)
				logger::info("vr: {}", std::format(a_text, std::forward<A>(a_args)...));
		}

		bool Sane(const RE::NiPoint3& a_p) { return std::isfinite(a_p.x) && std::isfinite(a_p.y) && std::isfinite(a_p.z); }

		// a position near the body, a direction of length one, a damage that can be
		const char* WhatIsWrong(const RE::NiPoint3& a_at, const RE::NiPoint3& a_dir, float a_damage, const RE::Actor* a_victim)
		{
			if (!Sane(a_at) || !Sane(a_dir) || !std::isfinite(a_damage))
				return "not numbers";
			if (a_at.GetDistance(a_victim->GetPosition()) > 400.0f)
				return "too far from the body";
			if (const float l = a_dir.Length(); l > 1e-3f && std::fabs(l - 1.0f) > 0.1f)
				return "the direction is not one";
			if (a_damage < 0.0f || a_damage > 1.0e6f)
				return "the damage is impossible";
			return nullptr;
		}
	}

	bool Read(const void* a_from, void* a_to, std::size_t a_size)
	{
		SIZE_T done = 0;
		return a_from && ::ReadProcessMemory(::GetCurrentProcess(), a_from, a_to, a_size, &done) && done == a_size;
	}

	std::optional<Hit> LastHit(RE::Actor* a_victim, RE::FormID a_attacker)
	{
		auto* process = a_victim ? a_victim->GetActorRuntimeData().currentProcess : nullptr;
		if (!process)
			return std::nullopt;
		if (!Is()) {
			auto* hit = process->middleHigh ? process->middleHigh->lastHitData : nullptr;
			if (!hit)
				return std::nullopt;
			return Hit{ hit->hitPosition, hit->hitDirection, hit->totalDamage };
		}
		static std::atomic<int> toldGood{ 0 }, toldNone{ 0 }, toldBad{ 0 };
		const auto              at = [](const void* a_base, std::size_t a_offset) { return static_cast<const std::uint8_t*>(a_base) + a_offset; };
		const void*             middle = nullptr;
		const void*             kept = nullptr;
		if (!Read(at(process, offsetof(RE::AIProcess, middleHigh)), &middle, 8) || !Read(at(middle, offsetof(RE::MiddleHighProcessData, lastHitData)), &kept, 8) || !kept) {
			++g_hitNone;
			Say(toldNone, 5, "no last blow kept for {}: placed by the mod", a_victim->GetDisplayFullName());
			return std::nullopt;
		}
		alignas(16) std::uint8_t raw[sizeof(RE::HitData)]{};
		if (!Read(kept, raw, sizeof(raw))) {
			++g_hitBad;
			Say(toldBad, 10, "last blow on {}: not readable - left alone", a_victim->GetDisplayFullName());
			return std::nullopt;
		}
		Hit           h;
		std::uint32_t by = 0, on = 0;
		std::memcpy(&h.position, raw + offsetof(RE::HitData, hitPosition), 12);
		std::memcpy(&h.direction, raw + offsetof(RE::HitData, hitDirection), 12);
		std::memcpy(&h.damage, raw + offsetof(RE::HitData, totalDamage), 4);
		std::memcpy(&by, raw + offsetof(RE::HitData, aggressor), 4);
		std::memcpy(&on, raw + offsetof(RE::HitData, target), 4);
		auto*       attacker = RE::TESForm::LookupByID<RE::Actor>(a_attacker);
		const auto  want = a_victim->GetHandle().native_handle();
		const auto  from = attacker ? attacker->GetHandle().native_handle() : 0u;
		const char* wrong = on != want ? "it names another victim" : !from || by != from ? "it names another attacker" : WhatIsWrong(h.position, h.direction, h.damage, a_victim);
		if (wrong) {
			++g_hitBad;
			Say(toldBad, 10, "last blow on {}: {} (target {:08X} for {:08X}, attacker {:08X} for {:08X}, at {:.0f} {:.0f} {:.0f}) - left alone, placed by the mod",
				a_victim->GetDisplayFullName(), wrong, on, want, by, from, h.position.x, h.position.y, h.position.z);
			return std::nullopt;
		}
		++g_hitGood;
		const auto from_ = h.position - a_victim->GetPosition();
		Say(toldGood, 5, "last blow on {}: right victim and attacker, {:.0f} {:.0f} {:.0f} from the feet, damage {:.1f} - used", a_victim->GetDisplayFullName(), from_.x, from_.y, from_.z, h.damage);
		return h;
	}

	bool MayWrite(const RE::HitData& a_hit, const RE::Actor* a_victim)
	{
		if (!Is())
			return true;
		static std::atomic<int> toldGood{ 0 }, toldBad{ 0 };
		const char*             wrong = !a_victim ? "no victim" : WhatIsWrong(a_hit.hitPosition, a_hit.hitDirection, a_hit.totalDamage, a_victim);
		if (!wrong && !a_hit.aggressor.get())
			wrong = "no attacker";
		if (wrong) {
			++g_cifBad;
			Say(toldBad, 5, "a blow from Core Impact Framework: {} - its damage is left alone", wrong);
			return false;
		}
		++g_cifGood;
		Say(toldGood, 3, "a blow from Core Impact Framework reads well (damage {:.1f})", a_hit.totalDamage);
		return true;
	}

	bool ListsFit(const RE::BSGraphics::TriShape* a_shape, std::uint32_t a_vertices)
	{
		if (!Is() || g_listGood.load(std::memory_order_relaxed) >= 200)
			return true;  // seen right 200 times: no more doubt
		static std::atomic<int>                    told{ 0 }, toldGood{ 0 };
		alignas(8) std::uint8_t                    raw[sizeof(RE::BSGraphics::TriShape)]{};
		std::uint8_t                               vertex[16]{};
		std::uint16_t                              triangle[3]{};
		const void *                               vertices = nullptr, *triangles = nullptr;
		const char*                                wrong = nullptr;
		if (!Read(a_shape, raw, sizeof(raw)))
			wrong = "the shape cannot be read";
		else {
			std::memcpy(&vertices, raw + offsetof(RE::BSGraphics::TriShape, rawVertexData), 8);
			std::memcpy(&triangles, raw + offsetof(RE::BSGraphics::TriShape, rawIndexData), 8);
			if (!vertices || !triangles)
				return true;  // empty: the caller already refuses it
			if (!Read(vertices, vertex, sizeof(vertex)))
				wrong = "its vertices cannot be read";
			else if (!Read(triangles, triangle, sizeof(triangle)))
				wrong = "its triangles cannot be read";
			else if (a_vertices && (triangle[0] >= a_vertices || triangle[1] >= a_vertices || triangle[2] >= a_vertices))
				wrong = "its first triangle is out of range";
		}
		if (wrong) {
			++g_listBad;
			Say(told, 10, "a shape does not read as expected: {} - left whole", wrong);
			return false;
		}
		++g_listGood;
		Say(toldGood, 1, "the vertices and triangles of the armour read as expected");
		return true;
	}

	bool FitsKept() { return !Is() || Settings::Get().vrFitKept; }
	bool LeaveMesh(const RE::Actor* a_actor) { return Is() && a_actor && a_actor->IsPlayerRef() && !Settings::Get().vrPlayerMesh; }

	namespace
	{
		bool NodeAt(const RE::NiPointer<RE::NiNode>& a_node, RE::NiPoint3& o_at, RE::NiMatrix3* o_turn, std::string* o_name)
		{
			auto*                   player = RE::PlayerCharacter::GetSingleton();
			alignas(16) std::uint8_t raw[sizeof(RE::NiAVObject)]{};
			void*                   node = nullptr;
			if (!player || !Read(&a_node, &node, 8) || !node || !Read(node, raw, sizeof(raw)))
				return false;
			RE::NiTransform w;
			std::memcpy(&w, raw + offsetof(RE::NiAVObject, world), sizeof(w));
			const auto from = w.translate - player->GetPosition();
			if (!std::isfinite(from.x + from.y + from.z) || std::fabs(from.x) > 300.0f || std::fabs(from.y) > 300.0f || std::fabs(from.z) > 300.0f || !(w.scale > 0.01f && w.scale < 100.0f))
				return false;  // no hand is four metres from its feet
			o_at = w.translate;
			if (o_turn)
				*o_turn = w.rotate;
			if (o_name) {
				const char* name = nullptr;
				char        text[48]{};
				std::memcpy(&name, raw + offsetof(RE::NiAVObject, name), 8);
				if (name)
					for (std::size_t i = 0; i + 1 < sizeof(text) && Read(name + i, text + i, 1) && text[i]; ++i)
						;
				*o_name = text;
			}
			return true;
		}
	}

	bool HandAt(bool a_left, RE::NiPoint3& o_at, std::string* o_name)
	{
		auto* player = Is() ? RE::PlayerCharacter::GetSingleton() : nullptr;
		auto* nodes = player ? player->GetVRNodeData() : nullptr;
		return nodes && NodeAt(a_left ? nodes->LeftWandNode : nodes->RightWandNode, o_at, nullptr, o_name);
	}

	bool HeadAt(RE::NiPoint3& o_at, float& o_heading)
	{
		auto*         player = Is() ? RE::PlayerCharacter::GetSingleton() : nullptr;
		auto*         nodes = player ? player->GetVRNodeData() : nullptr;
		RE::NiMatrix3 turn;
		if (!nodes || !NodeAt(nodes->HmdNode, o_at, &turn, nullptr))
			return false;
		o_heading = std::atan2(turn.entry[0][1], turn.entry[1][1]);
		return true;
	}

	bool BoxFits(const RE::MessageBoxData* a_box)
	{
		if (!Is())
			return a_box != nullptr;
		static const REL::Relocation<std::uintptr_t> table{ RE::VTABLE_MessageBoxData[0] };
		std::uintptr_t                               has = 0;
		const bool                                   fits = a_box && Read(a_box, &has, 8) && has == table.address();
		static std::atomic<int>                      told{ 0 };
		Say(told, 2, "the kit's question box {} (table {:X}, expected {:X})", fits ? "reads as expected" : "is NOT what is expected: no question asked", has, table.address());
		return fits;
	}

	void NoteHitEvent(std::uint32_t a_flags)
	{
		if (!Is())
			return;
		++g_events;
		if ((a_flags & 0xFFFFFF00u) == 0x59914000u) {  // PLANCK's own mark (planckinterface001.h)
			++g_planck;
			static std::atomic<int> told{ 0 };
			Say(told, 3, "a blow of PLANCK, seen through the game's hit event");
		}
	}

	bool LibraryFits()
	{
		if (!Is())
			return true;
		static constexpr auto kFile = "Data\\SKSE\\Plugins\\version-1-4-15-0.csv";
		std::ifstream in(kFile);
		const auto    lib = CheckLibrary(in);
		logger::info("vr: VR Address Library {}: {} ids read, {} asked for by this mod", lib.version, lib.read, std::size(kIds));
		if (!lib.moved.empty())
			logger::warn("vr: ids with another address than in the copy this version was checked with (0.194.0):{}", lib.moved);
		if (lib.missing.empty())
			return true;
		logger::error("vr: this VR Address Library lacks:{}. The mod does NOT load. Install its latest version", lib.missing);
		return false;
	}

	void LogStart()
	{
		if (!Is())
			return;
		const auto& s = Settings::Get();
		const auto  on = [](bool a_on) { return a_on ? "on" : "OFF"; };
		logger::info("vr: Skyrim VR {}. Places of the game this mod touches:", REL::Module::get().version().string("."));
		logger::info("vr:   PlayerCharacter::Update, slot 0xAF ........ on   (proven: CommonLibSSE-NG, Actor.cpp)");
		logger::info("vr:   CalcArmorRating, slot 0xE8 ............... {}   (proven: CommonLibSSE-NG, Actor.cpp) - [Protection] fRatingLoss", on(s.ratingLoss > 0.0f));
		logger::info("vr:   head OnVisible, slot 0x35 ................ {}  (proven: CommonLibSSE-NG, NiAVObject.cpp; off in this first version) - [Pieces] bHelmetHair", on(s.helmetHair));
		logger::info("vr:   SmithingMenu::Accept, slot 1 ............. {}  (address proven, layout of the menu not) - [Repair] bByImprove", on(s.repairByImprove));
		logger::info("vr:   price, InventoryEntryData::GetValue 15757  {}  (address proven, its first bytes are checked) - [Pieces] bPriceByWear", on(s.priceByWear));
		logger::info("vr:   BSLightingShader::SetupGeometry, slot 6 .. {}  (proven, the marks were never seen in two eyes) - [General] bShaderInject", on(s.shaderInject));
		logger::info("vr:   last blow kept by the game ............... checked at each blow (place not proven)");
		logger::info("vr:   actor value cache, left-hand attack ...... OFF  (places not proven)");
		logger::info("vr:   RaceMenu's sliders ........................ OFF  (its VR DLL was not checked)");
		logger::info("vr:   the shape RaceMenu keeps, made to fit ...... {} - [VR] bFitKeptShape (what RaceMenu VR does with it was not checked)", on(s.vrFitKept));
		logger::info("vr:   repair kit ................................ laid down by a click or a drop, mends at once, no animation, controls never taken");
		logger::info("vr:   repair kit, its question box .............. {} - [VR] bKitMenu (its table of functions is checked)", on(s.vrKitMenu));
		logger::info("vr:   repair kit, blows with one's own hands .... {} - [VR] bKitHands (LeftWandNode, RightWandNode: CommonLibSSE-NG, PlayerCharacter.h)", on(s.vrKitHands));
		logger::info("vr:   the player's own armour .................. {} - [VR] bPlayerMesh", s.vrPlayerMesh ? "cut too" : "wears down, its look is not changed");
		for (auto& [dll, what] : { std::pair{ "vrik.dll", "VRIK" }, std::pair{ "higgs_vr.dll", "HIGGS" }, std::pair{ "activeragdoll.dll", "PLANCK" }, std::pair{ "skyrimvresl.dll", "Skyrim VR ESL Support" } })
			logger::info("vr:   {} ({}): {}", what, dll, GetModuleHandleA(dll) ? "loaded" : "not seen under this name");
	}

	std::string Describe()
	{
		return std::format("hit events {} ({} from PLANCK); last blow used {}, none {}, refused {}; CIF blows fit {}, refused {}; shapes fit {}, refused {}", g_events.load(), g_planck.load(),
			g_hitGood.load(), g_hitNone.load(), g_hitBad.load(), g_cifGood.load(), g_cifBad.load(), g_listGood.load(), g_listBad.load());
	}
}
