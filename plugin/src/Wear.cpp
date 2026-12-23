// Procedural Armor Destruction - wear of each worn piece, from the blows it takes
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A blow is kept in the frame of the piece's bone nearest to it (bone name + point and direction in that bone's space),
// so it does not depend on the pose. For each 3D part of the piece, the point is then brought back into the mesh's rest
// pose with the inverse of that bone's skinToBone: the same space as ModelPosition in the shader.
#include "Wear.h"

#include "Kit.h"

#include "Armor3D.h"
#include "Exclusions.h"
#include "CompatCore.h"
#include "Cut.h"
#include "Grade.h"
#include "Element.h"
#include "Copies.h"
#include "EnchantFade.h"
#include "Feel.h"
#include "Material.h"
#include "Piece.h"
#include "Rating.h"
#include "React.h"
#include "Spots.h"
#include "Hair.h"
#include "Zones.h"
#include "Ward.h"
#include "Rigid.h"
#include "Weapons.h"
#include "Render.h"
#include "SaveFormat.h"
#include "Settings.h"
#include "Text.h"
#include "Watch.h"
#include "UnderBody.h"
#include "UnderLay.h"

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
			RE::NiPoint3      swingLocal;    // 0.18.0: the way the weapon moved, in the bone's space (zero: not known)
			int               weapon = 0;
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
			bool            ruined = false;                 // 0.17.0: at 100 it stayed on, in ruins (bRuin); saved as destroyed = 2
			std::vector<Cut::Dent> dents;                   // pressed into the mesh, oldest first
			std::vector<Cut::Dent> tears;                   // holes (cloth, leather)
			std::vector<Cut::Dent> chips;                   // small pieces knocked off
			std::vector<Cut::Dent> blows;                   // 0.10.0: every blow, for the local damage (strength = energy, radius = weapon kind + 1)
			std::int64_t    hotMs = 0, coldMs = 0;          // 0.15.0: until when it is softened by fire, made brittle by frost
			std::int64_t    struckMs = 0;                   // when the last blow fell
			std::uint32_t   freshKey = 0;                   // the dentKey of the last blow, until it has been worked out
			std::uint32_t   dentKey = 0;                    // changes with the dents
			Copies::Id      copy = 0;                       // 0.20.0: the number of the very copy it is about (CopyBook.h)
			float           rust = 0.0f;                    // 0.18.0: 0..1, iron and steel in the rain and in water; a repair takes it off
		};

		std::uint32_t g_dentSerial = 0;

		// destroyed pieces of the player and followers lying on the ground as items: armour form -> how many. Whoever of
		// them picks one up gets it back destroyed (to repair).
		std::map<RE::FormID, std::int32_t> g_ground;
		std::set<RE::FormID>               g_refit;  // 0.23.0: their pieces were mended: the game dresses them again (Rebuild)

		PieceKind KindOf(RE::TESObjectARMO* a_armor);

		constexpr std::uint32_t kChestLeft = 0x400u, kChestRight = 0x800u;  // 0.28.2: PieceState::broken, a cuirass's breastplate split

		// a_actor, a_armor: for the body shown under a broken gauntlet or boot (option)
		Cut::Look LookOf(const PieceState& a_st, RE::Actor* a_actor = nullptr, RE::TESObjectARMO* a_armor = nullptr)
		{
			const auto& s = Settings::Get();
			Cut::Look   l;
			// 0.31.3 (Codex's review of his 0.31.1 log: Wind Ruler's gauntlets a minute after broken Black Hellebore Gloves): the hand hangs on the
			// actor, not on the piece; one asked for a piece no longer worn stayed under the next gloves. Only for a piece worn now
			if (s.underBody && a_actor && a_armor && a_actor->Is3DLoaded() && IsWornPiece(a_actor, a_armor)) {
				const PieceKind     kind = KindOf(a_armor);
				const std::uint32_t bits = kind == kKindHands ? (Cut::kLeftArm | Cut::kRightArm) : kind == kKindFeet ? (Cut::kLeftLeg | Cut::kRightLeg) : 0u;
				if (bits && (a_st.broken & bits) && UnderBody::Show(a_actor, a_armor, kind == kKindFeet))
					l.uncovered = bits;
			}
			l.zones = a_st.broken & 0xFFu;
			l.split = (a_st.broken & 0x100u) ? -1 : (a_st.broken & 0x200u) ? 1 : 0;  // 0.17.0: a split helmet
			l.chest = (a_st.broken & kChestLeft) ? -1 : (a_st.broken & kChestRight) ? 1 : 0;  // 0.28.2: a split breastplate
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
				l.grime = s.blowGrime;
				l.freshKey = a_st.freshKey;
			}
			if (s.dentsGrow)
				l.depth *= 1.0f + std::clamp(a_st.damage / 100.0f, 0.0f, 1.0f);  // step 8: the more worn, the deeper (x2 at 100)
			return l;
		}

		std::map<std::pair<RE::FormID, RE::FormID>, PieceState> g_state;
		CopyBook::Bag<PieceState>                               g_bag;  // 0.20.0: the states of the copies not worn now

		bool Nothing(const PieceState& a_st)
		{
			return a_st.wear <= 0.0f && !a_st.broken && a_st.damage <= 0.0f && !a_st.destroyed && a_st.rust <= 0.0f && a_st.blows.empty() &&
			       std::ranges::none_of(a_st.zoneDamage, [](float d) { return d > 0.0f; });
		}

		// 0.20.0: g_state speaks of the copy a_actor wears now (another one put on, one taken from the dead...)
		void Match(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			if (!Settings::Get().perCopy || !a_actor || !a_armor)
				return;
			// a shield is worn in the left hand for the game
			auto* list = Copies::Worn(a_actor, a_armor);
			if (!list)
				list = Copies::Worn(a_actor, a_armor, true);
			if (!list)
				return;  // not worn: what is known stays as it is
			// 0.23.0: the game dropped its number on the way (a chest, the ground): a copy of ours no longer carried comes back as this one
			if (!Copies::Of(list)) {
				const auto id = a_actor->GetFormID(), form = a_armor->GetFormID();
				Copies::Id lost = 0;
				if (auto it = g_state.find({ id, form }); it != g_state.end() && it->second.copy && !Copies::Has(a_actor, a_armor, it->second.copy))
					lost = it->second.copy;
				for (auto& [copy, k] : g_bag.bag)
					if (!lost && k.form == form && CopyBook::Base(copy) == id && !Copies::Has(a_actor, a_armor, copy))
						lost = copy;
				if (lost) {
					const auto now = Copies::Ensure(a_actor, list);
					if (now && g_bag.Renamed(g_state, lost, now))
						logger::info("copy: {} of {} came back without its number: {} is now {}", a_armor->GetName(), a_actor->GetDisplayFullName(), CopyBook::Number(lost), CopyBook::Number(now));
				}
			}
			const auto change = g_bag.Match(g_state, a_actor->GetFormID(), a_armor->GetFormID(), Copies::Of(list));
			if (change == CopyBook::Change::kNone || change == CopyBook::Change::kTagged)
				return;
			if (change == CopyBook::Change::kOther) {
				auto& st = g_state[{ a_actor->GetFormID(), a_armor->GetFormID() }];
				st.dentKey = Nothing(st) ? 0 : ++g_dentSerial;
				st.freshKey = 0;
				st.struckMs = st.hotMs = st.coldMs = 0;
				st.solid = 0;
			} else if (a_actor->Is3DLoaded() && !a_actor->IsDead()) {
				Cut::Apply(a_actor, a_armor, Cut::Look{}, Cut::kNone, nullptr);
			}
			if (Settings::Get().debugLog)
				logger::info("copy: {} wears another {}: {}", a_actor->GetDisplayFullName(), a_armor->GetName(),
					change == CopyBook::Change::kOther ? std::format("wear {:.0f}", g_state[{ a_actor->GetFormID(), a_armor->GetFormID() }].damage) : std::string("whole"));
		}

		// a state just made or changed: the copy worn has a number from now on
		void Tag(PieceState& a_st, RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			if (a_st.copy || !Settings::Get().perCopy)
				return;
			auto* list = Copies::Worn(a_actor, a_armor);
			a_st.copy = Copies::Ensure(a_actor, list ? list : Copies::Worn(a_actor, a_armor, true));
			if (a_st.copy && Settings::Get().debugLog)
				logger::info("copy: {} / {}: number {} of {:08X}", a_actor->GetDisplayFullName(), a_armor->GetName(), CopyBook::Number(a_st.copy), CopyBook::Base(a_st.copy));
		}

		// every state of the player's and followers' pieces: worn (shown) or in their bags
		struct Held
		{
			std::pair<RE::FormID, RE::FormID> key;  // owner, piece
			PieceState*                       st = nullptr;
			bool                              shown = true;
		};
		std::vector<Held> AllHeld()
		{
			std::vector<Held> out;
			for (auto& [key, st] : g_state)
				out.push_back({ key, &st, true });
			for (auto& [id, k] : g_bag.bag) {
				auto owner = RE::TESForm::LookupByID<RE::Actor>(CopyBook::Base(id));
				auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(k.form);
				if (owner && armor && (owner->IsPlayerRef() || owner->IsPlayerTeammate()) && Copies::Has(owner, armor, id))
					out.push_back({ { owner->GetFormID(), k.form }, &k.state, false });
			}
			return out;
		}

		// what each actor's worn pieces still protect; filled by Rebuild, read by ProtectionMult (pre-hit)
		struct Prot
		{
			std::uint32_t bare = 0;                 // Cut::Zone bits broken off
			float         damage[kKindCount]{};     // worn, not destroyed pieces: their wear (0..100), by kind
			std::vector<Cut::Dent> holes;           // 0.10.0: where the pieces are open
			struct Piece
			{
				std::uint32_t          broken = 0;
				std::vector<Cut::Dent> holes;
			};
			std::unordered_map<RE::FormID, Piece> pieces;  // 0.30.6: the same, piece by piece (OpenAt)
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
			case Element::kPoison:
				value = RE::ActorValue::kPoisonResist;
				break;
			case Element::kShadow:
			case Element::kArcane:
			case Element::kSun:
				value = RE::ActorValue::kResistMagic;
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
			const float wearer = (value == RE::ActorValue::kResistMagic ? 0.0f : av->GetActorValue(value)) + av->GetActorValue(RE::ActorValue::kResistMagic);
			const float left = Ward::Left(piece, wearer, a_wear, { s.enchantFloor, s.enchantCap, s.enchantPersonal });
			if (s.debugLog && (piece != 0.0f || wearer != 0.0f))
				logger::info("ward: {}: its own resistance {:.0f} %, the wearer's {:.0f} %, wear {:.0f}: {:.0f} % of the spell gets to it", a_armor->GetName(), piece, wearer, a_wear, left * 100.0f);
			return left;
		}

		// 0.18.0 (his test of the 0.17.7: "it seems to work for my player only"): enemies take a few blows only before they die
		float EnemyMult(RE::Actor* a_victim) { return !a_victim || a_victim->IsPlayerRef() || a_victim->IsPlayerTeammate() ? 1.0f : Settings::Get().enemyMult; }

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
			return d * (1.0f - s.levelReduction * std::clamp(static_cast<float>(a_victim->GetLevel()) / 80.0f, 0.0f, 1.0f)) * EnemyMult(a_victim);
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

		// 0.29.0: the finer matter of a piece (Grade.h), once per piece and class
		float GradeOf(RE::TESObjectARMO* a_armor, float a_material)
		{
			static std::unordered_map<std::uint64_t, int> known;
			const int     cls = a_material < 0.5f ? 0 : a_material < 1.5f ? 1 : 2;
			const auto    key = (static_cast<std::uint64_t>(a_armor ? a_armor->GetFormID() : 0) << 2) | static_cast<std::uint64_t>(cls);
			auto [it, fresh] = known.try_emplace(key, 0);
			if (fresh) {
				it->second = Grade::OfForm(a_armor, cls);
				if (Settings::Get().debugLog && a_armor)
					logger::info("matter: {}: {}", a_armor->GetName(), Grade::Name(cls, it->second));
			}
			return Grade::kStep * static_cast<float>(it->second);
		}

		void FillData(const PieceState& a_st, RE::BSGeometry* a_geom, Render::WearData& o_data, std::uint32_t& o_used, float a_grade = 0.0f)
		{
			const auto& s = Settings::Get();
			o_data.fill(0.0f);
			o_used = 0;
			const auto put = [&](const RE::NiPoint3& a_p, float a_radius, const RE::NiPoint3& a_along, float a_strength, const RE::NiPoint3& a_normal, float a_kind) {
				float* f = &o_data[4 * (3 + 3 * o_used)];
				f[0] = a_p.x, f[1] = a_p.y, f[2] = a_p.z, f[3] = a_radius;
				f[4] = a_along.x, f[5] = a_along.y, f[6] = a_along.z, f[7] = a_strength;
				f[8] = a_normal.x, f[9] = a_normal.y, f[10] = a_normal.z, f[11] = a_kind;
				++o_used;
			};
			std::uint32_t nb = 0;
			auto          skin = Skin(a_geom, nb);
			if (const auto* marks = s.localDamage ? Cut::MarksOf(a_geom) : nullptr) {
				// 0.18.0: each blow where it met this very part, on its surface: no line runs on to the next plate
				for (auto& m : *marks)
					if (o_used < Render::kMaxHits && m.weapon >= 8)  // 0.23.0: a spell's own drawing, the wider the more it took
						put(m.pos, std::clamp(4.2f + 2.2f * std::sqrt(m.energy), 4.0f, 11.0f), m.along, std::clamp(0.60f + 0.25f * m.energy, 0.6f, 1.0f), m.normal, static_cast<float>(m.weapon));
					else if (o_used < Render::kMaxHits)
						put(m.pos, s.hitRadius * std::clamp(0.80f + 0.15f * m.energy, 0.7f, 1.5f), m.along, std::clamp(0.50f + 0.40f * m.energy, 0.4f, 1.0f), m.normal,
							static_cast<float>(m.weapon + (m.soft ? 4 : 0)));
			} else if (skin && !s.localDamage) {
				const auto boneData = skin->skinData->GetBoneData();
				for (auto it = a_st.hits.rbegin(); it != a_st.hits.rend() && o_used < Render::kMaxHits; ++it) {
					for (std::uint32_t j = 0; j < nb; ++j) {
						if (!skin->bones[j] || !OnBone(skin->bones[j], it->bone))
							continue;
						const RE::NiTransform toMesh = boneData[j].skinToBone.Invert();
						put(toMesh * it->local, it->radius, toMesh.rotate * it->swingLocal, it->strength, toMesh.rotate * it->dirLocal * -1.0f,
							static_cast<float>(it->weapon + (a_st.material >= 0.5f ? 4 : 0)));
						break;
					}
				}
			}
			// overall wear shows even where no single blow landed on this part
			o_data[0] = (std::max)(a_st.wear, 0.001f);
			o_data[1] = a_st.material + a_grade;  // 0.29.0: and its finer matter
			o_data[2] = a_st.seed;
			o_data[3] = static_cast<float>(o_used);
			o_data[4] = s.noiseScale;
			o_data[5] = s.dentDepth;
			o_data[6] = s.scratch;
			o_data[7] = s.grime;
			o_data[8] = s.rust ? a_st.rust : 0.0f;
			// 0.19.0: heated (it cools in ten seconds), frosted
			const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			o_data[9] = std::clamp(static_cast<float>(a_st.hotMs - now) / 10000.0f, 0.0f, 1.0f);
			o_data[10] = std::clamp(static_cast<float>(a_st.coldMs - now) / 10000.0f, 0.0f, 1.0f);
		}
	}

	namespace
	{
		// the piece falls off: a clone of it drops, the piece is unworn. The player's and followers' stay in the inventory,
		// unusable until repaired; an enemy's is gone (setting)
		bool Ruin(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir);  // 0.28.2: false: nothing of it could be seen to break
		bool Ruinable(RE::Actor* a_victim, RE::TESObjectARMO* a_armor);

		constexpr std::uint32_t kSplit = 0x300u;  // PieceState::broken: a half of the helmet is gone

		// 0.24.0 (his wish): a helmet splits a little before the end (fHelmetSplitAt); what is left of it falls at 100. Every other piece: at 100, once
		bool Gives(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, const PieceState& a_st)
		{
			const auto& s = Settings::Get();
			if (!s.destroyPieces || a_st.destroyed || (KindOf(a_armor) == kKindBody && !s.destroyBody))
				return false;
			if (a_st.broken & kSplit)
				return a_st.damage >= 100.0f;
			if (a_st.damage >= 100.0f)
				return !a_st.ruined;
			return s.ruin && s.helmetSplit && !a_st.ruined && a_st.damage >= s.helmetSplitAt && KindOf(a_armor) == kKindHead && IsWornPiece(a_victim, a_armor) &&
			       !(s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(a_armor)) && Ruinable(a_victim, a_armor);
		}
		bool BreakSide(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir);

		void Destroy(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir)
		{
			const auto& s = Settings::Get();
			const bool half = (a_st.broken & kSplit) != 0;  // 0.24.0: the other half goes too
			if ((a_st.ruined && !half) || !IsWornPiece(a_victim, a_armor)) {
				a_st.damage = (std::min)(a_st.damage, a_st.ruined ? 100.0f : 99.0f);  // 0.18.0: a creature's own skin is never taken off
				return;
			}
			// 0.17.0 (plan 2, point 9): a pair with a side still on loses that side only, and stays worn
			if (s.pairSides) {
				const PieceKind     kind = KindOf(a_armor);
				const std::uint32_t both = kind == kKindHands ? (Cut::kLeftArm | Cut::kRightArm) : kind == kKindFeet ? (Cut::kLeftLeg | Cut::kRightLeg) : 0u;
				if (both && (a_st.broken & both) != both && BreakSide(a_victim, a_armor, a_st, a_centre, a_dir)) {
					if ((a_st.broken & both) != both) {
						a_st.damage = s.pairSideLeft;  // the other side goes on wearing down from here
						return;
					}
				}
			}
			// 0.17.0 (plan 2, point 43; his wish: "the ejection is not immersive"): the piece stays on, in ruins
			// 0.28.2 (his wish: "everything must be able to be destroyed"): a piece in which nothing can break (no part comes off, no split,
			// no hole can open) falls whole instead of staying on unchanged
			if (s.ruin && !half && Ruinable(a_victim, a_armor) && Ruin(a_victim, a_armor, a_st, a_centre, a_dir))
				return;
			a_st.destroyed = true;
			a_st.ruined = false;  // else it would be saved as still worn
			const bool keep = Keep(a_victim);
			// 0.17.4 (plan 2, point 23): a rigid shield splits in two, both halves fall; the shield stays in the bag (unusable
			// until a forge mends it: it is destroyed) instead of falling whole as an item
			const bool split = KindOf(a_armor) == kKindShield && s.shieldSplit && Rigid::DropHalves(a_victim, a_armor, a_dir, a_centre, KindOfClass(a_st.material));
			const bool realDrop = keep && s.dropRealItem && !split && !half;  // half a helmet: it falls as it is, the item stays in the bag
			auto       parts = realDrop || split ? std::vector<Cut::FallenPart>{} : Cut::WholeParts(a_victim, a_armor);
			if (split) {
				// its halves already fall
			} else if (realDrop) {
				// the item itself falls (the game's physics); no clone
			} else if (!parts.empty()) {
				Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material), a_armor->GetFormID());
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
				Piece::DropRigid(a_victim, rigid, a_dir, nullptr, KindOfClass(a_st.material), a_armor->GetFormID());
			}
			if (realDrop) {
				const RE::NiPoint3 at = a_centre;
				if (a_st.copy)  // 0.20.0: its number says it when it is picked up and put on
					g_bag.Put(a_st.copy, a_armor->GetFormID(), a_st);
				// 0.8.9 (code review): the worn copy itself, with its extra data (an enchantment the player made, tempering): with
				// no list the game picks a copy, and a plain one may be dropped while the worn one stays
				a_victim->RemoveItem(a_armor, 1, RE::ITEM_REMOVE_REASON::kDropping, ListOf(a_victim, a_armor), nullptr, &at);
				if (!a_st.copy)
					++g_ground[a_armor->GetFormID()];
				a_st.dropped = true;
			} else if (!keep && s.enemyLosesPiece) {
				a_victim->RemoveItem(a_armor, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			} else if (auto eq = RE::ActorEquipManager::GetSingleton()) {
				eq->UnequipObject(a_victim, a_armor);
			}
			TellPiece(a_victim, "Destroyed", a_armor->GetName());
			React::OnBroke(a_victim, a_armor, KindOf(a_armor), React::Broke::kGone);
			BreakFeel(a_victim, a_armor, KindOfClass(a_st.material), a_centre);
			if (s.debugLog)
				logger::info("destroyed: {} / {}: {} part(s) falling, {}", a_victim->GetDisplayFullName(), a_armor->GetName(), parts.size(),
					realDrop ? "dropped to the ground" : keep ? "unworn, kept until repaired" : s.enemyLosesPiece ? "gone" : "unworn");
		}

		// 0.17.0 (plan 2, points 6-9): gauntlets and boots are a pair in one item. At 100 the most worn side comes off alone (its
		// zone: arm for the hands, leg for the feet; the hand or foot under it is the piece's own, or shown by bUnderBody); the
		// pair is destroyed only once both sides are gone. False: no side can come off here (then the pair goes as before)
		bool BreakSide(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir)
		{
			const PieceKind kind = KindOf(a_armor);
			if (kind != kKindHands && kind != kKindFeet)
				return false;
			const int first = kind == kKindHands ? 2 : 6;  // Cut::kLeftArm, Cut::kLeftLeg
			for (int pass = 0; pass < 2; ++pass) {
				// the more worn side first
				const int z = pass == 0 ? (a_st.zoneDamage[first] >= a_st.zoneDamage[first + 1] ? first : first + 1)
				                        : (a_st.zoneDamage[first] >= a_st.zoneDamage[first + 1] ? first + 1 : first);
				const std::uint32_t zone = Cut::Bit(z);
				if ((a_st.broken | a_st.solid) & zone)
					continue;
				a_st.broken |= zone;
				const auto blowsWere = a_st.blows;
				std::erase_if(a_st.blows, [&](const Cut::Dent& b) { return Cut::ZoneOfBone(b.bone.c_str()) == zone; });
				std::vector<Cut::FallenPart> parts;
				Cut::Apply(a_victim, a_armor, LookOf(a_st, a_victim, a_armor), zone, &parts);
				if (parts.empty()) {
					a_st.broken &= ~zone;
					a_st.solid |= zone;
					a_st.blows = blowsWere;
					Cut::Apply(a_victim, a_armor, LookOf(a_st, a_victim, a_armor), Cut::kNone, nullptr);
					continue;
				}
				a_st.zoneDamage[z] = 100.0f;
				Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material), a_armor->GetFormID());
				TellPiece(a_victim, "BrokenOff", Text::Zone(z));
				React::OnBroke(a_victim, a_armor, KindOf(a_armor), React::Broke::kPart, z);
				BreakFeel(a_victim, a_armor, KindOfClass(a_st.material), a_centre);
				if (Settings::Get().debugLog)
					logger::info("pair: {} / {}: {} came off alone", a_victim->GetDisplayFullName(), a_armor->GetName(), Cut::ZoneName(zone));
				return true;
			}
			return false;
		}

		// 0.17.0: a piece with bones (cuirass, gauntlets, boots, helmet): its triangles can be taken away. A shield or a rigid
		// helmet still breaks and falls as before
		bool Ruinable(RE::Actor* a_victim, RE::TESObjectARMO* a_armor)
		{
			// gauntlets and boots too: when no side can come off alone (the rule keeps it: nothing under it without bUnderBody,
			// seen on 9 of 9 pairs of his mods, 11/12), the pair stays on in ruins instead of vanishing whole
			if (!a_victim || !a_armor || !a_victim->Is3DLoaded() || a_victim->IsDead() || KindOf(a_armor) == kKindShield || Cut::LeftWhole(a_victim, a_armor))
				return false;  // 0.36.3: left whole for its physics: it falls whole
			bool skinned = false;
			ForEachGeometry(a_victim, a_armor, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				skinned = skinned || Skin(g, nb) != nullptr;
			});
			return skinned;
		}

		// 0.17.0 (plan 2, points 43-44): every part that can come off comes off (the zone rule), and strong blows spread all
		// over the piece open big holes (the local damage engine: a hole opens only where something shows behind it, the
		// wearer's own body for a cuirass). Straps, belts, rims and collars stay: the engine opens plates, and a hole needs
		// room. The piece stays worn; it no longer protects (Rating), and a forge mends it as a destroyed one.
		bool Ruin(RE::Actor* a_victim, RE::TESObjectARMO* a_armor, PieceState& a_st, const RE::NiPoint3& a_centre, const RE::NiPoint3& a_dir)
		{
			const auto& s = Settings::Get();
			const float was = a_st.damage;
			a_st.ruined = true;
			a_st.damage = 100.0f;
			// 0.17.0 (plan 2, point 46): a helmet splits in two; the half on the struck side falls
			if (KindOf(a_armor) == kKindHead && s.helmetSplit) {
				auto*               root = a_victim->Get3D(false);
				const RE::NiPoint3  right = root ? RE::NiPoint3(root->world.rotate.entry[0][0], root->world.rotate.entry[1][0], root->world.rotate.entry[2][0]) : RE::NiPoint3(1, 0, 0);
				const bool          rightSide = (a_dir * -1.0f).Dot(right) > 0.0f;  // the blow came from the right
				a_st.broken |= rightSide ? 0x200u : 0x100u;
				a_st.damage = std::clamp(was, (std::min)(s.helmetSplitAt, 99.0f), 99.0f);  // 0.24.0: the half stays on until 100
				Cut::Look look = LookOf(a_st, a_victim, a_armor);
				look.splitFresh = true;
				std::vector<Cut::FallenPart> parts;
				Cut::Apply(a_victim, a_armor, look, Cut::kNone, &parts);
				if (!parts.empty())
					Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material), a_armor->GetFormID());
				TellPiece(a_victim, "Split", a_armor->GetName());
				React::OnBroke(a_victim, a_armor, kKindHead, React::Broke::kPart);
				BreakFeel(a_victim, a_armor, KindOfClass(a_st.material), a_centre);
				if (s.debugLog)
					logger::info("ruin: {} / {}: split, the {} half {}", a_victim->GetDisplayFullName(), a_armor->GetName(), rightSide ? "right" : "left",
						parts.empty() ? "could not be taken off" : "falls");
				return true;
			}
			// 1. the parts
			int fell = 0;
			for (int z = 0; z < Cut::kZoneCount; ++z) {
				const std::uint32_t zone = Cut::Bit(z);
				if ((a_st.broken | a_st.solid) & zone)
					continue;
				a_st.broken |= zone;
				const auto blowsWere = a_st.blows;
				std::erase_if(a_st.blows, [&](const Cut::Dent& b) { return Cut::ZoneOfBone(b.bone.c_str()) == zone; });
				std::vector<Cut::FallenPart> parts;
				Cut::Apply(a_victim, a_armor, LookOf(a_st, a_victim, a_armor), zone, &parts);
				if (parts.empty()) {
					a_st.broken &= ~zone;
					a_st.solid |= zone;
					a_st.blows = blowsWere;
					continue;
				}
				a_st.zoneDamage[z] = 100.0f;
				Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material), a_armor->GetFormID());
				++fell;
			}
			// 1b. 0.28.2 (his test of the 0.28.1: "the breastplate itself never came off"): a cuirass of plates (metal, leather) splits
			// down the front; the half on the struck side falls, the back, the straps and the other half stay on
			const char* chest = "";
			if (s.chestSplit && KindOf(a_armor) == kKindBody && a_st.material < 1.5f && !(a_st.broken & (kChestLeft | kChestRight))) {
				auto*              root = a_victim->Get3D(false);
				const RE::NiPoint3 right = root ? RE::NiPoint3(root->world.rotate.entry[0][0], root->world.rotate.entry[1][0], root->world.rotate.entry[2][0]) : RE::NiPoint3(1, 0, 0);
				const bool         rightSide = (a_dir * -1.0f).Dot(right) > 0.0f;
				a_st.broken |= rightSide ? kChestRight : kChestLeft;
				Cut::Look look = LookOf(a_st, a_victim, a_armor);
				look.chestFresh = true;
				std::vector<Cut::FallenPart> parts;
				Cut::Apply(a_victim, a_armor, look, Cut::kNone, &parts);
				if (parts.empty()) {
					a_st.broken &= ~(kChestLeft | kChestRight);
					chest = ", the breastplate could not be split";
				} else {
					Piece::Drop(a_victim, parts, a_centre, a_dir, KindOfClass(a_st.material), a_armor->GetFormID());
					chest = rightSide ? ", the right half of the breastplate falls" : ", the left half of the breastplate falls";
				}
			}
			if (fell == 0 && !(a_st.broken & (kChestLeft | kChestRight)) && Cut::LocalRefused(a_victim, a_armor)) {
				a_st.ruined = false;
				a_st.damage = was;
				if (s.debugLog)
					logger::info("ruin: {} / {}: nothing of it can break where it is worn - it falls whole", a_victim->GetDisplayFullName(), a_armor->GetName());
				return false;
			}
			// 2. the holes: strong blows all around, on the piece only
			int  holes = 0;
			auto at3D = [&](const RE::NiPoint3& a_at) {
				RE::NiAVObject* best = nullptr;
				float           bestD = 18.0f;
				ForEachGeometry(a_victim, a_armor, [&](RE::BSGeometry* g) {
					std::uint32_t nb = 0;
					if (auto skin = Skin(g, nb))
						for (std::uint32_t j = 0; j < nb; ++j)
							if (auto b = skin->bones[j]; b && b->world.translate.GetDistance(a_at) < bestD) {
								bestD = b->world.translate.GetDistance(a_at);
								best = b;
							}
				});
				return best;
			};
			static std::uint32_t draw = 0x2545F491u;
			for (int tries = 0; tries < s.ruinSites * 6 && holes < s.ruinSites; ++tries) {
				draw = draw * 1664525u + 1013904223u;
				const float  a = static_cast<float>((draw >> 8) % 3600) * 0.001745329f;  // all around
				RE::NiPoint3 toward(std::cos(a), std::sin(a), 0.0f);
				RE::NiPoint3 at;
				if (!SpotOnBody(a_victim, toward, KindOf(a_armor) != kKindHead, at) || PieceAt(a_victim, at) != a_armor)
					continue;
				auto bone = at3D(at);
				if (!bone)
					continue;
				const RE::NiPoint3 dir = toward * -1.0f;
				const float        kind = static_cast<float>(holes % 3 == 1 ? 2 : 1) + 1.0f;  // maces, a blade now and then
				for (int k = 0; k < 2; ++k)  // two blows at the same place: one site, a big piece goes
					AddBlow(a_st.blows, { bone->name, bone->world.Invert() * at, bone->world.rotate.Transpose() * dir, s.ruinEnergy, kind }, s.localMaxBlows);
				++holes;
			}
			a_st.dentKey = a_st.freshKey = ++g_dentSerial;
			a_st.struckMs = 0;
			TellPiece(a_victim, "Ruined", a_armor->GetName());
			React::OnBroke(a_victim, a_armor, KindOf(a_armor), React::Broke::kRuin);
			BreakFeel(a_victim, a_armor, KindOfClass(a_st.material), a_centre);
			if (s.debugLog)
				logger::info("ruin: {} / {}: stays on in ruins, {} part(s) fell, {} hole site(s){}", a_victim->GetDisplayFullName(), a_armor->GetName(), fell, holes, chest);
			return true;
		}
	}

	namespace
	{
		std::atomic<std::int64_t> g_blockStartMs{ 0 };
		std::int64_t              NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		// 0.27.8 (his log of the 0.27.7: in a fight of five, the check ran five to ten times a second, 12 to 21 ms each, all on
		// the game's thread): after an ordinary blow it runs at most four times a second; what asked meanwhile is done at the
		// next turn (Render asks again). A part that breaks, comes loose or a piece destroyed is still shown at once
		constexpr std::int64_t kRebuildGapMs = 250;
		std::int64_t           g_lastRebuildMs = 0;

		void RebuildSoon()
		{
			if (NowMs() - g_lastRebuildMs >= kRebuildGapMs)
				Rebuild();
			else
				Render::RequestRefresh();
		}
	}

	void RebuildDue() { RebuildSoon(); }

	bool Counts(RE::Actor* a_actor)
	{
		const int who = Settings::Get().who;
		return a_actor && (who >= 2 || a_actor->IsPlayerRef() || (who == 1 && a_actor->IsPlayerTeammate()));
	}

	void NoteBlockStart() { g_blockStartMs = NowMs(); }

	bool IsPerfectParry(RE::Actor* a_victim)
	{
		const float w = Settings::Get().parryWindow;
		return w > 0.0f && a_victim && a_victim->IsPlayerRef() && NowMs() - g_blockStartMs.load() <= static_cast<std::int64_t>(w * 1000.0f);
	}

	bool SpotOnBody(RE::Actor* a_actor, const RE::NiPoint3& a_toward, bool a_noHead, RE::NiPoint3& o_at, const char** o_part, std::uint32_t* io_draw)
	{
		auto root = a_actor ? a_actor->Get3D(false) : nullptr;
		if (!root)
			return false;
		static std::uint32_t chance = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()) | 1u;
		std::uint32_t&       draw = io_draw ? *io_draw : chance;
		auto at = [&](const char* a_bone, Spots::V& o) {
			auto b = a_bone ? root->GetObjectByName(a_bone) : nullptr;
			if (b)
				o = { b->world.translate.x, b->world.translate.y, b->world.translate.z };
			return b != nullptr;
		};
		const RE::NiMatrix3& r = root->world.rotate;  // the wearer's forward: its own +Y
		const Spots::V       ahead{ r.entry[0][1], r.entry[1][1], r.entry[2][1] };
		const Spots::V       toward{ a_toward.x, a_toward.y, a_toward.z };
		for (int tries = 0; tries < 4; ++tries) {
			const int    k = Spots::PickPart(draw, a_noHead);
			const auto&  p = Spots::kParts[k];
			const int    side = Spots::Unit(draw) < 0.5 ? 0 : 1;
			Spots::V     from, to, before;
			if (!at(p.a[side], from))
				continue;
			if (p.b[side]) {
				if (!at(p.b[side], to))
					continue;
			} else {
				if (!at(p.before[side], before))
					continue;
				to = from + (from - before) * p.extend;
			}
			const double   t = Spots::Unit(draw), spread = Spots::Unit(draw) * 2.0 - 1.0;
			const Spots::V q = Spots::Place(k, from, to, toward, ahead, t, spread);
			o_at = RE::NiPoint3(static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z));
			if (o_part)
				*o_part = p.name;
			return true;
		}
		return false;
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

	namespace
	{
		// 0.32.0 (idea 2): what a creature's blow is like, by its race (a mod's creatures carry the same words in their races' names):
		// 1 claws or teeth (three or four cuts side by side), 2 a crushing weight (a giant's club, a mammoth, a dragon: one wide dent), 0 neither
		int BeastOf(RE::Actor* a_attacker)
		{
			auto* race = a_attacker ? a_attacker->GetRace() : nullptr;
			if (!race || !race->GetFormEditorID())
				return 0;
			std::string id = race->GetFormEditorID();
			std::ranges::transform(id, id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			for (const char* w : { "giant", "mammoth", "dragon", "lurker", "gargoyle", "centurion", "ogre" })
				if (id.find(w) != std::string::npos)
					return 2;
			for (const char* w : { "werewolf", "werebear", "bear", "troll", "sabrecat", "wolf", "spriggan", "hagraven", "horker", "chaurus", "skeever", "riekling" })
				if (id.find(w) != std::string::npos)
					return 1;
			return 0;
		}

		void Struck(const Blow& a_blow);
	}

	// 0.32.0 (idea 2): a creature's blow takes its shape here, then goes on as any blow
	void OnBlow(const Blow& a_given)
	{
		Blow b = a_given;
		if (!b.test && b.attacker && b.weaponKind != 3)
			if (auto* who = RE::TESForm::LookupByID<RE::Actor>(b.attacker); who && who != b.victim) {
				const int beast = BeastOf(who);
				switch (beast) {
				case 1:
					b.weaponKind = 2, b.edge = 0, b.claws = true;
					break;
				case 2:
					b.weaponKind = 1, b.power = !b.blocked, b.force *= 1.3f;  // a power blow's wide dent, and more
					break;
				default:
					break;
				}
				if (beast) {
					static std::unordered_set<RE::FormID> told;
					if (Settings::Get().debugLog && told.insert(who->GetRace()->GetFormID()).second)
						logger::info("blow: {} ({}) strikes as {}", who->GetDisplayFullName(), who->GetRace()->GetFormEditorID(), b.claws ? "claws" : "a crushing weight");
				}
			}
		Struck(b);
	}

	namespace
	{
	void Struck(const Blow& a_blow)
	{
		if (!a_blow.victim || !a_blow.armor || !a_blow.victim->Is3DLoaded())
			return;
		if (!Counts(a_blow.victim))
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
		const bool worn = IsWornPiece(a_blow.victim, a_blow.armor);
		// 0.18.0 (plan 2, point 29; trial): an automaton, or an undead whose armour is part of its skin: marked, never taken apart
		const bool creature = !worn && s.creatures && !a_blow.victim->IsPlayerRef() && !IsBodyObject(a_blow.armor) &&
		                      (a_blow.victim->HasKeywordString("ActorTypeDwarven") || a_blow.victim->HasKeywordString("ActorTypeUndead"));
		if (!worn && !creature) {
			static int told = 0;
			if (s.debugLog && told++ < 20)
				logger::info("blow: {} on {} ignored - not a piece worn from the inventory (a race skin?)", a_blow.armor->GetName(),
					a_blow.victim->GetDisplayFullName());
			return;  // a race skin (creature, werewolf, vampire lord, naked): never worn down, cut or destroyed (step 20)
		}
		if (bool noWear = false; Exclusions::IsExcluded(a_blow.victim, a_blow.armor, &noWear) && noWear)
			return;  // excluded in the INI, wear included (step 18)

		// 0.21.0 (his log: two blows 19 000 units away): a place that is nowhere near its wearer is not one. Somewhere on that piece,
		// on the side the blow came from
		RE::NiPoint3 where = a_blow.position;
		if (auto* root = a_blow.victim->Get3D(false); root && !(where.GetDistance(root->world.translate) < 260.0f)) {
			const RE::NiPoint3 toward = a_blow.direction.Length() > 0.1f ? a_blow.direction * -1.0f : RE::NiPoint3(0, 1, 0);
			for (int tries = 0; tries < 24; ++tries)
				if (RE::NiPoint3 at; SpotOnBody(a_blow.victim, toward, KindOf(a_blow.armor) != kKindHead, at)) {
					where = at;
					if (PieceAt(a_blow.victim, at) == a_blow.armor)
						break;
				}
			Blow moved = a_blow;
			moved.position = where;
			if (where.GetDistance(root->world.translate) < 260.0f)
				OnBlow(moved);
			return;
		}

		// 0.23.0 (his test: "the damage is always at the same places, hardly a dent or a slash"; his log: melee blows 45 to 117 units from the piece they
		// struck): such a place is the weapon's, not the armour's. Every one went to the nearest finger or calf, or showed nothing. The blow
		// lands on that piece, on the side it came from, at about its height
		if (!a_blow.placed && !a_blow.zone) {
			float closest = 1e9f;
			ForEachGeometry(a_blow.victim, a_blow.armor, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				if (auto skin = Skin(g, nb))
					for (std::uint32_t j = 0; j < nb; ++j)
						if (skin->bones[j])
							closest = (std::min)(closest, skin->bones[j]->world.translate.GetDistance(a_blow.position));
			});
			if (closest > 22.0f && closest < 1e8f) {
				RE::NiPoint3 toward = a_blow.direction.Length() > 0.1f ? a_blow.direction * -1.0f : a_blow.position - a_blow.victim->GetPosition();
				toward.z = 0.0f;
				if (toward.Length() < 0.1f)
					toward = RE::NiPoint3(0, 1, 0);
				toward.Unitize();
				Blow  moved = a_blow;
				float bestBy = 1e9f;
				for (int tries = 0, found = 0; tries < 60 && found < 6; ++tries)
					if (RE::NiPoint3 at; SpotOnBody(a_blow.victim, toward, KindOf(a_blow.armor) != kKindHead, at) && PieceAt(a_blow.victim, at) == a_blow.armor) {
						++found;
						if (const float by = std::fabs(at.z - a_blow.position.z); by < bestBy)
							bestBy = by, moved.position = at;
					}
				moved.placed = true;
				if (bestBy < 1e8f) {
					if (s.debugLog)
						logger::info("blow: given {:.0f} units from {} - placed on it", closest, a_blow.armor->GetName());
					OnBlow(moved);
					return;
				}
			}
		}

		// 0.24.0 (his log of the 0.23.0: 121 blows of 150 on the fingers and the toes, 4 on the cuirass): the place given is the weapon's as it meets
		// the body's outline, and the hands and feet are what is nearest to it. Most of those blows land where they would: on the side they came
		// from, by the surface of each part, on the piece worn there. An arrow's place is right; a blocked blow stays on the hands
		if (!a_blow.placed && !a_blow.zone && !a_blow.test && !a_blow.blocked && a_blow.weaponKind != 3) {
			const auto                            kind = KindOf(a_blow.armor);
			static std::mt19937                   rng{ std::random_device{}() };
			std::uniform_real_distribution<float> u(0.0f, 1.0f);
			if ((kind == kKindHands || kind == kKindFeet) && u(rng) < s.spreadBlows) {
				RE::NiPoint3 toward = a_blow.direction.Length() > 0.1f ? a_blow.direction * -1.0f : a_blow.position - a_blow.victim->GetPosition();
				toward.z = 0.0f;
				if (toward.Length() < 0.1f)
					toward = RE::NiPoint3(0, 1, 0);
				toward.Unitize();
				for (int tries = 0; tries < 12; ++tries) {
					RE::NiPoint3 at;
					if (!SpotOnBody(a_blow.victim, toward, false, at))
						break;
					auto* there = PieceAt(a_blow.victim, at);
					if (!there || !IsWornPiece(a_blow.victim, there))
						continue;
					Blow moved = a_blow;
					moved.position = at;
					moved.armor = there;
					moved.placed = true;
					if (s.debugLog)
						logger::info("blow: given to {} - lands on {}", a_blow.armor->GetName(), there->GetName());
					OnBlow(moved);
					return;
				}
			}
		}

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

		Match(a_blow.victim, a_blow.armor);
		auto& st = g_state[{ a_blow.victim->GetFormID(), a_blow.armor->GetFormID() }];
		Tag(st, a_blow.victim, a_blow.armor);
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
		// 0.18.0: the mark follows the weapon. a_blow.direction goes into the armour; the weapon also slid along it
		RE::NiPoint3 slid = a_blow.swing - dir * a_blow.swing.Dot(dir);
		if (a_blow.weaponKind == 3 || slid.Length() < 0.3f)
			slid = RE::NiPoint3();  // an arrow, a thrust, or not known: any line, but always the same (Damage::Sites)
		else
			slid.Unitize();
		h.swingLocal = best->world.rotate.Transpose() * slid;
		h.weapon = std::clamp(a_blow.weaponKind, 0, 3);
		const bool   blade = a_blow.weaponKind == 2;
		const RE::NiPoint3 dirMark = best->world.rotate.Transpose() * (slid.Length() > 0.5f ? dir * (blade ? 0.60f : 0.92f) + slid * (blade ? 0.80f : 0.39f) : dir);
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
			float energy = (a_blow.blocked ? 0.35f : a_blow.power ? 1.7f : 1.0f) * a_blow.force * a_blow.look;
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
				if (!a_blow.blocked)
					energy = (std::max)(energy, s.leastSeen * a_blow.force);  // 0.23.0: skill and level slow the wear; what is seen of a blow never goes to nothing
			}
			// 0.18.0 (his wish: "I would like even more dents"): a plain blow on metal leaves small dents beside it. Put in before
			// it: the last of the list is the blow itself
			if (energy > 0.3f && !a_blow.blocked && a_blow.weaponKind != 3) {  // 0.21.0: leather and cloth too: small cuts
				static std::mt19937                   rng{ std::random_device{}() };
				std::uniform_real_distribution<float> u(-1.0f, 1.0f);
				const bool his = a_blow.victim->IsPlayerRef() || a_blow.victim->IsPlayerTeammate();
				for (int k = 0; k < (his ? s.extraDents : (std::min)(1, s.extraDents)); ++k) {  // 0.25.0: one for the others: a third of the work
					RE::NiPoint3 away(u(rng), u(rng), u(rng));
					away = away - dir * away.Dot(dir);
					if (away.Length() < 0.1f)
						continue;
					away.Unitize();
					AddBlow(st.blows, { h.bone, inv * (a_blow.position + away * (6.5f + 3.0f * u(rng))), h.dirLocal, energy * (st.material < 0.5f ? 0.40f + 0.15f * u(rng) : 0.50f + 0.15f * u(rng)), (st.material < 0.5f ? blade && k % 2 == 0 : blade || k == 0) ? 3.0f : 2.0f }, s.localMaxBlows);  // 0.23.0: a blade slashes metal too; 0.24.0: a mace on leather or fur: one cut, the rest bruises
				}
			}
			// 0.32.0 (idea 2): claws rake: two or three more cuts beside the first, a finger apart, across the way the paw went
			if (energy > 0.01f && a_blow.claws) {
				RE::NiPoint3 across = dir.Cross(slid.Length() > 0.5f ? slid : RE::NiPoint3(0, 0, 1));
				if (across.Length() > 0.1f) {
					across.Unitize();
					static std::mt19937 rng{ std::random_device{}() };
					const int more = 2 + static_cast<int>(rng() % 2);
					for (int k = 1; k <= more; ++k) {
						const float off = (k % 2 ? 1.0f : -1.0f) * 1.6f * static_cast<float>((k + 1) / 2);
						AddBlow(st.blows, { h.bone, inv * (a_blow.position + across * off), dirMark, energy * (0.75f + 0.05f * static_cast<float>(k)), 3.0f }, s.localMaxBlows);
					}
				}
			}
			if (energy > 0.01f) {
				AddBlow(st.blows, { h.bone, h.local, dirMark, energy, static_cast<float>(std::clamp(a_blow.weaponKind, 0, 3) + 1) + (a_blow.weaponKind == 2 ? 0.2f * static_cast<float>(std::clamp(a_blow.edge, 0, 2)) : 0.0f) }, s.localMaxBlows);
				st.dentKey = ++g_dentSerial;
				st.freshKey = st.dentKey;
				st.struckMs = NowMs();
			}
		}
		while (st.hits.size() > 8) {
			st.hits.pop_front();
			st.wear += 0.02f;
		}
		st.wear = (std::min)(1.0f, st.wear + s.wearPerHit * (a_blow.power ? s.powerMult : 1.0f) * (a_blow.blocked ? s.blockedMult : 1.0f));

		// the part of that zone (pauldron, arm plates, tasset, leg plates; left or right)
		const std::uint32_t zone = a_blow.zone ? a_blow.zone : bestShoulder && bestShoulderD <= 15.0f ? Cut::ZoneOfBone(bestShoulder->name.c_str()) : Cut::kNone;
		const int           z = Cut::Index(zone);
		bool                loose = false;  // 0.14.0: a strap has just given
		const std::uint32_t brokenBefore = st.broken;  // 0.27.8: a part broken by this blow is shown at once
		if (z >= 0 && !creature && !((st.broken | st.solid) & zone)) {
			const float before = st.zoneDamage[z];
			st.zoneDamage[z] = (std::min)(100.0f,
				st.zoneDamage[z] + s.zoneDamagePerHit * (s.localDamage ? s.localZoneMult : 1.0f) * (a_blow.power ? s.powerMult : 1.0f) * (a_blow.blocked ? s.blockedMult : 1.0f) * (a_blow.test ? 1.0f : EnemyMult(a_blow.victim)) * a_blow.force);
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
					Piece::Drop(a_blow.victim, parts, centre, dir, KindOfClass(st.material), a_blow.armor->GetFormID());
					TellPiece(a_blow.victim, "BrokenOff", Text::Zone(z));
					React::OnBroke(a_blow.victim, a_blow.armor, KindOf(a_blow.armor), React::Broke::kPart, z);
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
		st.damage = (std::min)(100.0f, st.damage + PieceDamage(a_blow.victim, a_blow.armor, st.material, a_blow.power, a_blow.blocked, a_blow.weaponKind) * a_blow.force);
		if (s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(a_blow.armor))
			st.damage = (std::min)(st.damage, 99.0f);  // step 13: a legendary piece is never destroyed
		if (creature)
			st.damage = (std::min)(st.damage, 99.0f);
		// tears (cloth, leather) once worn enough; a chip each time the damage passes a step
		const auto cap = static_cast<std::size_t>((std::max)(1, s.maxDents));
		if (s.tears && !s.localDamage && st.material >= 0.5f && st.damage >= s.tearFrom && !a_blow.blocked && Cut::CanTear(a_blow.armor)) {
			st.tears.push_back({ h.bone, h.local, h.dirLocal, 1.0f,
				s.tearRadius * (1.0f + st.damage / 100.0f) * (a_blow.weaponKind == 3 ? s.pierceTearSize : 1.0f) });
			while (st.tears.size() > cap)
				st.tears.erase(st.tears.begin());
			st.dentKey = ++g_dentSerial;
		}
		if (s.chips && !creature && s.chipEvery > 0.0f && static_cast<int>(st.damage / s.chipEvery) > static_cast<int>(before / s.chipEvery) && st.damage < 100.0f) {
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
				Piece::Drop(a_blow.victim, bits, a_blow.position, dir, KindOfClass(st.material), a_blow.armor->GetFormID());
				TellPiece(a_blow.victim, "Chipped", a_blow.armor->GetName());
				BreakFeel(a_blow.victim, a_blow.armor, KindOfClass(st.material), a_blow.position);
			} else {
				st.chips.pop_back();  // nothing small near the blow: no chip kept (keeps the list for real ones)
			}
			if (s.debugLog)
				logger::info("chip: {} / {}: {}", a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(), off ? "a piece came off" : "nothing small there");
		}
		// 0.17.3 (plan 2, point 31, step 1): does the worn copy already carry a number of its own (ExtraUniqueID)? Once per piece and
		// session, the player's only: it says whether a state per copy (two identical swords, a looted piece) can lean on it
		if (a_blow.victim->IsPlayerRef()) {
			static std::unordered_set<RE::FormID> seen;
			if (seen.insert(a_blow.armor->GetFormID()).second) {
				auto* list = ListOf(a_blow.victim, a_blow.armor);
				auto* id = list ? list->GetByType<RE::ExtraUniqueID>() : nullptr;
				logger::info("instance: {}: {}", a_blow.armor->GetName(),
					!list ? "no extra data on the worn copy" : id ? std::format("number {} (base {:08X})", id->uniqueID, id->baseID) : std::string("extra data, no number of its own"));
			}
		}
		// 0.17.0 (plan 2, point 47): under a helmet, are the hairs still loaded (only hidden), or gone? Once per person and session:
		// it says which way a split helmet can show them again
		if (KindOf(a_blow.armor) == kKindHead) {
			static std::unordered_set<RE::FormID> told;
			if (told.insert(a_blow.victim->GetFormID()).second) {
				auto* hair = a_blow.victim->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kHair);
				logger::info("hair: {} under {}: {}", a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(),
					!hair                                              ? "absent (not loaded with the helmet on)" :
					hair->GetAppCulled()                               ? "loaded, hidden (culled)" :
					hair->GetFlags().any(RE::NiAVObject::Flag::kHidden) ? "loaded, hidden (flag)" :
																		  "loaded and shown");
			}
		}
		if (s.debugLog)
			logger::info("blow ({}): {} / {} [{}] bone '{}' at {:.1f} u, piece {:.0f}, wear {:.2f}, hits {}{}{}, swing {}", a_blow.source,
				a_blow.victim->GetDisplayFullName(), a_blow.armor->GetName(), MaterialName(st.material), best->name.c_str(), bestD, st.damage,
				st.wear, st.hits.size(), a_blow.power ? ", power" : "", a_blow.blocked ? ", blocked" : "",
				slid.Length() > 0.5f ? std::format("({:.2f} {:.2f} {:.2f}) {}", slid.x, slid.y, slid.z, a_blow.swingHow) : std::format("none ({})", a_blow.swingHow));
		if (before < 50.0f && st.damage >= 50.0f && st.damage < 100.0f)
			TellPiece(a_blow.victim, "Damaged", a_blow.armor->GetName());
		// 0.32.0 (idea 12): a warning before it gives, for the player's and the followers' pieces only
		if (s.creakAt > 0.0f && before < s.creakAt && st.damage >= s.creakAt && st.damage < 100.0f && !st.destroyed &&
			(a_blow.victim->IsPlayerRef() || a_blow.victim->IsPlayerTeammate()))
			Feel::Play(Feel::Event::kCreak, KindOfClass(st.material), best->world.translate);
		if (Gives(a_blow.victim, a_blow.armor, st))
			Destroy(a_blow.victim, a_blow.armor, st, best->world.translate, dir);
		const auto victim = a_blow.victim;
		const auto armor = a_blow.armor;
		const bool destroyed = st.destroyed;
		if (loose || destroyed || st.broken != brokenBefore)
			Rebuild();  // st may be gone after it
		else
			RebuildSoon();  // 0.27.8
		if (loose && !destroyed && (Cut::Hanging(victim, armor) & zone)) {
			TellPiece(victim, "Loose", Text::Zone(z));
			Feel::Play(Feel::Event::kBreak, Material::kLeather, bestShoulder ? bestShoulder->world.translate : a_blow.position);
		}
	}
	}  // namespace (Struck)

	namespace
	{
		bool Rusts(RE::TESObjectARMO* a_armor);  // below

		// 0.19.0 (his question: "steel may be a conductor?" - it is): how much a piece suffers from each element, by what it is
		// made of. a_weapon: 4 fire, 5 frost, 6 lightning, 7 acid and poison, 8 decay. Its material keyword says it; a metal
		// with none counts as steel
		float ShareOf(RE::TESObjectARMO* a_armor, int a_weapon)
		{
			struct Row
			{
				std::string_view word;
				float            by[5];  // fire, frost, lightning, acid, decay
			};
			static constexpr Row kRows[]{
				{ "stalhrim", { 2.0f, 0.1f, 0.6f, 0.7f, 0.5f } },     // ice that never melts, but for magic fire
				{ "daedric", { 0.25f, 0.6f, 0.7f, 0.3f, 0.2f } }, { "ebony", { 0.5f, 0.7f, 0.5f, 0.4f, 0.4f } }, { "glass", { 1.2f, 1.6f, 0.3f, 0.3f, 0.6f } },
				{ "dragonplate", { 0.35f, 0.8f, 0.3f, 0.5f, 0.7f } }, { "dragonscale", { 0.35f, 0.9f, 0.3f, 0.6f, 0.8f } }, { "bonemold", { 0.9f, 1.4f, 0.35f, 1.1f, 1.1f } },
				{ "chitin", { 1.1f, 1.4f, 0.35f, 0.9f, 1.0f } }, { "dwarven", { 0.6f, 0.9f, 1.7f, 0.7f, 0.4f } }, { "orcish", { 0.7f, 0.9f, 1.1f, 0.8f, 0.6f } },
				{ "elven", { 1.2f, 1.0f, 1.4f, 0.9f, 0.6f } }, { "silver", { 1.4f, 0.9f, 1.8f, 0.9f, 0.7f } }, { "ironbanded", { 1.0f, 1.1f, 1.3f, 1.5f, 0.8f } },
				{ "iron", { 1.0f, 1.1f, 1.3f, 1.5f, 0.8f } }, { "steel", { 0.9f, 1.0f, 1.35f, 1.2f, 0.7f } }, { "hide", { 1.1f, 0.7f, 0.5f, 1.2f, 1.3f } },
				{ "studded", { 1.0f, 0.8f, 0.8f, 1.2f, 1.2f } }, { "leather", { 1.0f, 0.7f, 0.4f, 1.2f, 1.3f } }, { "scaled", { 0.9f, 1.0f, 1.1f, 1.1f, 0.9f } } };
			if (!Settings::Get().elementByMaterial || a_weapon < 4 || a_weapon > 8)
				return 1.0f;
			static std::unordered_map<RE::FormID, const Row*> known;  // main thread
			auto [it, fresh] = known.try_emplace(a_armor->GetFormID(), nullptr);
			if (fresh) {
				std::string words;
				a_armor->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
					std::string id = a_kw ? a_kw->GetFormEditorID() : "";
					std::ranges::transform(id, id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					if (id.find("material") != std::string::npos)
						words += id + " ";
					return RE::BSContainer::ForEachResult::kContinue;
				});
				for (auto& r : kRows)
					if (!it->second && words.find(r.word) != std::string::npos)
						it->second = &r;
			}
			if (it->second)
				return it->second->by[a_weapon - 4];
			const float m = MaterialOf(a_armor);
			static constexpr float kPlain[3][5]{ { 0.9f, 1.0f, 1.35f, 1.2f, 0.7f }, { 1.0f, 0.7f, 0.4f, 1.2f, 1.3f }, { 1.2f, 0.4f, 0.4f, 1.2f, 1.3f } };
			return kPlain[m < 0.5f ? 0 : m < 1.5f ? 1 : 2][a_weapon - 4];
		}

		float ForceOf(int a_element)
		{
			const auto& s = Settings::Get();
			switch (a_element) {
			case Element::kFire:
			case Element::kSun:
				return s.fireForce;
			case Element::kFrost:
				return s.frostForce;
			case Element::kShock:
				return s.shockForce;
			case Element::kAcid:
			case Element::kPoison:
			case Element::kShadow:
				return s.corrosionForce;
			default:
				return s.otherForce;
			}
		}

		const char* ElementName(int a_element)
		{
			for (auto& [n, k] : Element::kNames)
				if (k == a_element)
					return n.data();
			return "?";
		}

		// what each element takes off the piece as a whole: fire, frost, lightning, acid, decay on metal, leather, cloth
		constexpr float kEats[5][3]{ { 0.5f, 1.1f, 2.2f }, { 0.6f, 0.4f, 0.2f }, { 0.6f, 0.4f, 0.4f }, { 1.6f, 1.4f, 1.4f }, { 0.2f, 1.0f, 1.2f } };

		// a mark of a_weapon at a_at on a piece; one held on a place makes the same mark grow
		void Brand(PieceState& a_st, const Cut::Dent& a_b)
		{
			const auto near_ = std::ranges::find_if(a_st.blows, [&](auto& o) { return o.bone == a_b.bone && o.radius == a_b.radius && o.local.GetDistance(a_b.local) < 6.0f; });  // 4 up to the 0.20.0: flames left sixty faint marks and no deep one
			if (near_ != a_st.blows.end())
				near_->strength = (std::min)(30.0f, near_->strength + a_b.strength);
			else
				AddBlow(a_st.blows, a_b, Settings::Get().localMaxBlows);
			a_st.dentKey = ++g_dentSerial;
		}

		// 0.19.0: a spell caught on a raised shield: the shield takes it. False: no shield up, or not from the front
		bool OnShieldElement(RE::Actor* a_victim, int a_element, const Element::Deed& a_deed, float a_energy, const RE::NiPoint3& a_dir)
		{
			auto held = a_victim->IsBlocking() ? a_victim->GetEquippedObject(true) : nullptr;
			auto armor = held ? held->As<RE::TESObjectARMO>() : nullptr;
			auto root = armor && KindOf(armor) == kKindShield ? a_victim->Get3D(false) : nullptr;
			if (!root)
				return false;
			const RE::NiPoint3 ahead(root->world.rotate.entry[0][1], root->world.rotate.entry[1][1], root->world.rotate.entry[2][1]);
			if (ahead.Dot(a_dir) > -0.35f)
				return false;
			auto* at3D = Rigid::RootOf(a_victim, armor, false);
			static std::mt19937                   rng{ std::random_device{}() };
			std::uniform_real_distribution<float> u(-1.0f, 1.0f);
			const auto&                           s = Settings::Get();
			if (a_deed.weapon <= 2) {
				RE::NiPoint3 at = at3D ? at3D->worldBound.center : a_victim->GetPosition();
				at += RE::NiPoint3(u(rng), u(rng), u(rng)) * 6.0f;
				OnShieldBlock(a_victim, a_energy * a_deed.force > 1.6f, a_dir, at3D ? &at : nullptr, a_deed.weapon);
				return true;
			}
			Match(a_victim, armor);
			auto& st = g_state[{ a_victim->GetFormID(), armor->GetFormID() }];
			Tag(st, a_victim, armor);
			if (st.destroyed)
				return true;
			if (st.damage == 0.0f && st.hits.empty())
				st.material = MaterialOf(armor);
			const float ward = WardOf(a_victim, armor, a_element, st.damage) * (EnchantmentOf(a_victim, armor) ? 1.0f - s.enchantSturdier : 1.0f);
			const float force = a_energy * a_deed.force * ForceOf(a_element) * ShareOf(armor, a_deed.weapon) * ward * EnemyMult(a_victim) *
			                    (s.legendary && Exclusions::IsLegendary(armor) ? s.legendaryWearMult : 1.0f);
			if (force <= 0.02f)
				return true;
			Cut::Dent b;
			bool      placed = false;
			if (at3D) {
				const RE::NiPoint3 at = at3D->worldBound.center + RE::NiPoint3(u(rng), u(rng), u(rng)) * (at3D->worldBound.radius * 0.45f);
				RE::NiAVObject*    bone = nullptr;
				float              bestD = 60.0f;
				ForEachGeometry(a_victim, armor, [&](RE::BSGeometry* g) {
					std::uint32_t nb = 0;
					if (auto skin = Skin(g, nb))
						for (std::uint32_t j = 0; j < nb; ++j)
							if (auto* k = skin->bones[j]; k && k->world.translate.GetDistance(at) < bestD)
								bestD = k->world.translate.GetDistance(at), bone = k;
				});
				if (bone) {
					b = { bone->name, bone->world.Invert() * at, bone->world.rotate.Transpose() * a_dir, 1.0f, 1.0f };
					placed = true;
				} else {
					placed = Rigid::ToFrame(at3D, at, a_dir, b);
				}
			}
			if (placed) {
				b.strength = force * s.elementMarks;
				b.radius = static_cast<float>(a_deed.weapon + 1);
				Brand(st, b);
				st.freshKey = st.dentKey;
			}
			const float before = st.damage;
			const int   cls = st.material < 0.5f ? 0 : st.material < 1.5f ? 1 : 2;
			st.damage = (std::min)(s.spellsDestroy ? 100.0f : 99.0f, st.damage + s.elementWear * force * kEats[a_deed.weapon - 4][cls]);
			if (s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(armor))
				st.damage = (std::min)(st.damage, 99.0f);
			if (s.debugLog)
				logger::info("spell: {} caught on {} / {}: force {:.2f}, shield {:.1f}", ElementName(a_element), a_victim->GetDisplayFullName(), armor->GetName(), force, st.damage);
			if (before < 50.0f && st.damage >= 50.0f && st.damage < 100.0f)
				TellPiece(a_victim, "Damaged", armor->GetName());
			if (st.damage >= 100.0f && s.destroyPieces)
				Destroy(a_victim, armor, st, a_victim->GetPosition(), a_dir);
			st.destroyed ? Rebuild() : RebuildSoon();  // 0.27.8
			return true;
		}
	}

	void OnElement(RE::Actor* a_victim, RE::Actor* a_caster, int a_element, float a_magnitude)
	{
		const auto& s = Settings::Get();
		if (!s.spells || !a_victim || a_element < Element::kFire || a_element >= Element::kCount || a_caster == a_victim || !a_victim->Is3DLoaded() || a_victim->IsDead() || !Counts(a_victim))
			return;
		// flames and breaths come many times a second: one mark every third of a second at most
		static std::map<std::pair<RE::FormID, int>, std::int64_t> last;
		if (auto& t = last[{ a_victim->GetFormID(), a_element }]; NowMs() - t < (a_element == Element::kStone ? 800 : 330))
			return;
		else
			t = NowMs();
		if (last.size() > 256)
			last.clear();
		if (!a_victim->Get3D(false))
			return;
		static std::mt19937                   rng{ std::random_device{}() };
		std::uniform_real_distribution<float> u(-1.0f, 1.0f);
		const bool                            dragon = a_caster && a_caster->HasKeywordString("ActorTypeDragon");
		RE::NiPoint3                          dir(u(rng), u(rng), -0.2f);
		if (a_caster)
			dir = a_victim->GetPosition() - a_caster->GetPosition();
		React::OnElement(a_victim, a_element, dragon);
		dir.z *= 0.5f;
		if (dir.Length() < 1.0f)
			dir = RE::NiPoint3(0.0f, 1.0f, 0.0f);
		dir.Unitize();
		const float        energy = std::clamp(a_magnitude / 30.0f, 0.3f, 3.2f);
		const auto         deed = Element::DeedOf(a_element);
		if (OnShieldElement(a_victim, a_element, deed, energy, dir))
			return;
		// 0.21.0 (his wish: weapons that rust, melt and break under the spells they stop): no shield, a weapon raised towards it. It takes
		// the spell; half of it still gets to the armour
		float past = 1.0f;
		if (s.weaponSpells && deed.weapon >= 4 && a_victim->IsBlocking())
			if (auto* root = a_victim->Get3D(false); RE::NiPoint3(root->world.rotate.entry[0][1], root->world.rotate.entry[1][1], root->world.rotate.entry[2][1]).Dot(dir) < -0.35f)
				if (Weapons::OnElement(a_victim, deed.weapon, energy * deed.force * ForceOf(a_element)))
					past = 0.5f;
		bool               any = false;
		for (int k = 0; k < (dragon ? 3 : 1); ++k) {
			// the game does not say where a spell lands on the body: 0.17.0, anywhere on the side turned to the caster, by the
			// surface of each part (before: the trunk only)
			RE::NiPoint3 at;
			if (!SpotOnBody(a_victim, dir * -1.0f, false, at))
				return;
			auto               armor = PieceAt(a_victim, at);
			if (!armor || !IsWornPiece(a_victim, armor) || IsHairOrJewellery(armor))
				continue;
			if (deed.weapon <= 2) {  // 0.15.1: a rock, a mace's blow; 0.19.0: arcane force, wind (a blade's), water
				Blow b;
				b.victim = a_victim;
				b.armor = armor;
				b.position = at - dir * 8.0f;
				b.direction = dir;
				b.power = a_magnitude >= 60.0f;
				b.force = deed.force * ForceOf(a_element);
				// 0.20.1 (his wish: the abstract spells of his mods too): how strong the spell is counts, as for fire; it did not
				b.look = s.elementMarks * std::clamp(std::sqrt(energy), 0.7f, 1.6f);
				b.weaponKind = deed.weapon;
				b.source = ElementName(a_element);
				if (deed.weapon == 2)
					b.swing = RE::NiPoint3(dir.y, -dir.x, 0.35f * u(rng));  // blades of air come across
				if (b.force <= 0.02f)
					return;
				if (a_element == Element::kWater)
					if (auto it = g_state.find({ a_victim->GetFormID(), armor->GetFormID() }); it != g_state.end() && it->second.material < 0.5f && s.rust && Rusts(armor))
						it->second.rust = (std::min)(1.0f, it->second.rust + 0.03f * energy * s.rustRate);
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
			Match(a_victim, armor);
			auto& st = g_state[{ a_victim->GetFormID(), armor->GetFormID() }];
			Tag(st, a_victim, armor);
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
			const float force = past * energy * deed.force * ForceOf(a_element) * ShareOf(armor, deed.weapon) * legend * ward * EnemyMult(a_victim);
			if (ward < 0.5f || force < 0.15f)
				;  // not enough of it to heat or freeze the piece
			else if (deed.weapon == 4)
				st.hotMs = NowMs() + 10000, st.coldMs = 0;
			else if (deed.weapon == 5)
				st.coldMs = NowMs() + 10000, st.hotMs = 0;
			const float before = st.damage;
			st.damage = (std::min)(s.spellsDestroy ? 100.0f : 99.0f, st.damage + s.elementWear * force * kEats[deed.weapon - 4][cls]);
			if (s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(armor))
				st.damage = (std::min)(st.damage, 99.0f);
			if (before < 50.0f && st.damage >= 50.0f && st.damage < 100.0f)
				TellPiece(a_victim, "Damaged", armor->GetName());
			Brand(st, { best->name, best->world.Invert() * at, best->world.rotate.Transpose() * dir, force * s.elementMarks, static_cast<float>(deed.weapon + 1) });
			// 0.24.0 (his wish: acid leaves rust too): around each of its places (Wear.hlsli), and the metals that rust do so a little all over
			if (deed.weapon == 7 && st.material < 0.5f && s.rust && Rusts(armor))
				st.rust = (std::min)(0.8f, (std::max)(st.rust, 0.10f) + 0.03f * force);
			// lightning runs through a metal that carries it: it comes out elsewhere on the piece, weaker
			if (deed.weapon == 6 && st.material < 0.5f && ShareOf(armor, 6) >= 1.1f)
				for (int more = 0, tries = 0; more < 2 && tries < 12; ++tries) {
					RE::NiPoint3 out;
					if (!SpotOnBody(a_victim, RE::NiPoint3(u(rng), u(rng), 0.0f), false, out) || PieceAt(a_victim, out) != armor || out.GetDistance(at) < 8.0f)
						continue;
					RE::NiAVObject* bone = nullptr;
					float           d = 30.0f;
					ForEachGeometry(a_victim, armor, [&](RE::BSGeometry* g) {
						std::uint32_t nb = 0;
						if (auto skin = Skin(g, nb))
							for (std::uint32_t j = 0; j < nb; ++j)
								if (auto* q = skin->bones[j]; q && q->world.translate.GetDistance(out) < d)
									d = q->world.translate.GetDistance(out), bone = q;
					});
					if (!bone)
						continue;
					Brand(st, { bone->name, bone->world.Invert() * out, bone->world.rotate.Transpose() * dir, force * 0.45f * s.elementMarks, 7.0f });
					++more;
				}
			any = true;
			if (s.debugLog)
				logger::info("spell: {} on {} / {}: force {:.2f} (material x{:.2f}), piece {:.1f}", ElementName(a_element), a_victim->GetDisplayFullName(), armor->GetName(), force,
					ShareOf(armor, deed.weapon), st.damage);
			if (Gives(a_victim, armor, st)) {
				Destroy(a_victim, armor, st, best->world.translate, dir);
				break;
			}
		}
		// 0.23.0: flames strike three times a second: shown at most twice a second; the check of every second sees to the rest
		static std::int64_t shownMs = 0;
		if (any && NowMs() - shownMs > 450) {
			shownMs = NowMs();
			Rebuild();
		}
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
			Piece::Drop(actor, parts, at, dir * -0.5f, info.fellOf, a_armor);  // out of the armour, not through it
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
		if (info.gone >= s.localMaxGone && IsWornPiece(actor, armor) && !st.ruined && s.destroyPieces && !never && (KindOf(armor) != kKindBody || s.destroyBody)) {
			st.damage = 100.0f;
			Destroy(actor, armor, st, at, dir);
		}
		st.destroyed ? Rebuild() : RebuildSoon();  // 0.27.8: a worked-out blow
	}

	// step 22: "Iron Cuirass (damaged)" / "(destroyed)" on the item itself (its instance), the player's and followers'
	// pieces; the name goes back at the repair. A name the item already had (one the player gave, a custom enchantment) is
	// never touched. Off by default: the name is kept in the save, and would stay if the mod were removed.
	namespace
	{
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

	// 0.23.0 (his test of the 0.22.0: "(damaged)" stayed on repaired pieces, and after a new start): each copy carried is looked at, worn or not.
	// The game keeps our name in the save: one of ours is known by its words, not only by what this session renamed
	void SyncNames()
	{
		const auto&          s = Settings::Get();
		std::set<RE::FormID> who{ 0x14 };
		for (auto& [key, st] : g_state)
			who.insert(key.first);
		for (auto id : who) {
			auto actor = RE::TESForm::LookupByID<RE::Actor>(id);
			auto inv = actor && Keep(actor) ? actor->GetInventoryChanges() : nullptr;
			if (!inv || !inv->entryList)
				continue;
			for (auto* entry : *inv->entryList) {
				auto* armor = entry && entry->object && entry->extraLists ? entry->object->As<RE::TESObjectARMO>() : nullptr;
				if (!armor)
					continue;
				const std::string plain = armor->GetName() ? armor->GetName() : "";
				const std::string ours[2]{ Text::F("NameDamaged", plain), Text::F("NameDestroyed", plain) };
				for (auto* list : *entry->extraLists) {
					if (!list)
						continue;
					const auto        copy = Copies::Of(list);
					const PieceState* st = nullptr;
					if (auto it = g_state.find({ id, armor->GetFormID() }); it != g_state.end() && (copy ? it->second.copy == copy : list->HasType(RE::ExtraDataType::kWorn) || list->HasType(RE::ExtraDataType::kWornLeft)))
						st = &it->second;
					else if (auto k = copy ? g_bag.bag.find(copy) : g_bag.bag.end(); k != g_bag.bag.end() && k->second.form == armor->GetFormID())
						st = &k->second.state;
					// 0.27.1 (his test: a holed cuirass named as new; it was under 50): "(damaged)" from 10, what Improve would mend first (Smith.cpp)
					const std::string want = !s.showStateInName || !st ? "" : st->destroyed || st->ruined ? ours[1] : st->damage >= 10.0f ? ours[0] : "";
					auto*             text = list->GetByType<RE::ExtraTextDisplayData>();
					const std::string_view now = text && text->displayName.c_str() ? text->displayName.c_str() : "";
					// "Iron Helmet (damaged)", and what the game's tempering adds after it: " (Fine)"
					const bool mine = !plain.empty() && std::ranges::any_of(ours, [&](auto& n) { return now.starts_with(n); });
					if (want.empty()) {
						if (mine)
							list->RemoveByType(RE::ExtraDataType::kTextDisplayData);  // back to the piece's own name
					} else if (!now.starts_with(want) && (!text || now.empty() || mine || now.starts_with(plain + " ("))) {
						if (text)
							list->RemoveByType(RE::ExtraDataType::kTextDisplayData);
						list->SetOverrideName(want.c_str());
					}
				}
			}
		}
	}

	namespace
	{
		// 0.18.0 (plan 2, point 12): the metals that rust. What has no known material counts as iron
		bool Rusts(RE::TESObjectARMO* a_armor)
		{
			bool ok = true;
			a_armor->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
				const std::string_view id = a_kw ? a_kw->GetFormEditorID() : "";
				for (auto k : { "Ebony"sv, "Daedric"sv, "Dragon"sv, "Dwarven"sv, "Orcish"sv, "Elven"sv, "Glass"sv, "Stalhrim"sv, "Silver"sv, "Chitin"sv, "Bonemold"sv, "Gold"sv })
					if (id.find("Material") != std::string_view::npos && id.find(k) != std::string_view::npos)
						ok = false;
				return ok ? RE::BSContainer::ForEachResult::kContinue : RE::BSContainer::ForEachResult::kStop;
			});
			return ok;
		}

		void Rusting()
		{
			static auto  last = std::chrono::steady_clock::now();
			const auto   now = std::chrono::steady_clock::now();
			const float  dt = std::chrono::duration<float>(now - last).count();
			if (dt < 0.9f)
				return;
			last = now;
			const auto& s = Settings::Get();
			auto*       ui = RE::UI::GetSingleton();
			if (!s.rust || s.rustRate <= 0.0f || (ui && ui->GameIsPaused()))
				return;
			auto*      sky = RE::Sky::GetSingleton();
			const bool rain = sky && sky->currentWeather && sky->currentWeatherPct > 0.5f && sky->currentWeather->data.flags.any(RE::TESWeather::WeatherDataFlag::kRainy);
			std::unordered_map<RE::FormID, float> wet;  // per person: how fast (a second's share of the whole)
			int                                   can = 0;   // 0.27.1 (his test: "rust does nothing"; nothing in his log): pieces rusting now
			for (auto& [key, st] : g_state) {
				// 0.27.2 (his log: "it rains - 0 piece(s) can rust", everything mended just before): a whole piece rusts too, at about a third of the speed
				if (st.material >= 0.5f || st.destroyed || st.rust >= 1.0f)
					continue;
				auto actor = RE::TESForm::LookupByID<RE::Actor>(key.first);
				if (!actor || !Keep(actor) || !actor->Is3DLoaded())
					continue;
				auto [it, fresh] = wet.try_emplace(key.first, 0.0f);
				if (fresh) {
					auto* cell = actor->GetParentCell();
					it->second = actor->AsActorState()->IsSwimming() ? 1.0f / 600.0f : rain && cell && cell->IsExteriorCell() ? 1.0f / 2400.0f : 0.0f;
				}
				if (it->second <= 0.0f)
					continue;
				auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
				if (!armor || !IsWornPiece(actor, armor) || !Rusts(armor))
					continue;
				++can;
				const float was = st.rust;
				st.rust = (std::min)(1.0f, st.rust + it->second * (std::min)(dt, 3.0f) * s.rustRate * (0.35f + 0.65f * st.damage / 100.0f) * (EnchantmentOf(actor, armor) ? 0.5f : 1.0f));
				if (s.debugLog && static_cast<int>(was * 10.0f) != static_cast<int>(st.rust * 10.0f))
					logger::info("rust: {} / {}: {:.0f} %", actor->GetDisplayFullName(), armor->GetName(), st.rust * 100.0f);
			}
			// once at each start of rain: whether anything can rust (iron and steel only, worn, outside; leather and the other metals never)
			static bool raining = false;
			if (rain != raining) {
				raining = rain;
				if (rain)
					logger::info("rust: it rains - {} piece(s) worn by you and your followers can rust now", can);
			}
		}
	}

	std::vector<std::pair<RE::TESObjectARMO*, float>> WornWear(RE::Actor* a_actor)
	{
		std::vector<std::pair<RE::TESObjectARMO*, float>> out;
		if (a_actor)
			for (auto& [key, st] : g_state)
				if (key.first == a_actor->GetFormID() && st.damage > 0.0f)
					if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second); armor && IsWornPiece(a_actor, armor))
						out.emplace_back(armor, st.damage);
		return out;
	}

	// 0.18.0 (plan 2, point 26): a piece lying on the ground is picked up; [Repair] iSalvagePieces of them give one unit of what
	// the armour or weapon is made of (its recipe's material). No object of ours in the game, no .esp: what is gathered but not
	// yet a whole unit is counted until the game is closed
	bool Salvage()
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!s.salvage || !player || player->IsInCombat() || !player->Is3DLoaded())
			return false;
		const float  h = player->GetAngleZ();
		RE::FormID   of = 0;
		int          kind = -1;
		if (!Piece::PickUp(player->GetPosition(), { std::sin(h), std::cos(h), 0.0f }, 150.0f, of, kind))
			return false;
		auto* item = RE::TESForm::LookupByID(of);
		const auto [mat, per] = MaterialOfItem(item);
		if (!mat) {
			RE::SendHUDMessage::ShowHUDMessage(Text::GetOr("SalvageNothing", "Nothing to be made of this piece").c_str());
			return true;
		}
		static std::map<RE::FormID, int> gathered;
		int&                             n = gathered[mat->GetFormID()];
		const std::string                name = mat->GetName();
		if (++n >= (std::max)(1, s.salvagePieces)) {
			n = 0;
			player->AddObjectToContainer(mat, nullptr, 1, nullptr);
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SalvageUnit", name).c_str());
		} else {
			const int need = s.salvagePieces;
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SalvagePiece", name, n, need).c_str());
		}
		logger::info("salvage: a piece of {} picked up ({})", item && item->GetName() ? item->GetName() : "?", name);
		return true;
	}

	namespace
	{
		// 0.27.8 (his log of the 0.27.7: the check took 16 to 20 ms of the game's thread, after every blow): where it goes,
		// step by step, for the log
		struct Laps
		{
			std::chrono::steady_clock::time_point        t = std::chrono::steady_clock::now();
			std::vector<std::pair<const char*, double>> v;
			void operator()(const char* a_name)
			{
				const auto now = std::chrono::steady_clock::now();
				const double ms = std::chrono::duration<double, std::milli>(now - t).count();
				t = now;
				for (auto& [n, sum] : v)
					if (std::strcmp(n, a_name) == 0) {
						sum += ms;
						return;
					}
				v.emplace_back(a_name, ms);
			}
			std::string Most(std::size_t a_count)
			{
				std::ranges::sort(v, [](const auto& a, const auto& b) { return a.second > b.second; });
				std::string out;
				for (std::size_t i = 0; i < v.size() && i < a_count; ++i)
					out += std::format("{}{} {:.1f}", i ? ", " : "", v[i].first, v[i].second);
				return out;
			}
		};

		// 0.33.0 (a player's wish): some bandits and Forsworn come with armour that has already seen fights: marks, holes, now and then a part missing,
		// never in ruins. The same person is always the same (drawn from their number), whether one goes away and comes back. One person per check
		std::unordered_set<RE::FormID> g_worn;  // looked at since their 3D is there

		void WornBefore()
		{
			const auto& s = Settings::Get();
			if (s.preWornChance <= 0 || Watch::Strained())
				return;
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* pl = RE::ProcessLists::GetSingleton();
			auto* dh = RE::TESDataHandler::GetSingleton();
			if (!player || !player->Is3DLoaded() || !pl || !dh)
				return;
			static const std::array<RE::TESFaction*, 2> kWho{ dh->LookupForm<RE::TESFaction>(0x1BCC0, "Skyrim.esm"), dh->LookupForm<RE::TESFaction>(0x43599, "Skyrim.esm") };  // bandits, Forsworn
			std::erase_if(g_worn, [](RE::FormID a_id) {
				auto a = RE::TESForm::LookupByID<RE::Actor>(a_id);
				return !a || !a->Is3DLoaded();
			});
			for (auto& h : pl->highActorHandles) {
				auto  ptr = h.get();
				auto* actor = ptr.get();
				if (!actor || actor == player || !actor->Is3DLoaded() || actor->IsDead() || g_worn.contains(actor->GetFormID()))
					continue;
				if (actor->GetPosition().GetDistance(player->GetPosition()) > 5000.0f)
					continue;  // later, when it is nearer
				g_worn.insert(actor->GetFormID());
				auto* base = actor->GetActorBase();
				if (!Counts(actor) || actor->IsPlayerTeammate() || !base || base->IsUnique() || !std::ranges::any_of(kWho, [&](auto* f) { return f && actor->IsInFaction(f); }))
					continue;
				if (std::ranges::any_of(g_state, [&](const auto& e) { return e.first.first == actor->GetFormID(); }))
					continue;  // struck already, or from the save
				std::uint32_t draw = (actor->GetFormID() * 2654435761u) ^ (base->GetFormID() * 40503u) ^ 0x5bd1e995u;
				const auto    U = [&]() {
                    draw = draw * 1664525u + 1013904223u;
                    return static_cast<float>(draw >> 8) / 16777216.0f;
				};
				U(), U();
				if (U() * 100.0f >= static_cast<float>(s.preWornChance))
					continue;
				const float how = std::clamp(s.preWornStrength, 0.05f, 1.0f) * (0.35f + 0.65f * U());  // 0..1
				// the pieces: the cuirass always, the others more often than not
				std::vector<std::pair<RE::TESObjectARMO*, int>> pieces;  // and the blows found for each
				std::uint32_t                                   seen = 0;
				for (std::uint32_t bit = 0; bit < 32; ++bit) {
					if (seen & (1u << bit))
						continue;
					auto* armor = actor->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit));
					if (!armor)
						continue;
					seen |= static_cast<std::uint32_t>(armor->GetSlotMask().underlying());
					const bool skip = KindOf(armor) != kKindBody && U() > 0.6f;
					if (skip || IsHairOrJewellery(armor) || IsBodyObject(armor) || KindOf(armor) == kKindShield || !IsWornPiece(actor, armor) || Exclusions::IsLegendary(armor))
						continue;
					if (bool noWear = false; Exclusions::IsExcluded(actor, armor, &noWear))
						continue;
					pieces.emplace_back(armor, 0);
				}
				if (pieces.empty())
					continue;
				const int most = 3 + static_cast<int>(how * 9.0f);
				for (int tries = 0; tries < 50; ++tries) {
					const float        a = U() * 6.2831853f;
					const RE::NiPoint3 toward(std::cos(a), std::sin(a), 0.0f);
					RE::NiPoint3       at;
					if (!SpotOnBody(actor, toward, false, at, nullptr, &draw))
						continue;
					auto* there = PieceAt(actor, at);
					auto  it = std::ranges::find(pieces, there, &std::pair<RE::TESObjectARMO*, int>::first);
					if (it == pieces.end() || it->second >= (KindOf(there) == kKindBody ? most : (most + 1) / 2))
						continue;
					RE::NiAVObject* bone = nullptr;
					float           bestD = 18.0f;
					ForEachGeometry(actor, there, [&](RE::BSGeometry* g) {
						std::uint32_t nb = 0;
						if (auto skin = Skin(g, nb))
							for (std::uint32_t j = 0; j < nb; ++j)
								if (auto b = skin->bones[j]; b && b->world.translate.GetDistance(at) < bestD) {
									bestD = b->world.translate.GetDistance(at);
									bone = b;
								}
					});
					if (!bone)
						continue;
					auto& st = g_state[{ actor->GetFormID(), there->GetFormID() }];
					if (!it->second++) {
						Tag(st, actor, there);
						st.material = MaterialOf(there);
						st.seed = static_cast<float>(there->GetFormID() % 997) * 0.731f;
						st.damage = 15.0f + 65.0f * how;
						st.wear = 0.1f + 0.5f * how;
					}
					AddBlow(st.blows, { bone->name, bone->world.Invert() * at, bone->world.rotate.Transpose() * (toward * -1.0f), 0.8f + 1.8f * how * (0.5f + U()), U() < 0.6f ? 3.0f : 2.0f }, s.localMaxBlows);
					st.dentKey = ++g_dentSerial;  // no freshKey: shown as it is, nothing falls and nothing is heard
				}
				// a part gone long ago
				bool lost = false;
				for (auto& [armor, n] : pieces) {
					if (!n || KindOf(armor) != kKindBody || U() > 0.15f + 0.6f * how)
						continue;
					auto& st = g_state[{ actor->GetFormID(), armor->GetFormID() }];
					const int first = static_cast<int>(U() * 4.0f);
					for (int k = 0; k < 4 && !lost; ++k) {
						const int           z = std::array{ 0, 1, 4, 5 }[static_cast<std::size_t>((first + k) % 4)];
						const std::uint32_t zone = Cut::Bit(z);
						const auto          were = st.blows;
						st.broken |= zone;
						std::erase_if(st.blows, [&](const Cut::Dent& b) { return Cut::ZoneOfBone(b.bone.c_str()) == zone; });
						std::vector<Cut::FallenPart> parts;
						Cut::Apply(actor, armor, LookOf(st, actor, armor), zone, &parts);
						if (parts.empty()) {
							st.broken &= ~zone;
							st.solid |= zone;
							st.blows = were;
							continue;
						}
						st.zoneDamage[z] = 100.0f;
						lost = true;
					}
				}
				if (s.debugLog) {
					std::string what;
					for (auto& [armor, n] : pieces)
						if (n)
							what += std::format("{}{} ({} marks)", what.empty() ? "" : ", ", armor->GetName(), n);
					logger::info("worn before: {} {:08X}: {:.0f} %, {}{}", actor->GetDisplayFullName(), actor->GetFormID(), how * 100.0f, what.empty() ? "nothing could be marked" : what, lost ? ", a part gone" : "");
				}
				return;  // one per check
			}
		}
	}

	void Rebuild()
	{
		const auto rebuildStart = std::chrono::steady_clock::now();
		Laps       lap;
		g_lastRebuildMs = NowMs();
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
		lap("body objects");
		Rusting();
		lap("rust");
		WornBefore();
		lap("worn before");
		EnchantFade::Tick();
		lap("enchantment fade");
		if (Settings::Get().perCopy) {
			// another copy put on without a word (a script, a follower's framework): looked at for those whose state is kept
			std::vector<std::pair<RE::Actor*, RE::TESObjectARMO*>> look;
			for (auto& [key, st] : g_state)
				if (auto actor = RE::TESForm::LookupByID<RE::Actor>(key.first); actor && Keep(actor))
					if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second))
						look.emplace_back(actor, armor);
			for (auto& [actor, armor] : look)
				Match(actor, armor);
			std::erase_if(g_bag.bag, [](const auto& e) { return Nothing(e.second.state); });  // mended since
			g_bag.Trim(400, [](Copies::Id a_id) { return CopyBook::Base(a_id) == 0x14; });
		}
		lap("copies");
		auto snap = std::make_shared<Render::Snapshot>();
		std::unordered_map<RE::FormID, Prot> bare;
		std::unordered_map<RE::FormID, RE::TESObjectARMO*> wantBody;  // 0.32.0: the worn body piece broken or worn down, per person (UnderLay)
		std::unordered_map<RE::FormID, std::pair<int, RE::TESObjectARMO*>> hairSide;  // 0.17.6: per person, the half of a worn split helmet that is gone
		std::vector<Hair::Open> open;  // 0.30.5: the worn helmets, for Dynamic Helmet Hair
		for (auto it = g_state.begin(); it != g_state.end();) {
			lap("pieces: the rest");
			auto actor = RE::TESForm::LookupByID<RE::Actor>(it->first.first);
			Zones::Learn(actor);  // 0.30.6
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
				if (it->second.copy && actor->IsDead() && !Copies::Forget(it->second.copy))  // 0.20.0: a body may be searched later
					g_bag.Put(it->second.copy, it->first.second, std::move(it->second));
				it = g_state.erase(it);  // an enemy gone from around the player is forgotten (only the player and followers are kept)
				continue;
			}
			if (!Counts(actor)) {  // 0.25.0 (iWho): whole to look at; a follower's wear is kept for when it counts again
				if (actor->Is3DLoaded() && !actor->IsDead()) {
					UnderBody::Hide(actor, armor);
					KindOf(armor) == kKindShield ? Rigid::Show(actor, armor, Cut::Look{}) : static_cast<void>(Cut::Apply(actor, armor, Cut::Look{}, Cut::kNone, nullptr));
				}
				if (!Keep(actor))
					it = g_state.erase(it);
				else
					++it;
				continue;
			}
			if (actor->Is3DLoaded()) {
				if (!it->second.destroyed && (it->second.broken || it->second.damage >= 25.0f) && armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody) && IsWornPiece(actor, armor))
					wantBody[actor->GetFormID()] = armor;  // 0.32.0
				// 0.31.3: and as soon as the piece is taken off (its broken state is kept for when it is put on again)
				if (!(it->second.broken & (Cut::kLeftArm | Cut::kRightArm | Cut::kLeftLeg | Cut::kRightLeg)) || it->second.destroyed || !IsWornPiece(actor, armor))
					UnderBody::Hide(actor, armor);
				lap("body under");
				if (Settings::Get().dullWorn && !actor->IsDead())  // step 8 (trial): less shine past 50
					Cut::Dull(actor, armor, it->second.destroyed ? 0.0f : std::clamp((it->second.damage - 50.0f) / 50.0f, 0.0f, 1.0f));
				lap("dull");
				if ((it->second.broken || it->second.dentKey) && !it->second.destroyed && !actor->IsDead()) {
					const auto look = LookOf(it->second, actor, armor);
					lap("cuts: look");  // 0.28.1: the step of the 0.28.0 cut in four, for the log
					// step 17: at most fFrameBudgetMs of this per second; what is left waits for the next second
					if (std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rebuildStart).count() < Settings::Get().frameBudgetMs) {
						const bool body = Cut::BodyChanged(actor, armor);
						lap("cuts: body changed?");
						const bool again = body || !Cut::IsShown(actor, armor, look);
						lap("cuts: shown?");
						if (again)
							Cut::Apply(actor, armor, look, Cut::kNone, nullptr);  // a new dent, or the 3D was rebuilt: show it again
					}
				}
				lap("cuts shown again");
				if (KindOf(armor) == kKindShield && !actor->IsDead() && !it->second.destroyed)
					Rigid::Show(actor, armor, LookOf(it->second));
				lap("shields");
				// 0.17.6 (plan 2, points 47-48, trial): the hair under a split helmet, while it is worn split
				// (one call per person, after the loop: a helmet and a circlet would otherwise undo each other)
				if (KindOf(armor) == kKindHead && !actor->IsDead()) {
					const std::uint32_t b = it->second.broken;
					auto&               side = hairSide[it->first.first];
					if (IsWornPiece(actor, armor) && (b & 0x300u))
						side = { (b & 0x100u) ? -1 : 1, armor };
					if (Hair::OtherToTell() && !it->second.destroyed && IsWornPiece(actor, armor)) {
						// what is open, and on which 3D: a dent alone changes nothing for the hair
						std::uint64_t k = 1469598103934665603ull;
						const auto    mix = [&](std::uint64_t a_v) { k = (k ^ a_v) * 1099511628211ull; };
						const auto    holes = Settings::Get().localDamage ? Cut::LocalOf(actor, armor, false).holes : std::vector<Cut::Dent>{};
						mix(armor->GetFormID());
						mix(b);
						for (auto& h : holes)
							mix(static_cast<std::uint64_t>(h.radius * 2.0f) + 1);
						ForEachGeometry(actor, armor, [&](RE::BSGeometry* g) { mix(reinterpret_cast<std::uintptr_t>(g)); });
						const bool any = b || !holes.empty();
						const auto was = std::ranges::find(open, actor, &Hair::Open::actor);  // a helmet and a circlet: both count
						const Hair::Open now{ actor, any ? k | 1 : 0, Cut::IsShown(actor, armor, LookOf(it->second, actor, armor)) };
						if (was == open.end())
							open.push_back(now);
						else if (now.open)
							was->open = was->open ? (was->open ^ now.open) | 1 : now.open, was->shown = was->shown && now.shown;
					}
				}
				bool worn = false;
				ForEachGeometry(actor, armor, [&](RE::BSGeometry* g) {
					worn = true;
					if (Cut::IsSkinShape(g))
						return;  // 0.21.0: the wearer's arms were frosted with the armour
					Render::WearData d;
					std::uint32_t    used = 0;
					FillData(it->second, g, d, used, GradeOf(armor, it->second.material));
					snap->map[g] = d;
					snap->keep.emplace_back(g);
				});
				lap("shader data");
				if (worn && (it->second.broken || it->second.damage > 0.0f) && !it->second.destroyed) {
					auto& pr = bare[it->first.first];
					pr.bare |= it->second.broken;
					float& d = pr.damage[KindOf(armor)];
					d = (std::max)(d, it->second.damage);
					if (Settings::Get().localDamage)
						for (auto& h : Cut::LocalOf(actor, armor, false).holes)
							pr.holes.push_back(h), pr.pieces[armor->GetFormID()].holes.push_back(h);
					if (it->second.broken)
						pr.pieces[armor->GetFormID()].broken = it->second.broken;
				}
				lap("holes");
			}
			++it;
		}
		lap("pieces: the rest");
		{
			std::scoped_lock l(g_bareLock);
			g_bare = std::move(bare);
		}
		for (auto& [id, side] : hairSide)
			if (auto a = RE::TESForm::LookupByID<RE::Actor>(id))
				Hair::Sync(a, side.first, side.second);
		Hair::TellOther(open);
		lap("hair");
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
				const float byWear = actor->IsPlayerRef() && Copies::SimpleRules() ? 0.0f : s.ratingLoss;  // 0.20.0: Simple Degradation does it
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
						lost += it->second.ruined ? rating * (std::max)(byWear, s.ruinRatingLoss)  // 0.17.0: in ruins
												   : rating * byWear * std::clamp((std::max)(it->second.damage / 100.0f, gone), 0.0f, 1.0f);
					}
				}
				if (all > 0.0f && lost > 0.0f)
					left[id] = 1.0f - lost / all;
			}
			Rating::Publish(std::move(left));
		}
		lap("armour rating");
		// the menu's view of the player
		if (auto player = RE::PlayerCharacter::GetSingleton()) {
			std::vector<PieceView> view;
			std::vector<RE::TESObjectARMO*> seen;
			auto add = [&](RE::TESObjectARMO* a_armor, bool a_worn, const PieceState* a_bag = nullptr) {
				if (!a_armor || IsBodyObject(a_armor) || (!a_bag && std::ranges::find(seen, a_armor) != seen.end()))
					return;  // 0.15.4: a body object (GT Softbody, TNG) is not listed
				if (!a_bag)
					seen.push_back(a_armor);
				PieceView v;
				v.name = a_armor->GetName();
				v.worn = a_worn;
				v.hasPauldrons = KindOf(a_armor) == kKindBody;
				v.kind = KindOf(a_armor);
				const auto it = g_state.find({ player->GetFormID(), a_armor->GetFormID() });
				if (a_bag || it != g_state.end()) {
					const auto& st = a_bag ? *a_bag : it->second;
					v.damage = st.damage;
					for (int z = 0; z < Cut::kZoneCount; ++z)
						v.zone[z] = st.zoneDamage[z];
					v.solid = st.solid;
					v.broken = st.broken;
					v.destroyed = st.destroyed;
					v.ruined = st.ruined;
					v.rust = st.rust;
					// 0.17.2 (plan 2, point 28): what the forge will take, worked out as RepairAtBench does
					int         units = 0;
					for (int z = 0; z < Cut::kZoneCount; ++z)
						units += (st.broken & Cut::Bit(z)) ? Settings::Get().materialPerBroken : st.zoneDamage[z] >= 50.0f ? Settings::Get().materialPerDamaged : 0;
					units += st.destroyed || st.ruined ? Settings::Get().materialPerDestroyed : st.damage >= 50.0f ? Settings::Get().materialPerDamagedPiece : 0;
					if (const auto [mat, per] = MaterialOfItem(a_armor); mat && units > 0) {
						v.cost = units * per;
						v.material = mat->GetName();
					}
				}
				if (a_worn || v.destroyed || (a_bag && (v.damage >= 5.0f || v.rust >= 0.05f)))
					view.push_back(std::move(v));
			};
			for (std::uint32_t bit = 0; bit < 32; ++bit)
				add(player->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(1u << bit)), true);
			for (auto& [key, st] : g_state)
				if (key.first == player->GetFormID() && st.destroyed)
					add(RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second), false);
			for (auto& [id, k] : g_bag.bag)  // 0.20.0: the other copies carried
				if (CopyBook::Base(id) == player->GetFormID() && view.size() < 40)
					if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(k.form); armor && Copies::Has(player, armor, id))
						add(armor, false, &k.state);
			std::scoped_lock l(g_viewLock);
			g_view = std::move(view);
		}
		lap("menu");
		{
			// 0.20.0: what each worn copy is worth
			std::unordered_map<Copies::Id, Copies::Worth> worth;
			const auto&                                   s = Settings::Get();
			if (s.perCopy && s.priceByWear) {
				auto put = [&](Copies::Id a_id, RE::FormID a_form, const PieceState& a_st) {
					const float lost = a_st.destroyed || a_st.ruined ? s.priceBroken : s.priceLoss * std::clamp((std::max)(a_st.damage / 100.0f, 0.4f * a_st.rust), 0.0f, 1.0f);
					if (a_id && lost > 0.005f)
						worth[a_id] = { a_form, 1.0f - std::clamp(lost, 0.0f, 1.0f) };
				};
				for (auto& [key, st] : g_state)
					put(st.copy, key.second, st);
				for (auto& [id, k] : g_bag.bag)
					put(id, k.form, k.state);
			}
			Copies::Publish(0, std::move(worth));
		}
		lap("prices");
		// 0.23.0 (his test: mended parts stayed invisible until the piece was taken off and put on again): the game makes their 3D again, as it does then
		if (!g_refit.empty())
			if (auto* ui = RE::UI::GetSingleton(); ui && !ui->IsMenuOpen("Crafting Menu") && !ui->GameIsPaused()) {
				const auto who = std::exchange(g_refit, {});
				for (auto id : who)
					if (auto actor = RE::TESForm::LookupByID<RE::Actor>(id); actor && actor->Is3DLoaded() && !actor->IsDead()) {
						SKSE::GetTaskInterface()->AddTask([h = actor->GetHandle()]() {
							if (auto a = h.get(); a && a->Is3DLoaded())
								a->DoReset3D(true);
						});
						logger::info("repair: {} dressed again", actor->GetDisplayFullName());
					}
			}
		lap("dressed again");
		Weapons::Paint(*snap);  // 0.21.0: burnt, rusted, frosted weapons
		lap("weapons painted");
		Render::Publish(std::move(snap));
		Weapons::Refresh();
		lap("weapons");
		Cut::Housekeeping();
		lap("cut housekeeping");
		UnderBody::Housekeeping();
		// 0.32.0: the equipped body (iOwnBodyWay=2): the player always (a body still worn from a save is taken off), the others asked
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			auto at = wantBody.find(player->GetFormID());
			UnderLay::Update(player, at == wantBody.end() ? nullptr : at->second);
		}
		for (auto& [id, piece] : wantBody)
			if (auto* who = RE::TESForm::LookupByID<RE::Actor>(id); who && !who->IsPlayerRef())
				UnderLay::Update(who, piece);
		UnderLay::EndOfTick();
		Hair::Housekeeping();
		Rigid::Housekeeping();
		lap("other housekeeping");
		// 0.25.0: what this costs the game's own thread, for the log
		if (const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rebuildStart).count(); Settings::Get().debugLog && ms > 6.0)
			logger::info("slow: the check of {} piece(s) took {:.1f} ms (most: {})", g_state.size(), ms, lap.Most(4));

		SyncNames();
		Weapons::SyncNames();  // 0.27.5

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
		Zones::Clear();
		Hair::Clear();  // 0.17.6: before the hair's cut partitions are dropped
		UnderBody::Clear();
		UnderLay::Clear();  // 0.32.0
		Cut::ClearLocal();
		Rigid::Clear();
		Weapons::Clear();
		Rating::Clear();
		React::Clear();
		g_state.clear();
		g_bag = {};
		g_ground.clear();
		g_refit.clear();
		g_worn.clear();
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

	namespace
	{
		// what mending it takes, in units of its material
		int UnitsOf(const PieceState& a_st)
		{
			const auto& s = Settings::Get();
			int         units = 0;
			for (int z = 0; z < Cut::kZoneCount; ++z) {
				if (a_st.broken & Cut::Bit(z))
					units += s.materialPerBroken;
				else if (a_st.zoneDamage[z] >= 50.0f)
					units += s.materialPerDamaged;
			}
			if (a_st.destroyed || a_st.ruined)
				units += s.materialPerDestroyed;
			else if (a_st.damage >= 50.0f)
				units += s.materialPerDamagedPiece;
			return units;
		}

		void Whole(RE::Actor* a_owner, Held& a_held)
		{
			auto& st = *a_held.st;
			if (a_held.shown && (st.broken || st.dentKey))
				if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_held.key.second)) {
					Cut::Apply(a_owner, armor, Cut::Look{}, Cut::kNone, nullptr);
					g_refit.insert(a_owner->GetFormID());
				}
			const float mat = st.material, seed = st.seed;
			const auto  copy = st.copy;
			st = PieceState{};
			st.copy = copy;
			st.material = mat;
			st.seed = seed;
		}
	}

	void List(std::vector<KitCore::Item>& o_items)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		for (auto& held : AllHeld()) {
			const auto& st = *held.st;
			auto        armor = held.key.first == player->GetFormID() ? RE::TESForm::LookupByID<RE::TESObjectARMO>(held.key.second) : nullptr;
			if (!armor || CountOfItem(player, armor) <= 0 || (Nothing(st) && !st.dentKey))
				continue;
			KitCore::Item i;
			i.gone = st.destroyed || st.ruined;
			i.worst.how = 1.0f + st.damage + 30.0f * static_cast<float>(std::popcount(st.broken)) + (i.gone ? 200.0f : 0.0f);
			i.worst.matter = st.material < 0.5f ? 0 : st.material < 1.5f ? 1 : 2;
			i.worst.shield = KindOf(armor) == kKindShield;
			i.kind = armor->IsClothing() && !i.worst.shield ? KitCore::Kind::kClothes : KitCore::Kind::kArmor;
			i.form = held.key.second;
			i.copy = st.copy;
			i.name = armor->GetName();
			i.percent = i.gone ? 100 : std::clamp(static_cast<int>(std::lround(st.damage)), 0, 100);
			i.units = UnitsOf(st);
			o_items.push_back(std::move(i));
		}
	}

	bool MakeWhole(RE::FormID a_armor, std::uint64_t a_copy)
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(a_armor);
		if (!player || !armor || CountOfItem(player, armor) <= 0)
			return false;
		for (auto& held : AllHeld()) {
			if (held.key.first != player->GetFormID() || held.key.second != a_armor || held.st->copy != a_copy)
				continue;
			Whole(player, held);
			React::OnMended(false);
			Rebuild();
			return true;
		}
		return false;
	}

	void RepairPlayer()
	{
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return;
		int n = 0;
		for (auto& held : AllHeld())
			if (held.key.first == player->GetFormID()) {
				Whole(player, held);
				++n;
			}
		Weapons::RepairFree();
		React::OnMended(false);  // 0.35.0: a kit, no powder: nobody speaks of powder
		Rebuild();
		RE::SendHUDMessage::ShowHUDMessage(Text::Get("TestRepaired").c_str());
		logger::info("repair: {} piece(s) of the player made whole", n);
	}

	// ---------------------------------------------------------------- 0.3: co-save
	namespace
	{
		constexpr std::uint32_t kRecord = 'PADS';
		constexpr std::uint32_t kRecordVersion = 7;  // 6 (0.18.0): + the rust; 7 (0.20.0): + the copy's number
		constexpr std::uint32_t kBagRecord = 'PADC';  // 0.20.0: the copies not worn, as kRecord; "actor" is the inventory that numbered them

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

	namespace
	{
		void WriteStates(SKSE::SerializationInterface* a_intfc, std::uint32_t a_record, const std::vector<std::pair<Saved, const PieceState*>>& out)
		{
		if (!a_intfc->OpenRecord(a_record, kRecordVersion)) {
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
			a_intfc->WriteRecordData(st->rust);
			a_intfc->WriteRecordData(CopyBook::Base(st->copy));
			a_intfc->WriteRecordData(static_cast<std::uint32_t>(CopyBook::Number(st->copy)));
		}
		}
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		std::vector<std::pair<Saved, const PieceState*>> out;
		for (auto& [key, st] : g_state) {
			if (st.wear <= 0.0f && !st.broken && !AnyZone(st) && st.damage <= 0.0f && !st.destroyed && st.rust <= 0.0f)
				continue;
			if (!Keep(RE::TESForm::LookupByID<RE::Actor>(key.first)))
				continue;  // enemies are forgotten
			Saved e{ key.first, key.second, st.wear, st.material, st.seed, {}, st.broken, st.solid, st.damage, st.ruined ? 2u : st.destroyed ? 1u : 0u };
			std::ranges::copy(st.zoneDamage, e.zoneDamage);
			out.emplace_back(e, &st);
		}
		WriteStates(a_intfc, kRecord, out);
		const auto n = static_cast<std::uint32_t>(out.size());
		out.clear();
		for (auto& [id, k] : g_bag.bag) {
			const auto& st = k.state;
			if (Nothing(st))
				continue;
			Saved e{ CopyBook::Base(id), k.form, st.wear, st.material, st.seed, {}, st.broken, st.solid, st.damage, st.ruined ? 2u : st.destroyed ? 1u : 0u };
			std::ranges::copy(st.zoneDamage, e.zoneDamage);
			out.emplace_back(e, &st);
		}
		WriteStates(a_intfc, kBagRecord, out);
		if (!out.empty())
			logger::info("save: {} copy(ies) not worn", out.size());
		logger::info("save: {} piece(s) kept", n);
		SaveGround(a_intfc);
		Weapons::Save(a_intfc);
		Kit::Save(a_intfc);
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
			if (type == 'PADK') {
				Kit::Load(a_intfc);
				continue;
			}
			if (type == 'PADW') {
				Weapons::Load(a_intfc, version);
				continue;
			}
			if (type != kRecord && type != kBagRecord)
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
				const auto  copy = CopyBook::Make(e.copyBase, static_cast<std::uint16_t>(e.copyNumber));
				if (type == kBagRecord && !copy)
					continue;
				if (type == kBagRecord)
					g_bag.bag[copy] = { f.armor, ++g_bag.order, {} };
				auto& st = type == kBagRecord ? g_bag.bag[copy].state : g_state[{ f.actor, f.armor }];
				st.copy = copy;
				st.wear = f.wear;
				st.material = f.material;
				st.seed = f.seed;
				std::ranges::copy(f.zoneDamage, st.zoneDamage);
				st.broken = f.broken;
				st.solid = 0;  // 0.9.2: asked again at the next blow (up to 0.9.0 every zone was found solid, and saved so)
				st.damage = f.damage;
				st.destroyed = f.destroyed == 1;
				st.ruined = f.destroyed == 2;  // 0.17.0
				st.rust = e.rust;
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
	float ProtectionMult(RE::Actor* a_victim, const RE::NiPoint3& a_position, bool a_arrow)
	{
		const auto& s = Settings::Get();
		const bool  zones = s.locationalDamageFound || (a_arrow && s.archeryDamageFound);  // another mod has its own damage by zone for this blow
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
		// 0.30.1: TrueArmor protects by the kind of armour and the zone, the rating is only a bonus there: the loss is counted on the blow
		// 0.36.3: and for the player too when Equipment Durability System has the numbers
		const bool onBlow = Compat::LossOnBlow(s.ratingLoss > 0.0f && Rating::Works(), s.trueArmorFound && s.withTrueArmor, Zones::SystemOn(), a_victim->IsPlayerRef() && Copies::SimpleRules());
		float      m = 1.0f + (onBlow ? s.wornProtectionLoss : 0.0f) * std::clamp(pr.damage[region] / 100.0f, 0.0f, 1.0f);
		// 0.10.0: a hole: more damage there, not elsewhere
		for (auto& h : pr.holes)
			if (auto node = root->GetObjectByName(h.bone); node && (node->world * h.local).GetDistance(a_position) <= h.radius + 5.0f) {
				m *= s.bareDamageMult;
				pr.bare = 0;  // counted once
				break;
			}
		if (!pr.bare || s.bareDamageMult == 1.0f)
			return zones ? 1.0f + (m - 1.0f) * s.withLocationalDamage : m;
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
		if (zones)
			m = 1.0f + (m - 1.0f) * s.withLocationalDamage;
		return m;
	}

	bool OpenAt(RE::Actor* a_victim, RE::FormID a_piece, const RE::NiPoint3& a_at, float a_slack)
	{
		auto* root = a_victim ? a_victim->Get3D(false) : nullptr;
		if (!root)
			return false;
		Prot::Piece p;
		{
			std::scoped_lock l(g_bareLock);
			const auto       it = g_bare.find(a_victim->GetFormID());
			if (it == g_bare.end())
				return false;
			const auto of = it->second.pieces.find(a_piece);
			if (of == it->second.pieces.end())
				return false;
			p = of->second;
		}
		for (auto& h : p.holes)
			if (auto* node = root->GetObjectByName(h.bone); node && (node->world * h.local).GetDistance(a_at) <= h.radius + a_slack)
				return true;
		const auto local = [&](const char* a_bone, RE::NiPoint3& o_at) {
			auto* node = root->GetObjectByName(a_bone);
			if (node)
				o_at = node->world.Invert() * a_at;
			return node != nullptr;
		};
		RE::NiPoint3 at;
		// the half of a helmet that fell (0x100 the left one), as Cut splits it: by the plane through the head's bone
		if ((p.broken & 0x300u) && local("NPC Head [Head]", at) && at.Length() < 25.0f && at.x * ((p.broken & 0x100u) ? -1.0f : 1.0f) > 0.5f)
			return true;
		// the half of a breastplate: in front, to that side of the middle
		if ((p.broken & (kChestLeft | kChestRight)) && local("NPC Spine2 [Spn2]", at) && at.Length() < 18.0f && at.y > 0.0f &&
			at.x * ((p.broken & kChestLeft) ? -1.0f : 1.0f) > 0.5f)
			return true;
		if (!(p.broken & 0xFFu))
			return false;
		float          bestD = 15.0f;
		std::uint32_t  zone = Cut::kNone;
		for (const char* name : { "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]", "NPC L Clavicle [LClv]", "NPC R Clavicle [RClv]", "NPC L Forearm [LLar]", "NPC R Forearm [RLar]",
				 "NPC L Hand [LHnd]", "NPC R Hand [RHnd]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC L Foot [Lft ]", "NPC R Foot [Rft ]",
				 "NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]", "NPC Pelvis [Pelv]" })
			if (auto* node = root->GetObjectByName(name))
				if (const float d = node->world.translate.GetDistance(a_at); d < bestD)
					bestD = d, zone = Cut::ZoneOfBone(name);
		return (zone & p.broken & 0xFFu) != 0;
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
		for (auto& held : AllHeld()) {
			auto& key = held.key;
			auto& st = *held.st;
			if (key.first != player->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(player, armor) <= 0 || (!st.destroyed && st.damage < 50.0f))
				continue;
			any = true;
			const int units = st.destroyed || st.ruined ? s.materialPerDestroyed : s.materialPerDamagedPiece;  // 0.17.0: in ruins = destroyed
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
			st.damage = st.destroyed || st.ruined ? 50.0f : 25.0f;
			st.rust = 0.0f;  // 0.18.0: rubbed clean
			st.destroyed = false;
			st.ruined = false;  // 0.17.0: patched, no longer in ruins (its holes stay until a forge: what came off needs one)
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
	bool IsSmith(RE::Actor* a_actor)
	{
		auto dh = RE::TESDataHandler::GetSingleton();
		if (!a_actor || !dh)
			return false;
		static RE::TESFaction* factions[2]{ dh->LookupForm<RE::TESFaction>(0x5091D, "Skyrim.esm"), dh->LookupForm<RE::TESFaction>(0xE3A50, "Skyrim.esm") };
		return (factions[0] && a_actor->IsInFaction(factions[0])) || (factions[1] && a_actor->IsInFaction(factions[1]));
	}

	// 0.30.0: what a blacksmith asks for everything the player carries (0: nothing to mend) - the prompt shows it
	int SmithQuote()
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return 0;
		int price = 0;
		for (auto& held : AllHeld()) {
			auto& st = *held.st;
			if (held.key.first != player->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(held.key.second);
			if (!armor || CountOf(player, armor) <= 0 || (!st.destroyed && st.damage <= 0.0f && !st.broken && !st.dentKey))
				continue;
			const float value = static_cast<float>((std::max)(static_cast<RE::TESValueForm*>(armor)->value, 10));
			float       p = value * s.smithPrice * (st.destroyed ? 1.0f : std::clamp(st.damage / 100.0f, 0.1f, 1.0f));
			p += value * 0.1f * static_cast<float>(std::popcount(st.broken));
			if (s.smithMax > 0.0f)
				p = (std::min)(p, s.smithMax);
			price += (std::max)(1, static_cast<int>(std::ceil(p)));
		}
		return price;
	}

	void SmithRepair(RE::Actor* a_smith)
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		auto        dh = RE::TESDataHandler::GetSingleton();
		if (!player || !dh || !s.smithRepair)
			return;
		RE::TESFaction* factions[2]{ dh->LookupForm<RE::TESFaction>(0x5091D, "Skyrim.esm"), dh->LookupForm<RE::TESFaction>(0xE3A50, "Skyrim.esm") };
		RE::Actor*      smith = a_smith;
		float           bestD = s.smithRange;
		if (auto pl = smith ? nullptr : RE::ProcessLists::GetSingleton())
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
		std::vector<std::tuple<RE::TESObjectARMO*, PieceState*, bool>> todo;
		for (auto& held : AllHeld()) {
			auto& key = held.key;
			auto& st = *held.st;
			if (key.first != player->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(player, armor) <= 0)
				continue;
			if (!st.destroyed && st.damage <= 0.0f && !st.broken && !st.dentKey)
				continue;
			// 0.30.0 (a player: "it says I have no gold"): the game's value counts the enchantment, so an enchanted or modded piece
			// cost thousands. The record's own value (without enchantment), and a cap per piece
			const float value = static_cast<float>((std::max)(static_cast<RE::TESValueForm*>(armor)->value, 10));
			float       p = value * s.smithPrice * (st.destroyed ? 1.0f : std::clamp(st.damage / 100.0f, 0.1f, 1.0f));
			p += value * 0.1f * static_cast<float>(std::popcount(st.broken));
			if (s.smithMax > 0.0f)
				p = (std::min)(p, s.smithMax);
			price += static_cast<int>(std::ceil(p));
			todo.emplace_back(armor, &st, held.shown);
		}
		if (todo.empty()) {
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithNothing", who).c_str());
			logger::info("smith repair: {} finds nothing to mend", who);
			return;
		}
		auto*      gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(0xF);  // 0.30.8 (his capture: "Alvor asks 806 gold, you have 1500092"): looked up as a TESBoundObject, which is no type of form: never found, always refused
		const int  have = (std::max)(gold ? CountOf(player, gold) : 0, static_cast<int>(player->GetGoldAmount()));  // 0.30.0: the game's own count too
		if (!gold || have < price) {
			RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithNoGold", who, price, have).c_str());
			logger::info("smith repair: refused, {} asks {} gold, {} there", who, price, have);
			return;
		}
		player->RemoveItem(gold, price, RE::ITEM_REMOVE_REASON::kRemove, nullptr, smith);
		for (auto& [armor, st, shown] : todo) {
			if (shown && (st->broken || st->dentKey)) {
				Cut::Apply(player, armor, Cut::Look{}, Cut::kNone, nullptr);
				UnderBody::Hide(player, armor);
			}
			const float keepMat = st->material, seed = st->seed;
			const auto  copy = st->copy;
			*st = PieceState{};
			st->copy = copy;
			st->material = keepMat;
			st->seed = seed;
		}
		React::OnMended(false);
		RE::SendHUDMessage::ShowHUDMessage(Text::F("SmithPrice", who, price).c_str());
		logger::info("smith repair: {} mended {} piece(s) for {} gold", who, todo.size(), price);
		Rebuild();
	}

	std::map<RE::FormID, std::set<std::uint64_t>> Mendable()
	{
		std::map<RE::FormID, std::set<std::uint64_t>> out;
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return out;
		for (auto& held : AllHeld()) {
			if (held.key.first != player->GetFormID())
				continue;
			auto& st = *held.st;
			if (!st.broken && !AnyZone(st) && st.damage <= 0.0f && st.rust <= 0.0f && !st.destroyed && !st.ruined)
				continue;
			if (auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(held.key.second); armor && CountOf(player, armor) > 0)
				out[held.key.second].insert(st.copy);
		}
		return out;
	}

	int RepairAtBench(bool a_forge, RE::TESObjectARMO* a_only, const std::set<RE::FormID>* a_skip, std::uint64_t a_copy)
	{
		const auto& s = Settings::Get();
		if (!a_only && (a_forge ? !s.repairAtForge : !s.repairAtArmorTable))
			return 0;
		auto player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return 0;
		bool changed = false;
		int  mended = 0;
		auto all = AllHeld();
		if (a_only)  // the worn copy first
			std::ranges::stable_sort(all, [](auto& x, auto& y) { return x.shown > y.shown; });
		for (auto& held : all) {
			auto& key = held.key;
			auto& st = *held.st;
			// the player's pieces, and those of followers standing near (the player pays)
			auto owner = RE::TESForm::LookupByID<RE::Actor>(key.first);
			if (!owner)
				continue;
			const bool mine = owner == player;
			if (a_only && (!mine || key.second != a_only->GetFormID()))
				continue;
			if (a_only && mended)
				break;
			if (a_only && a_copy && st.copy != a_copy)
				continue;  // 0.30.1: another copy than the line chosen
			if (a_skip && mine && a_skip->contains(key.second))
				continue;  // 0.27.4: shown in the improve menu: Improve mends it
			if (!mine && !(s.repairFollowers && owner->IsPlayerTeammate() && owner->Is3DLoaded() &&
							 owner->GetPosition().GetDistance(player->GetPosition()) <= s.repairFollowerRange))
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || CountOf(owner, armor) <= 0)
				continue;  // not in their hands any more
			const std::string whose = mine ? std::string(armor->GetName()) : Text::Owner(owner) + armor->GetName();
			const int units = UnitsOf(st);
			if (units == 0 && !AnyZone(st) && st.damage <= 0.0f && st.rust <= 0.0f)
				continue;  // nothing to mend (fine marks alone wear off on their own later)
			const auto [mat, per] = MaterialFor(armor);
			const int  need = mat ? units * per : 0;
			if (need > 0) {
				const int have = CountOf(player, mat);
				if (have < need) {
					const std::string matName = mat->GetName();
					RE::SendHUDMessage::ShowHUDMessage(Text::F("Need", whose, need, matName, have).c_str());
					logger::info("repair: {} needs {} x {}, the player has {}", whose, need, mat->GetName(), have);
					if (a_only)
						return -1;
					continue;
				}
				player->RemoveItem(mat, need, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			if (held.shown && (st.broken || st.dentKey))
				{
					Cut::Apply(owner, armor, Cut::Look{}, Cut::kNone, nullptr);
					UnderBody::Hide(owner, armor);
					g_refit.insert(owner->GetFormID());
				}
			const bool wasDestroyed = st.destroyed;
			{
				const float keepMat = st.material, seed = st.seed;
				const auto  copy = st.copy;
				// 0.32.0 (idea 6): mended by hand at the armour table or the grindstone, metal and leather keep a few of their blows, faint:
				// a dent or a scratch to tell its story. Only the forge (sitting at it, or a blacksmith paid) makes it new
				std::vector<Cut::Dent> scars;
				if (!a_forge && s.benchScars > 0 && keepMat < 1.5f) {
					scars = st.blows;
					std::ranges::sort(scars, [](const Cut::Dent& x, const Cut::Dent& y) { return x.strength > y.strength; });
					if (scars.size() > static_cast<std::size_t>(s.benchScars))
						scars.resize(static_cast<std::size_t>(s.benchScars));
					for (auto& d : scars)
						d.strength = (std::min)(d.strength * 0.3f, 0.35f);
				}
				st = PieceState{};
				st.copy = copy;
				st.material = keepMat;
				st.seed = seed;
				if (!scars.empty()) {
					st.blows = std::move(scars);
					st.dentKey = ++g_dentSerial;
				}
			}
			changed = true;
			++mended;
			if (owner->IsPlayerRef())
				React::OnMended(false);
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
		return mended;
	}

	// ---------------------------------------------------------------- 0.4: destroyed pieces stay off; the menu's view
	void OnEquip(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return;
		Match(a_actor, a_armor);
		auto it = g_state.find({ a_actor->GetFormID(), a_armor->GetFormID() });
		if (it == g_state.end() || !it->second.destroyed)
			return;
		if (auto eq = RE::ActorEquipManager::GetSingleton())
			eq->UnequipObject(a_actor, a_armor, Copies::Worn(a_actor, a_armor));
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

	void OnWake()
	{
		const auto& s = Settings::Get();
		auto        player = RE::PlayerCharacter::GetSingleton();
		if (!player || !s.restMend || s.restMendAmount <= 0.0f)
			return;
		bool changed = false;
		for (auto& [key, st] : g_state) {
			auto who = RE::TESForm::LookupByID<RE::Actor>(key.first);
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!who || !armor || who->IsPlayerRef() || !who->IsPlayerTeammate() || !who->Is3DLoaded() || who->IsDead() || st.destroyed ||
				st.damage <= 0.0f || who->GetPosition().GetDistance(player->GetPosition()) > s.repairFollowerRange || CountOf(who, armor) <= 0)
				continue;
			const auto [mat, per] = MaterialFor(armor);
			if (mat) {
				// 0.27.1 (his test: slept, nothing happened; his log said nothing): followers seldom carry ingots. Theirs first, else the player's
				RE::Actor* from = CountOf(who, mat) >= per ? who : CountOf(player, mat) >= per ? static_cast<RE::Actor*>(player) : nullptr;
				if (!from) {
					logger::info("rest: {} could not patch up {}: no {} (needs {}, with them or with you)", who->GetDisplayFullName(), armor->GetName(), mat->GetName(), per);
					continue;
				}
				from->RemoveItem(mat, per, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			const float was = st.damage;
			st.damage = (std::max)(0.0f, st.damage - s.restMendAmount);
			if (st.ruined && st.damage < 100.0f)
				st.ruined = false;  // patched: no longer in ruins (its holes and parts need a forge)
			changed = true;
			if (s.notifyFollowers)
				RE::SendHUDMessage::ShowHUDMessage(Text::F("RestMended", Text::Owner(who), std::string(armor->GetName())).c_str());
			logger::info("rest: {} patched up {}: {:.0f} -> {:.0f}{}", who->GetDisplayFullName(), armor->GetName(), was, st.damage, mat ? std::string(" with ") + mat->GetName() : "");
		}
		if (changed)
			Rebuild();
	}

	std::vector<PieceView> PlayerView()
	{
		std::scoped_lock l(g_viewLock);
		return g_view;
	}

	// 0.30.0: how the player's worn armour looks, for the reactions of the people around: 0 fine, 1 battered (worn down past
	// half), 2 torn (a part came off, split), 3 in ruins (a piece in ruins or destroyed, or several parts gone)
	int LookOfActor(RE::Actor* a_actor)
	{
		if (!a_actor)
			return 0;
		int look = 0, parts = 0;
		for (auto& [key, st] : g_state) {
			if (key.first != a_actor->GetFormID())
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || !IsWornPiece(a_actor, armor) || KindOf(armor) == kKindShield)
				continue;
			parts += std::popcount(st.broken & 0xFFu);
			if (st.ruined || (st.destroyed && KindOf(armor) == kKindBody))
				look = 3;
			else if (st.broken)
				look = (std::max)(look, 2);
			else if (st.damage >= 50.0f)
				look = (std::max)(look, 1);
		}
		if (parts >= 2)
			look = 3;
		return look;
	}

	ReactCore::Scene PlayerScene()
	{
		ReactCore::Scene o;
		auto             player = RE::PlayerCharacter::GetSingleton();
		if (!player)
			return o;
		o.look = LookOfActor(player);
		const auto id = player->GetFormID();
		float      worst = 0.0f, rust = 0.0f;
		bool       marked = false;
		for (auto& [key, st] : g_state) {
			if (key.first != id)
				continue;
			auto armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(key.second);
			if (!armor || !IsWornPiece(player, armor))
				continue;
			marked = marked || !Nothing(st);
			rust = (std::max)(rust, st.rust);
			const auto kind = KindOf(armor);
			const auto lost = [&](int a_left) { return (st.broken & (Cut::Bit(a_left) | Cut::Bit(a_left + 1))) != 0; };
			if (kind == kKindHead)
				o.helmetSplit = o.helmetSplit || (st.broken & 0x300u);
			if (kind == kKindBody) {
				o.chest = o.chest || (st.broken & (kChestLeft | kChestRight));
				o.shoulder = o.shoulder || lost(0);
				o.greave = o.greave || lost(6);
			}
			if (kind == kKindHands)
				o.gauntlet = o.gauntlet || lost(2);
			if (kind == kKindFeet) {
				o.boot = o.boot || lost(6);
				o.greave = o.greave || (!lost(6) && st.damage >= 50.0f);
			}
			// what it is made of: the most worn piece that shows
			if (kind != kKindShield && st.damage >= 50.0f && st.damage > worst) {
				worst = st.damage;
				const std::string name = armor->GetName();
				o.fur = st.material >= 0.5f && (name.find("Fur") != std::string::npos || name.find("fourrure") != std::string::npos || armor->HasKeywordString("ArmorMaterialBearStormcloak"));
				o.leather = !o.fur && st.material >= 0.5f && st.material < 1.5f;
				o.metal = st.material < 0.5f;
			}
		}
		o.rust = rust >= 0.4f;
		if (o.metal)
			o.has |= ReactCore::kNeedMetal;
		if (o.shoulder)
			o.has |= ReactCore::kNeedShoulder;
		if (o.greave)
			o.has |= ReactCore::kNeedGreave;
		// holes in the cuirass: on the front or the back of the trunk, by the way the player faces
		if (auto* root = player->Get3D(false); root && o.look > 0) {
			const RE::NiPoint3     ahead(root->world.rotate.entry[0][1], root->world.rotate.entry[1][1], root->world.rotate.entry[2][1]);
			std::vector<Cut::Dent> holes;
			{
				std::scoped_lock l(g_bareLock);
				if (auto it = g_bare.find(id); it != g_bare.end())
					holes = it->second.holes;
			}
			for (auto& h : holes) {
				if (!h.bone.c_str() || std::string_view(h.bone.c_str()).find("Spine") == std::string_view::npos)
					continue;
				if (auto* bone = root->GetObjectByName(h.bone)) {
					const float side = (bone->world * h.local - bone->world.translate).Dot(ahead);
					o.chest = o.chest || side > 4.0f;
					o.back = o.back || side < -4.0f;
				}
			}
		}
		auto* body = player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kBody);
		o.intact = body && !body->IsClothing() && !marked;
		return o;
	}

	// 0.30.0 (a player: "when turning into a werewolf or a vampire lord, the armour and clothing torn to shreds"): called as the
	// change begins, while the pieces are still worn. Each worn piece takes fBeastDamage; one that reaches 100 is destroyed as
	// by a blow (parts fly off, it falls or stays in ruins). Legendary pieces keep their rule.
	void OnBeastChange(RE::Actor* a_actor)
	{
		const auto& s = Settings::Get();
		if (!a_actor || !s.beastShred || s.beastDamage <= 0.0f || !a_actor->Is3DLoaded() || !Counts(a_actor))
			return;
		std::vector<RE::TESObjectARMO*> worn;
		for (auto& [obj, data] : a_actor->GetInventory([](RE::TESBoundObject& o) { return o.IsArmor(); }))
			if (data.second && data.second->IsWorn())
				if (auto armor = obj->As<RE::TESObjectARMO>(); armor && (s.beastShield || KindOf(armor) != kKindShield) && IsWornPiece(a_actor, armor))
					worn.push_back(armor);
		const RE::NiPoint3 centre = a_actor->GetPosition() + RE::NiPoint3(0.0f, 0.0f, 90.0f);
		int                torn = 0;
		for (auto armor : worn) {
			auto& st = g_state[{ a_actor->GetFormID(), armor->GetFormID() }];
			Tag(st, a_actor, armor);
			if (st.destroyed)
				continue;
			if (st.hits.empty() && st.wear == 0.0f && st.damage == 0.0f) {
				st.material = MaterialOf(armor);
				st.seed = static_cast<float>(armor->GetFormID() % 997) * 0.731f;
			}
			st.damage = (std::min)(100.0f, st.damage + s.beastDamage);
			if (s.legendary && s.legendaryNeverDestroyed && Exclusions::IsLegendary(armor))
				st.damage = (std::min)(st.damage, 99.0f);
			if (st.damage >= 100.0f) {
				RE::NiPoint3 out = RE::NiPoint3(std::sin(static_cast<float>(torn) * 2.4f), std::cos(static_cast<float>(torn) * 2.4f), 0.3f);
				Destroy(a_actor, armor, st, centre, out);
			}
			TellPiece(a_actor, "Shredded", armor->GetName());
			++torn;
		}
		if (torn) {
			if (a_actor->IsPlayerRef())
				React::OnShifted();
			logger::info("beast: {} changes - {} worn piece(s) torn (+{} each)", a_actor->GetDisplayFullName(), torn, s.beastDamage);
			Rebuild();
		}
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
		if (!a_victim || !a_victim->Is3DLoaded() || !Counts(a_victim))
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
		Match(a_victim, armor);
		auto&       st = g_state[{ a_victim->GetFormID(), armor->GetFormID() }];
		Tag(st, a_victim, armor);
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
			// 0.17.1 (plan 2, point 22): a shield with bones (14 of 161 in his mods, plugin\work\etude2\releve_nifs.txt) is drawn
			// by Cut.cpp as the armour is: its blow goes on its nearest bone. A rigid one, in its own frame (Rigid.cpp)
			RE::NiAVObject* bone = nullptr;
			float           bestD = 40.0f;
			ForEachGeometry(a_victim, armor, [&](RE::BSGeometry* g) {
				std::uint32_t nb = 0;
				if (auto skin = Skin(g, nb))
					for (std::uint32_t j = 0; j < nb; ++j)
						if (auto b = skin->bones[j]; b && b->world.translate.GetDistance(*a_at) < bestD) {
							bestD = b->world.translate.GetDistance(*a_at);
							bone = b;
						}
			});
			if (energy > 0.01f && bone) {
				AddBlow(st.blows, { bone->name, bone->world.Invert() * *a_at, bone->world.rotate.Transpose() * a_dir, energy,
									static_cast<float>(std::clamp(a_weaponKind, 0, 3) + 1) }, s.localMaxBlows);
				st.dentKey = st.freshKey = ++g_dentSerial;
			} else if (energy > 0.01f && Rigid::ToFrame(Rigid::RootOf(a_victim, armor, false), *a_at, a_dir, blow)) {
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
		st.destroyed ? Rebuild() : RebuildSoon();  // 0.27.8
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

	void OnCopyRenamed(RE::FormID a_oldBase, std::uint16_t a_old, RE::FormID a_newBase, std::uint16_t a_new)
	{
		const auto was = CopyBook::Make(a_oldBase, a_old), now = CopyBook::Make(a_newBase, a_new);
		const bool whole = Copies::Forget(was);
		if (!g_bag.Renamed(g_state, was, now))
			return;
		if (whole)
			g_bag.bag.erase(now ? now : was);
		if (Settings::Get().debugLog)
			logger::info("copy: number {} of {:08X} is now {} of {:08X}", a_old, a_oldBase, a_new, a_newBase);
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
