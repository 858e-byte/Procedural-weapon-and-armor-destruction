// Procedural Armor Destruction - the hair under a split helmet (0.17.6, trial). See Hair.h.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Hair.h"

#include "Armor3D.h"
#include "Cut.h"
#include "HairFit.h"
#include "Rule.h"
#include "Settings.h"

#include <mutex>
#include <set>
#include <thread>

namespace PAD::Hair
{
	namespace
	{
		// 0.22.0 (his rule of 12/12: the whole hair shows, tucked under what is left of the helmet; plan 2, point 48)
		struct Strand  // one shape of the head: hair, beard, or the face itself
		{
			RE::NiPointer<RE::BSGeometry>        geom;
			std::shared_ptr<const Cut::HeadMesh> made;  // as it was before us
			int                                  skin = 0;  // 1: the face; 2 (0.23.0): the mouth, the eyes, the brows
		};
		// the vertices of a head's shape as we keep them: the game may write its own again (expressions, a morph). Also read while drawing
		struct Held
		{
			RE::NiPointer<RE::BSGeometry> geom;
			RE::NiAVObject*               face = nullptr;  // only compared
			std::vector<float>            before, ours;    // four floats each
			std::size_t                   watch = 0;       // the vertex we moved the most
			int                           again = 0;
		};
		std::vector<Held> g_held;
		std::mutex        g_heldLock;
		std::atomic<int>  g_heldCount = 0;
		std::atomic<int>  g_serial = 0;

		struct Shown_
		{
			int                              side = 0;
			RE::NiPointer<RE::NiAVObject>    loaded;  // way B: our copy of the hair model (null: way A)
			RE::NiPointer<RE::NiNode>        parent;
			RE::NiPointer<RE::NiAVObject>    face;            // 0.20.1: the node the whole head hangs under
			RE::NiAVObject*                  root = nullptr;  // the actor's 3D (only compared)
			bool                             faceWasHidden = false;
			std::vector<Strand>              strands;
			std::uint64_t                    fitKey = 0;      // the helmet the strands were tucked under
			int                              serial = 0;      // the work under way (0: none)
			int                              again = 0, frames = 0;  // times hidden again by the game, frames looked at
			std::vector<RE::NiPointer<RE::BSGeometry>> unhidden;  // the game's head shapes we showed again (face, eyes, hair...)
			std::vector<std::pair<RE::NiPointer<RE::BSGeometry>, std::uint16_t>> parts;  // 0.18.0: ... and their skin partitions (body part number)
		};
		std::map<RE::FormID, Shown_> g_shown;
		struct Told
		{
			std::uint64_t open = 0;  // what Dynamic Helmet Hair was last told of
			int           waits = 0;
		};
		std::map<RE::FormID, Told> g_told;  // main thread
		std::recursive_mutex         g_lock;  // 0.20.1: Tick comes from the player's update, Sync from tasks

		// 0.20.1 (his tests of the 0.17.6 to the 0.20.0: never a face; his log: every shape of the head and every partition on, "1 shape
		// hidden"): the one thing hidden was the face's own node, above them all. It was shown once and never looked at again: only the shapes
		// were. Now the node, and what is above it, are looked at every frame. How many times the game hid them goes to the log
		bool Uncover(RE::NiAVObject* a_o)
		{
			if (!a_o || !a_o->GetAppCulled())
				return false;
			a_o->SetAppCulled(false);
			return true;
		}

		int UncoverAll(Shown_& a_s)
		{
			int n = 0;
			if (!a_s.face)
				return 0;
			if (Uncover(a_s.face.get())) {
				++n;
				a_s.faceWasHidden = true;
			}
			for (auto* up = a_s.face->parent; up && up != a_s.root; up = up->parent)
				n += Uncover(up) ? 1 : 0;
			for (auto& g : a_s.unhidden)
				n += Uncover(g.get()) ? 1 : 0;
			return n;
		}

