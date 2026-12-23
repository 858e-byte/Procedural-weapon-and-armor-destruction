// SPDX-License-Identifier: GPL-3.0-or-later
// Armour Zones - the modder interface, version 1 (Armour Zones 2.0.4 and later).
//
// Armour Zones looks at the meshes an actor really wears and says, for every weapon hit, what the blade met at that spot: a worn piece
// (covered), the edge of one or a seam between two (half), or bare skin (gap). This header is everything another SKSE plugin needs to get that
// verdict. It has no dependency of its own: include it after your CommonLibSSE headers (it only names a few RE:: classes by pointer).
//
// Two things are offered, both over the SKSE messaging interface:
//
//   1. THE HIT EVENT. For every weapon hit (melee, bash, arrow, bolt) on a living actor Armour Zones dispatches kMessage_Hit with a HitEvent.
//      Listen for it:
//
//          // in your SKSE messaging listener, at kPostLoad (every plugin is loaded then):
//          SKSE::GetMessagingInterface()->RegisterListener(ArmourZones::kPluginName, [](SKSE::MessagingInterface::Message* a_msg) {
//              if (auto* hit = ArmourZones::AsHitEvent(a_msg->type, a_msg->data, a_msg->dataLen)) {
//                  if (hit->location.verdict == ArmourZones::Verdict::kGap) {
//                      hit->damageMult *= 1.5f;   // bare skin: this hit deals 1.5 times its damage
//                  }
//              }
//              ArmourZones::TakeInterface(a_msg->type, a_msg->data, a_msg->dataLen);  // keeps the query interface when it is announced
//          });
//
//      WHEN IT FIRES. Synchronously, on the game's main thread, after the game has filled the hit (RE::HitData: the damage with the attacker's
//      perks and the target's armour rating already in it) and BEFORE the game applies it to the target. Exactly:
//        - with Core Impact Framework installed: inside its PreHit stage, from a PreHit callback Armour Zones registers with a high priority
//          (1000 unless the INI says otherwise), so before PreHit callbacks of a lower priority, before Core Impact Framework evaluates its own
//          rule files (HitMapping, ImpactMapping) and applies their DamageMult, and before the game's hit function runs;
//        - without Core Impact Framework: from Armour Zones' own hook on the same engine call (the call to the game's hit function inside the
//          function with Address Library ID 37673 on SE and 38627 on AE), before that function runs.
//      So a listener can still change the damage of this very hit. Do it through HitEvent::damageMult (multiply it; Armour Zones applies the
//      product of all listeners once, to totalDamage and physicalDamage) rather than by writing the hit data yourself: then two mods that both
//      react to the verdict do not overwrite each other. HitEvent::hitData is there to read, and for what damageMult cannot express.
//      The event is NOT sent for spells, shouts, explosions and hazards, nor for hits on a dead body.
//
//   2. THE QUERY INTERFACE. Armour Zones announces a table of functions with kMessage_Interface (at kPostPostLoad and again at kDataLoaded;
//      the data of the message is the address of the table). TakeInterface above keeps it and ArmourZones::GetInterface() returns it (null
//      until then, or when Armour Zones is not installed). The DLL also exports the same table as a plain function, for a plugin that cannot
//      listen in time (GetProcAddress on kDllName):
//          const ArmourZones::Interface* __cdecl ArmourZones_GetInterface(std::uint32_t a_version);
//          if (auto* az = ArmourZones::GetInterface()) {
//              ArmourZones::Location where{};
//              if (az->QueryPoint(actor, &point.x, nullptr, &where)) { ... where.verdict ... }
//          }
//      QueryPoint and QueryBone read the actor's loaded 3D: call them on the main thread only (inside a hit event, a game event sink that runs
//      there, or an SKSE task). GetLastHit reads Armour Zones' own table and may be called from any thread.
//
// Compatibility: structures only grow at the end; `size` says how much the Armour Zones in the game filled in, AsHitEvent and TakeInterface
// check it. A field Armour Zones did not fill is zero.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace RE
{
	class Actor;
	class HitData;
	class TESObjectARMO;
	class TESObjectWEAP;
}

namespace ArmourZones
{
	inline constexpr const char*   kPluginName = "MaterialSystemArmory";     // the SKSE plugin name of Armour Zones: the sender of its messages
	inline constexpr const char*   kDllName = "MaterialSystemArmory.dll";
	inline constexpr std::uint32_t kApiVersion = 1;

