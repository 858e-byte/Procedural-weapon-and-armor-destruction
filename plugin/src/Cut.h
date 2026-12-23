// Procedural Armor Destruction - parts taken off a worn mesh by removing their triangles (no Community Shaders needed)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>

namespace PAD::Damage
{
	struct Mesh;
}
namespace PAD::Local
{
	struct Source;
}
namespace PAD::Weapon
{
	struct Ask;
}

namespace PAD::Cut
{
	// zone i = bit (1 << i); even = left, odd = right. Same order in tools\pad_rule.py.
	enum Zone : std::uint32_t
	{
		kNone = 0,
		kLeftShoulder = 1 << 0,
		kRightShoulder = 1 << 1,
		kLeftArm = 1 << 2,
		kRightArm = 1 << 3,
		kLeftThigh = 1 << 4,
		kRightThigh = 1 << 5,
		kLeftLeg = 1 << 6,
		kRightLeg = 1 << 7,
	};
	inline constexpr int kZoneCount = 8;
	inline constexpr std::uint32_t Bit(int a_index) { return 1u << a_index; }
	int Index(std::uint32_t a_zone);  // the bit's index, -1 for none

	const char* ZoneName(std::uint32_t a_zone);  // "left pauldron", "right arm plates"...

	// the zone a bone belongs to (its name), or kNone
	std::uint32_t ZoneOfBone(std::string_view a_bone);