		bool Write(RE::BSGeometry* a_g, const std::vector<float>& a_to, std::size_t a_watch = SIZE_MAX)
		{
			auto* shape = a_g ? a_g->AsDynamicTriShape() : nullptr;
			if (!shape)
				return false;
			auto&               rd = shape->GetDynamicTrishapeRuntimeData();
			RE::BSSpinLockGuard l(rd.lock);
			if (!rd.dynamicData || rd.dataSize < a_to.size() * sizeof(float))
				return false;
			if (a_watch != SIZE_MAX) {  // only when the game wrote its own again
				const float* now = static_cast<const float*>(rd.dynamicData) + a_watch * 4;
				const float* want = &a_to[a_watch * 4];
				if (std::fabs(now[0] - want[0]) + std::fabs(now[1] - want[1]) + std::fabs(now[2] - want[2]) < 0.02f)
					return false;
			}
			std::memcpy(rd.dynamicData, a_to.data(), a_to.size() * sizeof(float));
			rd.frameCount = 0;  // sent to the graphics card again
			return true;
		}

		void Loose(RE::BSGeometry* a_g)  // its own vertices and lists again
		{
			{
				std::scoped_lock l(g_heldLock);
				std::erase_if(g_held, [&](Held& h) {
					if (h.geom.get() != a_g)
						return false;
					Write(a_g, h.before);
					return true;
				});
				g_heldCount = static_cast<int>(g_held.size());
			}
			Cut::Unstyle(a_g);
		}

		void LooseAll(Shown_& a_s)
		{
			for (auto& t : a_s.strands)
				Loose(t.geom.get());
			a_s.strands.clear();
			a_s.fitKey = 0;
			a_s.serial = 0;
		}

		bool IsHelmetShape(RE::BSGeometry* a_g)
		{
			if (!a_g || a_g->GetAppCulled() || Cut::IsSkinShape(a_g))
				return false;
			std::string n = a_g->name.c_str() ? a_g->name.c_str() : "";
			std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return !Rule::IsCollisionName(n);
		}

		// what the helmet shows now: another partition each time it is cut, dented or holed
		std::uint64_t KeyOf(RE::Actor* a_actor, RE::TESObjectARMO* a_helmet)
		{
			const auto&   s = Settings::Get();
			std::uint64_t k = 1469598103934665603ull;
			const auto    mix = [&](std::uint64_t a_v) { k = (k ^ a_v) * 1099511628211ull; };
			mix(static_cast<std::uint64_t>(s.hairMargin * 100.0f));
			mix(s.hairHold ? 1 : 2);
			ForEachArmorGeometry(a_actor, a_helmet, [&](RE::BSGeometry* g) {
				auto* skin = IsHelmetShape(g) ? g->GetGeometryRuntimeData().skinInstance.get() : nullptr;
				auto* p = skin ? skin->skinPartition.get() : nullptr;
				mix(reinterpret_cast<std::uintptr_t>(p));
				for (std::uint32_t j = 0; p && j < p->numPartitions; ++j)
					mix(p->partitions[j].triangles);
			});
			return k | 1;
		}

