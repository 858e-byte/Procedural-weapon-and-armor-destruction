// Procedural Armor Destruction - the field repair kit (0.35.0)
// .
// The way to kneel, hold still and get up is the one of another mod, seen working in game: the same calls of the game's own scripts,
// the marker effect that lets Open Animation Replacer put our clips in place of the game's kneel. Without OAR: the game's kneel.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Kit.h"

#include "Feel.h"
#include "HandCore.h"
#include "KitCore.h"
#include "KitLay.h"
#include "Material.h"
#include "Piece.h"
#include "Rule.h"
#include "Settings.h"
#include "Text.h"
#include "Vr.h"
#include "Weapons.h"
#include "Wear.h"

#include <array>
#include <chrono>
#include <functional>
#include <numbers>
#include <thread>

namespace PAD::Kit
{
	namespace
	{
		void Again(RE::ObjectRefHandle a_kit, KitCore::Kind a_kind);  // 0.37.0: the list, for the next one
		using namespace std::chrono_literals;
		using KitCore::Gesture;
		using KitCore::Work;
		using Point3 = KitCore::Point;

		constexpr const char*  kPlugin = "ProceduralArmorDestruction.esp";
		constexpr RE::FormID   kOld = 0x800, kItem = 0xFFC, kGround = 0xFFD, kStatKit = 0x80E, kStatWork[4]{ 0x80F, 0xFF2, 0xFF3, 0xFF4 }, kStatReal = 0xFF5, kEffect = 0xFF6, kSpell = 0xFF9;
		constexpr RE::FormID   kStrips = 0x800E4;                                        // Skyrim.esm: leather strips
		constexpr RE::FormID   kSoundHammer = 0xEA51B, kSoundGrind = 0x6D937;            // NPCHumanBlacksmithRepairHammerSD, NPCHumanBladeGrindLPMSD
		constexpr std::uint32_t kRecord = 'PADK';

		enum class Phase { kNone, kMenu, kSheathe, kWalk, kTurn, kStill, kDown, kLoop, kUp, kMove, kHands };  // kHands: VR edition
		struct State
		{
			Phase                                       phase = Phase::kNone;
			float                                       t = 0.0f;      // seconds in this phase
			KitCore::Plan                               plan;
			RE::TESBoundObject*                         real = nullptr;  // the player's own worst piece or weapon, shown
			struct Task
			{
				KitCore::Job        job;
				RE::TESBoundObject* real = nullptr;
			};
			KitCore::Item                               item;     // 0.37.0: the thing chosen
			std::vector<Task>                           tasks;   // 0.35.2: the armour, the shield, the weapon, one after the other
			std::size_t                                 at = 0;   // the one at work
			bool                                        marked = false;  // the marker of the next one is set
			RE::NiPointer<RE::NiAVObject>               tool;     // in the hand, from the second one on: the first is the game's
			RE::NiPointer<RE::NiAVObject>               copy;     // 0.35.4: their own shield or weapon as it looks now, on the anvil
			bool                                        copyOn = false;   // it is in the world (it waits for the kit's 3D)
			std::vector<RE::NiPointer<RE::NiAVObject>>  hidden;   // the shield on the arm, the weapon in its sheath: they are on the ground
			std::vector<RE::NiPointer<RE::TESObjectREFR>> refs;   // the first: the kit, which stays on the ground
			float                                       kitZ = 0.0f;  // its height, as it was laid
			std::vector<KitCore::Point>                 way;      // 0.36.0: to the place before it
			RE::NiPointer<RE::TESObjectREFR>            mark;     // walked to
			bool                                        driven = false;  // the game walks the player
			float                                       best = 0.0f, bestAt = 0.0f, turnFor = 0.0f;
			RE::NiPoint3                                was, wasTurn;  // moving it: where it was
			float                                       lastMove = 0.0f;
			RE::NiPointer<RE::TESObjectREFR>            realRef;
			bool                                        realStill = false;
			bool                                        held = false;    // the controls are taken
			bool                                        fresh = false;   // 0.36.2: being put down for the first time, from the bag
			bool                                        first = false;   // they were in first person: back to it after
			KitCore::Point                              feet;
			float                                       heading = 0.0f, scale = 1.0f;
			RE::BSSoundHandle                           grind;
			float                                       grindFor = 0.0f;
			int                                         beats = 0;
			HandCore::Hand                              hand[2];     // VR edition: left, right
			float                                       unread = 0.0f;  // ... seconds without knowing where they are
		};
		State             g;
		std::atomic<bool> g_struck{ false }, g_loopBegan{ false }, g_run{ false };
		std::atomic<int>  g_button{ 0 };       // while it is moved: 1 put it there, 2 leave it
		std::atomic<bool> g_moving{ false };
		std::atomic<int>  g_clock{ 0 };
		bool              g_savedBusy = false;

		template <class T>
		T* Own(RE::FormID a_id)
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<T>(a_id, kPlugin) : nullptr;
		}
		void Say(const char* a_key) { RE::SendHUDMessage::ShowHUDMessage(Text::Get(a_key).c_str()); }

