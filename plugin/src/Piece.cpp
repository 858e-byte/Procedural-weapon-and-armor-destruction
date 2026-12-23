// Procedural Armor Destruction - the plate that comes off and falls to the ground
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plate is a clone of the worn part drawing only the plate's triangles (a private partition from Cut), on a skin of
// its own whose bones are stand-in nodes frozen where the real bones were at the break. All of it hangs under one node
// attached to the actor's 3D root; each frame that node is placed so the plate flies, tumbles and lands, whatever the actor
// does. 0.18.0: its own small rigid body (Fall.h), the ground and the walls by the game's ray cast; nothing is added to the
// game's physics world. It goes after a while, or with the actor's 3D.
#include "Piece.h"

#include "Fall.h"
#include "Feel.h"
#include "Rule.h"
#include "Settings.h"

namespace PAD::Piece
{
	namespace
	{
		struct Falling
		{
			RE::NiPointer<RE::NiNode>                  root;
			RE::NiPointer<RE::NiNode>                  parent;
			std::vector<RE::NiPointer<RE::NiAVObject>> keep;
			RE::NiTransform                            rootWorld0;  // the root's world at the break
			Fall::Body                                 body;
			Fall::Ground                               ground;
			RE::NiPoint3                               castAt;       // where the ground was last looked for
			float                                      feetZ = 0.0f, age = 0.0f;
			RE::NiPointer<RE::Actor>                   actor;        // for the ground under it as it flies (step 9)
			int                                        kind = -1;    // its material
			bool                                       heard = false;
			RE::FormID                                 of = 0;       // the piece or weapon it comes from
		};
		std::vector<Falling> g_falling;

		Fall::V      To(const RE::NiPoint3& a_p) { return { a_p.x, a_p.y, a_p.z }; }
		RE::NiPoint3 From(const Fall::V& a_v) { return { static_cast<float>(a_v.x), static_cast<float>(a_v.y), static_cast<float>(a_v.z) }; }

