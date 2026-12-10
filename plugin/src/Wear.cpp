// Procedural Armor Destruction - wear of each worn piece, from the blows it takes
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A blow is kept in the frame of the piece's bone nearest to it (bone name + point and direction in that bone's space),
// so it does not depend on the pose. For each 3D part of the piece, the point is then brought back into the mesh's rest
// pose with the inverse of that bone's skinToBone: the same space as ModelPosition in the shader.
#include "Wear.h"

#include "Armor3D.h"
#include "Exclusions.h"
#include "Cut.h"
#include "Element.h"
#include "Feel.h"
#include "Material.h"
#include "Piece.h"
#include "Rating.h"
#include "Ward.h"
#include "Rigid.h"
#include "Weapons.h"
#include "Render.h"
#include "SaveFormat.h"
#include "Settings.h"
#include "Text.h"
#include "UnderBody.h"

#include <set>
#include <mutex>
#include <random>

namespace PAD::Wear
{
	namespace
	{
		struct Hit
		{
			RE::BSFixedString bone;
			RE::NiPoint3      local;     // in the bone's space
			RE::NiPoint3      dirLocal;  // in the bone's space
			float             strength = 0.7f;
			float             radius = 7.0f;
		};

		struct PieceState
		{
			float           wear = 0.0f;
			std::deque<Hit> hits;  // newest last, at most Render::kMaxHits
			float           material = 0.0f;
			float           seed = 0.0f;
			float           zoneDamage[Cut::kZoneCount]{};  // each part (pauldron, arm plates, tasset, leg plates), 100 = broken
			std::uint32_t   broken = 0;                     // Cut::Zone bits taken off
			std::uint32_t   solid = 0;                      // Cut::Zone bits that reached 100 with nothing to take off
			float           damage = 0.0f;                  // the whole piece: 50 = damaged, 100 = destroyed
			bool            destroyed = false;              // fell off; cannot be worn until repaired
			bool            dropped = false;                // its item went to the ground: forgotten here at the next Rebuild
			std::vector<Cut::Dent> dents;                   // pressed into the mesh, oldest first
			std::vector<Cut::Dent> tears;                   // holes (cloth, leather)
			std::vector<Cut::Dent> chips;                   // small pieces knocked off
			std::vector<Cut::Dent> blows;                   // 0.10.0: every blow, for the local damage (strength = energy, radius = weapon kind + 1)
			std::int64_t    hotMs = 0, coldMs = 0;          // 0.15.0: until when it is softened by fire, made brittle by frost
			std::int64_t    struckMs = 0;                   // when the last blow fell
			std::uint32_t   freshKey = 0;                   // the dentKey of the last blow, until it has been worked out
			std::uint32_t   dentKey = 0;                    // changes with the dents
		};

		std::uint32_t g_dentSerial = 0;

		// destroyed pieces of the player and followers lying on the ground as items: armour form -> how many. Whoever of
		// them picks one up gets it back destroyed (to repair).
		std::map<RE::FormID, std::int32_t> g_ground;

		PieceKind KindOf(RE::TESObjectARMO* a_armor);

		// a_actor, a_armor: for the body shown under a broken gauntlet or boot (option)
		Cut::Look LookOf(const PieceState& a_st, RE::Actor* a_actor = nullptr, RE::TESObjectARMO* a_armor = nullptr)
		{
			const auto& s = Settings::Get();
			Cut::Look   l;
			if (s.underBody && a_actor && a_armor && a_actor->Is3DLoaded()) {
				const PieceKind     kind = KindOf(a_armor);
				const std::uint32_t bits = kind == kKindHands ? (Cut::kLeftArm | Cut::kRightArm) : kind == kKindFeet ? (Cut::kLeftLeg | Cut::kRightLeg) : 0u;
				if (bits && (a_st.broken & bits) && UnderBody::Show(a_actor, a_armor, kind == kKindFeet))
					l.uncovered = bits;
			}
			l.zones = a_st.broken;
			// 0.14.0: pauldrons and tassets hang askew before they fall
			if (s.hangingParts)
				for (const int z : { 0, 1, 4, 5 })
					if (a_st.zoneDamage[z] >= s.hangFrom && !((a_st.broken | a_st.solid) & Cut::Bit(z))) {
						l.hang |= Cut::Bit(z);
						if (a_st.zoneDamage[z] >= (s.hangFrom + 100.0f) * 0.5f)
							l.hangMore |= Cut::Bit(z);
					}
			l.plates = a_st.material < 1.5f;
			l.dents = &a_st.dents;
			l.tears = &a_st.tears;
			l.chips = &a_st.chips;
			l.dentKey = a_st.dentKey;
			l.depth = !s.dents ? 0.0f : a_st.material < 0.5f ? s.meshDentDepth : a_st.material < 1.5f ? s.meshDentDepth * 0.5f : 0.0f;
			if (s.localDamage) {  // 0.10.0: damage where each blow landed, by material, in place of the dents and the tears
				l.dents = l.tears = nullptr;
				l.depth = 0.0f;
				l.blows = &a_st.blows;
				l.scorch = s.scorchMarks;
				l.freshKey = a_st.freshKey;
			}
			if (s.dentsGrow)
				l.depth *= 1.0f + std::clamp(a_st.damage / 100.0f, 0.0f, 1.0f);  // step 8: the more worn, the deeper (x2 at 100)
			return l;
		}

		std::map<std::pair<RE::FormID, RE::FormID>, PieceState> g_state;

		// what each actor's worn pieces still protect; filled by Rebuild, read by ProtectionMult (pre-hit)
		struct Prot
		{
			std::uint32_t bare = 0;                 // Cut::Zone bits broken off
			float         damage[kKindCount]{};     // worn, not destroyed pieces: their wear (0..100), by kind
			std::vector<Cut::Dent> holes;           // 0.10.0: where the pieces are open
		};
		std::mutex                             g_bareLock;
		std::unordered_map<RE::FormID, Prot> g_bare;

		std::mutex             g_viewLock;
		std::vector<PieceView> g_view;

		template <class F>
		void ForEachGeometry(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, F&& a_func)
		{
			ForEachArmorGeometry(a_actor, a_armor, std::forward<F>(a_func));
		}

		void Tell(RE::Actor* a_actor, const std::string& a_text)
		{
			if (a_actor && a_actor->IsPlayerRef())
				RE::SendHUDMessage::ShowHUDMessage(a_text.c_str());
		}

		RE::NiSkinInstance* Skin(RE::BSGeometry* a_geom, std::uint32_t& o_bones)
		{
			auto skin = a_geom->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones)
				return nullptr;
			o_bones = skin->skinData->GetBoneCount();
			return o_bones ? skin : nullptr;
		}

		float MaterialOf(RE::TESObjectARMO* a_armor)
		{
			if (a_armor->IsClothing())
				return 2.0f;
			bool leather = false;
			a_armor->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
				const std::string_view id = a_kw ? a_kw->GetFormEditorID() : "";
				for (auto w : { "Leather"sv, "Hide"sv, "Fur"sv, "Studded"sv }) {
					if (id.starts_with("ArmorMaterial") && id.find(w) != std::string_view::npos) {
						leather = true;
						return RE::BSContainer::ForEachResult::kStop;
					}
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return leather ? 1.0f : 0.0f;
		}

		bool Keep(RE::Actor* a_actor)
		{
			if (!a_actor)
				return false;
			if (a_actor->IsPlayerRef())
				return true;
			return Settings::Get().keepFollowers && a_actor->IsPlayerTeammate();
		}

		// a message for the player's own piece, or (if wanted) a follower's. a_key: Damaged, BrokenOff, Destroyed, Chipped
		void TellPiece(RE::Actor* a_actor, const char* a_key, std::string_view a_piece)
		{
			if (!a_actor)
				return;
			if (!a_actor->IsPlayerRef() && !(Settings::Get().notifyFollowers && a_actor->IsPlayerTeammate()))
				return;
			const std::string owner = Text::Owner(a_actor);
			const std::string piece(a_piece);
			RE::SendHUDMessage::ShowHUDMessage(Text::F(a_key, owner, piece).c_str());
		}

		PieceKind KindOf(RE::TESObjectARMO* a_armor)
		{
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			if (a_armor->HasPartOf(S::kShield))
				return kKindShield;
			if (a_armor->HasPartOf(S::kBody))
				return kKindBody;
			if (a_armor->HasPartOf(S::kHead) || a_armor->HasPartOf(S::kHair) || a_armor->HasPartOf(S::kCirclet))
				return kKindHead;
			if (a_armor->HasPartOf(S::kHands) || a_armor->HasPartOf(S::kForearms))
				return kKindHands;
			if (a_armor->HasPartOf(S::kFeet) || a_armor->HasPartOf(S::kCalves))
				return kKindFeet;
			return kKindOther;
		}

		RE::ExtraDataList* ListOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor);  // below (step 22): the worn copy's extra data