		template <class... A>
		bool Static(const char* a_class, const char* a_fn, A... a_args)
		{
			auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm && vm->DispatchStaticCall(a_class, a_fn, RE::MakeFunctionArguments(std::move(a_args)...), none);
		}
		template <class... A>
		bool OnRef(RE::TESObjectREFR* a_on, const char* a_class, const char* a_fn, A... a_args)
		{
			auto vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			auto policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy || !a_on)
				return false;
			const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_on->GetFormType()), a_on);
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (handle == policy->EmptyHandle())
				return false;
			if (!vm->FindBoundObject(handle, a_class, object) || !object) {
				if (!vm->CreateObject(a_class, object) || !object || !vm->GetObjectBindPolicy())
					return false;
				vm->GetObjectBindPolicy()->BindObject(object, handle);
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			return vm->DispatchMethodCall(object, a_fn, RE::MakeFunctionArguments(std::move(a_args)...), none);
		}
		template <class... A>
		bool OnPlayer(const char* a_class, const char* a_fn, A... a_args)
		{
			return OnRef(RE::PlayerCharacter::GetSingleton(), a_class, a_fn, std::move(a_args)...);
		}

		void Controls(bool a_on)
		{
			// as another mod: no moving, fighting, sneaking, menus, activating nor camera switch; looking around stays free
			if (a_on)
				Static("Game", "EnablePlayerControls", true, true, true, true, true, true, true, true, std::int32_t{ 0 });
			else
				Static("Game", "DisablePlayerControls", true, true, true, false, true, true, true, true, std::int32_t{ 0 });
			g.held = !a_on;
		}

		// 0.36.0: the kit is moved as another mod moves its machines: by the game's own scripts
		void PlaceRef(RE::TESObjectREFR* a_ref, float a_x, float a_y, float a_z, float a_turn)
		{
			OnRef(a_ref, "ObjectReference", "SetAngle", 0.0f, 0.0f, a_turn * 180.0f / std::numbers::pi_v<float>);
			OnRef(a_ref, "ObjectReference", "SetPosition", a_x, a_y, a_z);
		}

		void Driven(bool a_on)
		{
			if (g.driven != a_on)
				Static("Game", "SetPlayerAIDriven", bool{ a_on });
			g.driven = a_on;
		}

		RE::NiPointer<RE::TESObjectREFR> Put(RE::TESBoundObject* a_base, const KitCore::Point& a_local, float a_turn)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			auto ref = a_base ? player->PlaceObjectAtMe(a_base, false) : nullptr;
			if (!ref)
				return nullptr;
			ref->formFlags |= 1u << 14;  // temporary: not kept in a saved game
			const auto p = KitCore::ToWorld(g.feet, g.heading, g.scale, a_local);
			ref->SetAngle(RE::NiPoint3(0.0f, 0.0f, g.heading + a_turn));
			ref->SetPosition(p.x, p.y, p.z);
			if (std::fabs(g.scale - 1.0f) > 0.005f)
				ref->SetScale(g.scale);
			g.refs.push_back(ref);
			return ref;
		}

		void Mark(Gesture a_g, bool a_on)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			auto spell = Own<RE::SpellItem>(kSpell + static_cast<RE::FormID>(a_g));
			if (!spell)
				return;
			if (!a_on)
				OnPlayer("Actor", "DispelSpell", static_cast<RE::SpellItem*>(spell));
			else if (auto caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant))
				caster->CastSpellImmediate(spell, false, player, 1.0f, false, 0.0f, player);
		}

		// 0.35.2: the game leaves the shield on the arm of one who sheathes: it went through the anvil, and was seen twice
		void Hide()
		{
			auto        player = RE::PlayerCharacter::GetSingleton();
			const auto& biped = player->GetBiped(false);
			if (!biped)
				return;
			for (auto& o : biped->objects) {
				if (!o.item || !o.partClone || o.partClone->GetAppCulled())
					continue;
				const bool shield = &o == &biped->objects[RE::BIPED_OBJECT::kShield] && o.item->As<RE::TESObjectARMO>();
				const bool shown = o.item->As<RE::TESObjectWEAP>() && std::ranges::any_of(g.tasks, [&](const State::Task& a_t) { return a_t.real == o.item; });
				if (!shield && !shown)
					continue;
				o.partClone->SetAppCulled(true);
				if (std::ranges::find(g.hidden, o.partClone) == g.hidden.end())
					g.hidden.push_back(o.partClone);
			}
		}

		void Off(RE::NiPointer<RE::NiAVObject>& io_what)
		{
			if (io_what && io_what->parent)
				io_what->parent->DetachChild2(io_what.get());
			io_what.reset();
		}

		// 0.35.4: what they wear, with its holes and its
		// breaks, copied onto the anvil. False: not worn, or made with bones: our own broken piece lies there, as before
		bool Copy()
		{
			auto        player = RE::PlayerCharacter::GetSingleton();
			const auto  work = g.plan.work;
			const auto& biped = player->GetBiped(false);
			if (!biped || !g.real || (work != Work::kShield && work != Work::kReal && work != Work::kBlade))
				return false;
			RE::NiAVObject* worn = nullptr;
			for (auto& o : biped->objects)
				if (o.item == g.real && o.partClone && !worn)
					worn = o.partClone.get();
			if (!worn)
				return false;
			RE::NiPointer<RE::NiObject> made(worn->Clone());
			auto*                       clone = made ? netimmerse_cast<RE::NiAVObject*>(made.get()) : nullptr;
			if (!clone || clone == worn)
				return false;
			RE::NiPointer<RE::NiAVObject> keep(clone);
			clone->SetAppCulled(false);  // the worn one is hidden by now
			clone->local = RE::NiTransform();
			clone->local.scale = worn->local.scale;
			RE::NiUpdateData ud{};
			clone->Update(ud);
			bool                           ok = true;
			std::vector<std::array<Point3, 3>> tris;
			RE::BSVisit::TraverseScenegraphObjects(clone, [&](RE::NiAVObject* a_o) {
				const std::string_view n = a_o->name.c_str() ? a_o->name.c_str() : "";
				if (n == "Scb" || n.find("Blood") != std::string_view::npos)
					a_o->SetAppCulled(true);
				a_o->collisionObject.reset();  // only looked at
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			RE::BSVisit::TraverseScenegraphGeometries(clone, [&](RE::BSGeometry* a_g) {
				for (RE::NiAVObject* o = a_g; o; o = o == clone ? nullptr : o->parent)
					if (o->GetAppCulled())  // the whole one, under the damaged one
						return RE::BSVisit::BSVisitControl::kContinue;
				const auto& rd = a_g->GetGeometryRuntimeData();
				if (rd.skinInstance) {
					ok = false;
					return RE::BSVisit::BSVisitControl::kStop;
				}
				auto* s = netimmerse_cast<RE::BSTriShape*>(a_g);
				if (!s || !rd.rendererData || !rd.rendererData->rawVertexData || !rd.rendererData->rawIndexData || !netimmerse_cast<RE::BSLightingShaderProperty*>(rd.shaderProperty.get()))
					return RE::BSVisit::BSVisitControl::kContinue;
				RE::BSGraphics::VertexDesc desc = rd.rendererData->vertexDesc;
				const std::uint32_t        stride = desc.GetSize(), nv = s->GetTrishapeRuntimeData().vertexCount, nt = s->GetTrishapeRuntimeData().triangleCount;
				if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0 || stride < 12 || stride > 128)
					return RE::BSVisit::BSVisitControl::kContinue;
				const auto* raw = rd.rendererData->rawVertexData;
				const auto* idx = rd.rendererData->rawIndexData;
				for (std::uint32_t t = 0; t < nt; ++t) {
					std::array<Point3, 3> tri;
					bool                  sane = true;
					for (int k = 0; k < 3; ++k) {
						const std::uint32_t v = idx[t * 3 + k];
						if (v >= nv) {
							sane = false;
							break;
						}
						const auto at = Rule::ReadPosition(raw + static_cast<std::size_t>(v) * stride);
						if (!Rule::IsSanePosition(at)) {
							sane = false;
							break;
						}
						const auto w = a_g->world * RE::NiPoint3(at.x, at.y, at.z);
						tri[static_cast<std::size_t>(k)] = { w.x, w.y, w.z };
					}
					if (sane)
						tris.push_back(tri);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (!ok || tris.size() < 12)
				return false;
			const auto                   began = std::chrono::steady_clock::now();
			std::vector<KitLay::Sample> samples;
			KitLay::Spread(tris.size(), [&](std::size_t i) -> const std::array<Point3, 3>& { return tris[i]; }, 2500, samples);
			auto       w = g.real->As<RE::TESObjectWEAP>();
			const bool axe = w && (w->GetWeaponType() == RE::WEAPON_TYPE::kOneHandAxe || w->GetWeaponType() == RE::WEAPON_TYPE::kTwoHandAxe);
			const auto pose = work == Work::kShield ? KitLay::Shield(samples) : KitLay::Blade(samples, work == Work::kBlade, axe);
			logger::info("kit: {} as it is worn, on the anvil: {} triangles, {:.1f} wrong, {:.0f} ms", g.real->GetName(), tris.size(), pose.cost,
				std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - began).count());
			if (pose.cost > 25.0f)
				return false;
			for (int i = 0; i < 3; ++i) {
				clone->local.rotate.entry[i][0] = pose.r[i].x;
				clone->local.rotate.entry[i][1] = pose.r[i].y;
				clone->local.rotate.entry[i][2] = pose.r[i].z;
			}
			clone->local.translate = { pose.t.x, pose.t.y, pose.t.z + KitCore::kTop };  // under the kit's own 3D: its foot, its heading, its size
			clone->name = "PAD own piece";
			g.copy = std::move(keep);
			g.copyOn = false;
			return true;
		}
		void CopyOn()
		{
			if (!g.copy || g.refs.empty() || !g.refs.front())
				return;
			auto root = g.refs.front()->Get3D();
			auto node = root ? root->AsNode() : nullptr;
			if (!node || g.copy->parent == node)
				return;
			if (g.copy->parent)  // the kit's 3D was made again
				g.copy->parent->DetachChild2(g.copy.get());
			g.copy->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);
			node->AttachChild(g.copy.get(), true);
			RE::NiUpdateData ud{};
			g.copy->Update(ud);
			g.copyOn = true;
		}

		// the next gesture's tool: the game takes one in hand only when a kneel begins
		void Take(Gesture a_g)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			auto root = player->Get3D(false);
			auto found = root ? root->GetObjectByName("AnimObjectR") : nullptr;
			auto hand = found ? found->AsNode() : nullptr;
			if (!hand) {
				logger::warn("kit: no AnimObjectR on this skeleton: the tool stays the first one");
				return;
			}
			static constexpr const char* models[3]{ "hammer", "awl", "whetstone" };
			const std::string            path = std::string("ProceduralArmorDestruction\\") + models[static_cast<int>(a_g)] + ".nif";
			RE::NiPointer<RE::NiNode>         loaded;
			RE::BSModelDB::DBTraits::ArgsType args{};
			for (const auto& p : { path, "Meshes\\" + path })
				if (RE::BSModelDB::Demand(p.c_str(), loaded, args) == RE::BSResource::ErrorCode::kNone && loaded)
					break;
			RE::NiPointer<RE::NiObject> made(loaded ? loaded->Clone() : nullptr);
			auto*                       clone = made ? netimmerse_cast<RE::NiAVObject*>(made.get()) : nullptr;
			if (!clone || clone == loaded.get()) {
				logger::warn("kit: could not load '{}'", path);
				return;
			}
			for (auto& c : hand->GetChildren())  // the one before
				if (c)
					c->SetAppCulled(true);
			Off(g.tool);
			clone->name = "PAD tool";
			clone->local = RE::NiTransform();
			clone->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);
			hand->AttachChild(clone, true);
			RE::NiUpdateData ud{};
			clone->Update(ud);
			g.tool = RE::NiPointer<RE::NiAVObject>(clone);
		}

		void PutAway()
		{
			for (auto& h : g.hidden)
				if (h)
					h->SetAppCulled(false);
			g.hidden.clear();
			Off(g.tool);
			Off(g.copy);
			for (std::size_t i = 1; i < g.refs.size(); ++i)  // the kit itself stays where it was laid
				if (g.refs[i]) {
					g.refs[i]->Disable();
					g.refs[i]->SetDelete(true);
				}
			if (!g.refs.empty() && g.refs.front() && std::fabs(g.kitZ - g.feet.z) > 1.0f && g.phase >= Phase::kStill && g.phase <= Phase::kUp)
				OnRef(g.refs.front().get(), "ObjectReference", "SetPosition", g.refs.front()->GetPositionX(), g.refs.front()->GetPositionY(), float{ g.kitZ });
			g.refs.clear();
			if (g.mark) {
				g.mark->Disable();
				g.mark->SetDelete(true);
			}
			g.mark.reset();
			Driven(false);
			g.realRef.reset();
			if (g.grind.IsValid())
				g.grind.FadeOutAndRelease(80);
			g.grind = {};
		}

		// the model of the player's own piece: an armour's, lying on the ground; a weapon's
		const char* ModelOf(RE::TESBoundObject* a_item)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			if (auto armor = a_item ? a_item->As<RE::TESObjectARMO>() : nullptr) {
				const bool  she = player->GetActorBase() && player->GetActorBase()->GetSex() == RE::SEX::kFemale;
				const char* m = armor->worldModels[she ? 1 : 0].GetModel();
				return m && *m ? m : armor->worldModels[she ? 0 : 1].GetModel();
			}
			auto weapon = a_item ? a_item->As<RE::TESObjectWEAP>() : nullptr;
			return weapon ? weapon->GetModel() : nullptr;
		}

		// the kit once; then, for each thing to mend, what lies on it
		void LayOut()
		{
			for (std::size_t i = 1; i < g.refs.size(); ++i)
				if (g.refs[i]) {
					g.refs[i]->Disable();
					g.refs[i]->SetDelete(true);
				}
			if (g.refs.size() > 1)
				g.refs.resize(1);
			g.realRef.reset();
			Off(g.copy);
			const auto at = [](float x, float y, float z) { return KitCore::Point{ KitCore::kKit.x + x, KitCore::kKit.y + y, KitCore::kKit.z + z }; };
			constexpr float turn = std::numbers::pi_v<float> * 0.5f;
			if (g.refs.empty())
				return;
			if (Copy()) {
				CopyOn();
				logger::info("kit: laid out, gesture {}, their own {} on the anvil", static_cast<int>(g.plan.gesture), g.real->GetName());
				return;
			}
			if (g.plan.work != Work::kReal) {
				// where each lies on the anvil: kit\gestures.py, show=
				const KitCore::Point where[4]{ at(0, 0, KitCore::kTop), at(2.2f, 7.0f, KitCore::kTop + 0.2f), at(-6.3f, 0, KitCore::kTop + 0.3f), at(0, 0, KitCore::kTop) };
				const int k = static_cast<int>(g.plan.work);
				Put(Own<RE::TESObjectSTAT>(kStatWork[k]), where[k], g.plan.work == Work::kPlate ? turn : g.plan.work == Work::kShield ? 1.6406f : 0.0f);  // 0.35.3: the shield turned: the hammer on its broken edge, the hand on whole wood, not in the boss
			}
			// their own piece: the weapon under the whetstone, else the armour, the shield or the weapon beside the mat
			auto        stat = Own<RE::TESObjectSTAT>(kStatReal);
			const char* model = ModelOf(g.real);
			if (stat && model && *model && !(g.plan.work == Work::kBlade)) {
				stat->SetModel(model);
				if (g.plan.work == Work::kReal)
					g.realRef = Put(stat, at(-15.0f, 0.0f, KitCore::kTop + 1.0f), turn);  // a weapon's model: the blade along Y, the hand at 0
				else
					g.realRef = Put(stat, at(-68.0f, 6.0f, 0.3f - static_cast<float>(g.real->boundData.boundMin.z)), 0.35f);
				g.realStill = false;
			}
			logger::info("kit: laid out, gesture {}, work {}, own piece {}", static_cast<int>(g.plan.gesture), static_cast<int>(g.plan.work), g.realRef ? model : "none");
		}

		// their piece is only looked at: it does not fall, nothing bumps into it, no scabbard, no blood of the weapon's model
		void Quiet()
		{
			auto node = g.realRef && !g.realStill ? g.realRef->Get3D() : nullptr;
			if (!node)
				return;
			g.realStill = true;
			node->SetMotionType(RE::hkpMotion::MotionType::kKeyframed);
			node->SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
			RE::BSVisit::TraverseScenegraphObjects(node, [](RE::NiAVObject* a_o) {
				const std::string_view n = a_o->name.c_str() ? a_o->name.c_str() : "";
				if (n == "Scb" || n.find("Blood") != std::string_view::npos)
					a_o->SetAppCulled(true);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		bool SoundAt(RE::FormID a_id, const RE::NiPoint3& a_at, float a_volume, RE::BSSoundHandle& o_h)
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			auto form = dh ? dh->LookupForm<RE::BGSSoundDescriptorForm>(a_id, "Skyrim.esm") : nullptr;
			auto audio = RE::BSAudioManager::GetSingleton();
			if (!form || !audio || !audio->GetSoundHandle(o_h, static_cast<RE::BSISoundDescriptor*>(form)))
				return false;
			o_h.SetPosition(a_at);
			o_h.SetVolume(a_volume);
			return o_h.Play();
		}

		void Beat()
		{
			auto       player = RE::PlayerCharacter::GetSingleton();
			const auto p = KitCore::ToWorld(g.feet, g.heading, g.scale, { KitCore::kKit.x + 2.2f, KitCore::kKit.y, KitCore::kTop + 2.2f });
			const RE::NiPoint3 at(p.x, p.y, p.z);
			++g.beats;
			switch (g.plan.gesture) {
			case Gesture::kHammer: {
				RE::BSSoundHandle h;
				if (!SoundAt(kSoundHammer, at, 0.8f, h))
					Feel::Play(Feel::Event::kStruck, Material::kMetal, at);
				Feel::Bits(player, Material::kMetal, at);  // sparks (bFlyingBits)
				break;
			}
			case Gesture::kAwl:
				Feel::Play(Feel::Event::kCreak, Material::kLeather, at);
				break;
			case Gesture::kStone:
				if (g.grind.IsValid())
					g.grind.FadeOutAndRelease(60);
				g.grind = {};
				if (SoundAt(kSoundGrind, at, 0.35f, g.grind))
					g.grindFor = 0.75f;  // as long as the stroke away
				break;
			}
		}

		RE::TESBoundObject* Material(RE::FormID a_id)
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			return dh ? dh->LookupForm<RE::TESBoundObject>(a_id, "Skyrim.esm") : nullptr;
		}
		// 0.37.0: what the thing takes, as at the benches: its own recipe's material (Requiem's, a mod's...), by how worn it is
		struct Price
		{
			RE::TESBoundObject* what = nullptr;
			int                 need = 0, have = 0;
			bool                Enough() const { return have >= need; }
		};
		Price PriceOf(const KitCore::Item& a_item)
		{
			Price p;
			auto  form = RE::TESForm::LookupByID(a_item.form);
			if (!Settings::Get().kitCost || !form)
				return p;
			const auto [mat, per] = Wear::MaterialOfItem(form);
			p.need = KitCore::Need(mat != nullptr, a_item.units, per);
			p.what = p.need > 0 ? (mat ? mat : Material(kStrips)) : nullptr;
			if (!p.what)
				p.need = 0;
			else
				p.have = Wear::CountOfItem(RE::PlayerCharacter::GetSingleton(), p.what);
			return p;
		}
		bool Mend(const KitCore::Item& a_item)
		{
			const auto        p = PriceOf(a_item);
			const std::string what = p.what ? p.what->GetName() : "";
			if (!p.Enough()) {
				RE::SendHUDMessage::ShowHUDMessage(Text::F("Need", a_item.name, p.need, what, p.have).c_str());
				return false;
			}
			if (!(a_item.kind == KitCore::Kind::kWeapon ? Weapons::MakeWhole(a_item.form, a_item.copy) : Wear::MakeWhole(a_item.form, a_item.copy))) {
				logger::info("kit: {} is not there any more: nothing paid", a_item.name);
				return false;
			}
			if (p.what)
				RE::PlayerCharacter::GetSingleton()->RemoveItem(p.what, p.need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			const std::string paid = p.what ? Text::F("Paid", p.need, what) : std::string();
			RE::SendHUDMessage::ShowHUDMessage(Text::F("Repaired", a_item.name, paid).c_str());
			logger::info("kit: {} mended{}", a_item.name, paid);
			return true;
		}

		void To(Phase a_p)
		{
			g.phase = a_p;
			g.t = 0.0f;
		}

		void Release()
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			player->NotifyAnimationGraph("IdleForceDefaultState");
			OnPlayer("ObjectReference", "StopTranslation");
			for (const auto& t : g.tasks)
				Mark(t.job.plan.gesture, false);
			Controls(true);
			if (g.first)
				Static("Game", "ForceFirstPerson");
			PutAway();
			g = {};
			g_run = false;
		}

		// everything stops at once: nothing mended, nothing paid
		void Abort(const char* a_why, const char* a_say)
		{
			logger::info("kit: stopped ({})", a_why);
			if (g.phase == Phase::kWalk || g.phase == Phase::kTurn) {  // still standing
				PutAway();
				OnPlayer("ObjectReference", "StopTranslation");
				Controls(true);
				if (g.first)
					Static("Game", "ForceFirstPerson");
				g = {};
				g_run = false;
			} else if (g.held) {
				RE::PlayerCharacter::GetSingleton()->NotifyAnimationGraph("AnimObjectUnequip");
				Release();
			} else {
				PutAway();
				g = {};
				g_run = false;
			}
			if (a_say)
				Say(a_say);
		}

		// 0.36.0: may the kit lie there, and one kneel before it? Null: yes, and at what height; else what to say
		const char* Fits(const RE::NiPoint3& a_kit, float a_turn, float a_scale, const RE::TESObjectREFR* a_itself, float& o_z)
		{
			auto        player = RE::PlayerCharacter::GetSingleton();
			const float feet = player->GetPositionZ();
			o_z = Piece::GroundUnder(player, a_kit, feet, a_itself);
			const auto  s = KitCore::Spot({ a_kit.x, a_kit.y, o_z }, a_turn, a_scale);
			const float at = Piece::GroundUnder(player, { s.x, s.y, o_z }, feet, a_itself);
			logger::info("kit: the ground under it is {:.1f} from the player's feet, {:.1f} where one kneels", o_z - feet, at - feet);
			if (std::fabs(o_z - at) > 9.0f || std::fabs(o_z - feet) > 60.0f)
				return "KitSlope";
			return Piece::Wall(player, { s.x, s.y, at + 45.0f }, { a_kit.x, a_kit.y, at + 45.0f }) ? "KitNoRoom" : nullptr;
		}

		// one stretch of the way: the game walks the player to a marker (another mod: seen working in game)
		void Leg()
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			const auto& to = g.way.front();
			if (!g.mark) {
				auto dh = RE::TESDataHandler::GetSingleton();
				auto x = dh ? dh->LookupForm<RE::TESBoundObject>(0x3B, "Skyrim.esm") : nullptr;  // XMarker
				g.mark = x ? player->PlaceObjectAtMe(x, false) : nullptr;
				if (g.mark)
					g.mark->formFlags |= 1u << 14;
			}
			g.best = 1e9f;
			g.bestAt = 0.6f;  // the time to set off
			if (!g.mark)
				return;
			g.mark->SetPosition(to.x, to.y, player->GetPositionZ());
			OnPlayer("Actor", "PathToReference", static_cast<RE::TESObjectREFR*>(g.mark.get()), 0.4f);
		}

		void Moved(bool a_keep)  // the kit has its place, or goes back to the old one
		{
			auto kit = g.refs.empty() ? nullptr : g.refs.front();
			if (kit && a_keep) {
				const RE::NiPoint3 at = kit->GetPosition();
				float              z = 0.0f;
				if (const char* no = Fits(at, kit->GetAngleZ(), kit->GetScale(), kit.get(), z)) {
					Say(no);
					return;  // still in hand
				}
				PlaceRef(kit.get(), at.x, at.y, z, kit->GetAngleZ());
			} else if (kit && g.fresh) {  // 0.36.2: straight from the bag: back in it
				kit->Disable();
				kit->SetDelete(true);
				if (auto item = Own<RE::TESObjectMISC>(kItem))
					RE::PlayerCharacter::GetSingleton()->AddObjectToContainer(item, nullptr, 1, nullptr);
				Say("KitTaken");
			} else if (kit)
				PlaceRef(kit.get(), g.was.x, g.was.y, g.was.z, g.wasTurn.z);
			if (g.fresh && a_keep)
				Say("KitLaid");
			logger::info("kit: moved, {}", a_keep ? "put there" : g.fresh ? "back in the bag" : "back where it was");
			g_moving = false;
			Controls(true);
			g = {};
			g_run = false;
		}

		// VR edition: nothing is taken from the player, who stays in first person and strikes the anvil themselves
		void Hands(float a_dt)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			if (g.refs.empty() || !g.refs.front() || g.refs.front()->IsDisabled() || g.refs.front()->IsDeleted())
				return Abort("the kit is gone", nullptr);
			if (g_struck.exchange(false) || player->IsInCombat())
				return Abort("a fight", "KitStopped");
			const auto kit = g.refs.front()->GetPosition();
			if (g.t > 90.0f || player->GetPosition().GetDistance(kit) > 300.0f) {
				logger::info("kit: {} blow(s) felt; the left hand came within {:.0f} units aside, {:.0f} a second down; the right {:.0f}, {:.0f}", g.beats, g.hand[0].nearest, g.hand[0].fastest,
					g.hand[1].nearest, g.hand[1].fastest);
				return Abort(g.t > 90.0f ? "no more blows for too long" : "the player walked away", "KitStopped");
			}
			const RE::NiPoint3 face{ kit.x, kit.y, kit.z + KitCore::kTop * g.scale };
			const float        reach = player->AsActorState()->IsWeaponDrawn() ? HandCore::kArmed : HandCore::kBare;
			bool               any = false;
			for (int i = 0; i < 2; ++i) {
				RE::NiPoint3 at;
				if (!Vr::HandAt(i == 0, at))
					continue;
				any = true;
				const auto blow = g.hand[i].Look({ at.x - face.x, at.y - face.y, at.z - face.z }, a_dt, reach);
				if (!blow)
					continue;
				Beat();
				g.t = 0.0f;
				logger::info("kit: blow {} of {}, {} hand, {:.0f} units a second, {:.0f} above the anvil, {:.0f} aside", g.beats, Settings::Get().vrKitBlows, i ? "right" : "left", blow->speed, blow->height, blow->aside);
				if (g.beats >= Settings::Get().vrKitBlows) {
					const auto item = g.item;
					const auto ref = g.refs.front()->CreateRefHandle();
					PutAway();
					g = {};
					g_run = false;
					logger::info("kit: the last blow");
					if (Mend(item))
						Again(ref, item.kind);
					return;
				}
			}
			if ((g.unread = any ? 0.0f : g.unread + a_dt) > 2.0f) {
				logger::warn("kit: the hands cannot be read: mended at once. Please send this log");
				const auto item = g.item;
				PutAway();
				g = {};
				g_run = false;
				Mend(item);
			}
		}

		void Step(float a_dt)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			auto ui = RE::UI::GetSingleton();
			if (g.phase == Phase::kNone || !player || !ui)
				return;
			if (ui->GameIsPaused())  // a menu, the console: time stands still
				return;
			g.t += a_dt;
			if (!player->Is3DLoaded() || player->IsDead())
				return Abort("the player is gone", nullptr);
			if (g.phase == Phase::kHands)
				return Hands(a_dt);
			if (g.phase == Phase::kMove) {
				if (g.refs.empty() || !g.refs.front() || g.refs.front()->IsDeleted() || g_struck.exchange(false) || player->IsInCombat() || g.t > 90.0f)
					return Moved(false);
				if (const int b = g_button.exchange(0))
					return Moved(b == 1);
				if (g.t - g.lastMove < 0.04f)
					return;
				g.lastMove = g.t;
				auto        kit = g.refs.front().get();
				const auto  at = player->GetPosition();
				const float turn = player->GetAngleZ(), reach = KitCore::Reach(player->GetAngleX(), 75.0f);
				const float x = at.x + reach * std::sin(turn), y = at.y + reach * std::cos(turn);
				const float z = Piece::GroundUnder(player, { x, y, at.z }, at.z, kit);
				PlaceRef(kit, x, y, std::fabs(z - at.z) < 60.0f ? z : at.z, turn);
				return;
			}
			if (g_struck.exchange(false) || player->IsInCombat())
				return Abort("a fight", "KitStopped");
			if (g.refs.empty() || !g.refs.front() || g.refs.front()->IsDisabled())
				return Abort("the kit is gone", nullptr);
			Quiet();
			CopyOn();
			if (g.phase >= Phase::kDown)
				Hide();
			switch (g.phase) {
			case Phase::kMenu:  // the question has just closed
				if (g.t < 0.25f)
					return;
				if (player->AsActorState()->IsWeaponDrawn())
					player->DrawWeaponMagicHands(false);
				return To(Phase::kSheathe);
			case Phase::kSheathe: {
				if (player->AsActorState()->IsWeaponDrawn() && g.t < 3.0f)
					return;
				auto       kit = g.refs.front().get();
				const auto k = kit->GetPosition();
				const auto me = player->GetPosition();
				g.heading = kit->GetAngleZ();
				g.scale = kit->GetScale();
				g.kitZ = k.z;
				float z = 0.0f;
				if (const char* no = Fits(k, g.heading, g.scale, kit, z))
					return Abort(no, no);
				g.feet = KitCore::Spot({ k.x, k.y, k.z }, g.heading, g.scale);
				g.feet.z = Piece::GroundUnder(player, { g.feet.x, g.feet.y, k.z }, k.z, kit);
				if (auto cam = RE::PlayerCamera::GetSingleton(); cam && cam->IsInFirstPerson())
					g.first = Static("Game", "ForceThirdPerson");
				Controls(false);
				const float away = std::hypot(me.x - g.feet.x, me.y - g.feet.y);
				logger::info("kit: {:.0f} units to walk, {:.0f} degrees to turn", away, std::fabs(KitCore::Turn(player->GetAngleZ() - g.heading)) * 57.3f);
				if (away <= 45.0f)
					return To(Phase::kTurn);
				g.way = KitCore::Way({ me.x, me.y, me.z }, { k.x, k.y, k.z }, g.heading, g.scale);
				Driven(true);
				return To(Phase::kWalk);
			}
			case Phase::kWalk: {  // the game takes the player a moment later: then the first stretch
				if (g.way.empty())
					return To(Phase::kTurn);
				if (g.best == 0.0f) {
					if (g.t >= 0.12f) {
						Leg();
						g.t = 0.0f;
					}
					return;
				}
				const auto  me = player->GetPosition();
				const float left = std::hypot(me.x - g.way.front().x, me.y - g.way.front().y);
				if (left < g.best - 2.0f)
					g.best = left, g.bestAt = (std::max)(g.bestAt, g.t);
				const bool there = left < 25.0f;
				if (!there && g.t < 5.0f && g.t - g.bestAt < 0.8f)
					return;
				g.way.erase(g.way.begin());
				if (there && !g.way.empty()) {
					Leg();
					g.t = 0.0f;
					return;
				}
				logger::info("kit: walked, {:.0f} units left{}", std::hypot(me.x - g.feet.x, me.y - g.feet.y), there ? "" : " (stuck: the rest is a slide)");
				Driven(false);
				return To(Phase::kTurn);
			}
			case Phase::kTurn: {  // the last steps and the turn, at a walking pace
				const auto  me = player->GetPosition();
				const float left = std::hypot(me.x - g.feet.x, me.y - g.feet.y), off = std::fabs(KitCore::Turn(player->GetAngleZ() - g.heading)) * 57.3f;
				if (g.turnFor == 0.0f) {
					const float speed = (std::max)(90.0f, left / 1.2f);
					g.turnFor = 0.05f + (std::max)(left / speed, off / 120.0f);
					if (left > 1.0f || off > 1.0f)
						OnPlayer("ObjectReference", "TranslateTo", float{ g.feet.x }, float{ g.feet.y }, float{ g.feet.z }, 0.0f, 0.0f, g.heading * 180.0f / std::numbers::pi_v<float>, float{ speed }, 120.0f);
				}
				if (g.t < g.turnFor)
					return;
				if (std::fabs(g.kitZ - g.feet.z) > 1.0f)  // on a slope: the hands must meet the anvil. Given its height back after
					OnRef(g.refs.front().get(), "ObjectReference", "SetPosition", g.refs.front()->GetPositionX(), g.refs.front()->GetPositionY(), float{ g.feet.z });
				OnPlayer("ObjectReference", "StopTranslation");
				OnPlayer("ObjectReference", "TranslateTo", float{ g.feet.x }, float{ g.feet.y }, float{ g.feet.z }, 0.0f, 0.0f, g.heading * 180.0f / std::numbers::pi_v<float> + 1.0f, 1000000.0f, 0.0001f);
				Mark(g.plan.gesture, true);
				return To(Phase::kStill);
			}
			case Phase::kStill: {  // OAR chooses a clip when it starts: the marker must be there first
				if (g.t < 0.35f)
					return;
				auto effect = Own<RE::EffectSetting>(kEffect + static_cast<RE::FormID>(g.plan.gesture));
				g_loopBegan = false;
				const bool sent = player->NotifyAnimationGraph("IdleKneelingEnter");
				logger::info("kit: kneeling {}, marker {}", sent ? "asked" : "refused by the game", effect && player->AsMagicTarget()->HasMagicEffect(effect));
				LayOut();
				return To(Phase::kDown);
			}
			case Phase::kDown:
				if (!g_loopBegan && g.t < 1.3f)  // the way down lasts a second
					return;
				logger::info("kit: at work after {:.2f} s{}", g.t, g_loopBegan ? "" : " (the game did not say so)");
				return To(Phase::kLoop);
			case Phase::kLoop: {
				const float last = KitCore::kLoop * static_cast<float>(g.tasks[g.at].job.turns);
				for (int n = KitCore::Passed(g.plan.gesture, g.t - a_dt - (g.t - a_dt <= 0.0f ? 0.001f : 0.0f), (std::min)(g.t, last - 0.001f)); n > 0; --n)
					Beat();
				if (g.grindFor > 0.0f && (g.grindFor -= a_dt) <= 0.0f && g.grind.IsValid()) {
					g.grind.FadeOutAndRelease(120);
					g.grind = {};
				}
				if (g.at + 1 < g.tasks.size()) {
					const auto next = g.tasks[g.at + 1].job.plan.gesture;
					if (!g.marked && g.t >= last - KitCore::kAhead) {
						g.marked = true;
						if (next != g.plan.gesture) {
							Mark(next, true);  // the new one first: never without
							Mark(g.plan.gesture, false);
						}
					}
					if (g.t < last)
						return;
					const bool other = next != g.plan.gesture;
					++g.at;
					g.t -= last;
					g.marked = false;
					g.plan = g.tasks[g.at].job.plan;
					g.real = g.tasks[g.at].real;
					if (other)
						Take(g.plan.gesture);
					LayOut();
					for (int n = KitCore::Passed(g.plan.gesture, -0.001f, g.t); n > 0; --n)
						Beat();
					return;
				}
				if (g.t < last)
					return;
				Mend(g.item);
				player->NotifyAnimationGraph("AnimObjectUnequip");
				Off(g.tool);
				player->NotifyAnimationGraph("IdleChairExitStart");
				logger::info("kit: work done, {} beat(s) heard", g.beats);
				return To(Phase::kUp);
			}
			case Phase::kUp:
				if (g.t >= 1.5f) {  // the way up of our clips
					const auto kit = g.refs.front()->CreateRefHandle();
					const auto kind = g.item.kind;
					Release();
					Again(kit, kind);
				}
				return;
			default:
				return;
			}
		}

		// a clock of its own while someone kneels, the steps on the game's thread; never two waiting
		void Clock()
		{
			g_run = true;
			const int mine = ++g_clock;
			std::thread([mine]() {
				static std::atomic<bool> asked{ false };
				asked = false;
				while (g_run && g_clock == mine) {
					std::this_thread::sleep_for(25ms);
					if (!asked.exchange(true))
						SKSE::GetTaskInterface()->AddTask([mine]() {
							static auto last = std::chrono::steady_clock::now();
							static int  of = 0;
							const auto  now = std::chrono::steady_clock::now();
							const float dt = of == mine ? std::clamp(std::chrono::duration<float>(now - last).count(), 0.0f, 0.1f) : 0.0f;
							last = now;
							of = mine;
							asked = false;
							if (g_run && g_clock == mine)
								Step(dt);
						});
				}
			}).detach();
		}
	}

	bool IsOld(RE::FormID a_item)
	{
		auto f = Own<RE::AlchemyItem>(kOld);
		return f && f->GetFormID() == a_item;
	}
	bool IsItem(RE::FormID a_item)
	{
		auto f = Own<RE::TESObjectMISC>(kItem);
		return f && f->GetFormID() == a_item;
	}
	bool IsGround(const RE::TESObjectREFR* a_ref)
	{
		auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
		return base && base == Own<RE::TESObjectACTI>(kGround);
	}

	void Renew(int a_used)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto was = Own<RE::AlchemyItem>(kOld);
		auto now = Own<RE::TESObjectMISC>(kItem);
		if (!player || !was || !now)
			return;
		const int held = Wear::CountOfItem(player, was);
		if (held > 0)
			player->RemoveItem(was, held, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		if (held + a_used <= 0)
			return;
		player->AddObjectToContainer(now, nullptr, held + a_used, nullptr);
		logger::info("kit: {} old kit(s) made new", held + a_used);
		Say("KitOld");
	}

	namespace
	{
	void Dropped(const RE::NiPointer<RE::TESObjectREFR>& dropped, int a_count)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto item = Own<RE::TESObjectMISC>(kItem);
		auto ground = Own<RE::TESObjectACTI>(kGround);
		if (!player || !item || !ground || !dropped || dropped->GetBaseObject() != item)
			return;
		const auto  me = player->GetPosition();
		const float turn = player->GetAngleZ(), size = player->GetScale();
		const auto  p = KitCore::ToWorld({ me.x, me.y, me.z }, turn, size, KitCore::kKit);
		float       z = me.z;
		const char* no = player->IsOnMount() || player->AsActorState()->IsSwimming() || player->IsInMidair() ? "KitNotNow" : Fits({ p.x, p.y, me.z }, turn, size, dropped.get(), z);
		int         back = a_count;
		if (!no) {
			auto kit = player->PlaceObjectAtMe(ground, true);  // kept in the saved game
			if (kit) {
				if (std::fabs(size - 1.0f) > 0.005f)
					kit->SetScale(size);
				kit->SetAngle(RE::NiPoint3(0.0f, 0.0f, turn));
				kit->SetPosition(p.x, p.y, z);
				--back;
			} else
				no = "KitNotNow";
		}
		dropped->Disable();
		dropped->SetDelete(true);
		if (back > 0)
			player->AddObjectToContainer(item, nullptr, back, nullptr);
		logger::info("kit: {} dropped, {}, {} given back", a_count, no ? no : "laid out", back);
		Say(no ? no : "KitLaid");
	}

	std::atomic<int> g_look{ 0 };  // frames left to look for a dropped kit
	}

	void Look()
	{
		g_look = 120;
	}

	// 0.36.2: the game's own news of a drop did not bring the thing dropped.
	// It is looked for around the player instead, once out of the inventory
	void Tick()
	{
		const int left = g_look;
		if (left <= 0)
			return;
		g_look = left - 1;
		if (left % 6 != 0 || g.phase != Phase::kNone)
			return;
		auto player = RE::PlayerCharacter::GetSingleton();
		auto item = Own<RE::TESObjectMISC>(kItem);
		auto tes = RE::TES::GetSingleton();
		if (!player || !item || !tes || !player->Is3DLoaded())
			return;
		RE::NiPointer<RE::TESObjectREFR> found;
		tes->ForEachReferenceInRange(player, 500.0f, [&](RE::TESObjectREFR* a_ref) {
			if (!a_ref || a_ref->GetBaseObject() != item || a_ref->IsDisabled() || a_ref->IsDeleted())
				return RE::BSContainer::ForEachResult::kContinue;
			found.reset(a_ref);
			return RE::BSContainer::ForEachResult::kStop;
		});
		if (!found)
			return;
		g_look = 0;
		SKSE::GetTaskInterface()->AddTask([ref = found->CreateRefHandle()]() {
			if (auto r = ref.get(); r && !r->IsDisabled() && !r->IsDeleted())
				Dropped(r, (std::max)(1, static_cast<int>(r->extraList.GetCount())));
		});
	}

	namespace
	{
		void Move(const RE::NiPointer<RE::TESObjectREFR>& a_kit, bool a_fresh = false)
		{
			if (RE::PlayerCharacter::GetSingleton()->IsInCombat())
				return Say("KitCombat");
			g = {};
			g.refs.push_back(a_kit);
			g.was = a_kit->GetPosition();
			g.wasTurn = a_kit->GetAngle();
			g.fresh = a_fresh;
			g_struck = false;
			g_button = 0;
			// free to walk and look; no fighting, sneaking, menus nor activating
			Static("Game", "DisablePlayerControls", false, true, false, false, true, true, true, false, std::int32_t{ 0 });
			g.held = true;
			To(Phase::kMove);
			g_moving = true;
			Say(a_fresh ? "KitPlacing" : "KitMoving");
			Clock();
		}

		void TakeUp(const RE::NiPointer<RE::TESObjectREFR>& a_kit)
		{
			auto item = Own<RE::TESObjectMISC>(kItem);
			if (!item)
				return;
			a_kit->Disable();
			a_kit->SetDelete(true);
			RE::PlayerCharacter::GetSingleton()->AddObjectToContainer(item, nullptr, 1, nullptr);
			Say("KitTaken");
		}

	}

	namespace
	{
		// VR edition: out of the bag and onto the ground before the player, in one go. What does not fit never leaves the bag
		void LayDown(RE::TESObjectMISC* a_item, RE::TESObjectACTI* a_ground)
		{
			auto        player = RE::PlayerCharacter::GetSingleton();
			const auto  me = player->GetPosition();
			const float turn = player->GetAngleZ(), size = player->GetScale();
			const auto  p = KitCore::ToWorld({ me.x, me.y, me.z }, turn, size, KitCore::kKit);
			RE::NiPoint3 head;
			if (float facing = 0.0f; Vr::HeadAt(head, facing))
				logger::info("kit: the game turns the player to {:.0f} degrees, the headset looks to {:.0f}", turn * 57.3f, facing * 57.3f);
			float z = me.z;
			if (const char* no = Fits({ p.x, p.y, me.z }, turn, size, nullptr, z)) {
				logger::info("kit: not laid down ({})", no);
				return Say(no);
			}
			auto kit = player->PlaceObjectAtMe(a_ground, true);
			if (!kit)
				return Say("KitNotNow");
			if (std::fabs(size - 1.0f) > 0.005f)
				kit->SetScale(size);
			kit->SetAngle(RE::NiPoint3(0.0f, 0.0f, turn));
			kit->SetPosition(p.x, p.y, z);
			player->RemoveItem(a_item, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			logger::info("kit: laid down from the bag");
			Say("KitLaid");
		}
	}

	// 0.36.2: its rolled things are clicked in the inventory, shown before the player, and put down by them
	void Take()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto item = Own<RE::TESObjectMISC>(kItem);
		auto ground = Own<RE::TESObjectACTI>(kGround);
		if (!player || !item || !ground || g.phase != Phase::kNone || Wear::CountOfItem(player, item) <= 0)
			return;
		if (auto queue = RE::UIMessageQueue::GetSingleton())
			for (const auto menu : { RE::InventoryMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME, RE::TweenMenu::MENU_NAME })
				if (auto ui = RE::UI::GetSingleton(); ui && ui->IsMenuOpen(menu))
					queue->AddMessage(menu, RE::UI_MESSAGE_TYPE::kHide, nullptr);
		if (player->IsInCombat())
			return Say("KitCombat");
		if (player->IsOnMount() || player->AsActorState()->IsSwimming() || player->IsInMidair())
			return Say("KitNotNow");
		if (Vr::Is())  // no following the look, no button to put it there: it is laid down where a dropped one is
			return LayDown(item, ground);
		auto kit = player->PlaceObjectAtMe(ground, true);
		if (!kit)
			return Say("KitNotNow");
		player->RemoveItem(item, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
		const auto  me = player->GetPosition();
		const float turn = player->GetAngleZ(), size = player->GetScale();
		const auto  p = KitCore::ToWorld({ me.x, me.y, me.z }, turn, size, KitCore::kKit);
		if (std::fabs(size - 1.0f) > 0.005f)
			kit->SetScale(size);
		kit->SetAngle(RE::NiPoint3(0.0f, 0.0f, turn));
		kit->SetPosition(p.x, p.y, Piece::GroundUnder(player, { p.x, p.y, me.z }, me.z, kit.get()));
		logger::info("kit: taken from the bag, to be put down");
		Move(kit, true);
	}

	namespace
	{
		using Then = std::function<void(const RE::NiPointer<RE::TESObjectREFR>&, int)>;
		class Answer : public RE::IMessageBoxCallback
		{
		public:
			Answer(RE::ObjectRefHandle a_kit, Then a_then) : kit(a_kit), then(std::move(a_then)) {}
			void Run(std::uint8_t a_button) override
			{
				if (Vr::Is())
					logger::info("kit: answer {}", a_button);
				SKSE::GetTaskInterface()->AddTask([a_button, ref = kit, what = then]() {
					auto k = ref.get();
					if (k && !k->IsDisabled() && !k->IsDeleted() && g.phase == Phase::kNone)
						what(k, a_button);
				});
			}
			RE::ObjectRefHandle kit;
			Then                then;
		};

		// the game's own message box; the last button is the way out
		bool Box(RE::ObjectRefHandle a_kit, const std::string& a_text, const std::vector<std::string>& a_buttons, Then a_then)
		{
			auto box = RE::UIMessageDataFactory::Create<RE::MessageBoxData>();
			if (!Vr::BoxFits(box))
				return false;
			box->bodyText = a_text.c_str();
			for (const auto& b : a_buttons)
				box->buttonText.push_back(RE::BSString(b.c_str()));
			box->warningType = 4;
			box->cancelButtonIndex = static_cast<std::int32_t>(a_buttons.size()) - 1;
			box->callback = RE::BSTSmartPointer<RE::IMessageBoxCallback>(new Answer(a_kit, std::move(a_then)));
			box->menuDepth = 10;
			box->buttonPressOffset = 0;
			box->isCancellable = true;
			RE::MessageBoxMenu::QueueMessage(box);
			return true;
		}

		void Use(const RE::NiPointer<RE::TESObjectREFR>& a_kit, const KitCore::Item& a_item);

		std::vector<KitCore::Item> Things()
		{
			std::vector<KitCore::Item> all;
			Wear::List(all);
			Weapons::List(all);
			KitCore::Sort(all);
			return all;
		}
		std::vector<KitCore::Item> Things(KitCore::Kind a_kind)
		{
			auto all = Things();
			std::erase_if(all, [&](const KitCore::Item& a_i) { return a_i.kind != a_kind; });
			return all;
		}
		std::string StateOf(const KitCore::Item& a_i)
		{
			if (!a_i.gone && a_i.percent <= 0 && a_i.units <= 0)
				return Text::Get("KitMarks");
			const std::string word = Text::Get(a_i.gone ? "KitGone" : a_i.units > 0 ? "KitDamaged" : "KitWorn");
			return Text::F("KitWear", word, a_i.percent);
		}
		std::string KindName(KitCore::Kind a_kind) { return Text::Get(std::format("KitKind{}", static_cast<int>(a_kind))); }

		void Kinds(const RE::NiPointer<RE::TESObjectREFR>& a_kit);
		void Pieces(const RE::NiPointer<RE::TESObjectREFR>& a_kit, KitCore::Kind a_kind, int a_page);

		void Piece1(const RE::NiPointer<RE::TESObjectREFR>& a_kit, const KitCore::Item& a_item, int a_page)
		{
			const auto        p = PriceOf(a_item);
			const std::string state = StateOf(a_item), what = p.what ? p.what->GetName() : "";
			const std::string cost = p.what ? Text::F("KitCost", p.need, what, p.have) : Text::Get("KitFree");
			std::string       text = KitCore::Short(a_item.name) + "\n" + state + "\n" + cost;
			std::vector<std::string> buttons;
			if (p.Enough())
				buttons.push_back(Text::Get("KitMendIt"));
			else
				text += "\n" + Text::Get("KitShort");
			buttons.push_back(Text::Get("KitBack"));
			Box(a_kit->CreateRefHandle(), text, buttons, [a_item, a_page, can = p.Enough()](const RE::NiPointer<RE::TESObjectREFR>& a_k, int a_b) {
				if (can && a_b == 0)
					Use(a_k, a_item);
				else
					Pieces(a_k, a_item.kind, a_page);
			});
		}

		void Pieces(const RE::NiPointer<RE::TESObjectREFR>& a_kit, KitCore::Kind a_kind, int a_page)
		{
			auto      items = Things(a_kind);
			const int total = static_cast<int>(items.size()), pages = KitCore::Pages(total);
			if (!total)
				return Kinds(a_kit);
			a_page = a_page < pages ? a_page : 0;
			std::string text = KindName(a_kind);
			if (pages > 1)
				text += std::format(" {}/{}", a_page + 1, pages);
			std::vector<std::string> buttons;
			for (int i = 0; i < KitCore::Rows(total, a_page); ++i) {
				const auto& it = items[static_cast<std::size_t>(a_page * KitCore::kRows + i)];
				text += std::format("\n{}. {} ({})", i + 1, KitCore::Short(it.name), StateOf(it));
				buttons.push_back(std::to_string(i + 1));
			}
			if (pages > 1)
				buttons.push_back(Text::Get("KitMore"));
			buttons.push_back(Text::Get("KitBack"));
			Box(a_kit->CreateRefHandle(), text, buttons, [items = std::move(items), total, pages, a_kind, a_page](const RE::NiPointer<RE::TESObjectREFR>& a_k, int a_b) {
				const int n = KitCore::Pick(a_b, total, a_page);
				if (n == KitCore::kMore)
					Pieces(a_k, a_kind, (a_page + 1) % pages);
				else if (n == KitCore::kBack)
					Kinds(a_k);
				else
					Piece1(a_k, items[static_cast<std::size_t>(n)], a_page);
			});
		}

		void Kinds(const RE::NiPointer<RE::TESObjectREFR>& a_kit)
		{
			const auto                 all = Things();
			std::vector<KitCore::Kind> kinds;
			std::vector<std::string>   buttons;
			for (const auto k : { KitCore::Kind::kArmor, KitCore::Kind::kClothes, KitCore::Kind::kWeapon })
				if (const auto n = std::ranges::count(all, k, &KitCore::Item::kind)) {
					kinds.push_back(k);
					buttons.push_back(std::format("{} ({})", KindName(k), n));
				}
			if (kinds.empty())
				return Say("KitNothing");
			buttons.push_back(Text::Get("KitBack"));
			Box(a_kit->CreateRefHandle(), Text::Get("KitWhat"), buttons, [kinds](const RE::NiPointer<RE::TESObjectREFR>& a_k, int a_b) {
				if (a_b >= 0 && a_b < static_cast<int>(kinds.size()))
					Pieces(a_k, kinds[static_cast<std::size_t>(a_b)], 0);
				else
					Ask(a_k->CreateRefHandle());
			});
		}

		void Again(RE::ObjectRefHandle a_kit, KitCore::Kind a_kind)
		{
			auto k = a_kit.get();
			auto player = RE::PlayerCharacter::GetSingleton();
			if (Vr::Is() && !Settings::Get().vrKitMenu)
				return;  // no question there
			if (k && !k->IsDisabled() && !k->IsDeleted() && player && !player->IsInCombat() && !Things().empty())
				Pieces(k, a_kind, 0);
		}
	}

	namespace
	{
		// VR edition, no question asked: what can be paid for is mended, the most damaged first (with bKitHands, that one only: it is struck).
		// Nothing to mend, or nothing that can be paid for: the kit is taken back
		void NoQuestion(const RE::NiPointer<RE::TESObjectREFR>& a_kit)
		{
			const auto all = Things();
			int        done = 0;
			for (const auto& i : all) {
				if (!PriceOf(i).Enough())
					continue;
				if (Settings::Get().vrKitHands)
					return Use(a_kit, i);
				done += Mend(i) ? 1 : 0;
			}
			logger::info("kit: activated, no question asked: {} of {} mended", done, all.size());
			if (done)
				return;
			if (!all.empty())
				Say("KitShort");
			TakeUp(a_kit);
		}
	}

	void Ask(RE::ObjectRefHandle a_ref)
	{
		if (g.phase != Phase::kNone || !a_ref.get())
			return;
		if (Vr::Is() && !Settings::Get().vrKitMenu)
			return NoQuestion(a_ref.get());
		std::vector<std::string> buttons;
		for (const char* k : { "KitDoMend", "KitDoMove", "KitDoTake", "KitDoLeave" })
			if (!Vr::Is() || std::string_view(k) != "KitDoMove")
				buttons.push_back(Text::Get(k));
		const bool asked = Box(a_ref, Text::Get("KitTitle"), buttons, [](const RE::NiPointer<RE::TESObjectREFR>& a_k, int a_b) {
			if (Vr::Is() && a_b >= 1)
				++a_b;  // "move it" is not offered there
			if (a_b == 0)
				Kinds(a_k);
			else if (a_b == 1)
				Move(a_k);
			else if (a_b == 2)
				TakeUp(a_k);
		});
		if (!asked && Vr::Is())
			NoQuestion(a_ref.get());
	}

	void OnButton(const RE::ButtonEvent& a_button)
	{
		if (!g_moving)
			return;
		auto map = RE::ControlMap::GetSingleton();
		auto names = RE::UserEvents::GetSingleton();
		auto ui = RE::UI::GetSingleton();
		if (!map || !names || !ui || ui->GameIsPaused())
			return;
		// the key itself: while activating is off, the game may give the press no name
		const auto id = a_button.GetIDCode();
		if (id == map->GetMappedKey(names->activate, a_button.GetDevice()))
			g_button = 1;
		else if (id == map->GetMappedKey(names->readyWeapon, a_button.GetDevice()))
			g_button = 2;
	}

	namespace
	{
	void Use(const RE::NiPointer<RE::TESObjectREFR>& a_kit, const KitCore::Item& a_item)
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || g.phase != Phase::kNone)
			return;
		auto       thing = RE::TESForm::LookupByID<RE::TESBoundObject>(a_item.form);
		const bool weapon = a_item.kind == KitCore::Kind::kWeapon;
		const auto jobs = KitCore::Jobs(weapon ? KitCore::Worst{} : a_item.worst, {}, weapon ? a_item.worst : KitCore::Worst{}, std::clamp(s.kitTurns, 1, 5));
		if (!thing || jobs.empty())
			return Say("KitNothing");
		if (Vr::Is() && !s.vrKitHands) {  // whatever bKit says: a camera or a walk that is not one's own makes one sick with a headset on
			if (Mend(a_item))
				Again(a_kit->CreateRefHandle(), a_item.kind);
			return;
		}
		if (Vr::Is()) {
			if (player->IsInCombat())
				return Say("KitCombat");
			g = {};
			g.item = a_item;
			g.refs.push_back(a_kit);
			const auto k = a_kit->GetPosition();
			g.heading = a_kit->GetAngleZ();
			g.scale = a_kit->GetScale();
			g.kitZ = k.z;
			g.feet = KitCore::Spot({ k.x, k.y, k.z }, g.heading, g.scale);
			g.plan = jobs.front().plan;
			// our own broken piece on the anvil: theirs is only copied from a body, and which one shows in VR is not known
			const auto what = g.plan.work == Work::kReal ? Work::kPlate : g.plan.work;
			Put(Own<RE::TESObjectSTAT>(kStatWork[static_cast<int>(what)]), { KitCore::kKit.x, KitCore::kKit.y, KitCore::kTop }, what == Work::kPlate ? std::numbers::pi_v<float> * 0.5f : 0.0f);
			g.plan.gesture = Gesture::kHammer;  // heard and seen at each blow
			for (int i = 0; i < 2; ++i) {
				RE::NiPoint3 at;
				std::string  name;
				const bool   seen = Vr::HandAt(i == 0, at, &name);
				logger::info("kit: {} hand: {}", i ? "right" : "left", seen ? std::format("node '{}', {:.0f} units above the ground, {:.0f} from the kit", name, at.z - k.z, std::hypot(at.x - k.x, at.y - k.y)) : std::string("not readable"));
			}
			g_struck = false;
			To(Phase::kHands);
			Say("KitHands");
			Clock();
			return;
		}
		if (!s.kit) {  // no kneeling: at once, as the powder did
			if (Mend(a_item))
				Again(a_kit->CreateRefHandle(), a_item.kind);
			return;
		}
		if (player->IsInCombat())
			return Say("KitCombat");
		auto st = player->AsActorState();
		if (player->IsOnMount() || st->IsSwimming() || player->IsInMidair() || st->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal || st->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal)
			return Say("KitNotNow");
		g = {};
		g.item = a_item;
		g.refs.push_back(a_kit);
		for (const auto& j : jobs) {
			g.tasks.push_back({ j, thing });
			logger::info("kit: to mend: {}, gesture {}, {} turn(s)", a_item.name, static_cast<int>(j.plan.gesture), j.turns);
		}
		g.plan = g.tasks.front().job.plan;
		g.real = g.tasks.front().real;
		g_struck = false;
		To(Phase::kMenu);
		Clock();
	}
	}

	void OnHit()
	{
		if (g_run)
			g_struck = true;
	}

	void OnGraphEvent(const char* a_tag)
	{
		if (g_run && a_tag && _stricmp(a_tag, "tailKneel") == 0)
			g_loopBegan = true;
	}

	void Clear()
	{
		g_run = false;
		g_struck = false;
		g_moving = false;
		g_savedBusy = false;
		if (g.grind.IsValid())
			g.grind.Stop();
		for (auto& h : g.hidden)
			if (h)
				h->SetAppCulled(false);
		g = {};
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		if (g.held && a_intfc->OpenRecord(kRecord, 1))
			a_intfc->WriteRecordData(std::uint32_t{ 1 });
	}

	void Load(SKSE::SerializationInterface* a_intfc)
	{
		std::uint32_t v = 0;
		a_intfc->ReadRecordData(v);
		g_savedBusy = v != 0;
	}

	void AfterLoad()
	{
		Renew(0);  // 0.36.0: the kits of the 0.35.x and the powders before them
		if (!std::exchange(g_savedBusy, false))
			return;
		logger::info("kit: this game was saved in the middle of a repair: controls given back");
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		player->NotifyAnimationGraph("IdleForceDefaultState");
		OnPlayer("ObjectReference", "StopTranslation");
		Static("Game", "SetPlayerAIDriven", false);
		Controls(true);
		for (RE::FormID i = 0; i < 3; ++i)
			if (auto spell = Own<RE::SpellItem>(kSpell + i))
				OnPlayer("Actor", "DispelSpell", static_cast<RE::SpellItem*>(spell));
		std::vector<RE::NiPointer<RE::TESObjectREFR>> ours;
		if (auto cell = player->GetParentCell())
			cell->ForEachReferenceInRange(player->GetPosition(), 400.0f, [&](RE::TESObjectREFR* a_ref) {
				auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
				if (base && (base == Own<RE::TESObjectSTAT>(kStatKit) || base == Own<RE::TESObjectSTAT>(kStatReal) || std::ranges::any_of(kStatWork, [&](RE::FormID a_id) { return base == Own<RE::TESObjectSTAT>(a_id); })))
					ours.emplace_back(a_ref);
				return RE::BSContainer::ForEachResult::kContinue;
			});
		for (auto& r : ours) {
			r->Disable();
			r->SetDelete(true);
		}
	}
}