	// The types of the SKSE messages Armour Zones dispatches to its listeners.
	enum : std::uint32_t
	{
		kMessage_Interface = 0x415A4946,  // 'AZIF': data is an Interface
		kMessage_Hit = 0x415A4854         // 'AZHT': data is a HitEvent
	};

	// What the blade met at the spot.
	enum class Verdict : std::int32_t
	{
		kUnknown = 0,  // no verdict: a creature, the 3D not loaded, a hit nowhere near a bone, a mesh that could not be read, no contact point
		kCovered = 1,  // a worn piece covers the spot
		kHalf = 2,     // the edge of a piece, the end of a sleeve, the rim of an opening, or a seam between two pieces
		kGap = 3       // bare skin: no worn piece there
	};

	// The part of the body, split the way the body meshes are split.
	enum class Zone : std::int32_t
	{
		kOther = 0,     // not a bone of the human skeleton that wears armour
		kUpperLimb = 1, // upper arm, shoulder, thigh
		kForearm = 2,
		kHand = 3,
		kCalf = 4,
		kFoot = 5,
		kTorso = 6,     // spine and pelvis
		kHead = 7       // head and neck
	};

	// Where the point of the hit came from. It says how far the verdict can be trusted.
	enum class Contact : std::int32_t
	{
		kNone = 0,
		kPrecision = 1,        // Precision's weapon collision: the real point of contact and the body part it touched
		kProjectile = 2,       // the point an arrow or a bolt struck
		kGameHitPosition = 3,  // a melee hit without Precision: the game's own hit position, which is approximate
		kQuery = 4             // a point or a bone somebody asked about (QueryPoint, QueryBone)
	};

	enum class PieceType : std::int32_t
	{
		kNone = 0,
		kClothing = 1,
		kLight = 2,
		kHeavy = 3
	};

	enum : std::uint32_t
	{
		kFlag_Seam = 1u << 0,          // kHalf at a seam: `piece` and `under` close the spot together, there is no skin between them
		kFlag_ArmourSystem = 1u << 1,  // the armour system of Armour Zones is on and has already changed this hit's damage; materialClass is filled
		kFlag_Creature = 1u << 2,      // the target is not on the human skeleton: no verdict is made
		kFlag_PowerAttack = 1u << 3,
		kFlag_Bash = 1u << 4,
		kFlag_Projectile = 1u << 5,
		kFlag_Blocked = 1u << 6,
		kFlag_Sneak = 1u << 7
	};

	// A verdict and what it was made on. Plain data.
	struct Location
	{
		std::uint32_t      size;           // sizeof(Location) as the Armour Zones in the game knows it
		Verdict            verdict;
		Zone               zone;
		Contact            contact;
		std::uint32_t      flags;          // kFlag_*
		float              score;          // the share of the blade's footprint the piece covers, 0..1 (covered from 0.67, half from 0.2)
		RE::TESObjectARMO* piece;          // the worn piece that covers the spot (kCovered) or half covers it (kHalf); null for a gap
		RE::TESObjectARMO* under;          // kHalf only: the piece below or beside it; null = bare skin
		std::int32_t       pieceSlot;      // the biped slot of `piece`, 30..61; -1 when there is none
		PieceType          pieceType;      // clothing, light or heavy
		std::int32_t       materialClass;  // with the armour system on: the material class of `piece`, 0..19 (kMaterialNames); else -1
		std::int32_t       materialTier;   // with the armour system on: its tier, 0..7; else -1
		float              point[3];       // the point of the hit in the world
		char               bone[64];       // the node of the skeleton the verdict was made on ("NPC L Forearm [LLar]"), zero terminated
		char               material[24];   // the material class in words ("SteelPlate"), empty without the armour system
	};

	struct HitEvent
	{
		std::uint32_t      size;        // sizeof(HitEvent) as the Armour Zones in the game knows it
		std::uint32_t      version;     // kApiVersion of the Armour Zones in the game
		RE::Actor*         attacker;
		RE::Actor*         target;
		RE::HitData*       hitData;     // the game's hit, valid during the callback only
		RE::TESObjectWEAP* weapon;      // null for fists and creatures without a weapon
		float              damage;      // hitData's total damage at the moment of the event
		float              damageMult;  // 1 when the event starts. Multiply it to scale this hit; Armour Zones applies the product once
		Location           location;
	};

