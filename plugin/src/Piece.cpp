// Procedural Armor Destruction - the plate that comes off and falls to the ground
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plate is a clone of the worn part drawing only the plate's triangles (a private partition from Cut), on a skin of
// its own whose bones are stand-in nodes frozen where the real bones were at the break. All of it hangs under one node
// attached to the actor's 3D root; each frame that node is placed so the plate flies, spins and lands, whatever the actor
// does. No physics engine: a simple throw, ground = the actor's feet at the break. It goes after a while, or with the
// actor's 3D.
#include "Piece.h"

#include "Feel.h"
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
			RE::NiPoint3                               centre0, pos, vel, axis;
			float                                      angle = 0.0f, spin = 0.0f, groundZ = 0.0f, age = 0.0f;
			RE::NiPointer<RE::Actor>                   actor;      // for the ground under it as it flies (step 9)
			int                                        bounces = 0;
			bool                                       recast = false;
			bool                                       landed = false;
			int                                        kind = -1;  // its material
			RE::NiPoint3                               normal{ 0.0f, 0.0f, 1.0f };  // the ground's, where it lies (0.9.0)
			float                                      tilt = 0.0f;                  // 0 -> 1 once landed: lies along the slope
		};
		std::vector<Falling> g_falling;

		RE::NiMatrix3 AxisAngle(const RE::NiPoint3& a, float t)
		{
			const float c = std::cos(t), s = std::sin(t), k = 1.0f - c;
			RE::NiMatrix3 m;
			m.entry[0][0] = c + a.x * a.x * k;
			m.entry[0][1] = a.x * a.y * k - a.z * s;
			m.entry[0][2] = a.x * a.z * k + a.y * s;
			m.entry[1][0] = a.y * a.x * k + a.z * s;
			m.entry[1][1] = c + a.y * a.y * k;
			m.entry[1][2] = a.y * a.z * k - a.x * s;
			m.entry[2][0] = a.z * a.x * k - a.y * s;
			m.entry[2][1] = a.z * a.y * k + a.x * s;
			m.entry[2][2] = c + a.z * a.z * k;
			return m;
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

		// the turn that takes "up" to the ground's normal, a_t of the way (0.9.0)
		RE::NiMatrix3 Tilt(const RE::NiPoint3& a_n, float a_t)
		{
			RE::NiPoint3 axis(-a_n.y, a_n.x, 0.0f);  // up x n
			const float  len = axis.Length();
			if (a_t <= 0.0f || len < 1e-3f)
				return AxisAngle(RE::NiPoint3(1.0f, 0.0f, 0.0f), 0.0f);
			axis = axis / len;
			return AxisAngle(axis, std::acos(std::clamp(a_n.z, -1.0f, 1.0f)) * (std::min)(a_t, 1.0f));
		}

		void Place(Falling& f)
		{
			RE::NiTransform d;
			d.rotate = Tilt(f.normal, f.tilt) * AxisAngle(f.axis, f.angle);
			d.translate = f.pos - d.rotate * f.centre0;
			d.scale = 1.0f;
			f.root->local = f.parent->world.Invert() * (d * f.rootWorld0);
			RE::NiUpdateData ud{};
			f.root->Update(ud);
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

	void Drop(RE::Actor* a_actor, const std::vector<Cut::FallenPart>& a_parts, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_push, int a_kind)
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
		// the throw: out from the body, along the blow, a little up
		const RE::NiPoint3 body = a_actor->GetPosition();
		RE::NiPoint3       out(a_centre.x - body.x, a_centre.y - body.y, 0.0f);
		if (out.Length() > 0.01f)
			out.Unitize();
		RE::NiPoint3 push = a_push;
		if (push.Length() > 0.01f)
			push.Unitize();
		f.centre0 = a_centre;
		f.pos = a_centre;
		f.vel = out * 70.0f + push * 60.0f + RE::NiPoint3(0.0f, 0.0f, 110.0f);
		f.axis = RE::NiPoint3(out.y, -out.x, 0.3f);
		if (f.axis.Length() < 0.01f)
			f.axis = RE::NiPoint3(1.0f, 0.0f, 0.0f);
		f.axis.Unitize();
		f.spin = 6.0f;
		f.kind = a_kind;
		f.groundZ = GroundZ(a_actor, a_centre, body.z, &f.normal);
		f.actor = RE::NiPointer<RE::Actor>(a_actor);
		Place(f);
		g_falling.push_back(std::move(f));
		if (g_falling.size() > kMost) {
			Take(g_falling.front());
			g_falling.erase(g_falling.begin());
		}
		if (Settings::Get().debugLog)
			logger::info("piece: {} part(s) falling", made);
	}

	void DropRigid(RE::Actor* a_actor, RE::NiAVObject* a_source, const RE::NiPoint3& a_push, const RE::NiPoint3* a_centre, int a_kind)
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
		const RE::NiPoint3 body = a_actor->GetPosition();
		const RE::NiPoint3 centre = a_centre ? *a_centre : a_source->world.translate;
		RE::NiPoint3       out(centre.x - body.x, centre.y - body.y, 0.0f);
		if (out.Length() > 0.01f)
			out.Unitize();
		RE::NiPoint3 push = a_push;
		if (push.Length() > 0.01f)
			push.Unitize();
		f.centre0 = centre;
		f.pos = centre;
		f.vel = out * 60.0f + push * 50.0f + RE::NiPoint3(0.0f, 0.0f, 90.0f);
		f.axis = RE::NiPoint3(out.y, -out.x, 0.3f);
		if (f.axis.Length() < 0.01f)
			f.axis = RE::NiPoint3(1.0f, 0.0f, 0.0f);
		f.axis.Unitize();
		f.spin = 4.0f;
		f.kind = a_kind;
		f.groundZ = GroundZ(a_actor, f.centre0, body.z, &f.normal);
		f.actor = RE::NiPointer<RE::Actor>(a_actor);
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
			if (!f.landed) {
				f.vel.z -= 700.0f * dt;
				f.pos += f.vel * dt;
				f.angle += f.spin * dt;
				// the ground under where it is now, once, when it comes down near the ground it started over (slopes, stairs)
				if (!f.recast && f.vel.z < 0.0f && f.pos.z <= f.groundZ + 40.0f) {
					f.recast = true;
					f.groundZ = GroundZ(f.actor.get(), f.pos, f.groundZ, &f.normal);
				}
				if (f.pos.z <= f.groundZ + 4.0f) {
					if (f.bounces == 0 && f.kind >= 0)
						Feel::Play(Feel::Event::kLand, std::exchange(f.kind, -1), f.pos);
					f.pos.z = f.groundZ + 4.0f;
					if (f.bounces == 0 && f.vel.z < -150.0f) {  // one small bounce, then it lies
						++f.bounces;
						f.vel = RE::NiPoint3(f.vel.x * 0.4f, f.vel.y * 0.4f, -f.vel.z * 0.25f);
						f.spin *= 0.5f;
						f.recast = false;
					} else {
						f.landed = true;
					}
				}
			}
			if (f.landed && f.tilt < 1.0f)
				f.tilt = (std::min)(1.0f, f.tilt + dt / 0.15f);  // settles along the slope in 0.15 s
			Place(f);  // also while landed: the actor's root moves, the plate must not
			++it;
		}
	}

	void Clear()
	{
		for (auto& f : g_falling)
			Take(f);
		g_falling.clear();
	}
}