		// the corners a cut-off plate really has, in the world, where the body was at the break (its own skinning, by the
		// strongest bone of each)
		void PointsOf(const Cut::FallenPart& a_part, std::vector<Fall::V>& o_p)
		{
			auto* skin = a_part.source ? a_part.source->GetGeometryRuntimeData().skinInstance.get() : nullptr;
			auto* parts = a_part.plates.get();
			if (!skin || !skin->skinData || !skin->bones || !parts)
				return;
			const std::uint32_t nb = skin->skinData->GetBoneCount();
			for (std::uint32_t j = 0; j < parts->numPartitions; ++j) {
				const auto& part = parts->partitions[j];
				auto*       list = part.buffData;
				if (!list || !list->rawVertexData || !list->rawIndexData || part.triangles < 2)
					continue;
				RE::BSGraphics::VertexDesc desc = list->vertexDesc;
				if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED))
					continue;
				const std::uint32_t stride = desc.GetSize(), posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION), skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING);
				const std::uint32_t n = part.triangles * 3u, every = (std::max)(1u, n / 1500u);
				for (std::uint32_t i = 0; i < n; i += every) {
					const std::uint32_t v = list->rawIndexData[i];
					if (v >= parts->vertexCount)
						return;
					const std::uint8_t* vx = list->rawVertexData + static_cast<std::size_t>(v) * stride;
					float               most = 0.0f;
					int                 bone = -1;
					for (int k = 0; k < 4; ++k) {
						std::uint16_t w;
						std::memcpy(&w, vx + skinAt + 2 * k, 2);
						if (const float f = Rule::HalfToFloat(w); f > most && vx[skinAt + 8 + k] < nb && skin->bones[vx[skinAt + 8 + k]])
							most = f, bone = vx[skinAt + 8 + k];
					}
					const auto at = Rule::ReadPosition(vx + posAt);
					if (bone >= 0 && Rule::IsSanePosition(at))
						o_p.push_back(To(skin->bones[bone]->world * (skin->skinData->GetBoneData()[bone].skinToBone * RE::NiPoint3(at.x, at.y, at.z))));
				}
			}
		}

		void PointsOf(RE::NiAVObject* a_root, std::vector<Fall::V>& o_p)
		{
			RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* g) {
				auto*       s = netimmerse_cast<RE::BSTriShape*>(g);
				const auto& rd = g->GetGeometryRuntimeData();
				if (!s || rd.skinInstance || !rd.rendererData || !rd.rendererData->rawVertexData)
					return RE::BSVisit::BSVisitControl::kContinue;
				RE::BSGraphics::VertexDesc desc = rd.rendererData->vertexDesc;
				const std::uint32_t        n = s->GetTrishapeRuntimeData().vertexCount, stride = desc.GetSize();
				if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0 || stride < 12 || stride > 128)
					return RE::BSVisit::BSVisitControl::kContinue;
				for (std::uint32_t v = 0, every = (std::max)(1u, n / 1500u); v < n; v += every) {
					const auto at = Rule::ReadPosition(rd.rendererData->rawVertexData + static_cast<std::size_t>(v) * stride);
					if (Rule::IsSanePosition(at))
						o_p.push_back(To(g->world * RE::NiPoint3(at.x, at.y, at.z)));
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}

		// a wall between two places (the same ray cast as the ground's)
		bool WallBetween(RE::Actor* a_actor, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, RE::NiPoint3& o_normal)
		{
			auto cell = Settings::Get().groundRayCast && a_actor ? a_actor->GetParentCell() : nullptr;
			auto world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world)
				return false;
			const float     scale = RE::bhkWorld::GetWorldScale();
			RE::bhkPickData pick;
			pick.rayInput.from = RE::hkVector4(a_from.x * scale, a_from.y * scale, a_from.z * scale, 0.0f);
			pick.rayInput.to = RE::hkVector4(a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f);
			pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			{
				RE::BSReadLockGuard lock(world->worldLock);
				if (!world->PickObject(pick) || !pick.rayOutput.HasHit())
					return false;
			}
			alignas(16) float n[4];
			_mm_store_ps(n, pick.rayOutput.normal.quad);
			o_normal = RE::NiPoint3(n[0], n[1], 0.0f);
			if (std::fabs(n[2]) > 0.6f || o_normal.Length() < 0.3f)
				return false;  // ground or ceiling
			o_normal.Unitize();
			return true;
		}

		// step 9: the ground under a point, by the game's own ray cast (line-of-sight layer: what stops a look stops a
		// plate), in the actor's cell; a_fallback if nothing is hit within 2000 units
		float GroundZ(RE::Actor* a_actor, const RE::NiPoint3& a_at, float a_fallback, RE::NiPoint3* o_normal = nullptr)
		{
			if (o_normal)
				*o_normal = RE::NiPoint3(0.0f, 0.0f, 1.0f);
			if (!Settings::Get().groundRayCast || !a_actor)
				return a_fallback;
			auto cell = a_actor->GetParentCell();
			auto world = cell ? cell->GetbhkWorld() : nullptr;
			if (!world)
				return a_fallback;
			const float      scale = RE::bhkWorld::GetWorldScale();
			const RE::NiPoint3 from(a_at.x, a_at.y, a_at.z + 30.0f), to(a_at.x, a_at.y, a_at.z - 2000.0f);
			RE::bhkPickData  pick;
			pick.rayInput.from = RE::hkVector4(from.x * scale, from.y * scale, from.z * scale, 0.0f);
			pick.rayInput.to = RE::hkVector4(to.x * scale, to.y * scale, to.z * scale, 0.0f);
			pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			{
				RE::BSReadLockGuard lock(world->worldLock);
				if (!world->PickObject(pick) || !pick.rayOutput.HasHit())
					return a_fallback;
			}
			const float hitZ = from.z + (to.z - from.z) * pick.rayOutput.hitFraction;
			// 0.8.9 (code review): the ray starts inside the actor (at the shoulder); if it stops on the actor's own body
			// (or on anything well above the feet), the plate would lie in the air: then the feet, as before 0.8.5
			if (hitZ > a_fallback + 40.0f)
				return a_fallback;
			if (o_normal) {
				// 0.9.0: the ground's slope (the plan's step 9, left out in 0.8.5); a wall or worse (over 60 degrees): flat
				alignas(16) float n[4];
				_mm_store_ps(n, pick.rayOutput.normal.quad);
				RE::NiPoint3 up(n[0], n[1], n[2]);
				if (up.Length() > 0.5f) {
					up.Unitize();
					if (up.z >= 0.5f)
						*o_normal = up;
				}
			}
			return hitZ;
		}

		void Place(Falling& f)
		{
			RE::NiTransform d;
			const auto      m = Fall::TurnOf(f.body);
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					d.rotate.entry[i][j] = static_cast<float>(m[i][j]);
			d.translate = From(f.body.pos) - d.rotate * From(f.body.box.centre);
			d.scale = 1.0f;
			f.root->local = f.parent->world.Invert() * (d * f.rootWorld0);
			RE::NiUpdateData ud{};
			f.root->Update(ud);
		}

		void LookForGround(Falling& f)
		{
			f.castAt = From(f.body.pos);
			RE::NiPoint3 normal;
			const float  z = GroundZ(f.actor.get(), f.castAt, f.feetZ, &normal);
			f.ground = { { f.body.pos.x, f.body.pos.y, z }, To(normal) };
		}

		// the throw: out from the body, along the blow, a little up
		void Throw(Falling& f, RE::Actor* a_actor, const std::vector<Fall::V>& a_points, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_push, float a_out, float a_along, float a_up,
			float a_turn)
		{
			Fall::Box box = Fall::BoxOf(a_points);
			if (a_points.size() < 3)
				box.centre = To(a_centre);
			const RE::NiPoint3 at = From(box.centre), body = a_actor->GetPosition();
			RE::NiPoint3       out(at.x - body.x, at.y - body.y, 0.0f);
			if (out.Length() > 0.01f)
				out.Unitize();
			RE::NiPoint3 push = a_push;
			if (push.Length() > 0.01f)
				push.Unitize();
			Fall::V axis = Fall::Unit({ out.y, -out.x, 0.3 }, { 1, 0, 0 });
			f.body.Start(box, To(out * a_out + push * a_along + RE::NiPoint3(0.0f, 0.0f, a_up)), axis * a_turn);
			f.feetZ = body.z;
			f.actor = RE::NiPointer<RE::Actor>(a_actor);
			LookForGround(f);
		}

		constexpr std::size_t kMost = 40;  // 0.15.3: at once; beyond, the oldest goes

		void Take(Falling& f)
		{
			if (f.root && f.root->parent)
				f.root->parent->DetachChild2(f.root.get());
		}

		RE::NiPointer<RE::BSGeometry> ClonePart(const Cut::FallenPart& a_part, RE::NiNode* a_root, RE::NiNode* a_parent,
			std::vector<RE::NiPointer<RE::NiAVObject>>& o_keep)
		{
			auto* g = a_part.source.get();
			auto* src = g->GetGeometryRuntimeData().skinInstance.get();
			if (!src || !src->skinData || !src->bones)
				return nullptr;
			const std::uint32_t   nb = src->skinData->GetBoneCount();
			const RE::NiTransform toParent = a_parent->world.Invert();
			RE::NiCloningProcess  process{};
			process.copyType = 2;  // unique names
			process.appendChar = '$';
			process.scale = RE::NiPoint3(1.0f, 1.0f, 1.0f);
			std::vector<RE::NiNode*> standIns(nb, nullptr);
			for (std::uint32_t i = 0; i < nb; ++i) {
				auto* bone = src->bones[i];
				if (!bone)
					continue;
				auto* n = RE::NiNode::Create();
				n->local = toParent * bone->world;
				a_root->AttachChild(n, true);
				o_keep.emplace_back(n);
				standIns[i] = n;
				process.cloneMap.emplace(static_cast<RE::NiObject*>(bone), static_cast<RE::NiObject*>(n));
			}
			if (src->rootParent)
				process.cloneMap.emplace(static_cast<RE::NiObject*>(src->rootParent), static_cast<RE::NiObject*>(a_root));
			RE::NiPointer<RE::NiObject> made(g->CreateClone(process));
			if (!made)
				return nullptr;
			g->ProcessClone(process);
			auto* clone = netimmerse_cast<RE::BSGeometry*>(made.get());
			auto* skin = clone ? clone->GetGeometryRuntimeData().skinInstance.get() : nullptr;
			if (!skin || skin == src || !skin->bones || !skin->boneWorldTransforms)
				return nullptr;  // never show a clone that shares the living actor's skin
			for (std::uint32_t i = 0; i < nb; ++i) {
				if (!standIns[i])
					return nullptr;
				skin->bones[i] = standIns[i];
				skin->boneWorldTransforms[i] = &standIns[i]->world;
			}
			skin->rootParent = a_root;
			skin->skinPartition = a_part.plates;
			clone->local = toParent * g->world;
			clone->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);
			return RE::NiPointer<RE::BSGeometry>(clone);
		}
	}

	float GroundUnder(RE::Actor* a_actor, const RE::NiPoint3& a_at, float a_feet, const RE::TESObjectREFR* a_not)
	{
		auto cell = Settings::Get().groundRayCast && a_actor ? a_actor->GetParentCell() : nullptr;
		auto world = cell ? cell->GetbhkWorld() : nullptr;
		if (!world)
			return a_feet;
		const float scale = RE::bhkWorld::GetWorldScale(), low = a_feet - 400.0f;
		RE::CFilter own;
		a_actor->GetCollisionFilterInfo(own);
		float z = a_feet + 60.0f;
		for (int i = 0; i < 10 && z > low; ++i) {
			RE::bhkPickData pick;
			pick.rayInput.from = RE::hkVector4(a_at.x * scale, a_at.y * scale, z * scale, 0.0f);
			pick.rayInput.to = RE::hkVector4(a_at.x * scale, a_at.y * scale, low * scale, 0.0f);
			pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			pick.rayInput.filterInfo.SetSystemGroup(own.GetSystemGroup());
			bool through = false;
			{
				RE::BSReadLockGuard lock(world->worldLock);
				if (!world->PickObject(pick) || !pick.rayOutput.HasHit())
					return low;
				const auto what = pick.rayOutput.rootCollidable->GetCollisionLayer();
				through = what == RE::COL_LAYER::kBiped || what == RE::COL_LAYER::kBipedNoCC || what == RE::COL_LAYER::kDeadBip || what == RE::COL_LAYER::kCharController || what == RE::COL_LAYER::kWeapon ||
				          (a_not && RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable) == a_not);
			}
			const float hit = z + (low - z) * pick.rayOutput.hitFraction;
			if (!through)
				return hit;
			z = hit - 2.0f;
		}
		return low;
	}
	bool  Wall(RE::Actor* a_actor, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to)
	{
		// 0.35.5: the look starts inside the actor, and stopped on
		// their own body. It now goes through every body, and says in the log what stops it
		auto cell = Settings::Get().groundRayCast && a_actor ? a_actor->GetParentCell() : nullptr;
		auto world = cell ? cell->GetbhkWorld() : nullptr;
		if (!world)
			return false;
		const float scale = RE::bhkWorld::GetWorldScale(), whole = a_from.GetDistance(a_to);
		RE::CFilter own;
		a_actor->GetCollisionFilterInfo(own);
		float gone = 0.0f;
		for (int i = 0; i < 8 && gone < whole; ++i) {
			const RE::NiPoint3 from = a_from + (a_to - a_from) * (gone / whole);
			RE::bhkPickData    pick;
			pick.rayInput.from = RE::hkVector4(from.x * scale, from.y * scale, from.z * scale, 0.0f);
			pick.rayInput.to = RE::hkVector4(a_to.x * scale, a_to.y * scale, a_to.z * scale, 0.0f);
			pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
			pick.rayInput.filterInfo.SetSystemGroup(own.GetSystemGroup());  // the game's way to leave out one's own body
			RE::COL_LAYER what;
			{
				RE::BSReadLockGuard lock(world->worldLock);
				if (!world->PickObject(pick) || !pick.rayOutput.HasHit())
					return false;
				what = pick.rayOutput.rootCollidable->GetCollisionLayer();
			}
			const float at = gone + (whole - gone) * pick.rayOutput.hitFraction;
			const bool  body = what == RE::COL_LAYER::kBiped || what == RE::COL_LAYER::kBipedNoCC || what == RE::COL_LAYER::kDeadBip || what == RE::COL_LAYER::kCharController || what == RE::COL_LAYER::kWeapon;
			alignas(16) float n[4];
			_mm_store_ps(n, pick.rayOutput.normal.quad);
			logger::info("room: something {:.0f} units ahead, layer {}, facing up {:.2f}{}", at, static_cast<int>(what), n[2], body ? ": a body, looked through" : "");
			if (!body)
				return std::fabs(n[2]) <= 0.6f;  // else ground or ceiling
			gone = at + 3.0f;
		}
		return false;
	}

	void Drop(RE::Actor* a_actor, const std::vector<Cut::FallenPart>& a_parts, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_push, int a_kind, RE::FormID a_of)
	{
		if (!Settings::Get().dropPiece || !a_actor || a_parts.empty())
			return;
		auto* parent = a_actor->Get3D(false) ? a_actor->Get3D(false)->AsNode() : nullptr;
		if (!parent)
			return;
		Falling f;
		f.parent = RE::NiPointer<RE::NiNode>(parent);
		f.root = RE::NiPointer<RE::NiNode>(RE::NiNode::Create());
		f.root->name = "PAD falling plate";
		parent->AttachChild(f.root.get(), true);
		f.rootWorld0 = parent->world;
		int made = 0;
		for (auto& part : a_parts) {
			if (auto clone = ClonePart(part, f.root.get(), parent, f.keep)) {
				f.root->AttachChild(clone.get(), true);
				f.keep.emplace_back(clone);
				++made;
			}
		}
		if (made == 0) {
			Take(f);
			logger::warn("piece: no clone could be made - the plate just disappears");
			return;
		}
		std::vector<Fall::V> points;
		for (auto& part : a_parts)
			PointsOf(part, points);
		f.kind = a_kind;
		f.of = a_of;
		Throw(f, a_actor, points, a_centre, a_push, 70.0f, 60.0f, 110.0f, 6.0f);
		const auto f0 = std::to_array(f.body.box.half);
		Place(f);
		g_falling.push_back(std::move(f));
		if (g_falling.size() > kMost) {
			Take(g_falling.front());
			g_falling.erase(g_falling.begin());
		}
		if (Settings::Get().debugLog)
			logger::info("piece: {} part(s) falling, {:.0f} x {:.0f} x {:.0f}", made, f0[0] * 2, f0[1] * 2, f0[2] * 2);
	}

	void DropRigid(RE::Actor* a_actor, RE::NiAVObject* a_source, const RE::NiPoint3& a_push, const RE::NiPoint3* a_centre, int a_kind, RE::FormID a_of)
	{
		if (!Settings::Get().dropPiece || !a_actor || !a_source)
			return;
		auto* parent = a_actor->Get3D(false) ? a_actor->Get3D(false)->AsNode() : nullptr;
		if (!parent)
			return;
		RE::NiPointer<RE::NiObject> made(a_source->Clone());
		auto* clone = made ? netimmerse_cast<RE::NiAVObject*>(made.get()) : nullptr;
		if (!clone || clone == a_source) {
			logger::warn("piece: the rigid piece could not be cloned - it just disappears");
			return;
		}
		Falling f;
		f.parent = RE::NiPointer<RE::NiNode>(parent);
		f.root = RE::NiPointer<RE::NiNode>(RE::NiNode::Create());
		f.root->name = "PAD falling piece";
		parent->AttachChild(f.root.get(), true);
		f.rootWorld0 = parent->world;
		clone->local = parent->world.Invert() * a_source->world;
		clone->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);
		f.root->AttachChild(clone, true);
		f.keep.emplace_back(clone);
		std::vector<Fall::V> points;
		PointsOf(a_source, points);
		f.kind = a_kind;
		f.of = a_of;
		Throw(f, a_actor, points, a_centre ? *a_centre : a_source->world.translate, a_push, 60.0f, 50.0f, 90.0f, 4.0f);
		Place(f);
		g_falling.push_back(std::move(f));
		if (g_falling.size() > kMost) {
			Take(g_falling.front());
			g_falling.erase(g_falling.begin());
		}
		if (Settings::Get().debugLog)
			logger::info("piece: rigid piece falling");
	}

	void Tick(float a_delta)
	{
		const float life = Settings::Get().pieceSeconds;
		const float dt = std::clamp(a_delta, 0.0f, 0.1f);
		for (auto it = g_falling.begin(); it != g_falling.end();) {
			auto& f = *it;
			f.age += dt;
			if (!f.root || !f.root->parent || f.root->parent != f.parent.get() || (life > 0.0f && f.age > life)) {
				Take(f);
				it = g_falling.erase(it);
				continue;
			}
			if (!f.body.resting) {
				const RE::NiPoint3 was = From(f.body.pos), way = From(f.body.vel);
				// a wall on its way
				if (const float fast = std::hypot(way.x, way.y); fast > 25.0f) {
					const RE::NiPoint3 ahead = was + RE::NiPoint3(way.x, way.y, 0.0f) * (dt + 4.0f / fast);
					if (RE::NiPoint3 n; WallBetween(f.actor.get(), was, ahead, n))
						Fall::Wall(f.body, To(n));
				}
				Fall::Step(f.body, f.ground, dt);
				// the ground under where it is now (slopes, stairs)
				if (const RE::NiPoint3 now = From(f.body.pos); std::hypot(now.x - f.castAt.x, now.y - f.castAt.y) > 8.0f)
					LookForGround(f);
				if (!f.heard && f.body.hardest > 40.0) {
					f.heard = true;
					if (f.kind >= 0)
						Feel::Play(Feel::Event::kLand, f.kind, From(f.body.pos));
				}
			}
			Place(f);  // also while landed: the actor's root moves, the plate must not
			++it;
		}
	}

	bool PickUp(const RE::NiPoint3& a_at, const RE::NiPoint3& a_look, float a_far, RE::FormID& o_of, int& o_kind)
	{
		auto  best = g_falling.end();
		float bestD = a_far;
		for (auto it = g_falling.begin(); it != g_falling.end(); ++it) {
			if (!it->body.resting || !it->of)
				continue;
			const RE::NiPoint3 to = From(it->body.pos) - a_at;
			const float        d = std::hypot(to.x, to.y);
			if (std::fabs(to.z) < 90.0f && d < bestD && (d < 25.0f || (to.x * a_look.x + to.y * a_look.y) / d > 0.35f)) {
				bestD = d;
				best = it;
			}
		}
		if (best == g_falling.end())
			return false;
		o_of = best->of;
		o_kind = best->kind;
		Take(*best);
		g_falling.erase(best);
		return true;
	}

	void Clear()
	{
		for (auto& f : g_falling)
			Take(f);
		g_falling.clear();
	}
}