	// a dent where a blow landed, kept in the frame of the bone nearest to it (independent of the pose)
	struct Dent
	{
		RE::BSFixedString bone;
		RE::NiPoint3      local;     // in the bone's space
		RE::NiPoint3      dirLocal;  // the blow's direction, in the bone's space
		float             strength = 1.0f;
		float             radius = 6.0f;
	};
	// 0.32.0: a blow kept on a piece (Wear's blows) holds its kind + 1 in radius, and a blade's edge in tenths: + 0.2 an axe, + 0.4 a dagger.
	// Saves of before read as swords; lround(radius) still gives the kind
	inline std::uint8_t EdgeOf(float a_radius)
	{
		const float tenths = (a_radius - static_cast<float>(std::lround(a_radius))) * 5.0f;
		return static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(tenths)), 0, 2));
	}

	// what a worn piece shows: the zones taken off, and the dents (no Community Shaders: the vertices move)
	struct Look
	{
		std::uint32_t            zones = 0;
		const std::vector<Dent>* dents = nullptr;
		const std::vector<Dent>* tears = nullptr;  // cloth, leather: holes around these points (radius = Dent::radius)
		const std::vector<Dent>* chips = nullptr;  // small separate pieces nearest these points come off
		const std::vector<Dent>* blows = nullptr;  // 0.10.0, local damage: every blow (strength = its energy, radius = weapon kind + 1)
		std::uint32_t            freshKey = 0;     // the dentKey of the last blow taken this session: what it takes off falls
		std::uint32_t            dentKey = 0;   // changes whenever the dents, tears or chips do (0 = none)
		float                    depth = 0.0f;  // how deep a full-strength dent is, in units (0 = no dents: cloth)
		bool                     scorch = false;  // 0.15.0: vertex colours may be added for the marks of spells
		bool                     grime = false;   // 0.17.2: blows darken where they fell
		std::uint32_t            hang = 0;      // 0.14.0: zones with a strap gone: the part hangs askew
		std::uint32_t            hangMore = 0;  // ... and about to fall
		std::uint32_t            uncovered = 0; // zones taken off even with nothing under them (the body is shown under them)
		bool                     plates = false;  // metal or leather: a pauldron welded to the rest may be cut out (0.9.2)
		bool*                    lastChipOff = nullptr;  // out: whether the newest chip took something off (its part goes to the pieces)
		std::int8_t              split = 0;       // 0.17.0: a helmet split in two: -1 its left half is gone, +1 its right half
		bool                     splitFresh = false;  // ... just now: the half goes to the pieces (it falls)
		std::int8_t              chest = 0;       // 0.28.2: a cuirass in ruins, the front of its breastplate split: -1 the left half is gone, +1 the right
		bool                     chestFresh = false;  // ... just now: that half falls
	};

	// Shows a_armor on a_actor as a_look says (zones taken off, dents; an empty look = whole again). a_newZone: the zone that just broke;
	// its parts are handed out in o_pieces (one per 3D part) for the piece that falls. A part with nothing under it in the
	// same armour (a gauntlet that is the hand itself, a sleeve with no arm under it) is never taken off. Main thread.
	struct FallenPart
	{
		RE::NiPointer<RE::BSGeometry>      source;    // the worn 3D part the plates came from
		RE::NiPointer<RE::NiSkinPartition> plates;    // a private partition holding only the plates
	};
	bool Apply(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look, std::uint32_t a_newZone, std::vector<FallenPart>* o_pieces);

	// the whole piece as it shows now (parts already off stay off), one part per 3D part, for the piece that falls
	// when a piece is destroyed. The body inside an armour is left out. Main thread, before the piece is unequipped.
	std::vector<FallenPart> WholeParts(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);

	std::uint32_t Hanging(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);  // the zones really shown hanging
	// 0.11.0, shared with Rigid.cpp
	bool IsCollisionShape(RE::BSGeometry* a_geom);
	bool IsSkinShape(RE::BSGeometry* a_geom);  // 0.21.0
	RE::NiSkinPartition* OriginalOf(RE::BSGeometry* a_geom);  // ENB edition: its mesh before anything came off, null when never touched
	std::string DiffuseOf(RE::BSGeometry* a_geom);  // 0.30.3: its colour texture's path in small letters, "" when not known
	void NameSource(RE::BSGeometry* a_geom, RE::TESObjectARMO* a_armor, Local::Source& o_s);  // its name, words and textures (o_s.skin already set)
	std::vector<std::uint8_t> Compact(const Damage::Mesh& a_m, std::vector<std::array<std::uint32_t, 3>>& io_tris);  // only the vertices io_tris use

	// 0.10.0: what the local damage shown on a worn piece means for the rest
	struct LocalInfo
	{
		float             gone = 0.0f;   // share of the piece's surface that is off
		int               struck = -1;   // the material the last blow met (Material::Kind), -1: none
		bool              fell = false;  // a piece came off with the last blow
		int               fellOf = 0;    // ... its material (Material::Kind)
		std::uint32_t     freshKey = 0;  // the last blow already worked out
		std::vector<Dent> holes;         // where it is open (bone, place, radius)
	};
	// 0.18.0: the blows as they met one 3D part (its rest pose, on its surface), newest first: for the fine marks of the shader
	struct Mark
	{
		RE::NiPoint3 pos, along, normal;
		float        energy = 1.0f;
		int          weapon = 0;     // 0 unknown, 1 blunt, 2 blade, 3 point; 0.23.0: 8 fire, 9 frost, 10 lightning, 11 acid, 12 decay
		bool         soft = false;   // leather, cloth, fur
	};
	// 0.23.0: the wearer's body shape changed since the piece was shown (OBody, RaceMenu): what is lent must be made again
	bool BodyChanged(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	const std::vector<Mark>* MarksOf(const RE::BSGeometry* a_geom);  // null: nothing known of this part (local damage off)
	LocalInfo LocalOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_take);  // a_take: "fell" is said once
	// a_call runs on the main thread when the damage of a worn piece has been worked out: it must show it (Apply)
	void OnLocalReady(std::function<void(RE::FormID a_actor, RE::FormID a_armor)> a_call);
	void ClearLocal();  // a save is loaded

	// 0.16.3: a snapped bow's string, hidden (a_hide) or shown again, in both views. Main thread. False: the bow is not drawn
	bool BowString(RE::Actor* a_actor, RE::TESObjectWEAP* a_bow, bool a_hide);
	void ClearBows();  // a save is loaded: every string shown again
	// 0.30.4: weapons hung on bones (claws, flails, whips: BonedCore.h). Main thread. a_view: bit 0 first person, bit 1 the left hand
	std::vector<RE::BSGeometry*> BonedShapes(RE::NiAVObject* a_root);
	int  BonedKind(RE::NiAVObject* a_root);  // Boned::Kind, -1: it hangs on no bones
	bool ShowBoned(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, RE::NiAVObject* a_root, int a_view, const Weapon::Ask& a_ask, std::uint32_t a_freshKey);  // as Rigid::ShowWeapon
	void TakeBoned(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, int a_view);  // whole again
	// 0.22.0: the hair under a split helmet (Hair.cpp, HairFit.h). Main thread.
	// what a skinned shape draws now: its vertices in the space of the head's bone, its triangles (over all its partitions, in order). A head's
	// shape keeps its vertices apart from its lists ("dynamic"). Null when read, else why not
	struct HeadMesh
	{
		std::vector<RE::NiPoint3>                 pos;   // in the space of the head's bone
		std::vector<std::array<std::uint16_t, 3>> tris;
		RE::NiTransform                           toHead;
		std::uint32_t                             head = 0;  // the head's bone, among the skin's
		bool                                      dynamic = false, physics = false;  // physics: some bones are not the skeleton's
	};
	const char* ReadOnHead(RE::BSGeometry* a_geom, HeadMesh& o_mesh);
	// a private copy of its partition drawn instead (as a pauldron taken off): without the triangles of a_hide; a_keep: the share of its own
	// bones each vertex keeps, the rest goes to a_head (empty: untouched); a_pos: new vertices, in the shape's own space (empty: untouched; not
	// for a dynamic shape, whose vertices are not in the lists). Null when shown, else why not. Unstyle puts its own back
	const char* Restyle(RE::BSGeometry* a_geom, const std::vector<std::uint8_t>& a_hide, const std::vector<float>& a_keep, std::uint32_t a_head,
		const std::vector<RE::NiPoint3>& a_pos);
	void Unstyle(RE::BSGeometry* a_geom);

	// once a second: cuts lost with a 3D reload are put back by the caller (Apply again); here, old partitions are freed
	// and parts gone from the scene forgotten
	void Housekeeping();
	// 0.30.10: a_actor takes a_armor off: the body lent under it goes at once. Main thread
	void TakenOff(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	// 0.30.10: each frame: the body lent stays drawn (the game switches its parts off at each change of equipment). Main thread
	void KeepDrawn(int a_frames = 1);  // 0.33.0: a_frames: how many frames have gone by since the last time
	// 0.32.7: a_actor put a piece on or took one off: the bodies lent to it are made again a moment later. Main thread
	void EquipmentChanged(RE::FormID a_actor);
	// 0.26.0 (idea 22): how many enemies show a cut or a dent now (main thread), for the log
	std::size_t ActorsCut();
	// reads a_armor's worn meshes on a_actor into the cache if not there yet (step 16); returns how many it read
	int Preload(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_plates);
	// the pieces whose cutting was switched off this session after repeated failures (step 19), for the diagnostic
	std::string DescribeSafety();
	// false once checking this piece's tears has proved slow (0.9.3): no new tear on it
	bool CanTear(RE::TESObjectARMO* a_armor);
	// step 8 (trial, off by default): a_armor on a_actor less shiny by a_amount (0..1), on a material copy of each of its
	// 3D parts alone (the material is shared by everyone wearing the same armour); 0 puts the shine back
	void Dull(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, float a_amount);
	// step 14: for the menu, what can come off a_armor as a_actor wears it: one line per zone with parts
	std::vector<std::string> Analyze(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_plates);
	// whether a_armor on a_actor shows a_look (false after a 3D reload)
	// 0.30.6: a_do with a_actor's pieces as they were made (for a mod that reads the meshes); ours are back when it returns. Main thread
	void WithOriginals(RE::Actor* a_actor, const std::function<void()>& a_do);
	bool IsShown(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look);
	// 0.36.3: a_armor has HDT-SMP / FSMP physics and bCutPhysicsParts is off: it wears down and is destroyed whole, never cut nor dented
	bool LeftWhole(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
	// 0.28.2: no part of this worn piece can take local holes (too many
	// vertices, made at another size, its lists keep failing). False when one can, or when nothing is known yet
	bool LocalRefused(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);
}