		// the hair, the beard and the face among the shapes of the head
		std::vector<Strand> StrandsOf(RE::Actor* a_actor, const Shown_& a_s)
		{
			std::vector<Strand> out;
			std::set<std::string_view> names;
			using H = RE::BGSHeadPart::HeadPartType;
			if (auto* base = a_actor->GetActorBase())
				for (const auto t : { H::kHair, H::kFacialHair })
					if (auto* part = base->GetCurrentHeadPartByType(t)) {
						names.insert(part->formEditorID.c_str());
						for (auto* more : part->extraParts)
							if (more)
								names.insert(more->formEditorID.c_str());
					}
			names.erase("");
			auto*      face = a_actor->GetHeadPartObject(H::kFace);
			const auto look = [&](RE::NiAVObject* a_root, bool a_allHair) {
				if (a_root)
					RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* g) {
						if (std::ranges::any_of(out, [&](const Strand& t) { return t.geom.get() == g; }))
							return RE::BSVisit::BSVisitControl::kContinue;
						const int  skin = g == face ? 1 : !a_allHair ? 2 : 0;
						bool       hair = skin != 1 && (a_allHair || names.contains(g->name.c_str() ? g->name.c_str() : ""));
						if (!hair && skin != 1)
							if (auto* d = netimmerse_cast<RE::BSDismemberSkinInstance*>(g->GetGeometryRuntimeData().skinInstance.get())) {
								auto& rd = d->GetRuntimeData();
								for (std::int32_t i = 0; rd.partitions && i < rd.numPartitions && i < 64; ++i)
									hair = hair || rd.partitions[i].slot == 131 || rd.partitions[i].slot == 141;
							}
						std::string n = g->name.c_str() ? g->name.c_str() : "";
						std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						if ((!hair && !skin) || Rule::IsCollisionName(n))
							return RE::BSVisit::BSVisitControl::kContinue;
						auto made = std::make_shared<Cut::HeadMesh>();
						if (const char* why = Cut::ReadOnHead(g, *made))
							logger::info("hair: {}: '{}' left as it is ({})", a_actor->GetDisplayFullName(), g->name.c_str(), why);
						else
							out.push_back({ RE::NiPointer<RE::BSGeometry>(g), std::move(made), hair ? 0 : skin });
						return RE::BSVisit::BSVisitControl::kContinue;
					});
			};
			look(a_s.face.get(), false);
			look(a_actor->GetHeadPartObject(H::kHair), true);
			look(a_s.loaded.get(), true);
			return out;
		}

		struct Work  // what the thread is given, and gives back: no game object in it
		{
			RE::FormID                                        id = 0;
			int                                               serial = 0;
			HairFit::Surface                                  shell, skull;
			HairFit::Params                                   params;
			std::vector<std::shared_ptr<const Cut::HeadMesh>> made;
			std::vector<std::uint8_t>                         skin, physics;
			std::vector<HairFit::Result>                      done;
			double                                            ms = 0.0;
		};

		std::vector<HairFit::V> Points(const Cut::HeadMesh& a_m)
		{
			std::vector<HairFit::V> out(a_m.pos.size());
			for (std::size_t v = 0; v < out.size(); ++v)
				out[v] = { a_m.pos[v].x, a_m.pos[v].y, a_m.pos[v].z };
			return out;
		}

		void Show(Work& a_w);

		void Run(std::shared_ptr<Work> a_w)
		{
			try {
				const auto           t0 = std::chrono::steady_clock::now();
				const HairFit::Scene scene(std::move(a_w->shell), std::move(a_w->skull), a_w->params);
				for (std::size_t i = 0; i < a_w->made.size(); ++i) {
					const auto pos = Points(*a_w->made[i]);
					if (a_w->skin[i]) {
						HairFit::Result r;
						r.hide = a_w->skin[i] == 1 ? HairFit::SkinThrough(scene, pos, a_w->made[i]->tris) : HairFit::Covered(scene, pos, a_w->made[i]->tris);
						r.hidden = static_cast<std::size_t>(std::ranges::count(r.hide, std::uint8_t{ 1 }));
						a_w->done.push_back(std::move(r));
					} else {
						a_w->done.push_back(HairFit::Fit(scene, pos, a_w->made[i]->tris, a_w->physics[i] != 0, a_w->params.blend, a_w->params.ease));
					}
				}
				a_w->ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			} catch (const std::exception& e) {
				a_w->done.clear();
				logger::error("hair: {}", e.what());
			}
			SKSE::GetTaskInterface()->AddTask([a_w]() { Show(*a_w); });
		}

		void Show(Work& a_w)  // main thread
		{
			std::scoped_lock l(g_lock);
			auto             it = g_shown.find(a_w.id);
			if (it == g_shown.end() || it->second.serial != a_w.serial)
				return;  // the helmet was mended or taken off, or the head rebuilt, meanwhile
			auto& s = it->second;
			s.serial = 0;
			if (a_w.done.size() != s.strands.size())
				return;
			auto*       actor = RE::TESForm::LookupByID<RE::Actor>(a_w.id);
			const char* who = actor ? actor->GetDisplayFullName() : "?";
			for (std::size_t i = 0; i < s.strands.size(); ++i) {
				auto&       t = s.strands[i];
				auto&       r = a_w.done[i];
				const auto& m = *t.made;
				auto*       g = t.geom.get();
				Loose(g);
				if (!g->parent || (!r.hidden && !r.moved && r.keep.empty()))
					continue;
				std::vector<RE::NiPoint3> pos;  // back in the shape's own space; what did not move keeps its exact place
				const auto                back = m.toHead.Invert();
				if (!t.skin) {
					pos.resize(m.pos.size());
					for (std::size_t v = 0; v < pos.size(); ++v)
						pos[v] = back * RE::NiPoint3(r.pos[v].x, r.pos[v].y, r.pos[v].z);
				}
				const char* why = Cut::Restyle(g, r.hide, r.keep, m.head, m.dynamic ? std::vector<RE::NiPoint3>{} : pos);
				if (!t.skin && m.dynamic && r.moved) {
					Held  h;
					auto& rd = g->AsDynamicTriShape()->GetDynamicTrishapeRuntimeData();
					{
						RE::BSSpinLockGuard dl(rd.lock);
						if (rd.dynamicData && rd.dataSize >= pos.size() * 16) {
							h.before.resize(pos.size() * 4);
							std::memcpy(h.before.data(), rd.dynamicData, pos.size() * 16);
						}
					}
					if (!h.before.empty()) {
						h.ours = h.before;
						for (std::size_t v = 0; v < pos.size(); ++v)
							if (r.pos[v].x != m.pos[v].x || r.pos[v].y != m.pos[v].y || r.pos[v].z != m.pos[v].z)
								h.ours[v * 4] = pos[v].x, h.ours[v * 4 + 1] = pos[v].y, h.ours[v * 4 + 2] = pos[v].z;
						h.geom.reset(g);
						h.face = s.face.get();
						h.watch = r.mostAt;
						Write(g, h.ours);
						std::scoped_lock hl(g_heldLock);
						g_held.push_back(std::move(h));
						g_heldCount = static_cast<int>(g_held.size());
					}
				}
				if (t.skin)
					logger::info("hair: {}: '{}': {} of {} triangles under or past the metal hidden{}{}", who, g->name.c_str(), r.hidden, r.hide.size(), why ? " - NOT DONE: " : "", why ? why : "");
				else
					logger::info("hair: {}: '{}' tucked: {} of {} vertices under the helmet, {} moved (at most {:.1f}), {} of {} triangles hidden{}{}{}", who, g->name.c_str(), r.covered, r.pos.size(), r.moved, r.most,
						r.hidden, r.hide.size(), m.physics ? (r.keep.empty() ? ", physics" : ", physics held under the helmet") : "", why ? " - NOT CUT: " : "", why ? why : "");
			}
			logger::info("hair: {}: worked out in {:.0f} ms, aside", who, a_w.ms);
		}

		// the hair tucked under a_helmet as it is now; nothing when nothing changed. Main thread
		void Tuck(RE::Actor* a_actor, Shown_& io_s, RE::TESObjectARMO* a_helmet)
		{
			const auto& s = Settings::Get();
			if (!s.hairFit || !a_helmet) {
				if (!io_s.strands.empty())
					LooseAll(io_s);
				return;
			}
			if (io_s.serial)
				return;  // under way
			if (std::ranges::any_of(io_s.strands, [](const Strand& t) { return !t.geom->parent; }))
				LooseAll(io_s);  // another hairdo (RaceMenu): read again
			// Dynamic Helmet Hair already fits the hair under open helmets (not under those that cover the whole head). 0.32.6: asked each time,
			// for this actor: its settings change in game (off, no NPCs, followers only)
			const bool theirs = !a_helmet->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kHead) && OtherHandles(a_actor);
			const auto key = theirs ? KeyOf(a_actor, a_helmet) ^ 2 : KeyOf(a_actor, a_helmet);
			if (key == io_s.fitKey)
				return;
			io_s.fitKey = key;
			if (theirs) {
				if (!io_s.strands.empty()) {
					LooseAll(io_s);  // ours until now: the hair as it was before us
					io_s.fitKey = key;
				}
				logger::info("hair: {}: left to Dynamic Helmet Hair (open helmet)", a_actor->GetDisplayFullName());
				return;
			}
			auto w = std::make_shared<Work>();
			ForEachArmorGeometry(a_actor, a_helmet, [&](RE::BSGeometry* g) {
				if (!IsHelmetShape(g))
					return;
				Cut::HeadMesh m;
				if (const char* why = Cut::ReadOnHead(g, m)) {
					logger::info("hair: {}: '{}' of {} not counted ({})", a_actor->GetDisplayFullName(), g->name.c_str(), a_helmet->GetName(), why);
					return;
				}
				w->shell.Add(Points(m), m.tris);
			});
			if (w->shell.Empty()) {
				logger::info("hair: {}: nothing of {} to tuck the hair under", a_actor->GetDisplayFullName(), a_helmet->GetName());
				LooseAll(io_s);
				io_s.fitKey = key;
				return;
			}
			if (io_s.strands.empty())
				io_s.strands = StrandsOf(a_actor, io_s);
			if (io_s.strands.empty())
				return;
			for (auto& t : io_s.strands) {
				w->made.push_back(t.made);
				w->skin.push_back(static_cast<std::uint8_t>(t.skin));
				w->physics.push_back(t.made->physics && s.hairHold ? 1 : 0);
				if (t.skin == 1)
					w->skull.Add(Points(*t.made), t.made->tris);
			}
			w->params.margin = s.hairMargin;
			w->id = a_actor->GetFormID();
			w->serial = io_s.serial = ++g_serial;
			std::thread(Run, std::move(w)).detach();
		}

		// the head about to be drawn: our vertices again if the game wrote its own (as Dynamic Helmet Hair does)
		struct OnVisibleHook
		{
			static void thunk(RE::BSFaceGenNiNode* a_this, RE::NiCullingProcess& a_process, std::int32_t a_group)
			{
				if (g_heldCount.load(std::memory_order_relaxed) > 0) {
					std::scoped_lock l(g_heldLock);
					for (auto& h : g_held)
						if (h.face == a_this && Write(h.geom.get(), h.ours, h.watch))
							++h.again;
				}
				func(a_this, a_process, a_group);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		RE::NiPointer<RE::NiNode> Load(const char* a_model)
		{
			RE::NiPointer<RE::NiNode>         node;
			RE::BSModelDB::DBTraits::ArgsType args{};
			if (RE::BSModelDB::Demand(a_model, node, args) == RE::BSResource::ErrorCode::kNone && node)
				return node;
			const std::string withRoot = std::string("Meshes\\") + a_model;
			if (RE::BSModelDB::Demand(withRoot.c_str(), node, args) == RE::BSResource::ErrorCode::kNone && node)
				return node;
			return nullptr;
		}

		// 0.18.0 (his tests of the 0.17.6 and 0.17.7: half of the face missing, though the log said "loaded and shown"): a helmet
		// does not hide the head's shapes, it switches off the skin partitions (130 head, 131 hair, 141, 142, 143...) inside them
		// (BSDismemberSkinInstance). Those that are off are switched on again, and kept to be put back
		int ShowParts(RE::BSGeometry* a_g, Shown_* o_s)
		{
			auto* skin = a_g ? netimmerse_cast<RE::BSDismemberSkinInstance*>(a_g->GetGeometryRuntimeData().skinInstance.get()) : nullptr;
			if (!skin)
				return 0;
			auto& rd = skin->GetRuntimeData();
			int   n = 0;
			for (std::int32_t i = 0; rd.partitions && i < rd.numPartitions && i < 64; ++i)
				if (!rd.partitions[i].visible) {
					const auto slot = rd.partitions[i].slot;
					skin->UpdateDismemberPartion(slot, true);
					rd.partitions[i].visible = true;
					if (o_s && std::ranges::none_of(o_s->parts, [&](auto& p) { return p.first.get() == a_g && p.second == slot; }))
						o_s->parts.emplace_back(a_g, slot);
					++n;
				}
			return n;
		}

		std::string PartsOf(RE::BSGeometry* a_g)  // for the log
		{
			auto* skin = a_g ? netimmerse_cast<RE::BSDismemberSkinInstance*>(a_g->GetGeometryRuntimeData().skinInstance.get()) : nullptr;
			if (!skin)
				return "no partitions";
			std::string out;
			auto&       rd = skin->GetRuntimeData();
			for (std::int32_t i = 0; rd.partitions && i < rd.numPartitions && i < 64; ++i)
				out += std::format("{}{}{}", out.empty() ? "" : " ", rd.partitions[i].slot, rd.partitions[i].visible ? "" : " off");
			return out;
		}

		// a_recull: the shapes we showed are hidden again (the helmet is whole again and still worn). With the helmet off the
		// game shows them itself: hiding them would leave a face missing
		void Take(RE::FormID a_id, Shown_& a_s, bool a_recull = true)
		{
			LooseAll(a_s);
			if (a_s.loaded && a_s.loaded->parent)
				a_s.loaded->parent->DetachChild2(a_s.loaded.get());
			if (a_recull)
				for (auto& g : a_s.unhidden)
					g->SetAppCulled(true);  // as the game had it (it hides it again itself on its next update anyway)
			if (a_recull && a_s.face && a_s.faceWasHidden)
				a_s.face->SetAppCulled(true);
			if (a_recull)
				for (auto& [g, slot] : a_s.parts)
					if (auto* skin = netimmerse_cast<RE::BSDismemberSkinInstance*>(g->GetGeometryRuntimeData().skinInstance.get()))
						skin->UpdateDismemberPartion(slot, false);
			if (Settings::Get().debugLog)
				logger::info("hair: {:08X}: hidden again (helmet mended or off)", a_id);
		}
	}

	void Install()
	{
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BSFaceGenNiNode[0] };
		OnVisibleHook::func = vtbl.write_vfunc(0x34, OnVisibleHook::thunk);
	}

	void Sync(RE::Actor* a_actor, int a_side, RE::TESObjectARMO* a_helmet)
	{
		if (!a_actor)
			return;
		std::scoped_lock l(g_lock);
		const auto id = a_actor->GetFormID();
		auto       it = g_shown.find(id);
		if (!Settings::Get().helmetHair || a_side == 0 || !a_actor->Is3DLoaded()) {
			if (it != g_shown.end()) {
				using S = RE::BGSBipedObjectForm::BipedObjectSlot;
				const bool covered = a_actor->GetWornArmor(S::kHead) || a_actor->GetWornArmor(S::kHair);
				Take(id, it->second, covered);
				g_shown.erase(it);
			}
			return;
		}
		if (it != g_shown.end() && it->second.face && it->second.face.get() != a_actor->GetFaceNodeSkinned() && a_actor->GetFaceNodeSkinned()) {
			logger::info("hair: {}: the head was rebuilt", a_actor->GetDisplayFullName());  // 0.20.1: another face node: all over again
			Take(id, it->second, false);
			g_shown.erase(it);
			it = g_shown.end();
		}
		if (it != g_shown.end() && it->second.side == a_side) {
			// the game may hide its hair again on an update: shown again (way A)
			UncoverAll(it->second);
			for (auto& [g, slot] : it->second.parts)
				ShowParts(g.get(), nullptr);
			Tuck(a_actor, it->second, a_helmet);
			return;
		}
		if (it != g_shown.end()) {
			Take(id, it->second);
			g_shown.erase(it);
		}
		Shown_ s;
		s.side = a_side;
		// 0.17.7 (his test of the 0.17.6: "half of the face is invisible"): a closed helmet (the head slot) makes the game hide
		// the whole face, not the hair only. Every head shape the game hid under the face node (face, eyes, brows, beard, hair)
		// is shown again; the hair is then tucked under what is left of the helmet (0.22.0)
		using H = RE::BGSHeadPart::HeadPartType;
		auto*           hair = a_actor->GetHeadPartObject(H::kHair);
		RE::NiAVObject* head = hair;
		for (const auto t : { H::kFace, H::kEyes, H::kEyebrows, H::kFacialHair, H::kMisc, H::kScar })
			if (!head)
				head = a_actor->GetHeadPartObject(t);
		int             shown = 0, parts = 0;
		RE::NiAVObject* faceNode = a_actor->GetFaceNodeSkinned();
		if (!faceNode)
			faceNode = head && head->parent ? head->parent : head;
		if (faceNode) {
			s.face.reset(faceNode);
			s.root = a_actor->Get3D(false);
			s.faceWasHidden = faceNode->GetAppCulled();
			// what is above the head, for the log: the next one to read it must not have to guess
			std::string up;
			for (RE::NiAVObject* o = faceNode; o; o = o->parent) {
				up += std::format("{}'{}'{}{}", up.empty() ? "" : " < ", o->name.c_str(), o->GetAppCulled() ? " HIDDEN" : "", o->world.scale < 0.5f ? std::format(" scale {:.3f}", o->world.scale) : "");
				if (o == s.root)
					break;
			}
			logger::info("hair: {}: the head hangs under {}", a_actor->GetDisplayFullName(), up);
			shown += UncoverAll(s);
			RE::BSVisit::TraverseScenegraphGeometries(faceNode, [&](RE::BSGeometry* g) {
				if (g->GetAppCulled() || g->GetFlags().any(RE::NiAVObject::Flag::kHidden)) {
					s.unhidden.emplace_back(g);
					g->SetAppCulled(false);
					g->GetFlags().reset(RE::NiAVObject::Flag::kHidden);
					++shown;
				}
				logger::info("hair: {}: '{}': {}", a_actor->GetDisplayFullName(), g->name.c_str(), PartsOf(g));
				parts += ShowParts(g, &s);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}
		// way A: the hair is loaded under the face node, only hidden
		if (hair) {
			logger::info("hair: {} - its own head shown again under the split helmet (way A, {} shape(s) and {} partition(s) were hidden)", a_actor->GetDisplayFullName(), shown, parts);
			Tuck(a_actor, g_shown[id] = std::move(s), a_helmet);
			return;
		}
		if (shown || parts)
			logger::info("hair: {} - {} hidden shape(s) and {} partition(s) of the head shown again under the split helmet", a_actor->GetDisplayFullName(), shown, parts);
		// way B: load the hair head part's model, bound to the actor's bones
		auto base = a_actor->GetActorBase();
		auto part = base ? base->GetCurrentHeadPartByType(RE::BGSHeadPart::HeadPartType::kHair) : nullptr;
		auto root = a_actor->Get3D(false) ? a_actor->Get3D(false)->AsNode() : nullptr;
		const char* model = part ? part->GetModel() : nullptr;
		if (!root || !model || !model[0]) {
			logger::info("hair: {} - no hair to show (no head part of type hair)", a_actor->GetDisplayFullName());
			g_shown[id] = std::move(s);  // asked once
			return;
		}
		auto loaded = Load(model);
		RE::NiPointer<RE::NiObject> made(loaded ? loaded->Clone() : nullptr);
		auto* clone = made ? netimmerse_cast<RE::NiNode*>(made.get()) : nullptr;
		if (!clone || clone == loaded.get()) {
			logger::warn("hair: could not load '{}'", model);
			g_shown[id] = std::move(s);
			return;
		}
		bool ok = true;
		const Bones mineOf(a_actor, root);
		RE::BSVisit::TraverseScenegraphGeometries(clone, [&](RE::BSGeometry* g) {
			auto skin = g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones || !skin->boneWorldTransforms)
				return RE::BSVisit::BSVisitControl::kContinue;
			for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount(); ++i) {
				auto* real = skin->bones[i] ? mineOf[skin->bones[i]->name] : nullptr;
				if (!real) {
					ok = false;
					return RE::BSVisit::BSVisitControl::kStop;
				}
				skin->bones[i] = real;
				skin->boneWorldTransforms[i] = &real->world;
			}
			skin->rootParent = root;
			// the actor's hair colour
			if (auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(g->GetGeometryRuntimeData().shaderProperty.get());
				lsp && lsp->material && lsp->material->GetFeature() == RE::BSShaderMaterial::Feature::kHairTint && base->headRelatedData && base->headRelatedData->hairColor) {
				const auto& c = base->headRelatedData->hairColor->color;
				static_cast<RE::BSLightingShaderMaterialHairTint*>(lsp->material)->tintColor = { c.red / 255.0f, c.green / 255.0f, c.blue / 255.0f };
			}
			return RE::BSVisit::BSVisitControl::kContinue;
		});
		if (!ok) {
			logger::warn("hair: '{}' does not fit {}'s skeleton", model, a_actor->GetDisplayFullName());
			g_shown[id] = std::move(s);
			return;
		}
		OnlyShapes(clone);
		clone->name = "PAD hair";
		clone->local = RE::NiTransform();
		root->AttachChild(clone, true);
		RE::NiUpdateData ud{};
		clone->Update(ud);
		s.loaded = RE::NiPointer<RE::NiAVObject>(clone);
		s.parent = RE::NiPointer<RE::NiNode>(root);
		logger::info("hair: {} - hair '{}' loaded under the split helmet (way B)", a_actor->GetDisplayFullName(), model);
		Tuck(a_actor, g_shown[id] = std::move(s), a_helmet);
	}

	void Tick()
	{
		std::scoped_lock l(g_lock);
		for (auto& [id, s] : g_shown) {
			if (!s.face || !s.face->parent)
				continue;
			const int n = UncoverAll(s);
			s.again += n ? 1 : 0;
			if (++s.frames == 300) {
				int              written = 0;
				std::scoped_lock hl(g_heldLock);
				for (auto& h : g_held)
					written += h.face == s.face.get() ? h.again : 0;
				logger::info("hair: {:08X}: in 300 frames the game hid the head again {} time(s), and wrote its own hair again {} time(s)", id, s.again, written);
			}
		}
	}

	// 0.32.6: the function its author (hasaryo) exports for us. Main thread; the answer is not to be kept
	using Handling = bool (*)(RE::Actor*);
	static Handling OtherAsked()
	{
		static const auto f = []() -> Handling {
			const auto other = GetModuleHandleA("DynamicHelmetHair.dll");
			const auto it = other ? reinterpret_cast<Handling>(GetProcAddress(other, "DHH_IsHandlingActor")) : nullptr;
			if (other)
				logger::info("hair: Dynamic Helmet Hair found, {}", it ? "asked for each actor (DHH_IsHandlingActor)" : "an older version: every open helmet is left to it");
			return it;
		}();
		return f;
	}

	bool OtherHandles(RE::Actor* a_actor)
	{
		static const bool there = GetModuleHandleA("DynamicHelmetHair.dll") != nullptr;
		if (!there || !a_actor)
			return false;
		const auto ask = OtherAsked();
		return !ask || ask(a_actor);
	}

	bool OtherToTell()
	{
		static const bool there = GetModuleHandleA("DynamicHelmetHair.dll") != nullptr;
		return there && !OtherAsked();
	}

	// 0.30.5: it fits the hair again when SKSE says that someone's 3D was rebuilt (NiNodeUpdateEvent). Only its own listener is called: the
	// event sent to all would have the other mods (physics, RaceMenu) work for nothing. It only notes the actor, and works later, as for the game's
	static bool Tell(RE::Actor* a_actor)
	{
		using Event = SKSE::NiNodeUpdateEvent;
		auto* source = SKSE::GetNiNodeUpdateEventSource();
		const auto other = GetModuleHandleA("DynamicHelmetHair.dll");
		if (!source || !other)
			return false;
		std::vector<RE::BSTEventSink<Event>*> its;
		{
			RE::BSSpinLockGuard l(source->lock);
			for (auto* sink : source->sinks) {
				HMODULE of = nullptr;
				if (sink && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, *reinterpret_cast<const char* const*>(sink), &of) && of == other)
					its.push_back(sink);
			}
		}
		const Event e{ a_actor };
		for (auto* sink : its)
			sink->ProcessEvent(&e, source);
		return !its.empty();
	}

	void TellOther(const std::vector<Open>& a_worn)
	{
		if (!OtherToTell())
			return;
		std::set<RE::FormID> seen;
		const auto           say = [](RE::Actor* a_actor, bool a_open) {
            const bool told = Tell(a_actor);
            logger::info("hair: {}: the helmet is {}: {}", a_actor->GetDisplayFullName(), a_open ? "open" : "whole again or off",
                told ? "Dynamic Helmet Hair told to fit the hair again" : "Dynamic Helmet Hair could not be told (no listener of its own found)");
		};
		for (auto& w : a_worn) {
			const auto id = w.actor->GetFormID();
			seen.insert(id);
			const auto it = g_told.find(id);
			if (it == g_told.end() ? w.open == 0 : it->second.open == w.open)
				continue;
			auto& t = g_told[id];
			if (!w.shown && ++t.waits < 5)
				continue;  // the cut is still being worked out: the next second
			t = { w.open, 0 };
			say(w.actor, w.open != 0);
		}
		std::erase_if(g_told, [&](auto& e) {
			if (seen.contains(e.first))
				return e.second.open == 0 && e.second.waits == 0;
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(e.first);  // mended and forgotten, or taken off
			if (actor && actor->Is3DLoaded() && !actor->IsDead() && e.second.open)
				say(actor, false);
			return true;
		});
	}

	void Housekeeping()
	{
		std::scoped_lock l(g_lock);
		std::erase_if(g_shown, [](auto& e) {
			auto*      actor = RE::TESForm::LookupByID<RE::Actor>(e.first);
			const bool gone = !actor || !actor->Is3DLoaded() || (e.second.loaded && (!e.second.loaded->parent || !e.second.parent || !e.second.parent->parent));
			if (gone)
				LooseAll(e.second);  // nothing of a head no longer there is kept
			return gone;
		});
	}

	void Clear()
	{
		std::scoped_lock l(g_lock);
		for (auto& [id, s] : g_shown)
			Take(id, s);
		g_shown.clear();
		g_told.clear();
	}
}