		// 0.15.2: the enchantment of the piece as worn: the one given to this copy, else the one it is made with
		RE::EnchantmentItem* EnchantmentOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			if (auto list = ListOf(a_actor, a_armor))
				if (auto extra = list->GetByType<RE::ExtraEnchantment>(); extra && extra->enchantment)
					return extra->enchantment;
			return a_armor->formEnchanting;
		}

		// what is left for the piece of a spell of a_element (Element::Kind), by its enchantment and its wearer's resistance
		float WardOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, int a_element, float a_wear)
		{
			const auto&    s = Settings::Get();
			RE::ActorValue value = RE::ActorValue::kNone;
			switch (a_element) {
			case Element::kFire:
				value = RE::ActorValue::kResistFire;
				break;
			case Element::kFrost:
				value = RE::ActorValue::kResistFrost;
				break;
			case Element::kShock:
				value = RE::ActorValue::kResistShock;
				break;
			case Element::kAcid:
				value = RE::ActorValue::kPoisonResist;
				break;
			default:
				break;
			}
			if (!s.enchantWard || value == RE::ActorValue::kNone)
				return 1.0f;
			float piece = 0.0f;
			if (auto ench = EnchantmentOf(a_actor, a_armor))
				for (auto* e : ench->effects)
					if (e && e->baseEffect && (e->baseEffect->data.primaryAV == value || e->baseEffect->data.primaryAV == RE::ActorValue::kResistMagic))
						piece += e->baseEffect->IsDetrimental() ? -std::fabs(e->effectItem.magnitude) : e->effectItem.magnitude;
			auto*       av = a_actor->AsActorValueOwner();
			const float wearer = av->GetActorValue(value) + av->GetActorValue(RE::ActorValue::kResistMagic);
			const float left = Ward::Left(piece, wearer, a_wear, { s.enchantFloor, s.enchantCap, s.enchantPersonal });
			if (s.debugLog && (piece != 0.0f || wearer != 0.0f))
				logger::info("ward: {}: its own resistance {:.0f} %, the wearer's {:.0f} %, wear {:.0f}: {:.0f} % of the spell gets to it", a_armor->GetName(), piece, wearer, a_wear, left * 100.0f);
			return left;
		}

		// how little a piece suffers: the wearer's armour skill, the piece's rating, the wearer's level (1 = all of it)
		float Suffers(RE::Actor* a_victim, RE::TESObjectARMO* a_armor)
		{
			const auto& s = Settings::Get();
			float       skill = 0.0f;
			if (KindOf(a_armor) == kKindShield)
				skill = a_victim->AsActorValueOwner()->GetActorValue(RE::ActorValue::kBlock);
			else if (a_armor->IsHeavyArmor())
				skill = a_victim->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHeavyArmor);
			else if (a_armor->IsLightArmor())
				skill = a_victim->AsActorValueOwner()->GetActorValue(RE::ActorValue::kLightArmor);
			float d = 1.0f - s.skillReduction * std::clamp(skill / 100.0f, 0.0f, 1.0f);
			if (s.enchantSturdier > 0.0f && EnchantmentOf(a_victim, a_armor))
				d *= 1.0f - s.enchantSturdier;  // 0.15.2: magic makes it last
			// the piece's own armour rating (CK value: armorRating / 100) and the wearer's level
			d *= 1.0f - s.ratingReduction * std::clamp(static_cast<float>(a_armor->armorRating) / 100.0f / 60.0f, 0.0f, 1.0f);
			return d * (1.0f - s.levelReduction * std::clamp(static_cast<float>(a_victim->GetLevel()) / 80.0f, 0.0f, 1.0f));
		}

		// 0.10.0: one more blow on the list. Past the limit, the two nearest of the same kind become one (their force adds up):
		// dropping the oldest would close its hole
		void AddBlow(std::vector<Cut::Dent>& io_blows, const Cut::Dent& a_blow, int a_max)
		{
			io_blows.push_back(a_blow);
			while (io_blows.size() > static_cast<std::size_t>((std::max)(4, a_max))) {
				std::size_t a = 0, b = 0;
				float       best = (std::numeric_limits<float>::max)();
				for (std::size_t i = 0; i + 1 < io_blows.size(); ++i)
					for (std::size_t j = i + 1; j + 1 < io_blows.size(); ++j)  // never the newest
						if (io_blows[i].bone == io_blows[j].bone && io_blows[i].radius == io_blows[j].radius)
							if (const float d = io_blows[i].local.GetSquaredDistance(io_blows[j].local); d < best) {
								best = d;
								a = i;
								b = j;
							}
				if (b == 0) {
					io_blows.erase(io_blows.begin());
					continue;
				}
				io_blows[a].strength = (std::min)(100.0f, io_blows[a].strength + io_blows[b].strength);
				io_blows.erase(io_blows.begin() + static_cast<std::ptrdiff_t>(b));
			}
		}

		// damage one blow does to the whole piece: settings x material x the wearer's armour skill
		float PieceDamage(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, float a_material, bool a_power, bool a_blocked, int a_weaponKind = 0)
		{
			const auto& s = Settings::Get();
			float       d = s.perHit[KindOf(a_armor)];
			d *= a_material < 0.5f ? s.metalMult : a_material < 1.5f ? s.leatherMult : s.clothMult;
			// step 12: a mace dents metal more, a blade cuts leather and cloth more, an arrow less (it goes through)
			if (a_weaponKind == 1 && a_material < 0.5f)
				d *= s.bluntVsMetal;
			else if (a_weaponKind == 2 && a_material >= 0.5f)
				d *= s.bladeVsSoft;
			else if (a_weaponKind == 3)
				d *= s.pierceMult;
			if (s.legendary && Exclusions::IsLegendary(a_armor))
				d *= s.legendaryWearMult;  // step 13
			d *= a_power ? s.powerMult : 1.0f;
			d *= a_blocked ? s.blockedMult : 1.0f;
			if (s.localDamage)
				d *= s.localWholeMult;  // 0.10.0: it breaks where it is struck first, as a whole only at the end
			return d * Suffers(a_victim, a_armor);
		}

		// the piece's own put-down sound (a clank of metal, leather...) where it breaks
		void BreakSound(RE::TESObjectARMO* a_armor, const RE::NiPoint3& a_at)
		{
			if (!Settings::Get().breakSound || !a_armor)
				return;
			RE::BGSSoundDescriptorForm* snd = a_armor->putdownSound ? a_armor->putdownSound : a_armor->pickupSound;
			auto                        audio = RE::BSAudioManager::GetSingleton();
			if (!snd || !audio)
				return;
			RE::BSSoundHandle h;
			if (audio->GetSoundHandle(h, static_cast<RE::BSISoundDescriptor*>(snd))) {
				h.SetPosition(a_at);
				h.Play();
			}
		}

		// 0.14.0: the sound of what broke, else the piece's own; bits fly
		void BreakFeel(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, int a_kind, const RE::NiPoint3& a_at)
		{
			if (!Settings::Get().breakSound || !Feel::Play(Feel::Event::kBreak, a_kind, a_at))
				BreakSound(a_armor, a_at);
			Feel::Bits(a_actor, a_kind, a_at);
		}
		int KindOfClass(float a_m) { return a_m < 0.5f ? Material::kMetal : a_m < 1.5f ? Material::kLeather : Material::kCloth; }

		const char* MaterialName(float a_m) { return a_m < 0.5f ? "metal" : a_m < 1.5f ? "leather" : "cloth"; }

		void FillData(const PieceState& a_st, RE::BSGeometry* a_geom, Render::WearData& o_data, std::uint32_t& o_used)
		{
			const auto& s = Settings::Get();
			o_data.fill(0.0f);
			o_used = 0;
			std::uint32_t nb = 0;
			auto          skin = Skin(a_geom, nb);
			if (skin) {
				const auto boneData = skin->skinData->GetBoneData();
				for (auto it = a_st.hits.rbegin(); it != a_st.hits.rend() && o_used < Render::kMaxHits; ++it) {
					for (std::uint32_t j = 0; j < nb; ++j) {
						if (!skin->bones[j] || skin->bones[j]->name != it->bone)
							continue;
						const RE::NiTransform toMesh = boneData[j].skinToBone.Invert();
						const RE::NiPoint3    p = toMesh * it->local;
						const RE::NiPoint3    d = toMesh.rotate * it->dirLocal;
						float*                f = &o_data[4 * (2 + 2 * o_used)];
						f[0] = p.x, f[1] = p.y, f[2] = p.z, f[3] = it->radius;
						f[4] = d.x, f[5] = d.y, f[6] = d.z, f[7] = it->strength;
						++o_used;
						break;
					}
				}
			}
			// overall wear shows even where no single blow landed on this part
			o_data[0] = (std::max)(a_st.wear, 0.001f);
			o_data[1] = a_st.material;
			o_data[2] = a_st.seed;
			o_data[3] = static_cast<float>(o_used);
			o_data[4] = s.noiseScale;
			o_data[5] = s.dentDepth;
			o_data[6] = s.scratch;
			o_data[7] = s.grime;
		}
	}

	namespace
	{
		// the piece falls off: a clone of it drops, the piece is unworn. The player's and followers' stay in the inventory,
		// unusable until repaired; an enemy's is gone (setting)
		void Destroy(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir)
		{
			const auto& s = Settings::Get();
			a_st.destroyed = true;
			const bool keep = Keep(a_victim);
			const bool realDrop = keep && s.dropRealItem;
			auto       parts = realDrop ? std::vector<Cut::FallenPart>{} : Cut::WholeParts(a_victim, a_armor);
			if (realDrop) {
				// the item itself falls (the game's physics); no clone
			} else if (!parts.empty()) {
				Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material));
			} else {
				// a rigid piece (shield, some helmets): its whole 3D, cloned as it is
				RE::NiAVObject* rigid = nullptr;
				for (auto arma : a_armor->armorAddons) {
					if (arma && !rigid)
						a_victim->VisitArmorAddon(a_armor, arma, [&](bool a_firstPerson, RE::NiAVObject& a_obj) {
							if (!a_firstPerson && !rigid)
								rigid = &a_obj;
						});
				}
				Piece::DropRigid(a_victim, rigid, a_dir, nullptr, KindOfClass(a_st.material));
			}
			if (realDrop) {
				const RE::NiPoint3 at = a_centre;
				// 0.8.9 (code review): the worn copy itself, with its extra data (an enchantment the player made, tempering): with
				// no list the game picks a copy, and a plain one may be dropped while the worn one stays
				a_victim->RemoveItem(a_armor, 1, RE::ITEM_REMOVE_REASON::kDropping, ListOf(a_victim, a_armor), nullptr, &at);
				++g_ground[a_armor->GetFormID()];
				a_st.dropped = true;
			} else if (!keep && s.enemyLosesPiece) {
				a_victim->RemoveItem(a_armor, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			} else if (auto eq = RE::ActorEquipManager::GetSingleton()) {
				eq->UnequipObject(a_victim, a_armor);
			}
			TellPiece(a_victim, "Destroyed", a_armor->GetName());
			BreakFeel(a_victim, a_armor, KindOfClass(a_st.material), a_centre);
			if (s.debugLog)
				logger::info("destroyed: {} / {}: {} part(s) falling, {}", a_victim->GetDisplayFullName(), a_armor->GetName(), parts.size(),
					realDrop ? "dropped to the ground" : keep ? "unworn, kept until repaired" : s.enemyLosesPiece ? "gone" : "unworn");
		}
	}

	namespace
	{
		std::atomic<std::int64_t> g_blockStartMs{ 0 };
		std::int64_t              NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}
	}

	void NoteBlockStart() { g_blockStartMs = NowMs(); }

	bool IsPerfectParry(RE::Actor* a_victim)
	{
		const float w = Settings::Get().parryWindow;
		return w > 0.0f && a_victim && a_victim->IsPlayerRef() && NowMs() - g_blockStartMs.load() <= static_cast<std::int64_t>(w * 1000.0f);
	}

	RE::TESObjectARMO* PieceAt(RE::Actor* a_actor, const RE::NiPoint3& a_at)
	{
		if (!a_actor || !a_actor->Is3DLoaded())
			return nullptr;
		RE::TESObjectARMO* best = nullptr;
		float              bestD = 30.0f;  // a blow farther than this from every bone of every piece hit no armour
		std::uint32_t      seen = 0;
		for (std::uint32_t bit = 0; bit < 32; ++bit) {
			if (seen & (1u << bit))
				continue;
			auto armor = a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
			if (!armor)
				continue;
			seen |= static_cast<std::uint32_t>(armor->GetSlotMask().underlying());
			if (IsHairOrJewellery(armor) || IsBodyObject(armor))
				continue;
			ForEachGeometry(a_actor, armor, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				if (auto skin = Skin(g, nb))
					for (std::uint32_t j = 0; j < nb; ++j)
						if (auto b = skin->bones[j]) {
							const float d = b->world.translate.GetDistance(a_at);
							if (d < bestD) {
								bestD = d;
								best = armor;
							}
						}
			});
		}
		return best;
	}

	void OnBlow(const Blow& a_blow)
	{
		if (!a_blow.victim || !a_blow.armor || !a_blow.victim->Is3DLoaded())
			return;
		if (a_blow.victim->IsDead())
			return;  // the dead belong to Flesh and Steel (it cuts corpses' meshes): never touch them, never fight over a mesh
		const auto& s = Settings::Get();
		if (s.excludeHairJewellery && IsHairOrJewellery(a_blow.armor))
			return;  // hair, amulets, rings, circlets: never worn down (step 16)
		if (a_blow.blocked && IsPerfectParry(a_blow.victim)) {
			if (s.debugLog)
				logger::info("blow: perfect parry - no wear");
			return;  // step 12
		}
		if (!IsWornPiece(a_blow.victim, a_blow.armor)) {
			static int told = 0;
			if (s.debugLog && told++ < 20)
				logger::info("blow: {} on {} ignored - not a piece worn from the inventory (a race skin?)", a_blow.armor->GetName(),
					a_blow.victim->GetDisplayFullName());
			return;  // a race skin (creature, werewolf, vampire lord, naked): never worn down, cut or destroyed (step 20)
		}
		if (bool noWear = false; Exclusions::IsExcluded(a_blow.victim, a_blow.armor, &noWear) && noWear)
			return;  // excluded in the INI, wear included (step 18)

		// the piece's bone nearest to the blow
		RE::NiAVObject* best = nullptr;
		float           bestD = (std::numeric_limits<float>::max)();
		RE::NiAVObject* bestShoulder = nullptr;  // the nearest shoulder bone: decides the pauldron zone
		float           bestShoulderD = (std::numeric_limits<float>::max)();
		ForEachGeometry(a_blow.victim, a_blow.armor, [&](RE::BSGeometry* g) {
			std::uint32_t nb = 0;
			if (auto skin = Skin(g, nb)) {
				for (std::uint32_t j = 0; j < nb; ++j) {
					if (auto b = skin->bones[j]) {
						const float d = b->world.translate.GetDistance(a_blow.position);
						if (d < bestD) {
							bestD = d;
							best = b;
						}
						if (d < bestShoulderD && Cut::ZoneOfBone(b->name.c_str()) != Cut::kNone) {  // the nearest zone bone
							bestShoulderD = d;
							bestShoulder = b;
						}
					}
				}
			}
		});
		if (!best) {
			if (s.debugLog)
				logger::info("blow ({}): {} on {:08X} - no skinned 3D for this piece, ignored", a_blow.source,
					a_blow.victim->GetDisplayFullName(), a_blow.armor->GetFormID());
			return;
		}

		auto& st = g_state[{ a_blow.victim->GetFormID(), a_blow.armor->GetFormID() }];
		if (st.destroyed)
			return;  // already off (its unequip may still be on its way)
		if (st.hits.empty() && st.wear == 0.0f && st.damage == 0.0f) {
			st.material = MaterialOf(a_blow.armor);
			st.seed = static_cast<float>(a_blow.armor->GetFormID() % 997) * 0.731f;
		}
		Hit h;
		h.bone = best->name;
		const RE::NiTransform inv = best->world.Invert();
		h.local = inv * a_blow.position;
		RE::NiPoint3 dir = a_blow.direction;
		if (dir.Length() < 1e-4f)
			dir = RE::NiPoint3(0, 0, -1);
		dir.Unitize();
		h.dirLocal = best->world.rotate.Transpose() * dir;
		h.strength = a_blow.blocked ? 0.35f : a_blow.power ? 1.0f : 0.7f;
		h.radius = s.hitRadius * (a_blow.power ? 1.3f : 1.0f);
		st.hits.push_back(h);
		if (s.gameDecals && st.material < 0.5f && a_blow.weapon) {
			// the weapon's own impact effect on the bone hit: the game puts its marks where its impact data has some
			auto weap = RE::TESForm::LookupByID<RE::TESObjectWEAP>(a_blow.weapon);
			auto mgr = RE::BGSImpactManager::GetSingleton();
			if (weap && weap->impactDataSet && mgr) {
				RE::NiPoint3 pick = dir;
				const bool   played = mgr->PlayImpactEffect(a_blow.victim, weap->impactDataSet, best->name.c_str(), pick, 30.0f, false, false);
				if (s.debugLog)
					logger::info("decal: {} impact on '{}': {}", weap->GetName(), best->name.c_str(), played ? "played" : "refused");
			}
		}
		if (s.dents && st.material < 1.5f) {
			st.dents.push_back({ h.bone, h.local, h.dirLocal, h.strength, s.meshDentRadius * (a_blow.power ? 1.2f : 1.0f) });
			while (st.dents.size() > static_cast<std::size_t>((std::max)(1, s.maxDents)))
				st.dents.erase(st.dents.begin());
			st.dentKey = ++g_dentSerial;
		}
		{
			// 0.10.0: kept whether local damage is on or not, so that it can be switched on later
			float energy = a_blow.blocked ? 0.35f : a_blow.power ? 1.7f : 1.0f;
			// 0.13.0: plates are thinner on the arms and legs, thicker on the head
			if (const int limb = Cut::Index(Cut::ZoneOfBone(h.bone.c_str())); limb >= 2)
				energy *= 1.25f;
			else if (h.bone == "NPC Head [Head]")
				energy *= 0.9f;
			// 0.15.0: hot metal gives, frozen metal and leather break
			if ((st.hotMs > NowMs() && st.material < 0.5f) || (st.coldMs > NowMs() && st.material < 1.5f))
				energy *= s.hotColdMult;
			if (!a_blow.test) {
				energy *= Suffers(a_blow.victim, a_blow.armor);
				if (s.legendary && Exclusions::IsLegendary(a_blow.armor))
					energy *= s.legendaryWearMult;
			}
			if (energy > 0.01f) {
				AddBlow(st.blows, { h.bone, h.local, h.dirLocal, energy, static_cast<float>(std::clamp(a_blow.weaponKind, 0, 3) + 1) }, s.localMaxBlows);
				st.dentKey = ++g_dentSerial;
				st.freshKey = st.dentKey;
				st.struckMs = NowMs();
			}
		}
		while (st.hits.size() > Render::kMaxHits) {
			st.hits.pop_front();
			st.wear += 0.02f;
		}
		st.wear = (std::min)(1.0f, st.wear + s.wearPerHit * (a_blow.power ? s.powerMult : 1.0f) * (a_blow.blocked ? s.blockedMult : 1.0f));

		// the part of that zone (pauldron, arm plates, tasset, leg plates; left or right)
		const std::uint32_t zone = a_blow.zone ? a_blow.zone : bestShoulder && bestShoulderD <= 15.0f ? Cut::ZoneOfBone(bestShoulder->name.c_str()) : Cut::kNone;
		const int           z = Cut::Index(zone);
		bool                loose = false;  // 0.14.0: a strap has just given
		if (z >= 0 && !((st.broken | st.solid) & zone)) {
			const float before = st.zoneDamage[z];
			st.zoneDamage[z] = (std::min)(100.0f,
				st.zoneDamage[z] + s.zoneDamagePerHit * (s.localDamage ? s.localZoneMult : 1.0f) * (a_blow.power ? s.powerMult : 1.0f) * (a_blow.blocked ? s.blockedMult : 1.0f));
			if (st.zoneDamage[z] >= 100.0f) {
				st.broken |= zone;
				const auto blowsWere = st.blows;
				std::erase_if(st.blows, [&](const Cut::Dent& b) { return Cut::ZoneOfBone(b.bone.c_str()) == zone; });  // their marks go with the part
				std::vector<Cut::FallenPart> parts;
				Cut::Apply(a_blow.victim, a_blow.armor, LookOf(st, a_blow.victim, a_blow.armor), zone, &parts);
				const bool cut = !parts.empty();
				if (!cut) {
					// nothing of this zone can come off this armour (welded, or nothing under it): it stays, at 100
					st.broken &= ~zone;
					st.solid |= zone;
					st.blows = blowsWere;
					Cut::Apply(a_blow.victim, a_blow.armor, LookOf(st, a_blow.victim, a_blow.armor), Cut::kNone, nullptr);
				}
				if (s.debugLog)
					logger::info("break: {} / {}: {} - {}, {} falling part(s)", a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(),
						Cut::ZoneName(zone), cut ? "parts taken off" : "nothing that can come off here", parts.size());
				if (cut) {
					RE::NiPoint3 centre = bestShoulder ? bestShoulder->world.translate : best->world.translate;
					Piece::Drop(a_blow.victim, parts, centre, dir, KindOfClass(st.material));
					TellPiece(a_blow.victim, "BrokenOff", Text::Zone(z));
					BreakFeel(a_blow.victim, a_blow.armor, KindOfClass(st.material), centre);
				}
			} else if (s.hangingParts && (z < 2 || z == 4 || z == 5) && before < s.hangFrom && st.zoneDamage[z] >= s.hangFrom) {
				loose = true;
			} else if (before < 50.0f && st.zoneDamage[z] >= 50.0f) {
				TellPiece(a_blow.victim, "Damaged", Text::Zone(z));
			}
		}

		// the whole piece
		const float before = st.damage;
		st.damage = (std::min)(100.0f, st.damage + PieceDamage(a_blow.victim, a_blow.armor, st.material, a_blow.power, a_blow.blocked, a_blow.weaponKind));
		if (s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(a_blow.armor))
			st.damage = (std::min)(st.damage, 99.0f);  // step 13: a legendary piece is never destroyed
		// tears (cloth, leather) once worn enough; a chip each time the damage passes a step
		const auto cap = static_cast<std::size_t>((std::max)(1, s.maxDents));
		if (s.tears && !s.localDamage && st.material >= 0.5f && st.damage >= s.tearFrom && !a_blow.blocked && Cut::CanTear(a_blow.armor)) {
			st.tears.push_back({ h.bone, h.local, h.dirLocal, 1.0f,
				s.tearRadius * (1.0f + st.damage / 100.0f) * (a_blow.weaponKind == 3 ? s.pierceTearSize : 1.0f) });
			while (st.tears.size() > cap)
				st.tears.erase(st.tears.begin());
			st.dentKey = ++g_dentSerial;
		}
		if (s.chips && s.chipEvery > 0.0f && static_cast<int>(st.damage / s.chipEvery) > static_cast<int>(before / s.chipEvery) && st.damage < 100.0f) {
			st.chips.push_back({ h.bone, h.local, h.dirLocal, 1.0f, 0.0f });
			while (st.chips.size() > cap)
				st.chips.erase(st.chips.begin());
			st.dentKey = ++g_dentSerial;
			// shown now, to know whether something came off: then it falls, makes its sound, and the player is told
			bool                         off = false;
			std::vector<Cut::FallenPart> bits;
			auto                         look = LookOf(st, a_blow.victim, a_blow.armor);
			look.lastChipOff = &off;
			Cut::Apply(a_blow.victim, a_blow.armor, look, Cut::kNone, &bits);
			if (off) {
				Piece::Drop(a_blow.victim, bits, a_blow.position, dir, KindOfClass(st.material));
				TellPiece(a_blow.victim, "Chipped", a_blow.armor->GetName());
				BreakFeel(a_blow.victim, a_blow.armor, KindOfClass(st.material), a_blow.position);
			} else {
				st.chips.pop_back();  // nothing small near the blow: no chip kept (keeps the list for real ones)
			}
			if (s.debugLog)
				logger::info("chip: {} / {}: {}", a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(), off ? "a piece came off" : "nothing small there");
		}
		if (s.debugLog)
			logger::info("blow ({}): {} / {} [{}] bone '{}' at {:.1f} u, piece {:.0f}, wear {:.2f}, hits {}{}{}", a_blow.source,
				a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(), MaterialName(st.material), best->name.c_str(), bestD, st.damage,
				st.wear, st.hits.size(), a_blow.power ? ", power" : "", a_blow.blocked ? ", blocked" : "");
		if (before < 50.0f && st.damage >= 50.0f && st.damage < 100.0f)
			TellPiece(a_blow.victim, "Damaged", a_blow.armor->GetName());
		if (st.damage >= 100.0f && s.destroyPieces && (KindOf(a_blow.armor) != kKindBody || s.destroyBody))
			Destroy(a_blow.victim, a_blow.armor, st, best->world.translate, dir);
		const auto victim = a_blow.victim;
		const auto armor = a_blow.armor;
		const bool destroyed = st.destroyed;
		Rebuild();  // st may be gone after it
		if (loose && !destroyed && (Cut::Hanging(victim, armor) & zone)) {
			TellPiece(victim, "Loose", Text::Zone(z));
			Feel::Play(Feel::Event::kBreak, Material::kLeather, bestShoulder ? bestShoulder->world.translate : a_blow.position);
		}
	}

	void OnElement(RE::Actor* a_victim, RE::Actor* a_caster, int a_element, float a_magnitude)
	{
		const auto& s = Settings::Get();
		if (!s.spells || !a_victim || a_element < Element::kFire || a_element > Element::kStone || a_caster == a_victim || !a_victim->Is3DLoaded() || a_victim->IsDead())
			return;
		// flames and breaths come many times a second: one mark every third of a second at most
		static std::map<std::pair<RE::FormID, int>, std::int64_t> last;
		if (auto& t = last[{ a_victim->GetFormID(), a_element }]; NowMs() - t < (a_element == Element::kStone ? 800 : 330))
			return;
		else
			t = NowMs();
		if (last.size() > 256)
			last.clear();
		auto root = a_victim->Get3D(false);
		auto chest = root ? root->GetObjectByName("NPC Spine2 [Spn2]") : nullptr;
		if (!chest)
			return;
		static std::mt19937                   rng{ std::random_device{}() };
		std::uniform_real_distribution<float> u(-1.0f, 1.0f);
		const bool                            dragon = a_caster && a_caster->HasKeywordString("ActorTypeDragon");
		RE::NiPoint3                          dir(u(rng), u(rng), -0.2f);
		if (a_caster)
			dir = a_victim->GetPosition() - a_caster->GetPosition();
		dir.z *= 0.5f;
		if (dir.Length() < 1.0f)
			dir = RE::NiPoint3(0.0f, 1.0f, 0.0f);
		dir.Unitize();
		const RE::NiPoint3 side(dir.y, -dir.x, 0.0f);
		const float        energy = std::clamp(a_magnitude / 35.0f, 0.25f, 2.0f);
		bool               any = false;
		for (int k = 0; k < (dragon ? 3 : 1); ++k) {
			// the game does not say where a spell lands on the body: the side turned to the caster, mostly the trunk
			const RE::NiPoint3 at = chest->world.translate + side * (u(rng) * 9.0f) + RE::NiPoint3(0.0f, 0.0f, u(rng) * 17.0f - 6.0f);
			auto               armor = PieceAt(a_victim, at);
			if (!armor || !IsWornPiece(a_victim, armor) || IsHairOrJewellery(armor))
				continue;
			if (a_element == Element::kStone) {  // 0.15.1: a rock: a mace's blow
				Blow b;
				b.victim = a_victim;
				b.armor = armor;
				b.position = at - dir * 8.0f;
				b.direction = dir;
				b.power = a_magnitude >= 60.0f;
				b.weaponKind = 1;
				b.source = "stone spell";
				OnBlow(b);
				return;
			}
			if (bool noWear = false; Exclusions::IsExcluded(a_victim, armor, &noWear) && noWear)
				continue;
			RE::NiAVObject* best = nullptr;
			float           bestD = (std::numeric_limits<float>::max)();
			ForEachGeometry(a_victim, armor, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				if (auto skin = Skin(g, nb))
					for (std::uint32_t j = 0; j < nb; ++j)
						if (auto b = skin->bones[j]; b && b->world.translate.GetDistance(at) < bestD) {
							bestD = b->world.translate.GetDistance(at);
							best = b;
						}
			});
			if (!best)
				continue;
			auto& st = g_state[{ a_victim->GetFormID(), armor->GetFormID() }];
			if (st.destroyed)
				continue;
			if (st.hits.empty() && st.wear == 0.0f && st.damage == 0.0f) {
				st.material = MaterialOf(armor);
				st.seed = static_cast<float>(armor->GetFormID() % 997) * 0.731f;
			}
			const int   cls = st.material < 0.5f ? 0 : st.material < 1.5f ? 1 : 2;
			const float legend = s.legendary && Exclusions::IsLegendary(armor) ? s.legendaryWearMult : 1.0f;
			// 0.15.2: what its enchantment lets through
			const float ward = WardOf(a_victim, armor, a_element, st.damage) * (EnchantmentOf(a_victim, armor) ? 1.0f - s.enchantSturdier : 1.0f);
			if (ward <= 0.02f)
				continue;
			if (ward < 0.5f)
				;  // not enough of it to heat or freeze the piece
			else if (a_element == 4)
				st.hotMs = NowMs() + 8000, st.coldMs = 0;
			else if (a_element == 5)
				st.coldMs = NowMs() + 8000, st.hotMs = 0;
			// the piece's wear: fire eats cloth, frost and lightning hardly anything
			static constexpr float kEats[4][3]{ { 0.3f, 1.0f, 2.2f }, { 0.4f, 0.5f, 0.2f }, { 0.5f, 0.2f, 0.2f }, { 1.6f, 1.4f, 1.4f } };
			const float            before = st.damage;
			st.damage = (std::min)(99.0f, st.damage + s.elementWear * energy * kEats[a_element - 4][cls] * legend * ward);  // a spell alone never destroys a piece
			if (before < 50.0f && st.damage >= 50.0f)
				TellPiece(a_victim, "Damaged", armor->GetName());
			if (a_element != 5) {
				Cut::Dent b{ best->name, best->world.Invert() * at, best->world.rotate.Transpose() * dir, energy * legend * ward, static_cast<float>(a_element + 1) };
				auto      near_ = std::ranges::find_if(st.blows, [&](auto& o) { return o.bone == b.bone && o.radius == b.radius && o.local.GetDistance(b.local) < 4.0f; });
				if (near_ != st.blows.end())
					near_->strength = (std::min)(30.0f, near_->strength + b.strength);  // a flame held on a place: the same mark grows
				else
					AddBlow(st.blows, b, s.localMaxBlows);
				st.dentKey = ++g_dentSerial;
			}
			any = true;
			if (s.debugLog)
				logger::info("spell: {} on {} / {}: force {:.2f}, piece {:.1f}", a_element == Element::kFire ? "fire" : a_element == Element::kFrost ? "frost" : a_element == Element::kAcid ? "acid" : "lightning", a_victim->GetDisplayFullName(), armor->GetName(), energy * ward, st.damage);
		}
		if (any)
			Rebuild();
	}

	// 0.10.0: the damage of a worn piece has been worked out (Local.cpp): show it; what came off with the last blow falls
	void OnLocalReady(RE::FormID a_actor, RE::FormID a_armor)
	{
		auto it = g_state.find({ a_actor, a_armor });
		auto actor = RE::TESForm::LookupByID<RE::Actor>(a_actor);
		auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_armor);
		if (it == g_state.end() || !actor || !armor || !actor->Is3DLoaded() || actor->IsDead() || it->second.destroyed)
			return;
		const auto&                  s = Settings::Get();
		auto&                        st = it->second;
		std::vector<Cut::FallenPart> parts;
		Cut::Apply(actor, armor, LookOf(st, actor, armor), Cut::kNone, &parts);
		const auto info = Cut::LocalOf(actor, armor, true);
		if (info.freshKey && info.freshKey == st.freshKey)
			st.freshKey = 0;
		RE::NiPoint3 at = actor->GetPosition() + RE::NiPoint3(0, 0, 80.0f), dir(0, 0, -1.0f);
		if (!st.blows.empty())
			if (auto root = actor->Get3D(false))
				if (auto bone = root->GetObjectByName(st.blows.back().bone)) {
					at = bone->world * st.blows.back().local;
					dir = bone->world.rotate * st.blows.back().dirLocal;
				}
		if (!parts.empty())
			Piece::Drop(actor, parts, at, dir * -0.5f, info.fellOf);  // out of the armour, not through it
		if (info.fell) {
			TellPiece(actor, "Chipped", armor->GetName());
			BreakFeel(actor, armor, info.fellOf, at);
		} else if (st.material >= 0.5f && (info.struck == Material::kMetal || info.struck == Material::kMail) && st.struckMs && NowMs() - st.struckMs < 250) {
			// a buckle, a plate on a light piece or a garment: the blow's own sound, made for the whole piece, has no metal in it
			Feel::Play(Feel::Event::kStruck, Material::kMail, at);
		}
		st.struckMs = 0;
		// too little of it is left to be worn
		const bool never = s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(armor);
		if (info.gone >= s.localMaxGone && s.destroyPieces && !never && (KindOf(armor) != kKindBody || s.destroyBody)) {
			st.damage = 100.0f;
			Destroy(actor, armor, st, at, dir);
		}
		Rebuild();
	}

	// step 22: "Iron Cuirass (damaged)" / "(destroyed)" on the item itself (its instance), the player's and followers'
	// pieces; the name goes back at the repair. A name the item already had (one the player gave, a custom enchantment) is
	// never touched. Off by default: the name is kept in the save, and would stay if the mod were removed.
	namespace
	{
		std::set<std::pair<RE::FormID, RE::FormID>> g_renamed;

		RE::ExtraDataList* ListOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			auto inv = a_actor ? a_actor->GetInventoryChanges() : nullptr;
			if (!inv || !inv->entryList)
				return nullptr;
			for (auto* entry : *inv->entryList) {
				if (!entry || entry->object != a_armor || !entry->extraLists)
					continue;
				RE::ExtraDataList* first = nullptr;
				for (auto* list : *entry->extraLists) {
					if (!list)
						continue;
					if (!first)
						first = list;
					if (list->HasType(RE::ExtraDataType::kWorn) || list->HasType(RE::ExtraDataType::kWornLeft))
						return list;
				}
				return first;
			}
			return nullptr;
		}
	}

	void SyncNames()
	{
		const auto& s = Settings::Get();
		std::set<std::pair<RE::FormID, RE::FormID>> want;
		if (s.showStateInName) {
			for (auto& [key, st] : g_state) {
				if (!st.destroyed && st.damage < 50.0f)
					continue;
				auto actor = RE::TESForm::LookupByID<RE::Actor>(key.first);
				auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
				if (!actor || !armor || !Keep(actor))
					continue;
				auto list = ListOf(actor, armor);
				if (!list)
					continue;
				if (!g_renamed.contains(key) && list->HasType(RE::ExtraDataType::kTextDisplayData))
					continue;  // a name of its own: left alone
				const std::string name = Text::F(st.destroyed ? "NameDestroyed" : "NameDamaged", std::string(armor->GetName()));
				list->SetOverrideName(name.c_str());
				g_renamed.insert(key);
				want.insert(key);
			}
		}
		for (auto it = g_renamed.begin(); it != g_renamed.end();) {
			if (want.contains(*it)) {
				++it;
				continue;
			}
			auto actor = RE::TESForm::LookupByID<RE::Actor>(it->first);
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(it->second);
			if (auto list = ListOf(actor, armor))
				list->RemoveByType(RE::ExtraDataType::kTextDisplayData);  // back to the piece's own name
			it = g_renamed.erase(it);
		}
	}

	void Rebuild()
	{
		const auto rebuildStart = std::chrono::steady_clock::now();
		// 0.9.4: what could not come off is asked again when the options that decide it change
		static int options = -1;
		if (const int now = (Settings::Get().ownBody ? 1 : 0) | (Settings::Get().weldedPlates ? 2 : 0); now != options) {
			options = now;
			for (auto& [key, st] : g_state)
				st.solid = 0;
		}
		// 0.15.4: a body object worn down or "destroyed" by an earlier version (GT Softbody's HDTSMPObjectBase took the
		// body's physics off with it) is forgotten, and put back on its wearer if it was taken off
		for (auto it = g_state.begin(); it != g_state.end();) {
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(it->first.second);
			if (!armor || !IsBodyObject(armor)) {
				++it;
				continue;
			}
			auto actor = RE::TESForm::LookupByID<RE::Actor>(it->first.first);
			if (actor && it->second.destroyed && CountOfItem(actor, armor) > 0)
				if (auto eq = RE::ActorEquipManager::GetSingleton())
					eq->EquipObject(actor, armor);
			logger::info("body object: {:08X} ({}) is not armour - its state is dropped{}", armor->GetFormID(), armor->GetName(),
				it->second.destroyed ? ", put back on" : "");
			it = g_state.erase(it);
		}
		auto snap = std::make_shared<Render::Snapshot>();
		std::unordered_map<RE::FormID, Prot> bare;
		for (auto it = g_state.begin(); it != g_state.end();) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(it->first.first);
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(it->first.second);
			if (!actor || !armor) {
				it = g_state.erase(it);
				continue;
			}
			if (it->second.dropped) {
				it = g_state.erase(it);  // its item is on the ground (g_ground)
				continue;
			}
			if (!actor->Is3DLoaded() && !Keep(actor)) {
				it = g_state.erase(it);  // an enemy gone from around the player is forgotten (only the player and followers are kept)
				continue;
			}
			if (actor->Is3DLoaded()) {
				if (!(it->second.broken & (Cut::kLeftArm | Cut::kRightArm | Cut::kLeftLeg | Cut::kRightLeg)) || it->second.destroyed)
					UnderBody::Hide(actor, armor);
				if (Settings::Get().dullWorn && !actor->IsDead())  // step 8 (trial): less shine past 50
					Cut::Dull(actor, armor, it->second.destroyed ? 0.0f : std::clamp((it->second.damage - 50.0f) / 50.0f, 0.0f, 1.0f));
				if ((it->second.broken || it->second.dentKey) && !it->second.destroyed && !actor->IsDead()) {
					const auto look = LookOf(it->second, actor, armor);
					// step 17: at most fFrameBudgetMs of this per second; what is left waits for the next second
					if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rebuildStart).count() < Settings::Get().frameBudgetMs &&
						!Cut::IsShown(actor, armor, look))
						Cut::Apply(actor, armor, look, Cut::kNone, nullptr);  // a new dent, or the 3D was rebuilt: show it again
				}
				if (KindOf(armor) == kKindShield && !actor->IsDead() && !it->second.destroyed)
					Rigid::Show(actor, armor, LookOf(it->second));
				bool worn = false;
				ForEachGeometry(actor, armor, [&](RE::BSGeometry* g) {
					worn = true;
					Render::WearData d;
					std::uint32_t    used = 0;
					FillData(it->second, g, d, used);
					snap->map[g] = d;
					snap->keep.emplace_back(g);
				});
				if (worn && (it->second.broken || it->second.damage > 0.0f) && !it->second.destroyed) {
					auto& pr = bare[it->first.first];
					pr.bare |= it->second.broken;
					float& d = pr.damage[KindOf(armor)];
					d = (std::max)(d, it->second.damage);
					if (Settings::Get().localDamage)
						for (auto& h : Cut::LocalOf(actor, armor, false).holes)
							pr.holes.push_back(h);
				}
			}
			++it;
		}
		{
			std::scoped_lock l(g_bareLock);
			g_bare = std::move(bare);
		}
		// 0.15.0: the armour rating of what is worn goes down with it
		{
			std::unordered_map<RE::FormID, float> left;
			const auto&                           s = Settings::Get();
			std::set<RE::FormID>                  who;
			for (auto& [key, st] : g_state)
				if (st.damage > 0.0f && !st.destroyed)
					who.insert(key.first);
			for (auto id : who) {
				auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
				if (!actor || !actor->Is3DLoaded() || s.ratingLoss <= 0.0f)
					continue;
				float         all = 0.0f, lost = 0.0f;
				std::uint32_t seen = 0;
				for (std::uint32_t bit = 0; bit < 32; ++bit) {
					if (seen & (1u << bit))
						continue;
					auto armor = actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
					if (!armor)
						continue;
					seen |= static_cast<std::uint32_t>(armor->GetSlotMask().underlying());
					const float rating = static_cast<float>(armor->armorRating);
					all += rating;
					if (auto it = g_state.find({ id, armor->GetFormID() }); it != g_state.end() && !it->second.destroyed) {
						const float gone = s.localDamage ? Cut::LocalOf(actor, armor, false).gone / (std::max)(0.05f, s.localMaxGone) : 0.0f;
						lost += rating * s.ratingLoss * std::clamp((std::max)(it->second.damage / 100.0f, gone), 0.0f, 1.0f);
					}
				}
				if (all > 0.0f && lost > 0.0f)
					left[id] = 1.0f - lost / all;
			}
			Rating::Publish(std::move(left));
		}
		// the menu's view of the player
		if (auto player = RE::PlayerCharacter::GetSingleton()) {
			std::vector<PieceView> view;
			std::vector<RE::TESObjectARMO*> seen;
			auto add = [&](RE::TESObjectARMO* a_armor, bool a_worn) {
				if (!a_armor || IsBodyObject(a_armor) || std::ranges::find(seen, a_armor) != seen.end())
					return;  // 0.15.4: a body object (GT Softbody, TNG) is not listed
				seen.push_back(a_armor);
				PieceView v;
				v.name = a_armor->GetName();
				v.worn = a_worn;
				v.hasPauldrons = KindOf(a_armor) == kKindBody;
				if (auto it = g_state.find({ player->GetFormID(), a_armor->GetFormID() }); it != g_state.end()) {
					v.damage = it->second.damage;
					for (int z = 0; z < Cut::kZoneCount; ++z)
						v.zone[z] = it->second.zoneDamage[z];
					v.solid = it->second.solid;
					v.broken = it->second.broken;
					v.destroyed = it->second.destroyed;
				}
				if (a_worn || v.destroyed)
					view.push_back(std::move(v));
			};
			for (std::uint32_t bit = 0; bit < 32; ++bit)
				add(player->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit)), true);
			for (auto& [key, st] : g_state)
				if (key.first == player->GetFormID() && st.destroyed)
					add(RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second), false);
			std::scoped_lock l(g_viewLock);
			g_view = std::move(view);
		}
		Render::Publish(std::move(snap));
		Weapons::Refresh();
		Cut::Housekeeping();
		UnderBody::Housekeeping();
		Rigid::Housekeeping();

		SyncNames();

		// step 16: what the player and the followers nearby wear is read in advance, outside combat, at most two meshes a
		// second (the first blow would otherwise pay for it: up to 33 ms on the heaviest meshes, measured hors du jeu)
		if (Settings::Get().preloadWorn) {
			int  budget = 2;
			auto readWorn = [&](RE::Actor* a_actor) {
				if (!a_actor || !a_actor->Is3DLoaded() || a_actor->IsDead() || budget <= 0)
					return;
				std::uint32_t seen = 0;
				for (std::uint32_t bit = 0; bit < 32 && budget > 0; ++bit) {
					if (seen & (1u << bit))
						continue;
					auto armor = a_actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
					if (!armor)
						continue;
					seen |= static_cast<std::uint32_t>(armor->GetSlotMask().underlying());
					if (!IsHairOrJewellery(armor) && !IsBodyObject(armor))
						budget -= Cut::Preload(a_actor, armor, HasPlates(armor));
				}
			};
			readWorn(RE::PlayerCharacter::GetSingleton());
			if (auto pl = RE::ProcessLists::GetSingleton())
				for (auto& h : pl->highActorHandles)
					if (auto a = h.get(); a && a->IsPlayerTeammate())
						readWorn(a.get());
		}
	}

	std::string Describe()
	{
		std::string out;
		for (auto& [key, st] : g_state) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(key.first);
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!actor || !armor || !Keep(actor))
				continue;
			out += std::format("  {} / {}: damage {:.0f}{}, parts off 0x{:02x}, dents {}, tears {}, chips {}, blows {}\n", actor->GetDisplayFullName(),
				armor->GetName(), st.damage, st.destroyed ? " DESTROYED" : "", st.broken, st.dents.size(), st.tears.size(), st.chips.size(), st.blows.size());
		}
		return out.empty() ? std::string("  none\n") : out;
	}

	void Clear()
	{
		Piece::Clear();
		UnderBody::Clear();
		Cut::ClearLocal();
		Rigid::Clear();
		Weapons::Clear();
		Rating::Clear();
		g_state.clear();
		g_ground.clear();
		{
			std::scoped_lock l(g_bareLock);
			g_bare.clear();
		}
		Render::Publish(std::make_shared<Render::Snapshot>());
	}

	bool HasPlates(RE::TESObjectARMO* a_armor) { return a_armor && MaterialOf(a_armor) < 1.5f; }

	namespace
	{
		// 0.10.0: a test blow where the camera looks: on the person aimed at, else on the player (turn the camera around)
		void TestBlowAimed(RE::PlayerCharacter* a_player)
		{
			static std::mt19937                   rng{ std::random_device{}() };
			std::uniform_real_distribution<float> u(-1.0f, 1.0f);
			auto                                  cam = RE::PlayerCamera::GetSingleton();
			if (!cam || !cam->cameraRoot)
				return;
			const auto&        w = cam->cameraRoot->world;
			RE::NiPoint3       look(w.rotate.entry[0][1], w.rotate.entry[1][1], w.rotate.entry[2][1]);
			const RE::NiPoint3 eye = w.translate;
			look.Unitize();
			RE::NiPointer<RE::Actor> other;
			if (auto pick = RE::CrosshairPickData::GetSingleton())
				if (auto ref = pick->GetActiveTarget().get())
					if (auto a = ref->As<RE::Actor>(); a && !a->IsDead() && a != a_player)
						other.reset(a);
			RE::Actor* who = other ? other.get() : a_player;
			auto       root = who->Get3D(false);
			if (!root)
				return;
			const bool first = !other && cam->IsInFirstPerson();
			static constexpr const char* kBones[]{ "NPC L Forearm [LLar]", "NPC R Forearm [RLar]", "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]", "NPC Spine2 [Spn2]",
				"NPC Spine1 [Spn1]", "NPC Spine [Spn0]", "NPC Pelvis [Pelv]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC Head [Head]" };
			RE::NiPoint3 at;
			float        best = (std::numeric_limits<float>::max)();
			for (int i = 0; i < static_cast<int>(std::size(kBones)); ++i) {
				auto bone = (first && i > 1) ? nullptr : root->GetObjectByName(kBones[i]);
				if (!bone)
					continue;
				const RE::NiPoint3 p = bone->world.translate;
				const RE::NiPoint3 on = eye + look * (std::max)(0.0f, (p - eye).Dot(look));
				RE::NiPoint3       aside = on - p;
				// the camera stands beside the player: its height counts more than its side
				const float d = first ? u(rng) : std::fabs(aside.z) * 1.5f + std::hypot(aside.x, aside.y) * (other ? 1.0f : 0.35f);
				if (d < best) {
					best = d;
					if (const float l = aside.Length(); l > 6.0f)
						aside = aside * (6.0f / l);
					at = p + aside;
				}
			}
			if (best >= 1e30f)
				return;
			if (const int element = Settings::Get().testWeapon; element >= 4) {
				OnElement(who, nullptr, element, 45.0f);  // 0.15.0: somewhere on the trunk, as spells do
				return;
			}
			const RE::NiPoint3 way = first ? RE::NiPoint3(0.0f, 0.0f, -1.0f) : look;
			Blow               b;
			b.victim = who;
			b.position = at - way * 8.0f;
			// a blade comes slanting: its cut has a direction
			b.direction = way + RE::NiPoint3(u(rng), u(rng), u(rng)) * 0.25f;
			b.weaponKind = Settings::Get().testWeapon;
			if (b.weaponKind <= 0) {
				static int turn = 0;
				b.weaponKind = 1 + (turn++ / 6) % 3;  // six blows of each
			}
			b.test = true;
			b.source = "test key";
			b.armor = PieceAt(who, at);
			if (!b.armor) {
				RE::SendHUDMessage::ShowHUDMessage(Text::Get("TestNoBody").c_str());
				return;
			}
			OnBlow(b);
		}
	}

	void TestBlowOnPlayer()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player || !player->Get3D(false))
			return;
		if (Settings::Get().localDamage) {
			TestBlowAimed(player);
			return;
		}
		using S = RE::BGSBipedObjectForm::BipedObjectSlot;
		auto root = player->Get3D(false);
		// 0.9.4: zone after zone (shoulders, arms, thighs, legs), each one until it breaks or turns out solid; the body armour
		// first, then the gauntlets and the boots. A zone the piece has no bone of is skipped.
		struct Spot
		{
			const char *bone, *next;
		};
		static constexpr Spot kSpots[Cut::kZoneCount]{
			{ "NPC L UpperArm [LUar]", nullptr }, { "NPC R UpperArm [RUar]", nullptr },
			{ "NPC L Forearm [LLar]", "NPC L Hand [LHnd]" }, { "NPC R Forearm [RLar]", "NPC R Hand [RHnd]" },
			{ "NPC L Thigh [LThg]", "NPC L Calf [LClf]" }, { "NPC R Thigh [RThg]", "NPC R Calf [RClf]" },
			{ "NPC L Calf [LClf]", "NPC L Foot [Lft ]" }, { "NPC R Calf [RClf]", "NPC R Foot [Rft ]" },
		};
		RE::TESObjectARMO* armor = nullptr;
		int                z = -1;
		bool               any = false;
		for (auto slot : { S::kBody, S::kHands, S::kFeet }) {
			auto piece = player->GetWornArmor(slot);
			if (!piece || piece == armor)
				continue;
			any = true;
			std::uint32_t has = 0;
			ForEachGeometry(player, piece, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				if (auto skin = Skin(g, nb))
					for (std::uint32_t j = 0; j < nb; ++j)
						if (skin->bones[j])
							has |= Cut::ZoneOfBone(skin->bones[j]->name.c_str());
			});
			std::uint32_t done = 0;
			if (auto it = g_state.find({ player->GetFormID(), piece->GetFormID() }); it != g_state.end())
				done = it->second.destroyed ? 0xFFu : it->second.broken | it->second.solid;
			for (int i = 0; i < Cut::kZoneCount && z < 0; ++i)
				if ((has & Cut::Bit(i)) && !(done & Cut::Bit(i)) && root->GetObjectByName(kSpots[i].bone))
					z = i;
			if (z >= 0) {
				armor = piece;
				break;
			}
		}
		if (z < 0) {
			RE::SendHUDMessage::ShowHUDMessage(any ? Text::GetOr("TestAllDone", "Test: every part has been tried (Shift + F8 repairs)").c_str() : Text::Get("TestNoBody").c_str());
			return;
		}
		static std::mt19937                   rng{ std::random_device{}() };
		std::uniform_real_distribution<float> u(-1.0f, 1.0f);
		auto                                  node = root->GetObjectByName(kSpots[z].bone);
		const bool                            left = z % 2 == 0;
		const float                           heading = player->GetAngleZ();
		RE::NiPoint3                          fwd(std::sin(heading), std::cos(heading), 0.0f);
		RE::NiPoint3                          side(fwd.y, -fwd.x, 0.0f);  // to the actor's right
		RE::NiPoint3                          outward = left ? side * -1.0f : side;
		Blow                                  b;
		b.victim = player;
		b.armor = armor;
		if (auto next = kSpots[z].next ? root->GetObjectByName(kSpots[z].next) : nullptr) {
			// a third of the way down the limb, on its outer side
			b.position = node->world.translate + (next->world.translate - node->world.translate) * 0.3f + outward * 4.0f + fwd * (u(rng) * 2.0f);
			b.direction = outward * -1.0f + fwd * (u(rng) * 0.6f);
		} else {
			// the top of a shoulder: upper arm joint + up + a little outwards
			b.position = node->world.translate + RE::NiPoint3(0, 0, 6.0f) + outward * 2.0f + fwd * (u(rng) * 3.0f);
			b.direction = RE::NiPoint3(0, 0, -1.0f) + outward * -0.4f + fwd * (u(rng) * 0.6f);
		}
		b.power = u(rng) > 0.5f;
		b.source = "test key";
		b.zone = Cut::Bit(z);
		OnBlow(b);
		if (auto it = g_state.find({ player->GetFormID(), armor->GetFormID() }); it != g_state.end() && (it->second.solid & Cut::Bit(z)))
			RE::SendHUDMessage::ShowHUDMessage(std::format("{}: {}", Text::Zone(z), Text::GetOr("TestSolid", "nothing can come off here")).c_str());
	}

	void RepairPlayer()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		int n = 0;
		for (auto& [key, st] : g_state) {
			if (key.first != player->GetFormID())
				continue;
			if (st.broken || st.dentKey)
				if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second))
					Cut::Apply(player, armor, Cut::Look{}, Cut::kNone, nullptr);
			{
				const float mat = st.material, seed = st.seed;
				st = PieceState{};
				st.material = mat;
				st.seed = seed;
			}
			++n;
		}
		Weapons::RepairFree();
		Rebuild();
		RE::SendHUDMessage::ShowHUDMessage(Text::Get("TestRepaired").c_str());
		logger::info("repair: {} piece(s) of the player made whole", n);
	}

	// ---------------------------------------------------------------- 0.3: co-save
	namespace
	{
		constexpr std::uint32_t kRecord = 'PADS';
		constexpr std::uint32_t kRecordVersion = 5;

		struct SavedV1
		{
			RE::FormID    actor;
			RE::FormID    armor;
			float         wear;
			float         material;
			float         seed;
			float         zoneDamage[2];
			std::uint32_t broken;
		};

		struct SavedV2  // + the whole piece
		{
			RE::FormID    actor;
			RE::FormID    armor;
			float         wear;
			float         material;
			float         seed;
			float         zoneDamage[2];
			std::uint32_t broken;
			float         damage;
			std::uint32_t destroyed;
		};

		struct Saved  // v3: every part (8 zones)
		{
			RE::FormID    actor;
			RE::FormID    armor;
			float         wear;
			float         material;
			float         seed;
			float         zoneDamage[Cut::kZoneCount];
			std::uint32_t broken;
			std::uint32_t solid;
			float         damage;
			std::uint32_t destroyed;
		};

		// what Save writes is what SaveFormat.h reads
		static_assert(sizeof(Saved) == sizeof(SaveFormat::SavedV3) && offsetof(Saved, damage) == offsetof(SaveFormat::SavedV3, damage) &&
					  offsetof(Saved, destroyed) == offsetof(SaveFormat::SavedV3, destroyed));

		bool AnyZone(const PieceState& a_st)
		{
			return std::ranges::any_of(a_st.zoneDamage, [](float d) { return d > 0.0f; });
		}
	}

	void SaveGround(SKSE::SerializationInterface* a_intfc);
	void LoadGround(SKSE::SerializationInterface* a_intfc, std::uint32_t a_length);

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		std::vector<std::pair<Saved, const PieceState*>> out;
		for (auto& [key, st] : g_state) {
			if (st.wear <= 0.0f && !st.broken && !AnyZone(st) && st.damage <= 0.0f && !st.destroyed)
				continue;
			if (!Keep(RE::TESForm::LookupByID<RE::Actor>(key.first)))
				continue;  // enemies are forgotten
			Saved e{ key.first, key.second, st.wear, st.material, st.seed, {}, st.broken, st.solid, st.damage, st.destroyed ? 1u : 0u };
			std::ranges::copy(st.zoneDamage, e.zoneDamage);
			out.emplace_back(e, &st);
		}
		if (!a_intfc->OpenRecord(kRecord, kRecordVersion)) {
			logger::error("save: could not open the co-save record");
			return;
		}
		const auto n = static_cast<std::uint32_t>(out.size());
		a_intfc->WriteRecordData(n);
		for (auto& [e, st] : out) {
			a_intfc->WriteRecordData(e);
			// v3: the dents; v4: + tears, chips (bone name, point, direction, strength, radius); v5: + every blow
			for (auto* list : { &st->dents, &st->tears, &st->chips, &st->blows }) {
				const auto nd = static_cast<std::uint32_t>(list->size());
				a_intfc->WriteRecordData(nd);
				for (auto& d : *list) {
					const std::string_view name = d.bone.c_str();
					const auto             len = static_cast<std::uint16_t>((std::min)(name.size(), std::size_t{ 255 }));
					a_intfc->WriteRecordData(len);
					a_intfc->WriteRecordData(name.data(), len);
					const float f[8]{ d.local.x, d.local.y, d.local.z, d.dirLocal.x, d.dirLocal.y, d.dirLocal.z, d.strength, d.radius };
					a_intfc->WriteRecordData(f);
				}
			}
		}
		logger::info("save: {} piece(s) kept", n);
		SaveGround(a_intfc);
		Weapons::Save(a_intfc);
	}

	void Load(SKSE::SerializationInterface* a_intfc)
	{
		std::uint32_t type = 0, version = 0, length = 0;
		int           kept = 0, lost = 0;
		while (a_intfc->GetNextRecordInfo(type, version, length)) {
			if (type == 'PADG') {
				LoadGround(a_intfc, length);
				continue;
			}
			if (type == 'PADW') {
				Weapons::Load(a_intfc, version);
				continue;
			}
			if (type != kRecord)
				continue;
			// SaveFormat.h, shared with tools\save_test: an entry whose actor or piece is gone still has its lists read
			struct Reader
			{
				SKSE::SerializationInterface* intfc;
				std::uint32_t Read(void* a_data, std::uint32_t a_len) { return intfc->ReadRecordData(a_data, a_len); }
				bool          Resolve(std::uint32_t a_in, std::uint32_t& a_out)
				{
					RE::FormID out = 0;
					const bool ok = intfc->ResolveFormID(a_in, out);
					a_out = out;
					return ok;
				}
			} reader{ a_intfc };
			auto res = SaveFormat::ReadRecord(reader, version);
			if (*res.reason && !res.truncated) {
				logger::warn("load: co-save record version {} - {}, skipped", version, res.reason);
				continue;
			}
			if (res.truncated)
				logger::warn("load: co-save record cut short ({}): the pieces before it are kept", res.reason);
			if (res.clamped)
				logger::warn("load: {} value(s) out of bounds brought back", res.clamped);
			lost += res.lost;
			for (auto& e : res.entries) {
				const auto& f = e.fields;
				auto&       st = g_state[{ f.actor, f.armor }];
				st.wear = f.wear;
				st.material = f.material;
				st.seed = f.seed;
				std::ranges::copy(f.zoneDamage, st.zoneDamage);
				st.broken = f.broken;
				st.solid = 0;  // 0.9.2: asked again at the next blow (up to 0.9.0 every zone was found solid, and saved so)
				st.damage = f.damage;
				st.destroyed = f.destroyed != 0;
				std::vector<Cut::Dent>* lists[4]{ &st.dents, &st.tears, &st.chips, &st.blows };
				for (int l = 0; l < 4; ++l) {
					lists[l]->clear();
					for (auto& m : e.lists[l])
						lists[l]->push_back({ RE::BSFixedString(m.bone.c_str()), { m.f[0], m.f[1], m.f[2] }, { m.f[3], m.f[4], m.f[5] }, m.f[6], m.f[7] });
				}
				if (version < 5) {
					// a save of 0.9.x: its dents and tears become blows (a mace's, a blade's)
					for (auto d : st.dents) {
						d.radius = 2.0f;
						AddBlow(st.blows, d, Settings::Get().localMaxBlows);
					}
					for (auto d : st.tears) {
						d.strength = 1.5f;
						d.radius = 3.0f;
						AddBlow(st.blows, d, Settings::Get().localMaxBlows);
					}
				}
				st.dentKey = st.dents.empty() && st.tears.empty() && st.chips.empty() && st.blows.empty() ? 0 : ++g_dentSerial;
				++kept;
			}
		}
		logger::info("load: {} piece(s) restored{}", kept, lost ? std::format(", {} dropped (plugin gone)", lost) : "");
		// the cuts are put back by Rebuild once each actor's 3D is there (checked every second)
	}

	// ---------------------------------------------------------------- 0.3-0.5: less protection where armour is gone or worn
	float ProtectionMult(RE::Actor* a_victim, const RE::NiPoint3& a_position)
	{
		const auto& s = Settings::Get();
		if (!a_victim)
			return 1.0f;
		Prot pr;
		{
			std::scoped_lock l(g_bareLock);
			auto it = g_bare.find(a_victim->GetFormID());
			if (it == g_bare.end())
				return 1.0f;
			pr = it->second;
		}
		auto root = a_victim->Get3D(false);
		if (!root)
			return 1.0f;
		// which piece covers the point: the nearest of these bones
		static constexpr std::pair<std::string_view, PieceKind> kRegions[]{
			{ "NPC Head [Head]", kKindHead },
			{ "NPC L Hand [LHnd]", kKindHands }, { "NPC R Hand [RHnd]", kKindHands },
			{ "NPC L Forearm [LLar]", kKindHands }, { "NPC R Forearm [RLar]", kKindHands },
			{ "NPC L Foot [Lft ]", kKindFeet }, { "NPC R Foot [Rft ]", kKindFeet },
			{ "NPC L Calf [LClf]", kKindFeet }, { "NPC R Calf [RClf]", kKindFeet },
			{ "NPC Spine [Spn0]", kKindBody }, { "NPC Spine2 [Spn2]", kKindBody }, { "NPC Pelvis [Pelv]", kKindBody },
			{ "NPC L UpperArm [LUar]", kKindBody }, { "NPC R UpperArm [RUar]", kKindBody },
			{ "NPC L Thigh [LThg]", kKindBody }, { "NPC R Thigh [RThg]", kKindBody },
		};
		float     regionD = (std::numeric_limits<float>::max)();
		PieceKind region = kKindBody;
		for (auto& [name, k] : kRegions) {
			if (auto node = root->GetObjectByName(name)) {
				const float d = node->world.translate.GetDistance(a_position);
				if (d < regionD) {
					regionD = d;
					region = k;
				}
			}
		}
		// 0.15.0: the armour rating itself goes down now; this only where the game was not seen to follow
		float m = 1.0f + (s.ratingLoss > 0.0f && Rating::Works() ? 0.0f : s.wornProtectionLoss) * std::clamp(pr.damage[region] / 100.0f, 0.0f, 1.0f);
		// 0.10.0: a hole: more damage there, not elsewhere
		for (auto& h : pr.holes)
			if (auto node = root->GetObjectByName(h.bone); node && (node->world * h.local).GetDistance(a_position) <= h.radius + 5.0f) {
				m *= s.bareDamageMult;
				pr.bare = 0;  // counted once
				break;
			}
		if (!pr.bare || s.bareDamageMult == 1.0f)
			return s.locationalDamageFound ? 1.0f + (m - 1.0f) * s.withLocationalDamage : m;
		const std::uint32_t bits = pr.bare;
		// the same test as for the wear: the nearest zone bone, at most 15 units away
		static constexpr std::pair<std::string_view, std::uint32_t> kBones[]{
			{ "NPC L UpperArm [LUar]", Cut::kLeftShoulder }, { "NPC L Clavicle [LClv]", Cut::kLeftShoulder },
			{ "NPC R UpperArm [RUar]", Cut::kRightShoulder }, { "NPC R Clavicle [RClv]", Cut::kRightShoulder },
			{ "NPC L Forearm [LLar]", Cut::kLeftArm }, { "NPC L Hand [LHnd]", Cut::kLeftArm },
			{ "NPC R Forearm [RLar]", Cut::kRightArm }, { "NPC R Hand [RHnd]", Cut::kRightArm },
			{ "NPC L Thigh [LThg]", Cut::kLeftThigh }, { "NPC R Thigh [RThg]", Cut::kRightThigh },
			{ "NPC L Calf [LClf]", Cut::kLeftLeg }, { "NPC L Foot [Lft ]", Cut::kLeftLeg },
			{ "NPC R Calf [RClf]", Cut::kRightLeg }, { "NPC R Foot [Rft ]", Cut::kRightLeg },
		};
		float         bestD = 15.0f;
		std::uint32_t zone = Cut::kNone;
		for (auto& [name, z] : kBones) {
			if (auto node = root->GetObjectByName(name)) {
				const float d = node->world.translate.GetDistance(a_position);
				if (d <= bestD) {
					bestD = d;
					zone = z;
				}
			}
		}
		m = (zone & bits) ? m * s.bareDamageMult : m;
		if (s.locationalDamageFound)
			m = 1.0f + (m - 1.0f) * s.withLocationalDamage;
		return m;
	}

	// ---------------------------------------------------------------- 0.3: repair at the smithy
	namespace
	{
		bool KeywordIs(RE::BGSKeyword* a_kw, std::string_view a_id) { return a_kw && a_id == a_kw->GetFormEditorID(); }

		// the armour's own material: the temper recipe (armour table) first, else the forge recipe's most used component
		std::pair<RE::TESBoundObject*, int> MaterialFor(RE::TESForm* a_armor)
		{
			auto dh = RE::TESDataHandler::GetSingleton();
			if (!dh)
				return { nullptr, 0 };
			std::pair<RE::TESBoundObject*, int> forge{ nullptr, 0 };
			for (auto cobj : dh->GetFormArray<RE::BGSConstructibleObject>()) {
				if (!cobj || cobj->createdItem != a_armor)
					continue;
				auto& items = cobj->requiredItems;
				RE::TESBoundObject* best = nullptr;
				int                 bestN = 0;
				for (std::uint32_t i = 0; i < items.numContainerObjects; ++i) {
					auto e = items.containerObjects[i];
					if (e && e->obj && e->obj != a_armor && e->count > bestN) {
						best = e->obj;
						bestN = e->count;
					}
				}
				if (!best)
					continue;
				if (KeywordIs(cobj->benchKeyword, "CraftingSmithingArmorTable") || KeywordIs(cobj->benchKeyword, "CraftingSmithingSharpeningWheel"))
					return { best, 1 };  // tempering: one unit of the material
				if (KeywordIs(cobj->benchKeyword, "CraftingSmithingForge") && !forge.first)
					forge = { best, 1 };
			}
			return forge;
		}

		int CountOf(RE::Actor* a_actor, RE::TESBoundObject* a_obj)
		{
			auto counts = a_actor->GetInventoryCounts([a_obj](RE::TESBoundObject& o) { return &o == a_obj; });
			auto it = counts.find(a_obj);
			return it == counts.end() ? 0 : it->second;
		}
	}

	int CountOfItem(RE::Actor* a_actor, RE::TESBoundObject* a_item) { return CountOf(a_actor, a_item); }
	std::pair<RE::TESBoundObject*, int> MaterialOfItem(RE::TESForm* a_item) { return MaterialFor(a_item); }

	// step 11: patched up in the field with half the material: destroyed -> damaged (50, can be worn again), damaged -> 25.
	// Parts that came off are not put back (a forge is needed), dents and tears stay.
	void FieldRepair()
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || !s.fieldRepair)
			return;
		bool changed = false, any = false;
		for (auto& [key, st] : g_state) {
			if (key.first != player->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(player, armor) <= 0 || (!st.destroyed && st.damage < 50.0f))
				continue;
			any = true;
			const int units = st.destroyed ? s.materialPerDestroyed : s.materialPerDamagedPiece;
			const auto [mat, per] = MaterialFor(armor);
			const int need = mat ? (units * per + 1) / 2 : 0;  // half, rounded up
			if (need > 0) {
				const int have = CountOf(player, mat);
				if (have < need) {
					const std::string matName = mat->GetName();
					RE::SendHUDMessage::ShowHUDMessage(Text::F("Need", std::string(armor->GetName()), need, matName, have).c_str());
					continue;
				}
				player->RemoveItem(mat, need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			st.damage = st.destroyed ? 50.0f : 25.0f;
			st.destroyed = false;
			changed = true;
			const std::string matName = mat ? mat->GetName() : "";
			const std::string paid = need > 0 ? Text::F("Paid", need, matName) : std::string();
			RE::SendHUDMessage::ShowHUDMessage(Text::F("FieldRepaired", std::string(armor->GetName()), paid).c_str());
			logger::info("field repair: {} -> {:.0f}{}", armor->GetName(), st.damage, paid);
		}
		if (!any)
			RE::SendHUDMessage::ShowHUDMessage(Text::Get("FieldNothing").c_str());
		if (changed)
			Rebuild();
	}

	// step 10: a blacksmith nearby (JobBlacksmithFaction 0x5091D, JobTrainerSmithingFaction 0xE3A50 of Skyrim.esm, read
	// in the file on 09/12) mends everything the player carries, as the forge would, for gold instead of material
	void SmithRepair()
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		auto        dh = RE::TESDataHandler::GetSingleton();
		if (!player || !dh || !s.smithRepair)
			return;
		RE::TESFaction* factions[2]{ dh->LookupForm<RE::TESFaction>(0x5091D, "Skyrim.esm"), dh->LookupForm<RE::TESFaction>(0xE3A50, "Skyrim.esm") };
		RE::Actor*      smith = nullptr;
		float           bestD = s.smithRange;
		if (auto pl = RE::ProcessLists::GetSingleton())
			for (auto& h : pl->highActorHandles) {
				auto a = h.get();
				if (!a || a->IsDead() || a->IsHostileToActor(player))
					continue;
				const bool isSmith = (factions[0] && a->IsInFaction(factions[0])) || (factions[1] && a->IsInFaction(factions[1]));
				const float d = a->GetPosition().GetDistance(player->GetPosition());
				if (isSmith && d <= bestD) {
					bestD = d;
					smith = a.get();
				}
			}
		if (!smith) {
			RE::SendHUDMessage::ShowHUDMessage(Text::Get("SmithNone").c_str());
			return;
		}
		const std::string who = smith->GetDisplayFullName();
		// the price: a share of each piece's value by its wear, plus parts that came off and destroyed pieces
		int price = 0;
		std::vector<std::pair<RE::TESObjectARMO*, PieceState*>> todo;
		for (auto& [key, st] : g_state) {
			if (key.first != player->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(player, armor) <= 0)
				continue;
			if (!st.destroyed && st.damage <= 0.0f && !st.broken && !st.dentKey)
				continue;
			const float value = static_cast<float>((std::max)(armor->GetGoldValue(), 10));
			float       p = value * s.smithPrice * (st.destroyed ? 1.0f : std::clamp(st.damage / 100.0f, 0.1f, 1.0f));
			p += value * 0.1f * static_cast<float>(std::popcount(st.broken));
			price += static_cast<int>(std::ceil(p));
			todo.emplace_back(armor, &st);
		}
		if (todo.empty()) {
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithNothing", who).c_str());
			return;
		}
		auto       gold = dh->LookupForm<RE::TESBoundObject>(0xF, "Skyrim.esm");
		const int  have = gold ? CountOf(player, gold) : 0;
		if (!gold || have < price) {
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithNoGold", who, price, have).c_str());
			return;
		}
		player->RemoveItem(gold, price, RE::ITEM_REMOVE_REASON::kRemove, nullptr, smith);
		for (auto& [armor, st] : todo) {
			if (st->broken || st->dentKey) {
				Cut::Apply(player, armor, Cut::Look{}, Cut::kNone, nullptr);
				UnderBody::Hide(player, armor);
			}
			const float keepMat = st->material, seed = st->seed;
			*st = PieceState{};
			st->material = keepMat;
			st->seed = seed;
		}
		RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithPrice", who, price).c_str());
		logger::info("smith repair: {} mended {} piece(s) for {} gold", who, todo.size(), price);
		Rebuild();
	}

	void RepairAtBench(bool a_forge)
	{
		const auto& s = Settings::Get();
		if (a_forge ? !s.repairAtForge : !s.repairAtArmorTable)
			return;
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		bool changed = false;
		for (auto& [key, st] : g_state) {
			// the player's pieces, and those of followers standing near (the player pays)
			auto owner = RE::TESForm::LookupByID<RE::Actor>(key.first);
			if (!owner)
				continue;
			const bool mine = owner == player;
			if (!mine && !(s.repairFollowers && owner->IsPlayerTeammate() && owner->Is3DLoaded() &&
							 owner->GetPosition().GetDistance(player->GetPosition()) <= s.repairFollowerRange))
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(owner, armor) <= 0)
				continue;  // not in their hands any more
			const std::string whose = mine ? std::string(armor->GetName()) : Text::Owner(owner) + armor->GetName();
			int units = 0;
			for (int z = 0; z < Cut::kZoneCount; ++z) {
				const std::uint32_t bit = Cut::Bit(z);
				if (st.broken & bit)
					units += s.materialPerBroken;
				else if (st.zoneDamage[z] >= 50.0f)
					units += s.materialPerDamaged;
			}
			if (st.destroyed)
				units += s.materialPerDestroyed;
			else if (st.damage >= 50.0f)
				units += s.materialPerDamagedPiece;
			if (units == 0 && !AnyZone(st) && st.damage <= 0.0f)
				continue;  // nothing to mend (fine marks alone wear off on their own later)
			const auto [mat, per] = MaterialFor(armor);
			const int  need = mat ? units * per : 0;
			if (need > 0) {
				const int have = CountOf(player, mat);
				if (have < need) {
					const std::string matName = mat->GetName();
					RE::SendHUDMessage::ShowHUDMessage(Text::F("Need", whose, need, matName, have).c_str());
					logger::info("repair: {} needs {} x {}, the player has {}", whose, need, mat->GetName(), have);
					continue;
				}
				player->RemoveItem(mat, need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			if (st.broken || st.dentKey)
				{
					Cut::Apply(owner, armor, Cut::Look{}, Cut::kNone, nullptr);
					UnderBody::Hide(owner, armor);
				}
			const bool wasDestroyed = st.destroyed;
			{
				const float keepMat = st.material, seed = st.seed;
				st = PieceState{};
				st.material = keepMat;
				st.seed = seed;
			}
			changed = true;
			const std::string matName = mat ? mat->GetName() : "";
			const std::string paid = need > 0 ? Text::F("Paid", need, matName) : std::string(mat ? "" : Text::Get("Free"));
			RE::SendHUDMessage::ShowHUDMessage(Text::F("Repaired", whose, paid).c_str());
			logger::info("repair at the {}: {} mended{}", a_forge ? "forge" : "armour table", whose, paid);
			if (!mine && wasDestroyed)
				if (auto eq = RE::ActorEquipManager::GetSingleton())
					eq->EquipObject(owner, armor);  // a follower puts the mended piece back on (the player chooses for themself)
		}
		if (changed)
			Rebuild();
	}

	// ---------------------------------------------------------------- 0.4: destroyed pieces stay off; the menu's view
	void OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return;
		auto it = g_state.find({ a_actor->GetFormID(), a_armor->GetFormID() });
		if (it == g_state.end() || !it->second.destroyed)
			return;
		if (auto eq = RE::ActorEquipManager::GetSingleton())
			eq->UnequipObject(a_actor, a_armor);
		// step 24: a follower framework (NFF re-equips anything wearable) or the game's AI puts it back on again and again:
		// after 3 times in 30 s, the destroyed piece is handed to the player, who repairs it
		if (!a_actor->IsPlayerRef() && Settings::Get().handOverLooping) {
			static std::map<std::pair<RE::FormID, RE::FormID>, std::deque<std::chrono::steady_clock::time_point>> refusals;
			auto&      q = refusals[{ a_actor->GetFormID(), a_armor->GetFormID() }];
			const auto now = std::chrono::steady_clock::now();
			q.push_back(now);
			while (!q.empty() && now - q.front() > 30s)
				q.pop_front();
			if (q.size() >= 3) {
				q.clear();
				auto player = RE::PlayerCharacter::GetSingleton();
				if (player && CountOf(a_actor, a_armor) > 0) {
					a_actor->RemoveItem(a_armor, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, ListOf(a_actor, a_armor), player);  // with its extra data
					auto& st = it->second;
					g_state[{ player->GetFormID(), a_armor->GetFormID() }] = st;  // its state goes with it
					g_state.erase(it);
					RE::SendHUDMessage::ShowHUDMessage(Text::F("HandedOver", Text::Owner(a_actor), std::string(a_armor->GetName())).c_str());
					logger::info("equip loop: {} kept putting on the destroyed {} - handed to the player", a_actor->GetDisplayFullName(), a_armor->GetName());
					return;
				}
			}
		}
		if (a_actor->IsPlayerRef())
			RE::SendHUDMessage::ShowHUDMessage(Text::F("EquipRefused", std::string(a_armor->GetName())).c_str());
		if (Settings::Get().debugLog)
			logger::info("equip refused: {} / {} is destroyed", a_actor->GetDisplayFullName(), a_armor->GetName());
	}

	std::vector<PieceView> PlayerView()
	{
		std::scoped_lock l(g_viewLock);
		return g_view;
	}

	void TestBlowOnPiece(int a_kind)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto root = player ? player->Get3D(false) : nullptr;
		if (!root)
			return;
		using S = RE::BGSBipedObjectForm::BipedObjectSlot;
		struct Target
		{
			S           slot;
			const char* node;
			const char* what;
		};
		static constexpr Target kTargets[]{
			{ S::kBody, "NPC Spine2 [Spn2]", "cuirass" },
			{ S::kHead, "NPC Head [Head]", "helmet" },
			{ S::kHands, "NPC R Hand [RHnd]", "gauntlets" },
			{ S::kFeet, "NPC R Foot [Rft ]", "boots" },
		};
		if (a_kind == 4) {
			const float heading = player->GetAngleZ();
			auto        shield = player->GetEquippedObject(true);
			auto        piece = shield ? shield->As<RE::TESObjectARMO>() : nullptr;
			auto        at3D = Rigid::RootOf(player, piece, false);
			static std::mt19937                   rng{ std::random_device{}() };
			std::uniform_real_distribution<float> u(-3.0f, 3.0f);
			// on its face, whichever way the arm hangs: its 3D has its front towards -z
			RE::NiPoint3 at, into(-std::sin(heading), -std::cos(heading), 0.0f);
			if (at3D) {
				at = at3D->worldBound.center + RE::NiPoint3(u(rng), u(rng), u(rng));
				into = at3D->world.rotate * RE::NiPoint3(u(rng) * 0.1f, u(rng) * 0.1f, 1.0f);
			}
			static int turn = 0;
			const int  kind = Settings::Get().testWeapon;
			OnShieldBlock(player, true, into, at3D ? &at : nullptr, kind > 0 && kind < 4 ? kind : 1 + (turn++ / 6) % 3, true);
			return;
		}
		if (a_kind < 0 || a_kind > 3)
			return;
		const auto& t = kTargets[a_kind];
		auto        armor = player->GetWornArmor(t.slot);
		if (!armor && a_kind == 1)
			armor = player->GetWornArmor(S::kHair);
		auto node = root->GetObjectByName(t.node);
		if (!armor || !node) {
			static constexpr const char* kKeys[]{ "MenuChest", "MenuHelmet", "MenuGauntlets", "MenuBoots" };
			const std::string            what = Text::Get(kKeys[a_kind]);
			RE::SendHUDMessage::ShowHUDMessage(Text::F("TestNoPiece", what).c_str());
			return;
		}
		const float  heading = player->GetAngleZ();
		RE::NiPoint3 fwd(std::sin(heading), std::cos(heading), 0.0f);
		Blow         b;
		b.victim = player;
		b.armor = armor;
		b.position = node->world.translate + fwd * 4.0f;
		b.direction = fwd * -1.0f;
		b.power = true;
		b.test = true;
		b.weaponKind = (std::clamp)(Settings::Get().testWeapon, 1, 3);
		b.source = "menu test";
		OnBlow(b);
	}

	// ---------------------------------------------------------------- 0.5: shields wear down as they block
	void OnRigidFell(RE::FormID a_actor, RE::FormID a_armor, const RE::NiPoint3& a_at, int a_kind)
	{
		auto actor = RE::TESForm::LookupByID<RE::Actor>(a_actor);
		auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_armor);
		if (!actor || !armor)
			return;
		if (auto it = g_state.find({ a_actor, a_armor }); it != g_state.end())
			it->second.freshKey = 0;
		TellPiece(actor, "Chipped", armor->GetName());
		BreakFeel(actor, armor, a_kind, a_at);
	}

	void OnShieldBlock(RE::Actor* a_victim, bool a_power, const RE::NiPoint3& a_dir, const RE::NiPoint3* a_at, int a_weaponKind, bool a_test)
	{
		if (!a_victim || !a_victim->Is3DLoaded())
			return;
		if (IsPerfectParry(a_victim)) {
			if (Settings::Get().debugLog)
				logger::info("shield: perfect parry - no wear");
			return;  // step 12
		}
		auto shield = a_victim->GetEquippedObject(true);
		auto armor = shield ? shield->As<RE::TESObjectARMO>() : nullptr;
		if (!armor || KindOf(armor) != kKindShield)
			return;
		const auto& s = Settings::Get();
		auto&       st = g_state[{ a_victim->GetFormID(), armor->GetFormID() }];
		if (st.destroyed)
			return;
		if (st.damage == 0.0f && st.hits.empty())
			st.material = MaterialOf(armor);
		const float before = st.damage;
		// 0.11.0: its mark, where the blow was parried
		if (a_at) {
			float energy = a_power ? 1.7f : 1.0f;
			if (!a_test)
				energy *= Suffers(a_victim, armor) * (s.legendary && Exclusions::IsLegendary(armor) ? s.legendaryWearMult : 1.0f);
			Cut::Dent blow;
			if (energy > 0.01f && Rigid::ToFrame(Rigid::RootOf(a_victim, armor, false), *a_at, a_dir, blow)) {
				blow.strength = energy;
				blow.radius = static_cast<float>(std::clamp(a_weaponKind, 0, 3) + 1);
				AddBlow(st.blows, blow, s.localMaxBlows);
				st.dentKey = st.freshKey = ++g_dentSerial;
			}
		}
		// a blocked blow: the shield takes it whole (no "blocked" reduction here)
		st.damage = (std::min)(100.0f, st.damage + PieceDamage(a_victim, armor, st.material, a_power, false));
		if (s.debugLog)
			logger::info("block: {} / {} [{}], shield {:.0f}{}", a_victim->GetDisplayFullName(), armor->GetName(), MaterialName(st.material),
				st.damage, a_power ? ", power" : "");
		if (before < 50.0f && st.damage >= 50.0f && st.damage < 100.0f)
			TellPiece(a_victim, "Damaged", armor->GetName());
		if (st.damage >= 100.0f && s.destroyPieces) {
			RE::NiPoint3 dir = a_dir;
			if (dir.Length() < 1e-4f)
				dir = RE::NiPoint3(0, 0, -1);
			Destroy(a_victim, armor, st, a_victim->GetPosition(), dir);
		}
		Rebuild();
	}

	// ---------------------------------------------------------------- 0.7: destroyed pieces picked up from the ground
	void OnContainerChanged(RE::FormID a_from, RE::FormID a_to, RE::FormID a_item, std::int32_t a_count)
	{
		if (a_from != 0 || a_to == 0 || a_count <= 0)
			return;  // only from the world into someone's hands
		auto g = g_ground.find(a_item);
		if (g == g_ground.end())
			return;
		auto taker = RE::TESForm::LookupByID<RE::Actor>(a_to);
		auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_item);
		const std::int32_t n = (std::min)(a_count, g->second);
		if ((g->second -= n) <= 0)
			g_ground.erase(g);
		if (!taker || !armor || !Keep(taker))
			return;  // someone else took it: it is theirs, whole
		auto& st = g_state[{ taker->GetFormID(), armor->GetFormID() }];
		st.destroyed = true;
		st.damage = 100.0f;
		st.material = MaterialOf(armor);
		if (Settings::Get().debugLog)
			logger::info("ground: {} picked up {} (destroyed, to repair)", taker->GetDisplayFullName(), armor->GetName());
		Rebuild();
	}

	void SaveGround(SKSE::SerializationInterface* a_intfc)
	{
		if (!a_intfc->OpenRecord('PADG', 1))
			return;
		const auto n = static_cast<std::uint32_t>(g_ground.size());
		a_intfc->WriteRecordData(n);
		for (auto& [form, count] : g_ground) {
			a_intfc->WriteRecordData(form);
			a_intfc->WriteRecordData(count);
		}
	}

	void LoadGround(SKSE::SerializationInterface* a_intfc, std::uint32_t a_length)
	{
		(void)a_length;
		std::uint32_t n = 0;
		if (a_intfc->ReadRecordData(n) != sizeof(n))
			return;
		for (std::uint32_t k = 0; k < n; ++k) {
			RE::FormID   form = 0, resolved = 0;
			std::int32_t count = 0;
			if (a_intfc->ReadRecordData(form) != sizeof(form) || a_intfc->ReadRecordData(count) != sizeof(count))
				return;
			if (a_intfc->ResolveFormID(form, resolved) && count > 0)
				g_ground[resolved] += count;
		}
	}
}
