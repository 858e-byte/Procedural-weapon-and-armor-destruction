// Procedural Armor Destruction - the part rule, with no game code: which separate pieces of a worn mesh come off when
// a zone breaks, and whether something is under them. Compiled into the plugin (Cut.cpp) AND into the desk tool
// tools\rule_check (PAD_RULE_STANDALONE), so the tool checks the very code the game runs.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace PAD::Rule
{
#ifdef PAD_RULE_STANDALONE
	struct Vec3
	{
		float x = 0.0f, y = 0.0f, z = 0.0f;
		float GetSquaredDistance(const Vec3& o) const { return (x - o.x) * (x - o.x) + (y - o.y) * (y - o.y) + (z - o.z) * (z - o.z); }
	};
#else
	using Vec3 = RE::NiPoint3;
#endif

	// half floats, as the game stores the skin weights and UVs (moved here from Cut.cpp so tools\rule_check times the same code)
	inline float HalfToFloat(std::uint16_t h)
	{
		const std::uint32_t sign = (h & 0x8000u) << 16;
		const std::uint32_t exp = (h >> 10) & 0x1F;
		std::uint32_t       mant = h & 0x3FF;
		std::uint32_t       bits;
		if (exp == 0) {
			if (mant == 0) {
				bits = sign;
			} else {
				int e = -1;
				do {
					++e;
					mant <<= 1;
				} while ((mant & 0x400) == 0);
				bits = sign | (static_cast<std::uint32_t>(127 - 15 - e) << 23) | ((mant & 0x3FF) << 13);
			}
		} else if (exp == 31) {
			bits = sign | 0x7F800000u | (mant << 13);
		} else {
			bits = sign | ((exp - 15 + 127) << 23) | (mant << 13);
		}
		float f;
		std::memcpy(&f, &bits, 4);
		return f;
	}

	inline std::uint16_t FloatToHalf(float f)
	{
		std::uint32_t x;
		std::memcpy(&x, &f, 4);
		const std::uint32_t sign = (x >> 16) & 0x8000u;
		const int           exp = static_cast<int>((x >> 23) & 0xFF) - 127 + 15;
		std::uint32_t       mant = x & 0x7FFFFFu;
		if (exp <= 0) {
			if (exp < -10)
				return static_cast<std::uint16_t>(sign);
			mant |= 0x800000u;
			const int shift = 14 - exp;
			return static_cast<std::uint16_t>(sign | ((mant + (1u << (shift - 1))) >> shift));
		}
		if (exp >= 31)
			return static_cast<std::uint16_t>(sign | 0x7C00u);
		const std::uint32_t h = sign + (static_cast<std::uint32_t>(exp) << 10) + ((mant + 0x1000u) >> 13);  // +, not |: the carry would be lost (0.49999 gave 0.25, found 10/12)
		return static_cast<std::uint16_t>(h);  // a rounding carry rolls into the exponent, which is right
	}

	// A skinned vertex starts with THREE FULL FLOATS (then the bitangent's x). Always: in Skyrim SE the VF_FULLPREC flag does
	// not say otherwise (it is Fallout 4's; here only the head shapes, which have no position in this list, carry it). Up to
	// 0.9.0 positions were read and written as halves when the flag was missing, so on every armour: no part was ever found,
	// and a dent threw its vertices thousands of units away (seen in the game on 09/12). Checked by tools\vertex_test.
	inline constexpr std::uint32_t kPositionBytes = 12;
	inline Vec3 ReadPosition(const std::uint8_t* a_at)
	{
		float f[3];
		std::memcpy(f, a_at, kPositionBytes);
		return { f[0], f[1], f[2] };
	}
	inline void WritePosition(std::uint8_t* a_at, float a_x, float a_y, float a_z)
	{
		const float f[3]{ a_x, a_y, a_z };
		std::memcpy(a_at, f, kPositionBytes);
	}
	// a worn mesh fits well within this; false for NaN and infinity too
	inline bool IsSanePosition(const Vec3& a_p)
	{
		return std::fabs(a_p.x) < 2000.0f && std::fabs(a_p.y) < 2000.0f && std::fabs(a_p.z) < 2000.0f;
	}

	// 0.30.7: the name a bone had before FSMP renamed it: the bones of an armour that the wearer's skeleton has not are added to it as
	// "hdtSSEPhysics_AutoRename_Armor_0000002F L Breast01". Empty: not renamed
	constexpr std::string_view NameBeforePhysics(std::string_view a_name)
	{
		constexpr std::string_view kMark = "hdtSSEPhysics_AutoRename_Armor_";
		constexpr std::size_t      kNumber = 8;
		const auto                 from = kMark.size() + kNumber;
		return a_name.starts_with(kMark) && a_name.size() > from + 1 && a_name[from] == ' ' ? a_name.substr(from + 1) : std::string_view{};
	}
	// 0.31.1 (a player: "the position of the damage is different every time you unequip and re-equip something"): the number FSMP gives
	// changes each time the piece is put on: a mark kept under the old name never found its bone again and was lost without a word
	constexpr bool SameBone(std::string_view a_one, std::string_view a_other)
	{
		if (a_one == a_other)
			return true;
		const auto one = NameBeforePhysics(a_one), other = NameBeforePhysics(a_other);
		return !(one.empty() && other.empty()) && (one.empty() ? a_one : one) == (other.empty() ? a_other : other);
	}
	static_assert(SameBone("hdtSSEPhysics_AutoRename_Armor_00000009 WR 1", "hdtSSEPhysics_AutoRename_Armor_00000020 WR 1"));
	static_assert(SameBone("L Breast01", "hdtSSEPhysics_AutoRename_Armor_00000020 L Breast01"));
	static_assert(!SameBone("hdtSSEPhysics_AutoRename_Armor_00000009 WR 1", "hdtSSEPhysics_AutoRename_Armor_00000009 WR 2"));
	static_assert(!SameBone("NPC Spine", "NPC Spine2") && SameBone("NPC Spine", "NPC Spine"));
	static_assert(NameBeforePhysics("hdtSSEPhysics_AutoRename_Armor_0000002F L Breast01") == "L Breast01");
	static_assert(NameBeforePhysics("hdtSSEPhysics_AutoRename_Armor_0000002C NPC L Butt") == "NPC L Butt");
	static_assert(NameBeforePhysics("L Breast01").empty());
	static_assert(NameBeforePhysics("hdtSSEPhysics_AutoRename_Armor_0000002F ").empty());
	static_assert(NameBeforePhysics("hdtSSEPhysics_AutoRename_Head_0000002F Hair 1").empty());

	// 0.31.3: a bone that body physics moves on its own (CBPC, SMP): breasts, butt, belly, the soft parts of 3BA, UBE, CBBE and the
	// others. Codex's study of his Fur Kilt: the outfit's body is an old CBBE ("NPC L Breast", 2 bones) and his body 3BA ("L Breast01" to 03,
	// 6 bones): the body lent under it swung on bones the outfit never follows, two bodies. A body is lent only where the armour itself is
	// bound to every such bone its triangles need (Cut.cpp, ShowBody). The skeleton's own bones (NPC L Thigh [LThg]) are not ones
	constexpr bool IsSoftBone(std::string_view a_name)
	{
		constexpr std::string_view kSoft[] = { "breast", "butt", "belly", "pussy", "vagina", "clit", "anus", "labia", "frontthigh", "rearthigh", "rearcalf" };
		const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
		for (const auto soft : kSoft)
			for (std::size_t at = 0; at + soft.size() <= a_name.size(); ++at) {
				std::size_t k = 0;
				while (k < soft.size() && lower(a_name[at + k]) == soft[k])
					++k;
				if (k == soft.size())
					return true;
			}
		return false;
	}
	static_assert(IsSoftBone("L Breast01") && IsSoftBone("NPC L Breast") && IsSoftBone("NPC R Butt") && IsSoftBone("NPC Belly") && IsSoftBone("NPC L Pussy02"));
	static_assert(IsSoftBone("NPC L FrontThigh") && IsSoftBone("NPC R RearCalf [RrClf]") && IsSoftBone("hdtSSEPhysics_AutoRename_Armor_0000002F L Breast02"));
	static_assert(!IsSoftBone("NPC L Thigh [LThg]") && !IsSoftBone("NPC Spine2 [Spn2]") && !IsSoftBone("NPC L Forearm [LLar]") && !IsSoftBone("NPC L Calf [LClf]"));

	// 0.32.2: to which bone the lent body binds one of its own (Cut.cpp ShowBody), from what the armour has. Checked here, out of the game, on his
	// cases: the 0.32.1 bound a UBE body to the wrong breast bones because the armour used the skeleton's very bones (a_armourHasIt and a_sameNode)
	enum class Bind
	{
		kSkeleton,       // the skeleton's own bone (the armour uses it too, or has nothing to do with it)
		kArmour,         // the armour's bone of that name (a physics copy of the skeleton's)
		kArmourRenamed,  // the armour's bone renamed by FSMP, resting where the body's does
		kFollowSame,     // a node of ours on the armour's bone of that name, which rests elsewhere
		kFollowNearest   // a node of ours on the armour's nearest bone: the armour moves, but not with this one
	};
	constexpr Bind BindOf(bool a_soft, bool a_renamedHere, bool a_armourHasIt, bool a_sameNode, bool a_restKnown, bool a_armourMoves)
	{
		if (a_renamedHere)
			return Bind::kArmourRenamed;
		if (a_armourHasIt)
			return a_sameNode ? Bind::kSkeleton : Bind::kArmour;
		if (!a_soft)
			return Bind::kSkeleton;
		if (a_restKnown)
			return Bind::kFollowSame;
		return a_armourMoves ? Bind::kFollowNearest : Bind::kSkeleton;
	}
	// UBE Fur Kilt, robes: the armour bound to the skeleton's L Breast01 itself -> the skeleton's (not another breast bone)
	static_assert(BindOf(true, false, true, true, true, true) == Bind::kSkeleton);
	// an armour with its own copy of the bone (CBPC armour bones) -> that copy
	static_assert(BindOf(true, false, true, false, true, true) == Bind::kArmour);
	// FSMP renamed it, at the same place -> it
	static_assert(BindOf(true, true, false, false, true, true) == Bind::kArmourRenamed);
	// FSMP renamed it, resting elsewhere -> follow it through a node of ours
	static_assert(BindOf(true, false, false, false, true, true) == Bind::kFollowSame);
	// his 3BA Fur Kilt: old CBBE "NPC L Breast" only, the body's L Breast01 nowhere in it -> follow the armour's nearest
	static_assert(BindOf(true, false, false, false, false, true) == Bind::kFollowNearest);
	// a rigid plate (no physics bone at all) -> the skeleton's: the body keeps its own physics where the plate fell
	static_assert(BindOf(true, false, false, false, false, false) == Bind::kSkeleton);
	// an ordinary bone (spine, arm) never changes
	static_assert(BindOf(false, false, false, false, false, true) == Bind::kSkeleton);

	// a physics shape, never drawn ("Belt Col", "BagCol", "_Fuse00_Kitsune_Col_Jacket", "Proxy", "VirtualGround"); "Collar" or
	// "Color" is not one. a_lower: the name in lower case. Same rule in tools\pad_rule.py is_collision().
	inline bool IsCollisionName(std::string_view a_lower)
	{
		std::size_t i = 0;
		while (i < a_lower.size()) {
			if (a_lower[i] < 'a' || a_lower[i] > 'z') {
				++i;
				continue;
			}
			std::size_t e = i;
			while (e < a_lower.size() && a_lower[e] >= 'a' && a_lower[e] <= 'z')
				++e;
			const auto w = a_lower.substr(i, e - i);
			if (w == "collider" || w == "collisions" || w == "proxy" || w.starts_with("virtual") || w.ends_with("col") || w.ends_with("collision"))
				return true;
			i = e;
		}
		return false;
	}

	inline constexpr int kZones = 8;  // as Cut::Zone: bit i = zone i; even = left, odd = right

	// the zone index a bone belongs to (its name), or -1
	inline int ZoneIndexOfBone(std::string_view a_n)
	{
		using namespace std::literals;
		const bool left = a_n.find(" L ") != std::string_view::npos || a_n.find("[L") != std::string_view::npos;
		const bool right = a_n.find(" R ") != std::string_view::npos || a_n.find("[R") != std::string_view::npos;
		if (left == right)
			return -1;
		// plain arrays (empty = unused): a table of std::initializer_list would point at temporaries
		static constexpr std::array<std::array<std::string_view, 8>, 4> kChains{ {
			{ "Clavicle"sv, "UpperArm"sv, "Upperarm"sv, "Pauldron"sv, "Shoulder"sv },
			{ "Forearm"sv, "Hand"sv, "Finger"sv, "Thumb"sv, "Index"sv, "Middle"sv, "Ring"sv, "Pinky"sv },
			{ "Thigh"sv },
			{ "Calf"sv, "Foot"sv, "Toe"sv },
		} };
		for (int c = 0; c < 4; ++c)
			for (auto w : kChains[c])
				if (!w.empty() && a_n.find(w) != std::string_view::npos)
					return 2 * c + (left ? 0 : 1);
		return -1;
	}

	// whether a 3D part's name (lower case) says it is the armour of zone chain a_chain (0 shoulder, 1 arm, 2 thigh, 3 leg)
	inline bool IsOwnName(std::string_view a_lower, int a_chain)
	{
		using namespace std::literals;
		static constexpr std::array<std::array<std::string_view, 5>, 4> kOwnNames{ {
			{ "pauldron"sv, "shoulder"sv, "spaulder"sv },
			{ "gauntlet"sv, "glove"sv, "vambrace"sv, "bracer"sv, "hand"sv },
			{ "tasset"sv, "faulds"sv, "thigh"sv },
			{ "boot"sv, "greave"sv, "shoe"sv, "feet"sv, "foot"sv },
		} };
		for (auto w : kOwnNames[a_chain])
			if (!w.empty() && a_lower.find(w) != std::string_view::npos)
				return true;
		return false;
	}

	// the shoulder joint of a side: the upper arm, else its twist bones, else the clavicle (a mesh may lack some);
	// the rank of a_bone in that list, or -1
	inline int JointRank(std::string_view a_bone, int a_side)
	{
		using namespace std::literals;
		static constexpr std::string_view kJoint[2][4]{
			{ "NPC L UpperArm [LUar]"sv, "NPC L UpperarmTwist1 [LUt1]"sv, "NPC L UpperarmTwist2 [LUt2]"sv, "NPC L Clavicle [LClv]"sv },
			{ "NPC R UpperArm [RUar]"sv, "NPC R UpperarmTwist1 [RUt1]"sv, "NPC R UpperarmTwist2 [RUt2]"sv, "NPC R Clavicle [RClv]"sv },
		};
		for (int k = 0; k < 4; ++k)
			if (a_bone == kJoint[a_side][k])
				return k;
		return -1;
	}

	struct Params
	{
		float plateWeightShare = 0.35f;
		float plateOtherMax = 0.10f;
		float plateBelowJoint = 10.0f;
		float plateMaxShare = 0.35f;
		float ownMaxShare = 0.65f;  // when the piece is the zone's own armour (gauntlets for arms, boots for legs, or named for it)
		float minPartSize = 8.0f;   // a zone's parts, together, are dropped when smaller than this across (units) AND than
		float minPartShare = 0.15f; // this share of their mesh's size: a buckle, a ring, studs are not a pauldron (0 = off)
		bool  weldedParts = false;  // first person only (0.8.8): every triangle on the zone, jagged
		float coverRadius = 6.0f;
		float coverMin = 0.5f;
	};

	struct Mesh
	{
		std::vector<Vec3>                         pos;    // rest pose
		std::vector<std::array<float, kZones>>    zoneW;  // weight on each zone's bones
		std::vector<std::array<std::uint16_t, 3>> tris;
		std::vector<std::uint32_t>                partEnd;  // tris index where each partition ends
		Vec3                                      joint[2];  // the shoulder joints, rest pose
		bool                                      hasJoint[2]{ false, false };
		int                                       jointRank[2]{ 9, 9 };
		std::vector<std::uint32_t>                piece;  // the separate piece each vertex belongs to
	};

	struct UnionFind
	{
		std::vector<std::uint32_t> p;
		explicit UnionFind(std::size_t n) : p(n) { std::iota(p.begin(), p.end(), 0u); }
		std::uint32_t Find(std::uint32_t x)
		{
			while (p[x] != x)
				x = p[x] = p[p[x]];
			return x;
		}
		void Join(std::uint32_t a, std::uint32_t b) { p[Find(a)] = Find(b); }
	};

	// the separate pieces: shared indices, and vertices at the same place (UV seams do not split a plate)
	inline void FindPieces(Mesh& a_m)
	{
		const std::size_t nv = a_m.pos.size();
		UnionFind         uf(nv);
		for (auto& t : a_m.tris) {
			uf.Join(t[0], t[1]);
			uf.Join(t[1], t[2]);
		}
		std::unordered_map<std::uint64_t, std::uint32_t> at;
		at.reserve(nv);
		for (std::uint32_t v = 0; v < nv; ++v) {
			auto q = [](float f) { return static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(f * 50.0f)) & 0x1FFFFF); };
			const std::uint64_t key = q(a_m.pos[v].x) | (q(a_m.pos[v].y) << 21) | (q(a_m.pos[v].z) << 42);
			auto [it, fresh] = at.try_emplace(key, v);
			if (!fresh)
				uf.Join(v, it->second);
		}
		a_m.piece.resize(nv);
		for (std::uint32_t v = 0; v < nv; ++v)
			a_m.piece[v] = uf.Find(v);
	}

	// which triangles are the parts of zone a_z (same rule as tools\pad_rule.py parts()); a_own: the piece is the
	// zone's own armour: a part may be up to ownMaxShare of it; a_whole: the 3D part IS the pauldron or tasset (0.9.2)
	inline std::vector<std::uint8_t> SelectParts(const Mesh& a_m, int a_z, bool a_own, std::string& o_how, const Params& s, bool a_whole = false)
	{
		std::vector<std::uint8_t> sel(a_m.tris.size(), 0);
		const int                 chain = a_z / 2, side = a_z % 2;
		if (chain == 0 && !a_m.hasJoint[side]) {
			o_how = "no upper arm bone in this skin";
			return sel;
		}
		struct Piece
		{
			double        w = 0.0, other = 0.0, z = 0.0;
			std::uint32_t verts = 0, tris = 0;
			float         lo[3]{ 1e30f, 1e30f, 1e30f }, hi[3]{ -1e30f, -1e30f, -1e30f };
		};
		std::unordered_map<std::uint32_t, Piece> pieces;
		for (std::uint32_t v = 0; v < a_m.pos.size(); ++v) {
			auto& p = pieces[a_m.piece[v]];
			p.w += a_m.zoneW[v][a_z];
			p.other += a_m.zoneW[v][a_z ^ 1];
			p.z += a_m.pos[v].z;
			++p.verts;
			const float c[3]{ a_m.pos[v].x, a_m.pos[v].y, a_m.pos[v].z };
			for (int k = 0; k < 3; ++k) {
				p.lo[k] = (std::min)(p.lo[k], c[k]);
				p.hi[k] = (std::max)(p.hi[k], c[k]);
			}
		}
		for (auto& t : a_m.tris)
			++pieces[a_m.piece[t[0]]].tris;
		const float                       limit = a_whole ? 1.0f : a_own ? s.ownMaxShare : s.plateMaxShare;
		std::uint32_t                     taken = 0, takenPieces = 0;
		std::unordered_set<std::uint32_t> chosen;
		for (auto& [root, p] : pieces) {
			if (p.tris == 0)
				continue;
			const float share = static_cast<float>(p.w / p.verts);
			const float other = static_cast<float>(p.other / p.verts);
			if (share < s.plateWeightShare || other > s.plateOtherMax || p.tris > a_m.tris.size() * limit)
				continue;
			if (chain == 0 && static_cast<float>(p.z / p.verts) < a_m.joint[side].z - s.plateBelowJoint)
				continue;  // a pauldron sits on the shoulder, not under it
			chosen.insert(root);
			taken += p.tris;
			++takenPieces;
		}
		// everything the zone takes off, together, must be big enough: a lone buckle, ring or studs are not a pauldron (a
		// pauldron made of several small layers is kept; a mesh made at another scale is judged by its own size). Left to the chips.
		if (taken && s.minPartSize > 0.0f) {
			float lo[3]{ 1e30f, 1e30f, 1e30f }, hi[3]{ -1e30f, -1e30f, -1e30f };
			for (auto root : chosen) {
				const auto& p = pieces[root];
				for (int k = 0; k < 3; ++k) {
					lo[k] = (std::min)(lo[k], p.lo[k]);
					hi[k] = (std::max)(hi[k], p.hi[k]);
				}
			}
			float mlo[3]{ 1e30f, 1e30f, 1e30f }, mhi[3]{ -1e30f, -1e30f, -1e30f };
			for (auto& v : a_m.pos) {
				const float c[3]{ v.x, v.y, v.z };
				for (int k = 0; k < 3; ++k) {
					mlo[k] = (std::min)(mlo[k], c[k]);
					mhi[k] = (std::max)(mhi[k], c[k]);
				}
			}
			const float size = (std::max)({ hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] });
			const float meshSize = (std::max)({ mhi[0] - mlo[0], mhi[1] - mlo[1], mhi[2] - mlo[2] });
			if (size < s.minPartSize && size < s.minPartShare * meshSize) {
				chosen.clear();
				taken = takenPieces = 0;
			}
		}
		for (std::size_t t = 0; t < a_m.tris.size(); ++t)
			sel[t] = chosen.contains(a_m.piece[a_m.tris[t][0]]) ? 1 : 0;
		if (!taken && s.weldedParts) {
			// option (off by default): no separate part, so the triangles whose three corners all sit on the zone. A
			// jagged edge; the check for something under it still applies. Judged on pictures: fine on some armours
			// (Knights of the Nine), odd on others (patches cut out of a skirt).
			std::uint32_t n = 0;
			for (std::size_t t = 0; t < a_m.tris.size(); ++t) {
				bool  on = true;
				float zsum = 0.0f;
				for (auto v : a_m.tris[t]) {
					on = on && a_m.zoneW[v][a_z] >= 0.85f && a_m.zoneW[v][a_z ^ 1] <= 0.05f;
					zsum += a_m.pos[v].z;
				}
				if (on && chain == 0 && zsum / 3.0f < a_m.joint[side].z - s.plateBelowJoint)
					on = false;
				sel[t] = on ? 1 : 0;
				n += on;
			}
			if (n > a_m.tris.size() * s.plateMaxShare) {
				std::ranges::fill(sel, std::uint8_t{ 0 });
				n = 0;
			}
			o_how = n ? std::format("welded: {} triangles", n) : "no separate part";
			return sel;
		}
		// no single-triangle fallback unless asked: it would punch holes in a welded mesh
		o_how = taken ? std::format("{} piece(s), {} triangles", takenPieces, taken) : "no separate part";
		return sel;
	}

	// what stays (every 3D part of the armour, body included, minus what is taken off) in a grid of a_radius cells
	struct Grid
	{
		float                                                r = 6.0f;
		std::unordered_map<std::uint64_t, std::vector<Vec3>> cells;
		static std::uint64_t Key(int x, int y, int z)
		{
			return (static_cast<std::uint64_t>(x & 0x1FFFFF)) | (static_cast<std::uint64_t>(y & 0x1FFFFF) << 21) |
			       (static_cast<std::uint64_t>(z & 0x1FFFFF) << 42);
		}
		void Add(const Vec3& p)
		{
			cells[Key(static_cast<int>(std::floor(p.x / r)), static_cast<int>(std::floor(p.y / r)), static_cast<int>(std::floor(p.z / r)))].push_back(p);
		}
		bool Near(const Vec3& p) const
		{
			const int gx = static_cast<int>(std::floor(p.x / r)), gy = static_cast<int>(std::floor(p.y / r)), gz = static_cast<int>(std::floor(p.z / r));
			for (int dx = -1; dx <= 1; ++dx)
				for (int dy = -1; dy <= 1; ++dy)
					for (int dz = -1; dz <= 1; ++dz) {
						auto it = cells.find(Key(gx + dx, gy + dy, gz + dz));
						if (it == cells.end())
							continue;
						for (auto& q : it->second)
							if (q.GetSquaredDistance(p) <= r * r)
								return true;
					}
			return false;
		}
		// every vertex of a_m used by a triangle that a_remove does not take off
		void AddKept(const Mesh& a_m, const std::vector<std::uint8_t>& a_remove)
		{
			std::vector<std::uint8_t> keep(a_m.pos.size(), 0);
			for (std::size_t t = 0; t < a_m.tris.size(); ++t)
				if (!a_remove[t])
					for (auto v : a_m.tris[t])
						keep[v] = 1;
			for (std::size_t v = 0; v < keep.size(); ++v)
				if (keep[v])
					Add(a_m.pos[v]);
		}
	};

	// the share of a selection's vertices (about 200 sampled) with something of the grid under them; 1 when empty
	inline float Coverage(const Mesh& a_m, const Grid& a_grid, const std::vector<std::uint8_t>& a_sel)
	{
		std::vector<std::uint16_t> verts;
		for (std::size_t t = 0; t < a_sel.size(); ++t)
			if (a_sel[t])
				for (auto v : a_m.tris[t])
					verts.push_back(v);
		if (verts.empty())
			return 1.0f;
		std::ranges::sort(verts);
		verts.erase(std::unique(verts.begin(), verts.end()), verts.end());
		const std::size_t step = (std::max)(std::size_t{ 1 }, verts.size() / 200);
		std::size_t       n = 0, under = 0;
		for (std::size_t k = 0; k < verts.size(); k += step, ++n)
			under += a_grid.Near(a_m.pos[verts[k]]) ? 1 : 0;
		return n ? static_cast<float>(under) / n : 0.0f;
	}

	// ---------------------------------------------------------------------------------------------------------------
	// 0.9.2: what comes off a worn piece when one zone breaks, looked at on the whole piece (every 3D part, the body
	// included). Same rule in tools\pad_rule.py (class Piece); tools\verify_release.ps1 compares the two.
	//   1. the zone's separate parts (SelectParts);
	//   2. none, at a shoulder: the piece of plate welded to the rest, cut out only where skin is right under it;
	//   3. kept on when one would see nothing behind it, or the cut edge of the skin (an arm floating in the air).
	// In doubles, as Python: the two must agree to the triangle.
	struct D3
	{
		double x = 0, y = 0, z = 0;
		D3() = default;
		D3(double a, double b, double c) : x(a), y(b), z(c) {}
		explicit D3(const Vec3& v) : x(v.x), y(v.y), z(v.z) {}
		D3 operator-(const D3& o) const { return { x - o.x, y - o.y, z - o.z }; }
		D3 operator+(const D3& o) const { return { x + o.x, y + o.y, z + o.z }; }
		D3 operator*(double k) const { return { x * k, y * k, z * k }; }
		double Dot(const D3& o) const { return x * o.x + y * o.y + z * o.z; }
		D3 Cross(const D3& o) const { return { y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x }; }
		double Len() const { return std::sqrt(Dot(*this)); }
	};

	inline constexpr float  kPlateWeight = 0.5f, kPlateOther = 0.05f;
	inline constexpr double kPlateLateral = 1.5, kPlateLow = 0.3, kPlateHigh = 12.0, kPlateMedian = 1.2, kPlateMinSize = 8.0;
	inline constexpr int    kPlateRings = 2;
	inline constexpr std::size_t kPlateMinTris = 12;
	inline constexpr double kEdgeFar = 10.0;
	inline constexpr int    kEdgeMax = 8;
	inline constexpr double kUnderFar[2]{ 8.0, 4.0 }, kUnderMin[2]{ 0.40, 0.35 };  // shoulders and thighs; arms and legs

	// the index of the first vertex at the same place, for each vertex
	inline std::vector<std::uint32_t> Weld(const std::vector<Vec3>& a_pos)
	{
		struct Hash
		{
			std::size_t operator()(const std::array<std::int32_t, 3>& k) const
			{
				return static_cast<std::size_t>(k[0]) * 73856093u ^ static_cast<std::size_t>(k[1]) * 19349663u ^ static_cast<std::size_t>(k[2]) * 83492791u;
			}
		};
		std::unordered_map<std::array<std::int32_t, 3>, std::uint32_t, Hash> seen;
		seen.reserve(a_pos.size());
		std::vector<std::uint32_t> out(a_pos.size());
		auto q = [](float f) { return static_cast<std::int32_t>(std::floor(static_cast<double>(f) * 50.0 + 0.5)); };
		for (std::uint32_t v = 0; v < a_pos.size(); ++v)
			out[v] = seen.try_emplace({ q(a_pos[v].x), q(a_pos[v].y), q(a_pos[v].z) }, v).first->second;
		return out;
	}

	struct SkinPoint
	{
		D3  pos, nrm;
		int ring = 99;  // from the edge of the skin (0: on it)
	};

	inline constexpr double kPlateReach = 12.2;  // a point at most kPlateHigh up and kPlateLateral aside is nearer than this

	// the skin's points in a grid: the nearest one within kPlateReach (null: none so near)
	struct SkinGrid
	{
		static constexpr double                                         kCell = 3.0;
		std::unordered_map<std::uint64_t, std::vector<const SkinPoint*>> cells;
		static int           At(double v) { return static_cast<int>(std::floor(v / kCell)); }
		static std::uint64_t Key(int x, int y, int z)
		{
			return static_cast<std::uint64_t>(x & 0x1FFFFF) | (static_cast<std::uint64_t>(y & 0x1FFFFF) << 21) | (static_cast<std::uint64_t>(z & 0x1FFFFF) << 42);
		}
		explicit SkinGrid(const std::vector<SkinPoint>& a_points)
		{
			for (auto& q : a_points)
				cells[Key(At(q.pos.x), At(q.pos.y), At(q.pos.z))].push_back(&q);
		}
		const SkinPoint* Nearest(const D3& p, double& o_d2) const
		{
			const int        cx = At(p.x), cy = At(p.y), cz = At(p.z);
			const SkinPoint* best = nullptr;
			o_d2 = kPlateReach * kPlateReach;
			for (int r = 0; r <= static_cast<int>(kPlateReach / kCell) + 1; ++r) {
				if (best && o_d2 <= (r - 1) * kCell * ((r - 1) * kCell))
					break;  // nothing of this shell can be nearer
				for (int x = -r; x <= r; ++x)
					for (int y = -r; y <= r; ++y)
						for (int z = -r; z <= r; z += (std::abs(x) == r || std::abs(y) == r || r == 0) ? 1 : 2 * r) {
							auto it = cells.find(Key(cx + x, cy + y, cz + z));
							if (it == cells.end())
								continue;
							for (auto* q : it->second) {
								const D3     o = p - q->pos;
								const double d = o.Dot(o);
								if (d < o_d2 || (best && d == o_d2 && q < best)) {
									o_d2 = d;
									best = q;
								}
							}
						}
			}
			return best;
		}
	};

	inline void AddSkin(const Mesh& a_m, std::vector<SkinPoint>& o_points)
	{
		const auto                              w = Weld(a_m.pos);
		std::vector<D3>                         n(a_m.pos.size());
		std::unordered_map<std::uint64_t, int>  edges;
		std::vector<std::vector<std::uint32_t>> around(a_m.pos.size());
		for (auto& t : a_m.tris) {
			const std::uint32_t c[3]{ w[t[0]], w[t[1]], w[t[2]] };
			if (c[0] == c[1] || c[1] == c[2] || c[0] == c[2])
				continue;
			const D3 A(a_m.pos[c[0]]), f = (D3(a_m.pos[c[1]]) - A).Cross(D3(a_m.pos[c[2]]) - A);
			for (int k = 0; k < 3; ++k) {
				n[c[k]] = n[c[k]] + f;
				const std::uint32_t i = c[k], j = c[(k + 1) % 3];
				++edges[(static_cast<std::uint64_t>((std::min)(i, j)) << 32) | (std::max)(i, j)];
				around[i].push_back(j);
				around[j].push_back(i);
			}
		}
		std::vector<int>           ring(a_m.pos.size(), 99);
		std::vector<std::uint32_t> front, next;
		for (auto& [e, count] : edges)
			if (count == 1)
				for (auto i : { static_cast<std::uint32_t>(e >> 32), static_cast<std::uint32_t>(e) })
					if (ring[i] == 99) {
						ring[i] = 0;
						front.push_back(i);
					}
		for (int r = 1; r <= kPlateRings; ++r) {
			next.clear();
			for (auto i : front)
				for (auto j : around[i])
					if (ring[j] == 99) {
						ring[j] = r;
						next.push_back(j);
					}
			front.swap(next);
		}
		for (std::size_t i = 0; i < around.size(); ++i)
			if (const double l = n[i].Len(); !around[i].empty() && l > 1e-9)
				o_points.push_back({ D3(a_m.pos[i]), n[i] * (1.0 / l), ring[i] });
	}

	// the triangles of a_in (flags) in groups that share a corner (welded vertices); in triangle order
	inline std::vector<std::vector<std::uint32_t>> Groups(const Mesh& a_m, const std::vector<std::uint32_t>& a_w, const std::vector<std::uint8_t>& a_in, bool a_flag)
	{
		UnionFind uf(a_m.pos.size());
		for (std::size_t t = 0; t < a_m.tris.size(); ++t)
			if ((a_in[t] != 0) == a_flag) {
				uf.Join(a_w[a_m.tris[t][0]], a_w[a_m.tris[t][1]]);
				uf.Join(a_w[a_m.tris[t][1]], a_w[a_m.tris[t][2]]);
			}
		std::unordered_map<std::uint32_t, std::size_t> at;
		std::vector<std::vector<std::uint32_t>>        out;
		for (std::uint32_t t = 0; t < a_m.tris.size(); ++t)
			if ((a_in[t] != 0) == a_flag) {
				auto [it, fresh] = at.try_emplace(uf.Find(a_w[a_m.tris[t][0]]), out.size());
				if (fresh)
					out.emplace_back();
				out[it->second].push_back(t);
			}
		return out;
	}

	// the piece of plate of shoulder a_z welded to the rest of a_m, where skin is right under it (empty: none)
	inline std::vector<std::uint8_t> SelectPlate(const Mesh& a_m, int a_z, const SkinGrid& a_skin, const Params& s)
	{
		const std::size_t nt = a_m.tris.size();
		if (a_skin.cells.empty() || nt == 0 || a_z > 1 || !a_m.hasJoint[a_z])
			return {};
		std::vector<std::uint8_t> onZone(nt, 0);
		bool                      any = false;
		for (std::size_t t = 0; t < nt; ++t) {
			bool   on = true;
			double zsum = 0.0;
			for (auto v : a_m.tris[t]) {
				on = on && a_m.zoneW[v][a_z] >= kPlateWeight && a_m.zoneW[v][a_z ^ 1] <= kPlateOther;
				zsum += a_m.pos[v].z;
			}
			onZone[t] = on && zsum / 3 >= static_cast<double>(a_m.joint[a_z].z) - s.plateBelowJoint;
			any = any || onZone[t];
		}
		if (!any)
			return {};
		const auto                 w = Weld(a_m.pos);
		std::vector<std::int8_t>   known(a_m.pos.size(), -1);
		std::vector<double>        height(a_m.pos.size(), 0.0);
		auto                       look = [&](std::uint32_t a_v) {
            const auto v = w[a_v];
            if (known[v] < 0) {
                const D3         p(a_m.pos[v]);
                double           bestD = 0.0;
                const SkinPoint* best = a_skin.Nearest(p, bestD);
                known[v] = 0;
                if (!best)
                    return false;
                height[v] = (p - best->pos).Dot(best->nrm);
                const double lat = std::sqrt((std::max)(0.0, bestD - height[v] * height[v]));
                known[v] = lat <= kPlateLateral && best->ring >= kPlateRings && height[v] >= kPlateLow && height[v] <= kPlateHigh ? 1 : 0;
            }
            return known[v] == 1;
		};
		std::vector<std::uint8_t> sel(nt, 0);
		for (std::size_t t = 0; t < nt; ++t)
			sel[t] = onZone[t] && look(a_m.tris[t][0]) && look(a_m.tris[t][1]) && look(a_m.tris[t][2]);
		if (std::ranges::count(sel, std::uint8_t{ 1 }) < static_cast<std::ptrdiff_t>(kPlateMinTris) / 2)
			return {};  // next to nothing: the edges below are the dear part
		std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edge;
		for (std::uint32_t t = 0; t < nt; ++t)
			for (int k = 0; k < 3; ++k) {
				const auto i = w[a_m.tris[t][k]], j = w[a_m.tris[t][(k + 1) % 3]];
				if (i != j)
					edge[(static_cast<std::uint64_t>((std::min)(i, j)) << 32) | (std::max)(i, j)].push_back(t);
			}
		std::vector<std::vector<std::uint32_t>> beside(nt);
		for (auto& [e, ts] : edge)
			for (auto t : ts)
				for (auto o : ts)
					if (o != t)
						beside[t].push_back(o);
		auto count = [&](std::size_t t) {
			std::size_t n = 0;
			for (auto o : beside[t])
				n += sel[o];
			return n;
		};
		// a cleaner edge: notches filled, teeth taken back (twice)
		for (int pass = 0; pass < 2; ++pass) {
			std::vector<std::uint32_t> change;
			for (std::uint32_t t = 0; t < nt; ++t)
				if (!sel[t] && count(t) >= 2) {
					bool ok = true;
					for (auto v : a_m.tris[t])
						ok = ok && a_m.zoneW[v][a_z ^ 1] <= kPlateOther && look(v);
					if (ok)
						change.push_back(t);
				}
			for (auto t : change)
				sel[t] = 1;
			change.clear();
			for (std::uint32_t t = 0; t < nt; ++t)
				if (sel[t] && beside[t].size() >= 2 && count(t) <= 1)
					change.push_back(t);
			for (auto t : change)
				sel[t] = 0;
		}
		std::vector<std::uint8_t> keep(nt, 0);
		std::size_t               kept = 0;
		for (auto& g : Groups(a_m, w, sel, true))
			if (g.size() >= kPlateMinTris)
				for (auto t : g) {
					keep[t] = 1;
					++kept;
				}
		if (!kept)
			return {};
		// bits of the mesh that would be left hanging in the air go too, and small separate bits lying on the plate
		std::vector<std::uint32_t> whole(nt, 0);
		const auto                 all = Groups(a_m, w, std::vector<std::uint8_t>(nt, 1), true);
		for (std::uint32_t k = 0; k < all.size(); ++k)
			for (auto t : all[k])
				whole[t] = k;
		std::vector<std::uint8_t> touched(all.size(), 0);
		for (std::size_t t = 0; t < nt; ++t)
			if (keep[t])
				touched[whole[t]] = 1;
		const auto               rest = Groups(a_m, w, keep, false);
		std::vector<std::size_t> largest(all.size(), 0);
		for (auto& g : rest)
			largest[whole[g[0]]] = (std::max)(largest[whole[g[0]]], g.size());
		const std::size_t cut = kept;
		for (auto& g : rest)
			if (touched[whole[g[0]]] && g.size() < largest[whole[g[0]]] && g.size() * 2 <= cut)
				for (auto t : g) {
					keep[t] = 1;
					++kept;
				}
		auto corners = [&](auto&& a_each) {
			std::vector<std::uint32_t> vs;
			a_each([&](std::size_t t) {
				for (auto v : a_m.tris[t])
					vs.push_back(w[v]);
			});
			std::ranges::sort(vs);
			vs.erase(std::unique(vs.begin(), vs.end()), vs.end());
			return vs;
		};
		auto ofKeep = [&](auto&& a_f) {
			for (std::size_t t = 0; t < nt; ++t)
				if (keep[t])
					a_f(t);
		};
		const auto kv = corners(ofKeep);
		const auto withLoose = kept;
		std::size_t room = withLoose;
		for (auto& g : rest) {
			if (touched[whole[g[0]]] || g.size() * 2 > room)
				continue;
			const auto gv = corners([&](auto&& a_f) {
				for (auto t : g)
					a_f(t);
			});
			double sum = 0.0;
			for (auto v : gv)
				sum += a_m.zoneW[v][a_z];
			if (sum / gv.size() < kPlateWeight)
				continue;
			const bool on = std::ranges::all_of(gv, [&](auto v) {
				const D3 p(a_m.pos[v]);
				return std::ranges::any_of(kv, [&](auto q) {
					const D3 o = p - D3(a_m.pos[q]);
					return o.Dot(o) <= 9.0;
				});
			});
			if (on) {
				for (auto t : g)
					keep[t] = 1;
				kept += g.size();
				room = kept;
			}
		}
		const auto          vs = corners(ofKeep);
		D3                  lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		std::vector<double> hs;
		for (auto v : vs) {
			const D3 p(a_m.pos[v]);
			lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
			hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
			if (known[v] == 1)
				hs.push_back(height[v]);
		}
		std::ranges::sort(hs);
		if ((std::max)({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z }) < kPlateMinSize || hs.empty() || hs[hs.size() / 2] < kPlateMedian ||
			kept > nt * static_cast<double>(s.plateMaxShare))
			return {};
		return keep;
	}

	struct Shape3D
	{
		const Mesh* m = nullptr;
		bool        skin = false;
		bool        own = false;    // SelectParts' a_own for the zone asked
		bool        whole = false;  // its name says it is the pauldron (shoulders) or the tasset (thighs)
	};

	struct RayTri
	{
		D3     a, u, v, unit, mid;
		double reach = 0.0;
		bool   flat = false, mine = false;
	};

	// the triangles in a grid, so that a ray only looks at those near it (same answers, 20 times faster on heavy meshes)
	struct RayGrid
	{
		double                                  cell = 5.0;  // smaller on dense meshes
		const std::vector<RayTri>&              tris;
		D3                                      lo{ 1e30, 1e30, 1e30 };
		int                                     n[3]{ 0, 0, 0 };
		std::vector<std::vector<std::uint32_t>> cells[2];  // what stays, the part

		int At(double a_v, double a_lo, int a_n) const { return std::clamp(static_cast<int>(std::floor((a_v - a_lo) / cell)), 0, a_n - 1); }

		template <class F>
		bool Visit(const D3& a, const D3& b, F&& f) const
		{
			const int x0 = At(a.x, lo.x, n[0]), x1 = At(b.x, lo.x, n[0]), y0 = At(a.y, lo.y, n[1]), y1 = At(b.y, lo.y, n[1]), z0 = At(a.z, lo.z, n[2]),
					  z1 = At(b.z, lo.z, n[2]);
			for (int x = x0; x <= x1; ++x)
				for (int y = y0; y <= y1; ++y)
					for (int z = z0; z <= z1; ++z)
						if (f(static_cast<std::size_t>((x * n[1] + y) * n[2] + z)))
							return true;
			return false;
		}

		// a_lo, a_hi: the box the rays stay in (what is beyond is clamped into the outer cells)
		RayGrid(const std::vector<RayTri>& a_tris, const D3& a_lo, const D3& a_hi) : tris(a_tris), lo(a_lo)
		{
			const double size[3]{ a_hi.x - a_lo.x, a_hi.y - a_lo.y, a_hi.z - a_lo.z };
			cell = tris.size() > 60000 ? 1.5 : tris.size() > 15000 ? 2.5 : tris.size() > 4000 ? 3.5 : 5.0;
			for (int k = 0; k < 3; ++k)
				n[k] = std::clamp(static_cast<int>(size[k] / cell) + 1, 1, 96);
			for (auto& c : cells)
				c.resize(static_cast<std::size_t>(n[0]) * n[1] * n[2]);
			for (std::uint32_t i = 0; i < tris.size(); ++i) {
				const auto& t = tris[i];
				const D3    b = t.a + t.u, c = t.a + t.v;
				const D3    e(1e-6, 1e-6, 1e-6);
				Visit(D3((std::min)({ t.a.x, b.x, c.x }), (std::min)({ t.a.y, b.y, c.y }), (std::min)({ t.a.z, b.z, c.z })) - e,
					D3((std::max)({ t.a.x, b.x, c.x }), (std::max)({ t.a.y, b.y, c.y }), (std::max)({ t.a.z, b.z, c.z })) + e, [&](std::size_t k) {
						cells[t.mine][k].push_back(i);
						return false;
					});
			}
		}

		// whether a triangle of the part (a_mine) or of what stays is hit; a_front: only from its front; a_seen: only those
		// facing away from where the ray comes from (from the body: what one sees from outside)
		bool Cast(const D3& o, const D3& d, bool a_mine, double a_near, double a_far, bool a_front = false, bool a_seen = false) const
		{
			for (double from = (std::min)(0.0, a_near); from < a_far; from += cell) {  // step by step along the ray: few cells each
				const D3 p = o + d * from, q = o + d * (std::min)(a_far, from + cell);
				if (Visit(D3((std::min)(p.x, q.x), (std::min)(p.y, q.y), (std::min)(p.z, q.z)), D3((std::max)(p.x, q.x), (std::max)(p.y, q.y), (std::max)(p.z, q.z)),
						[&](std::size_t k) {
							return std::ranges::any_of(cells[a_mine][k], [&](auto i) { return (!a_seen || tris[i].unit.Dot(d) > 0.05) && Hit(tris[i], o, d, a_near, a_far, a_front); });
						}))
					return true;
			}
			return false;
		}

		static bool Hit(const RayTri& t, const D3& o, const D3& d, double a_near, double a_far, bool a_front)
		{
			const D3     pv = d.Cross(t.v);
			const double det = t.u.Dot(pv);
			if (std::fabs(det) <= 1e-9 || (a_front && det <= 0.0))
				return false;
			const double inv = 1.0 / det;
			const D3     tv = o - t.a;
			const double x = tv.Dot(pv) * inv;
			if (x < 0 || x > 1)
				return false;
			const D3     q = tv.Cross(t.u);
			const double y = q.Dot(d) * inv, r = t.v.Dot(q) * inv;
			return y >= 0 && x + y <= 1 && r > a_near && r < a_far;
		}
	};

	inline RayTri MakeRayTri(const Mesh& a_m, std::size_t a_t)
	{
		const auto& tr = a_m.tris[a_t];
		RayTri      r;
		r.a = D3(a_m.pos[tr[0]]);
		r.u = D3(a_m.pos[tr[1]]) - r.a;
		r.v = D3(a_m.pos[tr[2]]) - r.a;
		r.mid = r.a + (r.u + r.v) * (1.0 / 3.0);
		const D3 p0 = r.a - r.mid, p1 = r.a + r.u - r.mid, p2 = r.a + r.v - r.mid;
		r.reach = std::sqrt((std::max)({ p0.Dot(p0), p1.Dot(p1), p2.Dot(p2) }));
		const D3     n = r.u.Cross(r.v);
		const double l = n.Len();
		r.flat = l < 1e-9;
		r.unit = n * (1.0 / (std::max)(l, 1e-9));
		return r;
	}

	// the triangles of a piece around those marked in a_off (one list per shape, empty = none), for rays of a_reach at most
	struct Around
	{
		std::vector<RayTri>                   tris;
		std::vector<std::vector<std::int32_t>> at;  // the marked triangles' places in tris, per shape (-1: not marked)
		D3                                    lo{ 1e30, 1e30, 1e30 }, hi{ -1e30, -1e30, -1e30 };

		Around(const std::vector<Shape3D>& a_shapes, const std::vector<std::vector<std::uint8_t>>& a_off, double a_reach)
		{
			for (std::size_t i = 0; i < a_shapes.size(); ++i)
				for (std::size_t t = 0; t < a_off[i].size(); ++t)
					if (a_off[i][t])
						for (auto v : a_shapes[i].m->tris[t]) {
							const D3 p(a_shapes[i].m->pos[v]);
							lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
							hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
						}
			lo = lo - D3(a_reach, a_reach, a_reach);
			hi = hi + D3(a_reach, a_reach, a_reach);
			at.resize(a_shapes.size());
			for (std::size_t i = 0; i < a_shapes.size(); ++i) {
				at[i].assign(a_off[i].size(), -1);
				for (std::size_t t = 0; t < a_shapes[i].m->tris.size(); ++t) {
					const bool mine = !a_off[i].empty() && a_off[i][t];
					RayTri     r = MakeRayTri(*a_shapes[i].m, t);
					r.mine = mine;
					if (!mine && (r.mid.x + r.reach < lo.x || r.mid.x - r.reach > hi.x || r.mid.y + r.reach < lo.y || r.mid.y - r.reach > hi.y ||
									 r.mid.z + r.reach < lo.z || r.mid.z - r.reach > hi.z))
						continue;
					if (mine)
						at[i][t] = static_cast<std::int32_t>(tris.size());
					tris.push_back(r);
				}
			}
		}
	};

	// 0.9.3: of the triangles torn (a_off), those that really open: a surface that stays is seen straight behind the whole
	// triangle (its middle and near each corner). Up to 0.9.2, anything within 6 units would do: one saw through the body.
	inline constexpr double kTearFar = 8.0;
	inline void KeepOpenTears(const std::vector<Shape3D>& a_shapes, std::vector<std::vector<std::uint8_t>>& a_off)
	{
		if (std::ranges::all_of(a_off, [](auto& v) { return std::ranges::none_of(v, [](auto b) { return b != 0; }); }))
			return;
		const Around  near_(a_shapes, a_off, kTearFar + 1.0);
		const RayGrid grid(near_.tris, near_.lo, near_.hi);
		for (std::size_t i = 0; i < a_off.size(); ++i)
			for (std::size_t t = 0; t < a_off[i].size(); ++t) {
				if (!a_off[i][t])
					continue;
				const auto& r = near_.tris[static_cast<std::size_t>(near_.at[i][t])];
				const D3    d = r.unit * -1.0;
				bool        open = !r.flat;
				open = open && grid.Cast(r.mid, d, false, 0.0, kTearFar, true);
				if (open && r.reach >= 0.75)  // a tiny triangle: its middle is enough
					for (const D3& c : { r.a * 0.9 + r.mid * 0.1, (r.a + r.u) * 0.9 + r.mid * 0.1, (r.a + r.v) * 0.9 + r.mid * 0.1 })
						open = open && grid.Cast(c, d, false, 0.0, kTearFar, true);
				a_off[i][t] = open ? 1 : 0;
			}
	}

	// 0.9.3: the share of the triangles a_off of a chip behind which only backs of what stays are found (one would see through)
	inline constexpr double kChipThrough = 0.20;
	inline double Through(const std::vector<Shape3D>& a_shapes, const std::vector<std::vector<std::uint8_t>>& a_off)
	{
		const Around             near_(a_shapes, a_off, 26.0);
		const RayGrid            grid(near_.tris, near_.lo, near_.hi);
		std::vector<std::size_t> part;
		for (std::size_t k = 0; k < near_.tris.size(); ++k)
			if (near_.tris[k].mine)
				part.push_back(k);
		std::size_t n = 0, bad = 0;
		for (std::size_t k = 0; k < part.size(); k += (std::max)(std::size_t{ 1 }, part.size() / 100)) {
			const auto& r = near_.tris[part[k]];
			if (r.flat || grid.Cast(r.mid, r.unit, true, 0.05, 25.0))
				continue;
			++n;
			const D3 d = r.unit * -1.0;
			bad += grid.Cast(r.mid, d, false, 0.0, 25.0) && !grid.Cast(r.mid, d, false, 0.0, 25.0, true) ? 1 : 0;
		}
		return n ? static_cast<double>(bad) / n : 0.0;
	}

	// the triangles that come off each shape when zone a_z alone breaks (empty vectors: nothing); o_how: for the log
	inline std::vector<std::vector<std::uint8_t>> SelectZone(const std::vector<Shape3D>& a_shapes, int a_z, bool a_plates, const Params& s, std::string& o_how,
		std::vector<std::vector<std::uint8_t>>* o_raw = nullptr)
	{
		std::vector<std::vector<std::uint8_t>> sel(a_shapes.size());
		auto                                   some = [](const std::vector<std::uint8_t>& v) { return std::ranges::any_of(v, [](auto b) { return b != 0; }); };
		bool                                   any = false;
		for (std::size_t i = 0; i < a_shapes.size(); ++i) {
			if (a_shapes[i].skin)
				continue;
			std::string how;
			sel[i] = SelectParts(*a_shapes[i].m, a_z, a_shapes[i].own, how, s, a_shapes[i].whole);
			if (!some(sel[i]))
				sel[i].clear();
			any = any || !sel[i].empty();
		}
		o_how = "separate";
		if (!any && !(a_plates && a_z < 2)) {
			o_how = "nothing to take off";
			return sel;
		}
		std::vector<SkinPoint> skin;
		for (auto& sh : a_shapes)
			if (sh.skin)
				AddSkin(*sh.m, skin);
		if (!any) {
			o_how = "welded plate";
			const SkinGrid skinGrid(skin);
			for (std::size_t i = 0; i < a_shapes.size(); ++i)
				if (!a_shapes[i].skin) {
					sel[i] = SelectPlate(*a_shapes[i].m, a_z, skinGrid, s);
					any = any || !sel[i].empty();
				}
		}
		if (!any) {
			o_how = "nothing to take off";
			return sel;
		}
		if (o_raw && o_how == "separate")
			*o_raw = sel;  // for DecideZone
		// the triangles around the part only: no ray goes further than 25 units from it
		D3 lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		for (std::size_t i = 0; i < a_shapes.size(); ++i)
			for (std::size_t t = 0; t < sel[i].size(); ++t)
				if (sel[i][t])
					for (auto v : a_shapes[i].m->tris[t]) {
						const D3 p(a_shapes[i].m->pos[v]);
						lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
						hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
					}
		constexpr double    kAround = 2 * kEdgeFar + 1.0;
		std::vector<RayTri> tris;
		std::vector<std::size_t> mine;
		for (std::size_t i = 0; i < a_shapes.size(); ++i)
			for (std::size_t t = 0; t < a_shapes[i].m->tris.size(); ++t) {
				RayTri r = MakeRayTri(*a_shapes[i].m, t);
				r.mine = !sel[i].empty() && sel[i][t];
				if (!r.mine && (r.mid.x + r.reach < lo.x - kAround || r.mid.x - r.reach > hi.x + kAround || r.mid.y + r.reach < lo.y - kAround ||
								   r.mid.y - r.reach > hi.y + kAround || r.mid.z + r.reach < lo.z - kAround || r.mid.z - r.reach > hi.z + kAround))
					continue;
				if (r.mine)
					mine.push_back(tris.size());
				tris.push_back(r);
			}
		const D3      around(kAround, kAround, kAround);
		const RayGrid grid(tris, lo - around, hi + around);
		const int   limb = (a_z / 2) % 2;
		// 0.9.3: a separate shoulder part that goes down the arm must have an arm behind its low part
		constexpr double kLowBelow = 4.0, kLowPart = 0.30, kLowMin = 0.40;
		double           low = -1e30;
		if (a_z < 2 && o_how == "separate")
			for (std::size_t i = 0; i < a_shapes.size(); ++i)
				if (!sel[i].empty()) {
					low = static_cast<double>(a_shapes[i].m->joint[a_z].z) - kLowBelow;
					break;
				}
		std::size_t n = 0, under = 0, lowN = 0, lowUnder = 0;
		for (std::size_t k = 0; k < mine.size(); k += (std::max)(std::size_t{ 1 }, mine.size() / 200)) {
			const auto& t = tris[mine[k]];
			if (t.flat || grid.Cast(t.mid, t.unit, true, 0.05, 25.0))
				continue;  // an inner face
			++n;
			const bool hit = grid.Cast(t.mid, t.unit * -1.0, false, 0.0, kUnderFar[limb], true);
			under += hit;
			if (t.mid.z < low) {
				++lowN;
				lowUnder += hit;
			}
		}
		const bool   noArm = lowN && lowN >= kLowPart * n && lowUnder < kLowMin * lowN;
		const double share = n && !noArm ? static_cast<double>(under) / n : 0.0;
		int          bare = 0;
		if (share >= kUnderMin[limb])
			for (auto& q : skin)
				if (q.ring == 0 && q.pos.x > lo.x - kEdgeFar && q.pos.x < hi.x + kEdgeFar && q.pos.y > lo.y - kEdgeFar && q.pos.y < hi.y + kEdgeFar &&
					q.pos.z > lo.z - kEdgeFar && q.pos.z < hi.z + kEdgeFar)
					bare += grid.Cast(q.pos, q.nrm, true, 0.0, kEdgeFar) && !grid.Cast(q.pos, q.nrm, false, 0.02, kEdgeFar) ? 1 : 0;
		if (share < kUnderMin[limb] || bare > kEdgeMax) {
			o_how += share < kUnderMin[limb] ? std::format(", kept: nothing behind it ({:.2f})", share) : std::format(", kept: the skin's edge would show ({})", bare);
			for (auto& v : sel)
				v.clear();
			return sel;
		}
		o_how += std::format(", comes off ({:.2f} behind it)", share);
		return sel;
	}

	// 0.9.4: a separate part SelectZone keeps on (nothing behind it, or the skin's edge) comes off all the same when the
	// actor's own body can be shown in its place: the skin right under the part, and three more rings of it where the armour
	// that stays hides them. a_body: the naked body, in the same rest pose. Same rule: tools\pad_rule.py Piece.body().
	struct BodyPatch
	{
		bool                      ok = false;
		std::vector<std::uint8_t> show;  // a_body's triangles
		std::string               how;
	};
	// a_need: the fewest triangles of the body that make it worth showing (a small hole, 0.10: one)
	inline BodyPatch BodyUnder(const std::vector<Shape3D>& a_shapes, const std::vector<std::vector<std::uint8_t>>& a_sel, const Mesh& a_body, std::size_t a_need = 20)
	{
		constexpr double kFar = 10.0, kOut = 1.0, kJoin = 1.5, kMin = 0.40, kBare = 0.15;
		constexpr int    kRings = 3;
		BodyPatch        out;
		const Around     armour(a_shapes, a_sel, 26.0);
		const RayGrid    grid(armour.tris, armour.lo, armour.hi);
		D3               lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		std::vector<std::size_t> mine;
		for (std::size_t k = 0; k < armour.tris.size(); ++k)
			if (armour.tris[k].mine) {
				const D3& p = armour.tris[k].mid;
				lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
				hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				mine.push_back(k);
			}
		// 0.25.0: the box of the part itself, corners and all: a ray that misses it meets none of its triangles (looked at first: the bodies of today
		// have 36 000 triangles)
		D3 plo(1e30, 1e30, 1e30), phi(-1e30, -1e30, -1e30);
		for (auto k : mine)
			for (const D3& p : { armour.tris[k].a, armour.tris[k].a + armour.tris[k].u, armour.tris[k].a + armour.tris[k].v }) {
				plo = { (std::min)(plo.x, p.x - 1e-3), (std::min)(plo.y, p.y - 1e-3), (std::min)(plo.z, p.z - 1e-3) };
				phi = { (std::max)(phi.x, p.x + 1e-3), (std::max)(phi.y, p.y + 1e-3), (std::max)(phi.z, p.z + 1e-3) };
			}
		const auto Meets = [&](const D3& o, const D3& d, double a_from, double a_to) {
			const double oo[3]{ o.x, o.y, o.z }, dd[3]{ d.x, d.y, d.z }, l[3]{ plo.x, plo.y, plo.z }, h[3]{ phi.x, phi.y, phi.z };
			for (int k = 0; k < 3; ++k) {
				if (std::fabs(dd[k]) < 1e-12) {
					if (oo[k] < l[k] || oo[k] > h[k])
						return false;
					continue;
				}
				const double p = (l[k] - oo[k]) / dd[k], q = (h[k] - oo[k]) / dd[k];
				a_from = (std::max)(a_from, (std::min)(p, q)), a_to = (std::min)(a_to, (std::max)(p, q));
			}
			return a_from <= a_to;
		};
		lo = lo - D3(kFar, kFar, kFar);
		hi = hi + D3(kFar, kFar, kFar);
		const auto                 w = Weld(a_body.pos);
		const std::size_t          nt = a_body.tris.size();
		std::vector<std::int32_t>  at(nt, -1);  // near the part: its place in body
		std::vector<RayTri>        body;
		std::vector<std::uint32_t> of;
		for (std::uint32_t t = 0; t < nt; ++t) {
			RayTri r = MakeRayTri(a_body, t);
			if (r.flat || r.mid.x <= lo.x || r.mid.y <= lo.y || r.mid.z <= lo.z || r.mid.x >= hi.x || r.mid.y >= hi.y || r.mid.z >= hi.z)
				continue;
			at[t] = static_cast<std::int32_t>(body.size());
			body.push_back(r);
			of.push_back(t);
		}
		out.show.assign(nt, 0);
		std::size_t                shown = 0;
		std::vector<std::uint32_t> front, next;
		for (std::size_t k = 0; k < body.size(); ++k)
			if (Meets(body[k].mid, body[k].unit, -kOut, kFar) && grid.Cast(body[k].mid, body[k].unit, true, -kOut, kFar)) {
				out.show[of[k]] = 1;
				front.push_back(of[k]);
				++shown;
			}
		if (shown < a_need) {
			out.how = "the body is not under it";
			return out;
		}
		std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> around;
		for (auto t : of)
			for (auto v : a_body.tris[t])
				around[w[v]].push_back(t);
		for (int ring = 0; ring < kRings; ++ring) {
			std::unordered_set<std::uint32_t> seen;
			next.clear();
			for (auto t : front)
				for (auto v : a_body.tris[t])
					for (auto o : around[w[v]])
						if (!out.show[o] && seen.insert(o).second && grid.Cast(body[at[o]].mid, body[at[o]].unit, false, 0.0, kFar))
							next.push_back(o);
			for (auto t : next)
				out.show[t] = 1;
			front = next;
		}
		// looked at again, with the body there
		std::vector<RayTri> patch;
		for (std::size_t k = 0; k < body.size(); ++k)
			if (out.show[of[k]])
				patch.push_back(body[k]);
		const RayGrid skin(patch, armour.lo, armour.hi);
		std::size_t   n = 0, under = 0;
		for (std::size_t k = 0; k < mine.size(); k += (std::max)(std::size_t{ 1 }, mine.size() / 200)) {
			const auto& t = armour.tris[mine[k]];
			if (t.flat || grid.Cast(t.mid, t.unit, true, 0.05, 25.0))
				continue;
			++n;
			const D3 d = t.unit * -1.0;
			under += grid.Cast(t.mid, d, false, 0.0, kUnderFar[0], true) || skin.Cast(t.mid, d, false, 0.0, kUnderFar[0], true) ? 1 : 0;
		}
		const double share = n ? static_cast<double>(under) / n : 0.0;
		// the rim of what is shown, where neither the armour nor its own skin goes on from it. The body's own ends (wrists,
		// ankles, neck) do not count: hands, feet and head go on from there
		auto edgesOf = [&](bool a_all) {
			std::unordered_map<std::uint64_t, int> e;
			for (std::uint32_t t = 0; t < nt; ++t)
				if (a_all || out.show[t])
					for (int k = 0; k < 3; ++k) {
						const auto i = w[a_body.tris[t][k]], j = w[a_body.tris[t][(k + 1) % 3]];
						++e[(static_cast<std::uint64_t>((std::min)(i, j)) << 32) | (std::max)(i, j)];
					}
			std::unordered_set<std::uint32_t> v;
			for (auto& [key, count] : e)
				if (count == 1) {
					v.insert(static_cast<std::uint32_t>(key >> 32));
					v.insert(static_cast<std::uint32_t>(key));
				}
			return v;
		};
		const auto                            ends = edgesOf(true), rim = edgesOf(false);
		std::unordered_map<std::uint32_t, D3> nrm;
		for (std::size_t k = 0; k < body.size(); ++k)
			if (out.show[of[k]])
				for (auto v : a_body.tris[of[k]])
					nrm[w[v]] = nrm[w[v]] + body[k].unit;
		std::size_t rimN = 0, bare = 0;
		for (auto v : rim) {
			if (ends.contains(v))
				continue;
			++rimN;
			const D3 d = nrm[v] * (1.0 / (std::max)(nrm[v].Len(), 1e-9));
			bare += grid.Cast(D3(a_body.pos[v]), d, false, -kJoin, kFar) ? 0 : 1;
		}
		out.ok = share >= kMin && static_cast<double>(bare) / (std::max)(rimN, std::size_t{ 1 }) <= kBare;
		out.how = std::format("{}: {:.2f} behind it, {} of {} rim vertices bare", out.ok ? "own body shown" : "kept", share, bare, rimN);
		return out;
	}

	// 0.9.5: the rule for a body armour, with the wearer's naked body (same rest pose) to ask. SelectZone looked at the part: half
	// covered was enough, and the other half could be the arm itself (Wind Ruler, seen in the game on 09/12). Here the body is
	// asked: is each bit of the limb under the part still covered by something? Good parts: 0.00 to 0.01 bare; bad ones: over 0.1.
	//   covered: the part comes off;
	//   else, the wearer's own body is shown in its place (BodyUnder);
	//   else it stays.
	// Same rule: tools\pad_rule.py Piece.decide().
	struct ZoneResult
	{
		std::vector<std::vector<std::uint8_t>> sel;   // per shape (empty: nothing)
		std::vector<std::uint8_t>              show;  // triangles of the body to show (empty: none)
		std::string                            how;
		bool                                   off = false;
	};
	inline ZoneResult DecideZone(const std::vector<Shape3D>& a_shapes, int a_z, bool a_plates, const Params& s, const Mesh* a_body, bool a_lend)
	{
		constexpr double                       kFar = 10.0, kOut = 1.0, kHoleMax = 0.03, kBeyondFar = 7.0, kBeyondMax = 0.10;
		constexpr std::size_t                  kNeed = 20;
		ZoneResult                             out;
		std::vector<std::vector<std::uint8_t>> raw;
		out.sel = SelectZone(a_shapes, a_z, a_plates, s, out.how, &raw);
		out.off = std::ranges::any_of(out.sel, [](auto& v) { return !v.empty(); });
		if (!a_body || raw.empty())
			return out;
		const Around             armour(a_shapes, raw, 26.0);
		const RayGrid            grid(armour.tris, armour.lo, armour.hi);
		D3                       lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		std::vector<std::size_t> mine;
		for (std::size_t k = 0; k < armour.tris.size(); ++k)
			if (armour.tris[k].mine) {
				const D3& p = armour.tris[k].mid;
				lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
				hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				mine.push_back(k);
			}
		lo = lo - D3(kFar, kFar, kFar);
		hi = hi + D3(kFar, kFar, kFar);
		std::vector<RayTri> near_;
		for (std::size_t t = 0; t < a_body->tris.size(); ++t) {
			const RayTri r = MakeRayTri(*a_body, t);
			if (!r.flat && r.mid.x > lo.x && r.mid.y > lo.y && r.mid.z > lo.z && r.mid.x < hi.x && r.mid.y < hi.y && r.mid.z < hi.z)
				near_.push_back(r);
		}
		std::size_t n = 0;
		double      total = 0.0, bare = 0.0;
		for (std::size_t k = 0; k < near_.size(); k += (std::max)(std::size_t{ 1 }, near_.size() / 1500)) {
			const auto& r = near_[k];
			if (!grid.Cast(r.mid, r.unit, true, -kOut, kFar))
				continue;
			const double area = r.u.Cross(r.v).Len();
			++n;
			total += area;
			if (!grid.Cast(r.mid, r.unit, false, -3.0, kFar, false, true))
				bare += area;
		}
		if (n < kNeed)
			return out;  // the body is not under it: SelectZone's answer
		const double hole = bare / total;
		const bool   limb = (a_z / 2) % 2 != 0;
		if (hole <= kHoleMax && (!limb || out.off)) {
			out.sel = std::move(raw);
			out.off = true;
			out.how = std::format("separate, comes off ({:.2f} of the limb bare)", hole);
			return out;
		}
		const std::string was = out.how;
		for (auto& v : out.sel)
			v.clear();
		out.off = false;
		if (limb) {
			// an arm or leg part that goes on past the body is the hand or the foot too: never lent
			std::size_t seen = 0, beyond = 0;
			for (std::size_t k = 0; k < mine.size(); k += (std::max)(std::size_t{ 1 }, mine.size() / 300)) {
				const D3& p = armour.tris[mine[k]].mid;
				++seen;
				beyond += std::ranges::none_of(a_body->pos, [&](auto& q) {
					const D3 o = p - D3(q);
					return o.Dot(o) <= kBeyondFar * kBeyondFar;
				}) ? 1 : 0;
			}
			if (static_cast<double>(beyond) / seen > kBeyondMax) {
				out.how = std::format("separate, kept: it is the hand or foot itself ({} of {})", beyond, seen);
				return out;
			}
		}
		if (a_lend) {
			auto patch = BodyUnder(a_shapes, raw, *a_body);
			if (patch.ok) {
				out.sel = std::move(raw);
				out.show = std::move(patch.show);
				out.off = true;
				out.how = std::format("separate, comes off with the own body in its place ({:.2f} of the limb bare; {})", hole, patch.how);
				return out;
			}
			out.how = std::format("separate, kept: {:.2f} of the limb would be gone, and the own body does not fit ({})", hole, patch.how);
			return out;
		}
		out.how = std::format("separate, kept: {:.2f} of the limb would be gone", hole);
		return out;
	}

	// 0.20.1 (his captures of the 0.20.0: patches of arm with the world seen between them): BodyUnder takes the skin straight under
	// what went, and a little around. In a loose sleeve that is the front of the arm only: the skin whose own straight line leaves
	// by the hole's rim, and the far side of the limb, were left out, and one saw through. Here, around the hole, all the body
	// is shown that does not come out of what stays: hidden by it, or bare with no armour (nor skin of the armour) just under it.
	// a_sel: what went. Only adds to io_show. The decisions (BodyUnder, DecideZone, LookBehind) do not change
	inline std::size_t FillBody(const std::vector<Shape3D>& a_shapes, const std::vector<std::vector<std::uint8_t>>& a_sel, const Mesh& a_body, std::vector<std::uint8_t>& io_show)
	{
		constexpr double kReach = 9.0, kFar = 10.0, kOver = 0.8, kUnder = 2.5;
		const Around    armour(a_shapes, a_sel, kReach + kFar + 2.0);
		const RayGrid   grid(armour.tris, armour.lo, armour.hi);
		std::vector<D3> went;
		D3              lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
		for (auto& t : armour.tris)
			if (t.mine)
				for (const D3& p : { t.mid, t.a, t.a + t.u, t.a + t.v }) {
					went.push_back(p);
					lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
					hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				}
		// 0.27.9 (tools\local_bench, Wind Ruler: this step was 80 % of a blow's work, and grew with every hole): each body triangle
		// looked at every point of what went; now only those in the cells of a grid around it (the same answer)
		const auto cellOf = [&](const D3& p) {
			return std::array<std::int64_t, 3>{ static_cast<std::int64_t>(std::floor((p.x - lo.x) / kReach)), static_cast<std::int64_t>(std::floor((p.y - lo.y) / kReach)),
				static_cast<std::int64_t>(std::floor((p.z - lo.z) / kReach)) };
		};
		const auto keyOf = [](std::int64_t a_x, std::int64_t a_y, std::int64_t a_z) {
			return (static_cast<std::uint64_t>(a_x + (1 << 20)) << 42) ^ (static_cast<std::uint64_t>(a_y + (1 << 20)) << 21) ^ static_cast<std::uint64_t>(a_z + (1 << 20));
		};
		std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> cells;
		for (std::size_t i = 0; i < went.size(); ++i) {
			const auto c = cellOf(went[i]);
			cells[keyOf(c[0], c[1], c[2])].push_back(static_cast<std::uint32_t>(i));
		}
		const auto closeToWent = [&](const D3& a_at) {
			const auto c = cellOf(a_at);
			for (std::int64_t x = c[0] - 1; x <= c[0] + 1; ++x)
				for (std::int64_t y = c[1] - 1; y <= c[1] + 1; ++y)
					for (std::int64_t z = c[2] - 1; z <= c[2] + 1; ++z)
						if (auto it = cells.find(keyOf(x, y, z)); it != cells.end())
							for (auto i : it->second)
								if (const D3 d = went[i] - a_at; d.Dot(d) < kReach * kReach)
									return true;
			return false;
		};
		std::size_t added = 0;
		io_show.resize(a_body.tris.size(), 0);
		for (std::size_t t = 0; t < a_body.tris.size(); ++t) {
			if (io_show[t])
				continue;
			const RayTri r = MakeRayTri(a_body, t);
			if (r.flat || r.mid.x < lo.x - kReach || r.mid.y < lo.y - kReach || r.mid.z < lo.z - kReach || r.mid.x > hi.x + kReach || r.mid.y > hi.y + kReach || r.mid.z > hi.z + kReach)
				continue;
			if (!closeToWent(r.mid))
				continue;
			if (grid.Cast(r.mid, r.unit, false, 0.0, kFar) || !grid.Cast(r.mid, r.unit * -1.0, false, -kOver, kUnder)) {
				io_show[t] = 1;
				++added;
			}
		}
		return added;
	}

	// 0.10: may a hole be cut where a_sel is (local damage)? Yes when something is seen through it: another layer, the armour's
	// own skin, or the wearer's own body, lent for the occasion (show). Else the spot is only dented.
	struct Behind
	{
		bool                      open = false;
		std::vector<std::uint8_t> show;  // triangles of the body to show (empty: none needed)
		double                    seen = 0.0;  // share of the hole with a surface behind it, the body not counted
	};
	// a_out (0.37.1): the way out of the hole: only what faces it is asked. A skirt made of two sheets, one turned to the leg: from that one the look went
	// outward and met nothing, though the leg is there
	inline Behind LookBehind(const std::vector<Shape3D>& a_shapes, const std::vector<std::vector<std::uint8_t>>& a_sel, const Mesh* a_body, const D3* a_out = nullptr)
	{
		Behind        out;
		const Around  armour(a_shapes, a_sel, 13.0);
		const RayGrid grid(armour.tris, armour.lo, armour.hi);
		double        total = 0.0, seen = 0.0;
		std::size_t   n = 0;
		for (auto& t : armour.tris) {
			if (!t.mine || t.flat)
				continue;
			if (a_out && t.unit.Dot(*a_out) < 0.0)
				continue;
			const double area = t.u.Cross(t.v).Len();
			++n;
			total += area;
			if (grid.Cast(t.mid, t.unit * -1.0, false, 0.02, 9.0, true))
				seen += area;
		}
		if (!n)
			return out;
		out.seen = seen / total;
		if (out.seen >= 0.93) {
			out.open = true;
			// 0.27.2 (his wish: a longer study of the armours; tools\hole_test on 200 of his cuirasses): a hole opened on a layer seen behind it, and
			// the body behind that was never shown: looked at a little aside, one saw the world or the dark inside in its place. The body there
			// too, when it can be shown as under any hole (BodyUnder); the hole opens either way
			if (a_body)
				if (auto patch = BodyUnder(a_shapes, a_sel, *a_body, 1); patch.ok)
					out.show = std::move(patch.show);
			return out;
		}
		if (a_body) {
			auto patch = BodyUnder(a_shapes, a_sel, *a_body, 1);
			// BodyUnder asks that the hole be covered (armour or body) and that the body's rim stay hidden; a small hole is judged more
			// kindly on its rim, which is as long as it is wide
			if (patch.ok) {
				out.open = true;
				out.show = std::move(patch.show);
			}
		}
		return out;
	}
}