	// The names of the material classes of the armour system, by Location::materialClass.
	inline constexpr const char* kMaterialNames[20] = { "Cloth", "Hide", "Leather", "Scale", "Carapace", "RefinedCarapace", "Iron", "Steel", "RefinedSteel", "SteelPlate",
		"Dwarven", "Elven", "Orcish", "Glass", "LightStahlrim", "HeavyStahlrim", "Ebony", "Daedric", "Dragonscale", "Dragonplate" };

	// The message kMessage_Interface carries the address of this table (data points to a pointer, dataLen = the size of a pointer).
	struct Interface
	{
		std::uint32_t size;     // sizeof(Interface) as the Armour Zones in the game knows it
		std::uint32_t version;  // kApiVersion of the Armour Zones in the game

		// The version of the plugin: major << 24 | minor << 16 | patch << 8 (2.0.4 = 0x02000400).
		std::uint32_t (*GetPluginVersion)();

		// Whether the armour system (the protection table and everything that changes hits) is on. Off: Armour Zones changes nothing by itself.
		bool (*IsArmourSystemOn)();

		// The verdict for an actor at a point in the world. a_point: three floats. a_bone: the node of the body part the point lies on, or null
		// to let Armour Zones take the nearest bone of the human skeleton. True when a_out was filled (the verdict in it may still be kUnknown).
		// MAIN THREAD ONLY.
		bool (*QueryPoint)(RE::Actor* a_actor, const float* a_point, const char* a_bone, Location* a_out);

		// The verdict for a whole bone: points round the middle of the bone are asked and the most common verdict is returned in a_out, with
		// the share of them a piece covers in a_coveredShare (may be null). a_bone: a node name ("NPC L Forearm [LLar]"). MAIN THREAD ONLY.
		bool (*QueryBone)(RE::Actor* a_actor, const char* a_bone, Location* a_out, float* a_coveredShare);

		// The last hit Armour Zones judged on this actor in this session. a_secondsAgo (may be null): how long ago. False: none. ANY THREAD.
		bool (*GetLastHit)(RE::Actor* a_target, Location* a_out, float* a_secondsAgo);
	};

	namespace detail
	{
		inline const Interface*& Slot()
		{
			static const Interface* api = nullptr;
			return api;
		}
	}

	// The sizes of version 1: what every Armour Zones with this interface fills in at least.
	inline constexpr std::uint32_t kLocationSizeV1 = sizeof(Location);
	inline constexpr std::uint32_t kHitEventSizeV1 = sizeof(HitEvent);
	inline constexpr std::uint32_t kInterfaceSizeV1 = sizeof(Interface);

	// The hit event of an SKSE message from Armour Zones, or null when the message is something else or too short to be one.
	[[nodiscard]] inline HitEvent* AsHitEvent(std::uint32_t a_type, void* a_data, std::uint32_t a_dataLen)
	{
		if (a_type != kMessage_Hit || !a_data || a_dataLen < kHitEventSizeV1) {
			return nullptr;
		}
		auto* event = static_cast<HitEvent*>(a_data);
		return event->size >= kHitEventSizeV1 && event->size <= a_dataLen ? event : nullptr;
	}

	// Keeps the query interface when the message announces it. True when it did.
	inline bool TakeInterface(std::uint32_t a_type, void* a_data, std::uint32_t a_dataLen)
	{
		if (a_type != kMessage_Interface || !a_data || a_dataLen < sizeof(void*)) {
			return false;
		}
		const Interface* api = nullptr;  // the message carries the address of the table, which lives as long as the game
		std::memcpy(&api, a_data, sizeof(api));
		if (!api || api->size < kInterfaceSizeV1 || api->version < 1) {
			return false;
		}
		detail::Slot() = api;
		return true;
	}

	// The query interface TakeInterface kept. Null until Armour Zones announced it, or when it is not loaded (or is older than 2.0.4).
	[[nodiscard]] inline const Interface* GetInterface()
	{
		return detail::Slot();
	}

	[[nodiscard]] inline const char* VerdictName(Verdict a_verdict)
	{
		switch (a_verdict) {
		case Verdict::kCovered:
			return "covered";
		case Verdict::kHalf:
			return "half";
		case Verdict::kGap:
			return "gap";
		default:
			return "unknown";
		}
	}

	[[nodiscard]] inline const char* ZoneName(Zone a_zone)
	{
		constexpr const char* kNames[8] = { "other", "upper limb", "forearm", "hand", "calf", "foot", "torso", "head" };
		const auto            index = static_cast<std::int32_t>(a_zone);
		return index >= 0 && index < 8 ? kNames[index] : "other";
	}
}
