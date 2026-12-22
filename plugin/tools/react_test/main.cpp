// Procedural Armor Destruction (0.31.0) - desk test of src\ReactCore.h on the real list of lines:
//   react_test <ProceduralArmorDestruction_Lines.tsv>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/ReactCore.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>

using namespace PAD::ReactCore;

static int g_bad = 0;
static void Check(bool a_ok, const std::string& a_what)
{
	if (!a_ok) {
		++g_bad;
		std::cout << "BAD: " << a_what << "\n";
	}
}

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	std::ifstream     f(argv[1], std::ios::binary);
	const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	int               unread = 0;
	const auto        lines = Parse(text, &unread);
	std::cout << lines.size() << " lines, " << unread << " not read\n";
	Check(unread == 0 && lines.size() == 1675, "the list is not whole");
	std::set<int>                           numbers;
	std::map<int, int>                      per;
	std::map<std::string, const Line*>      byId;
	for (auto& l : lines) {
		Check(l.number >= 0 && numbers.insert(l.number).second, "number of " + l.id);
		Check(!(l.needs & kNeedNever), "unknown need of " + l.id);
		Check(!l.french.empty(), "no French for " + l.id);
		++per[l.situation];
		byId[l.id] = &l;
	}
	for (int i = 0; i < kSituations; ++i)
		Check(per[i] > 0, "no line for " + std::string(kNames[i]));

	// broken rows are left out, the rest is read; "\r\n", comments, a byte that ends the file
	int  bad = 0;
	auto odd = Parse("# c\r\nx1\tNight\tunkind\t2\thost,ring\tHi\tSalut\r\nx1\tNight\tplain\t0\t\tTwice\t\nx2\tNowhere\tplain\t0\t\tHi\t\n\nx3\tNight\nx4\tNight\tplain\t9\tbanana\tHi", &bad);
	Check(odd.size() == 2 && bad == 3 && odd[0].unkind && odd[0].least == 2 && odd[0].needs == (kNeedHost | kNeedRing) && odd[0].number == -1 && odd[1].needs == kNeedNever && odd[1].least == 0, "broken rows");
	Check(Parse("").empty(), "an empty file");

	// every scene drawn at random: what is said fits it, and nothing comes twice while something else of the same situation is left
	std::mt19937                    rng(7);
	std::unordered_set<std::string> said;
	std::set<std::string>           heard;
	std::map<int, int>              count;
	const auto                      coin = [&](double p) { return std::bernoulli_distribution(p)(rng); };
	int                             silent = 0;
	const int                       kScenes = 400000;
	for (int n = 0; n < kScenes; ++n) {
		Scene s;
		s.role = std::uniform_int_distribution<int>(0, kRoles - 1)(rng);
		s.look = std::uniform_int_distribution<int>(0, 3)(rng);
		s.unkind = coin(0.7);
		for (bool* b : { &s.helmetSplit, &s.helmetLost, &s.chest, &s.back, &s.shoulder, &s.gauntlet, &s.greave, &s.boot, &s.shield, &s.blade, &s.metal, &s.leather, &s.fur, &s.again, &s.often, &s.intact, &s.inn, &s.court,
				 &s.temple, &s.cold, &s.rust, &s.night, &s.shift, &s.dragon, &s.lowHealth, &s.ownTorn })
			*b = coin(0.15);
		s.fixed = s.look == 0 && coin(0.3);
		s.powder = coin(0.1);
		if (coin(0.3))
			s.element = std::uniform_int_distribution<int>(kFire, kMagic)(rng);
		s.has = static_cast<std::uint32_t>(rng()) & 0x3FFu;
		const auto  fitting = Fitting(s);
		const auto* l = Pick(lines, s, said, rng);
		if (!l) {
			++silent;
			Check(s.look == 0, "nobody speaks of a worn armour");
			continue;
		}
		Check(std::ranges::any_of(fitting, [&](auto& p) { return p.first == l->situation; }) && Fits(*l, s), "a line that does not fit: " + l->id);
		Check(!(l->unkind && !s.unkind), "unkind when turned off: " + l->id);
		heard.insert(l->id);
		++count[l->situation];
	}
	int general = 0, ofPart = 0;
	for (int i = kEnemyBreak; i <= kSelfRuin; ++i) {
		std::set<std::string> once;
		Scene                 s;
		s.look = 3;
		s.has = kNeedFoe | kNeedBandit | kNeedFriend | kNeedSword | kNeedAxe;
		for (int n = 0; n < per[i];) {
			const auto* l = Pick(lines, s, said, rng, i);
			if (l && i > kSelfBreak && l->situation == kSelfBreak) {
				++general;
				continue;
			}
			++n, ++ofPart;
			Check(l && l->situation == i && once.insert(l->id).second, "twice before all were said: " + std::string(kNames[i]));
			if (l)
				heard.insert(l->id);
		}
		Check(Pick(lines, s, said, rng, i) != nullptr, "silent once all were said");
	}
	// 0.34.0: who may say what, when something of theirs breaks
	std::cout << "of their own armour: " << general << " general lines among " << ofPart << "\n";
	for (int i = kSelfBreak; i <= kSelfRuin; ++i)
		for (std::uint32_t has : { static_cast<std::uint32_t>(kNeedFriend), static_cast<std::uint32_t>(kNeedFoe), static_cast<std::uint32_t>(kNeedFoe | kNeedBandit) }) {
			Scene s;
			s.look = 3, s.has = has;
			int own = 0;
			for (int n = 0; n < 500; ++n) {
				const auto* l = Pick(lines, s, said, rng, i);
				Check(l && (l->needs & ~has) == 0 && (l->situation == i || l->situation == kSelfBreak), "wrong speaker in " + std::string(kNames[i]));
				own += l && l->situation == i;
			}
			Check(i == kSelfBreak || ((has & kNeedFoe) ? own > 300 : own == 0), "share of " + std::string(kNames[i]));
		}
	const auto at = [](Part p, int z, bool w) { return SelfSituation(p, z, w); };
	Check(at(Part::kHead, -1, true) == kSelfHelmet && at(Part::kHands, 3, false) == kSelfArm && at(Part::kFeet, -1, true) == kSelfLeg && at(Part::kShield, -1, true) == kSelfShield &&
			  at(Part::kBody, 0, false) == kSelfShoulder && at(Part::kBody, 1, false) == kSelfShoulder && at(Part::kBody, 2, false) == kSelfArm && at(Part::kBody, 4, false) == kSelfLeg &&
			  at(Part::kBody, 7, false) == kSelfLeg && at(Part::kBody, -1, true) == kSelfRuin && at(Part::kBody, -1, false) == kSelfBreak,
		"the part -> what they speak of");
	for (auto& l : lines)
		Check(heard.contains(l.id), "never said: " + l.id + " " + l.english);
	std::cout << kScenes << " scenes, " << silent << " silent (nothing to see), " << heard.size() << " different lines heard\n";

	// what a player meets most: a plain passer-by, a smith, an inn
	const auto share = [&](const char* a_name, Scene s) {
		std::map<int, int> c;
		for (int n = 0; n < 20000; ++n)
			if (const auto* l = Pick(lines, s, said, rng))
				++c[l->situation];
		std::cout << a_name << ":";
		for (auto& [i, k] : c)
			std::cout << " " << kNames[i] << " " << k / 200 << " %";
		std::cout << "\n";
	};
	Scene a;
	a.look = 2, a.metal = true, a.shoulder = true;
	share("passer-by, a pauldron lost", a);
	a.role = kRoleSmith;
	share("smith, the same", a);
	a.role = kRoleFolk, a.inn = true, a.element = kFire;
	share("in an inn, after fire", a);
	std::cout << (g_bad ? std::to_string(g_bad) + " BAD\n" : "ALL OK\n");
	return g_bad ? 1 : 0;
}
