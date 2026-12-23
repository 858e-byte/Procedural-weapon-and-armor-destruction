// Procedural Armor Destruction - desk test of src\Element.h on every harmful effect of the author's plugins (work\spell_survey.py writes
// them: plugin, editor id, name, resistance, keywords). Usage: element <spells.tsv> [list]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/Element.h"
#include "../../src/Ward.h"

#include <cstdio>
#include <fstream>
#include <map>

using namespace PAD::Element;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	int  bad = 0;
	auto check = [&](const char* a_what, int a_got, int a_want) {
		if (a_got != a_want) {
			std::printf("WRONG: %s: %d, not %d\n", a_what, a_got, a_want);
			++bad;
		}
	};
	const auto fixes = ReadFixes("; a note\r\nRime Blossom = frost\r\nvoid = none ; why\nfoo = nothing\nSpecial Spells.esp = acid\n");
	check("three good lines", static_cast<int>(fixes.size()), 3);
	check("resistance", Of(41, "", "", "", {}), kFire);
	check("keyword when magic resists", Of(44, "Honed Bolt", "MagicDamageShock EldenItemMagic", "", {}), kShock);
	check("stone", Of(-1, "Stone Damage", "IconMagicEarth NaturaDestructionStone", "", {}), kStone);
	check("acid", Of(40, "Acidbolt", "_VENOM_MagicDamagePoison", "", {}), kAcid);
	check("placid is no acid", Of(-1, "Placid Voice", "", "", {}), kNone);
	check("voice is no ice", Of(-1, "Voice of the Sky", "MagicShout", "", {}), kNone);
	check("plain poison corrodes (0.19.0)", Of(40, "Poison Damage", "MAG_MagicDamagePoison", "", {}), kPoison);
	check("a poison on a blade stays in the body", Of(40, "Damage Health", "MagicAlchDamageHealth MagicAlchHarmful", "", {}), kNone);
	check("a drain", Of(44, "Drain Life", "", "", {}), kNone);
	check("sun", Of(44, "Sun Damage", "MAG_MagicDamageSun", "", {}), kSun);
	check("shadow", Of(44, "Shadowbolt", "_SSPMagicDamageShadow", "", {}), kShadow);
	check("astral", Of(44, "Starfall", "_A_MagicDamageAstral", "", {}), kArcane);
	check("a vampire's drain", Of(44, "Vampiric Drain", "MagicVampireDrain", "", {}), kNone);
	check("lightning is no light", Of(42, "Lightning Bolt", "MagicDamageShock", "", {}), kShock);
	check("earth that also says fire", Of(44, "Gravel", "MagicDamageFire MagicDamageEarth", "", {}), kStone);
	check("water that also says frost", Of(43, "Torrent", "MagicDamageFrost MagicDamageWater", "", {}), kWater);
	check("a weakness wounds nothing", Of(41, "Weakness to Fire", "", "", {}), kNone);
	check("corrected", Of(41, "Rime Blossom", "MagicDamageFrost", "", fixes), kFrost);
	check("raw magic with no word (0.20.1)", Of(44, "Sword Intent Blast 1", "", "", {}), kArcane);
	check("the mind", Of(44, "Psychic Intrusion", "", "", {}), kNone);
	check("no name at all", Of(44, "", "", "", {}), kNone);
	check("thunder by its name", Of(44, "Thunder Smite", "", "", {}), kShock);
	check("switched off", Of(43, "Void Frost", "", "", fixes), kNone);
	check("a whole plugin", Of(44, "x", "", "special spells.esp", fixes), kAcid);

	// 0.15.2: enchanted pieces (src\\Ward.h), in percent of the spell that gets to the piece
	const PAD::Ward::Rules r;
	auto                   left = [&](float p, float w, float d) { return static_cast<int>(std::lround(PAD::Ward::Left(p, w, d, r) * 100.0f)); };
	check("nothing", left(0, 0, 0), 100);
	check("60 % new", left(60, 60, 0), 40);
	check("60 % half worn: 45", left(60, 60, 50), 55);
	check("60 % about to break: 30", left(60, 60, 100), 70);
	check("the cap", left(100, 100, 0), 15);
	check("a potion of 40 % counts for 10", left(0, 40, 80), 90);
	check("both", left(50, 90, 0), 40);
	check("the wearer's weakness", left(0, -100, 0), 125);
	check("a cursed piece, worn or not", left(-50, -50, 100), 150);
	check("a number gone wrong", left(std::nanf(""), 0, 0), 100);
	for (float p = 0; p <= 100; p += 10)
		for (float d = 0; d < 100; d += 10)
			check("wear never helps", left(p, p, d) <= left(p, p, d + 10), 1);

	std::ifstream                           f(argv[1], std::ios::binary);
	std::string                             line;
	std::map<int, int>                      n, before;
	std::map<int, std::vector<std::string>> won;
	int                                     total = 0;
	while (std::getline(f, line)) {
		std::vector<std::string> c;
		for (std::size_t i = 0; i <= line.size();) {
			const auto e = line.find('\t', i);
			c.push_back(line.substr(i, e - i));
			i = e == std::string::npos ? line.size() + 1 : e + 1;
		}
		if (c.size() < 5)
			continue;
		++total;
		const int resist = std::atoi(c[3].c_str()), k = Of(resist, c[2], c[4], c[0], {});
		++n[k];
		++before[resist == 41 ? kFire : resist == 42 ? kShock : resist == 43 ? kFrost : kNone];
		if (k != kNone && (resist < 41 || resist > 43))
			won[k].push_back(c[0] + " | " + (c[2].empty() ? c[1] : c[2]));
	}
	std::printf("%d harmful effects\n", total);
	for (auto& [name, k] : kNames)
		std::printf("  %-10s %5d   (0.15.0: %d)\n", std::string(name).c_str(), n[k], before[k]);
	if (argc > 2)
		for (auto& [k, l] : won)
			for (std::size_t i = 0; i < l.size(); i += (std::max)(std::size_t{ 1 }, l.size() / 14))
				std::printf("    %d %s\n", k, l[i].c_str());
	const bool ok = !bad && total > 100 && n[kFire] > before[kFire] * 9 / 10 && n[kFrost] > before[kFrost] * 8 / 10 && n[kShock] > before[kShock] * 8 / 10 && n[kAcid] && n[kStone];
	std::printf(ok ? "ALL OK\n" : "FAILED\n");
	return ok ? 0 : 1;
}
