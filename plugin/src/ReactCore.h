// Procedural Armor Destruction - which line someone says about the player's armour (0.31.0). No game code: the plugin and
// tools\react_test compile this file. The lines are in Data\SKSE\Plugins\ProceduralArmorDestructionENB_Lines.tsv:
//   id <tab> situation <tab> tone <tab> least state <tab> needs <tab> English <tab> French
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace PAD::ReactCore
{
	// The order is the number of each one's topic in the .esp (tools\make_powder_esp.py reads it here): only add at the end.
	enum Situation : int
	{
		kGuardWorn, kGuardTorn, kGuardRuin, kSmithWorn, kSmithTorn, kSmithRuin, kMerchantWorn, kMerchantTorn, kMerchantRuin,
		kFollowerWorn, kFollowerTorn, kFollowerRuin, kFolkWorn, kFolkTorn, kFolkRuin,
		kGuardAny, kSmithAny, kMerchantAny, kFollowerAny, kFolkAny,
		kSoldier, kMage, kBard, kBeggar, kWorker, kNoble,
		kHelmetSplit, kHelmetLost, kChest, kBack, kShoulder, kGauntlet, kGreave, kBoot, kShield, kBlade,
		kMetal, kLeather, kFur,
		kFire, kIce, kShock, kAcid, kMagic,
		kAgain, kOften, kFixed, kIntact, kPowder,
		kInn, kCourt, kTemple, kCold, kRust, kNight,
		kShift, kDragon, kLowHealth, kFollowerOwn,
		kEnemyBreak, kEnemyRuin, kAllyBreak, kAllyRuin, kSelfBreak,
		kSelfHelmet, kSelfShoulder, kSelfArm, kSelfLeg, kSelfShield, kSelfWeapon, kSelfRuin,  // 0.34.0: what was broken on them
		kSituations
	};
	inline constexpr std::array<std::string_view, kSituations> kNames{
		"Guard_Worn", "Guard_Torn", "Guard_Ruin", "Smith_Worn", "Smith_Torn", "Smith_Ruin", "Merchant_Worn", "Merchant_Torn", "Merchant_Ruin",
		"Follower_Worn", "Follower_Torn", "Follower_Ruin", "Folk_Worn", "Folk_Torn", "Folk_Ruin",
		"Guard_Any", "Smith_Any", "Merchant_Any", "Follower_Any", "Folk_Any",
		"Soldier", "Mage", "Bard", "Beggar", "Worker", "Noble",
		"HelmetSplit", "HelmetLost", "Chest", "Back", "Shoulder", "Gauntlet", "Greave", "Boot", "Shield", "Blade",
		"Metal", "Leather", "Fur",
		"Fire", "Ice", "Shock", "Acid", "Magic",
		"Again", "Often", "Fixed", "Intact", "Powder",
		"Inn", "Court", "Temple", "Cold", "Rust", "Night",
		"Shift", "Dragon", "LowHealth", "FollowerOwn",
		"EnemyBreak", "EnemyRuin", "AllyBreak", "AllyRuin", "SelfBreak",
		"SelfHelmet", "SelfShoulder", "SelfArm", "SelfLeg", "SelfShield", "SelfWeapon", "SelfRuin"
	};

	enum Role : int  // who speaks; the first five have lines by state
	{
		kRoleGuard, kRoleSmith, kRoleMerchant, kRoleFollower, kRoleFolk,
		kRoleSoldier, kRoleMage, kRoleBard, kRoleBeggar, kRoleWorker, kRoleNoble,
		kRoles
	};
	inline constexpr std::array<std::string_view, kRoles> kRoleNames{ "Guard", "Smith", "Merchant", "Follower", "Folk", "Soldier", "Mage", "Bard", "Beggar", "Worker", "Noble" };

	// what a line may need to make sense (bits of Line::needs and Scene::has)
	enum Need : std::uint32_t
	{
		kNeedHost = 1u << 0,      // the speaker keeps the inn
		kNeedSword = 1u << 1,     // the broken weapon is a sword or a dagger
		kNeedAxe = 1u << 2,       // ... an axe
		kNeedRing = 1u << 3,      // the player wears a ring
		kNeedCloak = 1u << 4,     // ... a cloak
		kNeedHorns = 1u << 5,     // the helmet lost had horns
		kNeedMetal = 1u << 6,     // the worst piece is of metal
		kNeedShoulder = 1u << 7,  // a pauldron is missing
		kNeedGreave = 1u << 8,    // a leg plate is
		kNeedShield = 1u << 9,    // the shield was destroyed
		kNeedFoe = 1u << 10,      // 0.34.0: the speaker fights the player
		kNeedBandit = 1u << 11,   // ... and is a bandit
		kNeedFriend = 1u << 12,   // the speaker does not (so that all an enemy says is in the enemies' voice: tools\voice_bsa.py)
		kNeedNever = 1u << 31     // a word not known here: the line is left out
	};
	inline constexpr std::pair<std::string_view, std::uint32_t> kNeeds[]{ { "host", kNeedHost }, { "sword", kNeedSword }, { "axe", kNeedAxe }, { "ring", kNeedRing },
		{ "cloak", kNeedCloak }, { "horns", kNeedHorns }, { "metal", kNeedMetal }, { "shoulder", kNeedShoulder }, { "greave", kNeedGreave }, { "shield", kNeedShield }, { "foe", kNeedFoe }, { "bandit", kNeedBandit }, { "friend", kNeedFriend } };

	struct Line
	{
		std::string   id;         // r01.., p0001.., a0001..: never reused
		int           situation = 0;
		bool          unkind = false;
		int           least = 0;  // 1 battered, 2 torn, 3 in ruins
		std::uint32_t needs = 0;
		int           number = 0;  // its answer in the .esp (NumberOf)
		std::string   english, french;
	};

	// r01-r30 -> 0-29, p0001-p0450 -> 30-479, a0001-a1000 -> 480-1479, b0001-b0370 -> 1480-1849; -1: not one of these (said as a subtitle only)
	inline int NumberOf(std::string_view a_id)
	{
		if (a_id.size() < 2 || a_id.size() > 5)
			return -1;
		int n = 0;
		for (const char c : a_id.substr(1)) {
			if (c < '0' || c > '9')
				return -1;
			n = n * 10 + (c - '0');
		}
		switch (a_id[0]) {
		case 'r':
			return n >= 1 && n <= 30 ? n - 1 : -1;
		case 'p':
			return n >= 1 && n <= 450 ? 29 + n : -1;
		case 'a':
			return n >= 1 && n <= 1000 ? 479 + n : -1;
		case 'b':
			return n >= 1 && n <= 370 ? 1479 + n : -1;  // the .esp has no number after these
		default:
			return -1;
		}
	}

	// the file's text (UTF-8) -> the lines; what cannot be read is counted in o_bad and left out
	inline std::vector<Line> Parse(std::string_view a_text, int* o_bad = nullptr)
	{
		std::vector<Line>               out;
		std::unordered_set<std::string> ids;
		int                             bad = 0;
		for (std::size_t pos = 0; pos < a_text.size();) {
			const auto       end = (std::min)(a_text.find('\n', pos), a_text.size());
			std::string_view row = a_text.substr(pos, end - pos);
			pos = end + 1;
			if (!row.empty() && row.back() == '\r')
				row.remove_suffix(1);
			if (row.empty() || row.front() == '#')
				continue;
			std::array<std::string_view, 7> col{};
			std::size_t                     n = 0;
			for (std::size_t p = 0; n < col.size(); ++n) {
				const auto tab = n + 1 < col.size() ? row.find('\t', p) : std::string_view::npos;
				col[n] = row.substr(p, tab == std::string_view::npos ? tab : tab - p);
				if (tab == std::string_view::npos) {
					++n;
					break;
				}
				p = tab + 1;
			}
			const auto name = std::ranges::find(kNames, col[1]);
			if (n < 6 || col[0].empty() || name == kNames.end() || col[5].empty() || !ids.emplace(col[0]).second) {
				++bad;
				continue;
			}
			Line l;
			l.id = col[0];
			l.situation = static_cast<int>(name - kNames.begin());
			l.unkind = col[2] == "unkind";
			l.least = col[3].size() == 1 && col[3][0] >= '0' && col[3][0] <= '3' ? col[3][0] - '0' : 0;
			for (std::size_t p = 0; p < col[4].size();) {
				const auto c = (std::min)(col[4].find(',', p), col[4].size());
				const auto word = col[4].substr(p, c - p);
				const auto it = std::ranges::find(kNeeds, word, &std::pair<std::string_view, std::uint32_t>::first);
				l.needs |= it != std::end(kNeeds) ? it->second : static_cast<std::uint32_t>(kNeedNever);
				p = c + 1;
			}
			l.number = NumberOf(l.id);
			l.english = col[5];
			l.french = col[6];
			out.push_back(std::move(l));
		}
		if (o_bad)
			*o_bad = bad;
		return out;
	}

	// 0.34.0: what broke on someone -> what they speak of. a_zone: 0-1 shoulders, 2-3 arms, 4-7 legs, -1 none; a_whole: the piece is in ruins or gone
	enum class Part { kBody, kHead, kHands, kFeet, kShield };
	inline int SelfSituation(Part a_part, int a_zone, bool a_whole)
	{
		switch (a_part) {
		case Part::kHead:
			return kSelfHelmet;
		case Part::kHands:
			return kSelfArm;
		case Part::kFeet:
			return kSelfLeg;
		case Part::kShield:
			return kSelfShield;
		default:
			return a_whole ? kSelfRuin : a_zone < 0 ? kSelfBreak : a_zone < 2 ? kSelfShoulder : a_zone < 4 ? kSelfArm : kSelfLeg;
		}
	}

	// what someone who looks at the player can see and know
	struct Scene
	{
		int           role = kRoleFolk;
		int           look = 0;  // the player's armour: 0 fine, 1 battered, 2 torn, 3 in ruins
		bool          helmetSplit = false, helmetLost = false, chest = false, back = false, shoulder = false, gauntlet = false, greave = false, boot = false, shield = false, blade = false;
		bool          metal = false, leather = false, fur = false;
		int           element = -1;  // kFire, kIce, kShock or kAcid: the last spell that marked it; kMagic: another
		bool          again = false, often = false, fixed = false, intact = false, powder = false;
		bool          inn = false, court = false, temple = false, cold = false, rust = false, night = false;
		bool          shift = false, dragon = false, lowHealth = false, ownTorn = false;
		bool          unkind = true;  // unkind lines allowed, from this one
		std::uint32_t has = 0;        // Need bits that hold
	};

	// the situations that fit, with their weight: what is particular counts more than what is always true
	inline std::vector<std::pair<int, float>> Fitting(const Scene& a_s)
	{
		std::vector<std::pair<int, float>> out;
		const auto                         add = [&](bool a_if, int a_situation, float a_weight) {
            if (a_if)
                out.emplace_back(a_situation, a_weight);
		};
		// just mended: nothing else is worth saying
		if (a_s.look == 0 && (a_s.powder || a_s.fixed)) {
			add(a_s.powder, kPowder, 1.0f);
			add(a_s.fixed, kFixed, 3.0f);
			return out;
		}
		add(a_s.lowHealth, kLowHealth, 8.0f);
		add(a_s.helmetLost, kHelmetLost, 3.0f);
		add(a_s.shield, kShield, 3.0f);
		add(a_s.blade, kBlade, 3.0f);
		if (a_s.look <= 0) {
			add(a_s.intact && out.empty(), kIntact, 1.0f);
			return out;
		}
		const int state = (std::min)(a_s.look, 3) - 1;
		if (a_s.role <= kRoleFolk) {
			const bool trade = a_s.role == kRoleSmith || a_s.role == kRoleMerchant;  // they speak shop first
			add(true, a_s.role * 3 + state, trade ? 8.0f : 5.0f);
			add(true, kGuardAny + a_s.role, trade ? 5.0f : 4.0f);
		} else {
			add(true, kSoldier + (a_s.role - kRoleSoldier), 5.0f);
			add(true, kFolkWorn + state, 3.0f);
			add(true, kFolkAny, 2.0f);
		}
		add(a_s.helmetSplit, kHelmetSplit, 3.0f);
		add(a_s.chest, kChest, 3.0f);
		add(a_s.back, kBack, 3.0f);
		add(a_s.shoulder, kShoulder, 3.0f);
		add(a_s.gauntlet, kGauntlet, 3.0f);
		add(a_s.greave, kGreave, 2.0f);
		add(a_s.boot, kBoot, 3.0f);
		add(a_s.metal, kMetal, 1.5f);
		add(a_s.leather, kLeather, 1.5f);
		add(a_s.fur, kFur, 2.0f);
		add(a_s.element >= kFire && a_s.element <= kAcid, a_s.element, 4.0f);
		add(a_s.element >= kFire && a_s.element <= kMagic, kMagic, 1.0f);
		add(a_s.again, kAgain, 5.0f);
		add(a_s.often, kOften, 2.5f);
		add(a_s.inn, kInn, 4.0f);
		add(a_s.court, kCourt, 5.0f);
		add(a_s.temple, kTemple, 6.0f);
		add(a_s.cold, kCold, 2.0f);
		add(a_s.rust, kRust, 2.5f);
		add(a_s.night, kNight, 1.0f);
		add(a_s.shift, kShift, 6.0f);
		add(a_s.dragon, kDragon, 4.0f);
		add(a_s.ownTorn, kFollowerOwn, 3.0f);
		return out;
	}

	inline bool Fits(const Line& a_l, const Scene& a_s)
	{
		return a_l.least <= a_s.look && (a_l.needs & ~a_s.has) == 0 && (a_s.unkind || !a_l.unkind);
	}

	// A line for the scene: a situation drawn by weight among those that have one to say, then one of its lines not said yet
	// (io_said: the ids; once all were said, they may come again). a_only: that situation, whatever the scene (combat). Null: nothing to say
	inline const Line* Pick(const std::vector<Line>& a_lines, const Scene& a_s, std::unordered_set<std::string>& io_said, std::mt19937& a_rng, int a_only = -1)
	{
		// 0.34.0: what broke on them: mostly a line about that part, now and then one about any
		const auto fitting = a_only > kSelfBreak ? std::vector<std::pair<int, float>>{ { a_only, 4.0f }, { kSelfBreak, 1.0f } } :
		                     a_only >= 0         ? std::vector<std::pair<int, float>>{ { a_only, 1.0f } } :
		                                           Fitting(a_s);
		std::vector<std::vector<const Line*>> all(fitting.size()), fresh(fitting.size());
		for (auto& l : a_lines)
			for (std::size_t i = 0; i < fitting.size(); ++i)
				if (fitting[i].first == l.situation && Fits(l, a_s)) {
					all[i].push_back(&l);
					if (!io_said.contains(l.id))
						fresh[i].push_back(&l);
				}
		std::vector<double> weight(fitting.size());
		double              sum = 0.0;
		for (std::size_t i = 0; i < fitting.size(); ++i)
			sum += weight[i] = all[i].empty() ? 0.0 : fitting[i].second * (fresh[i].empty() ? 0.1 : 1.0);  // all of them said already: rather something else
		if (sum <= 0.0)
			return nullptr;
		const auto i = std::discrete_distribution<std::size_t>(weight.begin(), weight.end())(a_rng);
		if (fresh[i].empty()) {
			for (auto* l : all[i])
				io_said.erase(l->id);
			fresh[i] = all[i];
		}
		const auto* line = fresh[i][std::uniform_int_distribution<std::size_t>(0, fresh[i].size() - 1)(a_rng)];
		io_said.insert(line->id);
		return line;
	}
}
