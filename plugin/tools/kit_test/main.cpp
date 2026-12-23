// The field repair kit, without the game (0.35.0): which gesture for which wear, when a blow is heard, where the kit lies; and that the
// frames of the blows are those the clips were made with (kit\gestures.py). Usage: kit_test <plugin folder>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/KitCore.h"
#include "../../src/KitLay.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>

using namespace PAD::KitCore;
static int bad = 0;
static void Is(bool a_ok, const char* a_what)
{
	std::printf("%s  %s\n", a_ok ? "ok  " : "FAIL", a_what);
	bad += !a_ok;
}
// 0.35.4: every shield and blade of the game (work\\lab\\lay.bin, made by kit\\lay_export.py), whole and half gone, on the anvil
static void Real(const std::string& a_file, const char* a_out)
{
	using namespace PAD::KitLay;
	std::ifstream f(a_file, std::ios::binary);
	std::ofstream o;
	if (a_out)
		o.open(a_out);
	int   h[4], shields = 0, blades = 0, wrong = 0;
	float worst = 0, worstHalf = 0;
	while (f.read(reinterpret_cast<char*>(h), 16)) {
		std::string n(static_cast<std::size_t>(h[1]), 0);
		f.read(n.data(), h[1]);
		std::vector<Point>              v(static_cast<std::size_t>(h[2]));
		std::vector<std::array<int, 3>> t(static_cast<std::size_t>(h[3]));
		f.read(reinterpret_cast<char*>(v.data()), 12ll * h[2]);
		f.read(reinterpret_cast<char*>(t.data()), 12ll * h[3]);
		const auto lay = [&](int a_half) {
			std::vector<std::array<Point, 3>> tri;
			for (const auto& i : t)
				if (const std::array<Point, 3> c{ v[static_cast<std::size_t>(i[0])], v[static_cast<std::size_t>(i[1])], v[static_cast<std::size_t>(i[2])] };
					!a_half || (h[0] == 0 ? (a_half == 1 ? c[0].x : c[0].y) < 4 : c[0].y < 25))
					tri.push_back(c);
			std::vector<Sample> s;
			Spread(tri.size(), [&](std::size_t i) { return tri[i]; }, 2500, s);
			const bool axe = n.find("axe") != n.npos;
			auto       p = h[0] == 0 ? Shield(s) : Blade(s, a_half != 0 && !axe, axe);
			if (h[0] == 0) {  // under the hammer there is something, at the height of its face
				float high = -99;
				for (const auto& q : s)
					if (const Point w = p(q.at); std::hypot(w.x - kHit.x, w.y - kHit.y) < 1.8f)
						high = (std::max)(high, w.z);
				if (std::fabs(high - kHit.z) > 0.05f)
					p.cost = 1000;
			}
			return p;
		};
		const auto p = lay(0);
		if (h[0] == 0) {
			++shields;
			worst = (std::max)(worst, p.cost);
			for (const int half : { 1, 2 }) {
				const float c = lay(half).cost;
				worstHalf = (std::max)(worstHalf, c);
				if (c > 25)
					std::printf("      %s, half gone (%d): %.1f\n", n.c_str(), half, c);
			}
			if (p.cost > 8)
				std::printf("      %s: %.1f\n", n.c_str(), p.cost), ++wrong;
		} else {
			++blades;
			if (n.find("broken") == n.npos && (p.cost > 0 || lay(1).cost > 0))
				std::printf("      %s: no place\n", n.c_str()), ++wrong;
		}
		if (o) {
			o << n << '\t' << h[0];
			for (const auto& row : p.r)
				o << '\t' << row.x << '\t' << row.y << '\t' << row.z;
			o << '\t' << p.t.x << '\t' << p.t.y << '\t' << p.t.z << '\n';
		}
	}
	std::printf("      %d shields (worst %.1f, half gone %.1f), %d blades\n", shields, worst, worstHalf, blades);
	Is(shields >= 25 && blades >= 100 && !wrong && worstHalf <= 25, "the game's own shields and blades lie on the anvil");
}
// 0.36.0: from anywhere round the kit, the way to its place never crosses the anvil
static void Ways()
{
	bool good = true, round = false;
	for (const float turn : { 0.0f, 1.1f, 3.0f, -2.2f })
		for (const float size : { 0.9f, 1.0f, 1.1f }) {
			const Point kit{ 500, -300, 20 }, spot = Spot(kit, turn, size), back = ToWorld(spot, turn, size, kKit);
			good = good && std::hypot(back.x - kit.x, back.y - kit.y) < 0.01f && std::fabs(back.z - kit.z) < 0.01f;
			for (int a = 0; a < 72; ++a)
				for (const float far_ : { 50.0f, 80.0f, 120.0f, 150.0f }) {
					Point at{ kit.x + far_ * std::cos(a * 0.0873f), kit.y + far_ * std::sin(a * 0.0873f), 20 };
					const auto way = Way(at, kit, turn, size);
					round = round || way.size() == 2;
					good = good && way.size() <= 2 && std::hypot(way.back().x - spot.x, way.back().y - spot.y) < 0.01f;
					for (const auto& to : way) {
						for (int k = 0; k <= 50; ++k)
							if (std::hypot(at.x + (to.x - at.x) * k / 50 - kit.x, at.y + (to.y - at.y) * k / 50 - kit.y) < 24.0f * size)
								good = false;
						at = to;
					}
				}
		}
	Is(good && round, "the way to the kit's place goes round its anvil");
	Is(Reach(1.4f, 75) == 75 && Reach(0, 75) == 220 && Reach(0.7f, 75) > 100, "the kit is set down where one looks");
	Is(std::fabs(Turn(6.3f)) < 0.1f && std::fabs(Turn(-3.5f) - 2.783f) < 0.01f, "the shortest turn");
}
static Plan Of(Worst a, Worst w) { return Choose(a, w); }

int main(int argc, char** argv)
{
	const auto is = [](const Plan& p, Gesture g, Work w, bool of) { return p.gesture == g && p.work == w && p.ofWeapon == of; };
	Is(is(Of({ 50, 0 }, {}), Gesture::kHammer, Work::kPlate, false), "metal armour: the hammer on a plate");
	Is(is(Of({ 50, 1 }, {}), Gesture::kAwl, Work::kHide, false), "leather: the awl on a hide");
	Is(is(Of({ 50, 2 }, {}), Gesture::kAwl, Work::kHide, false), "cloth and fur: the awl");
	Is(is(Of({ 50, 1, true }, {}), Gesture::kHammer, Work::kShield, false), "a shield, hide or not: the hammer on a shield");
	Is(is(Of({ 20, 0 }, { 50, 0, false, true }), Gesture::kStone, Work::kReal, true), "a worn blade: the whetstone on their own weapon");
	Is(is(Of({ 20, 0 }, { 230, 0, false, true, true }), Gesture::kHammer, Work::kBlade, true), "a snapped blade: the hammer on the two halves");
	Is(is(Of({ 20, 0 }, { 50 }), Gesture::kHammer, Work::kPlate, true), "a mace, a bow: the hammer");
	Is(is(Of({ 230, 0 }, { 50, 0, false, true }), Gesture::kHammer, Work::kPlate, false), "the worst decides");

	{  // 0.35.2: one gesture for each of the armour, the shield, the weapon
		const Worst none, plate{ 50, 0 }, shield{ 80, 0, true }, sword{ 30, 0, false, true };
		const auto  both = Jobs(none, shield, sword, 2), all = Jobs(plate, shield, sword, 2), one = Jobs(none, none, sword, 2), five = Jobs(none, shield, sword, 5);
		Is(both.size() == 2 && is(both[0].plan, Gesture::kHammer, Work::kShield, false) && is(both[1].plan, Gesture::kStone, Work::kReal, true) && both[0].turns == 1 && both[1].turns == 1,
			"sword and shield: the hammer on the shield, then the stone on the sword, one turn each");
		Is(all.size() == 3 && all[0].from == 0 && all[1].from == 1 && all[2].from == 2 && all[0].turns + all[1].turns + all[2].turns == 3, "all three: the armour first, one turn each");
		Is(one.size() == 1 && one[0].turns == 2, "the sword alone: both turns");
		Is(five.size() == 2 && five[0].turns == 3 && five[1].turns == 2, "five turns for two: three and two");
		Is(Jobs(none, none, none, 2).empty(), "nothing worn: nothing to do");
		// 0.37.0: the list of the pieces, and what each takes
		bool all1 = true;
		for (int total = 1; total <= 40; ++total) {
			std::vector<int> seen(static_cast<std::size_t>(total));
			for (int page = 0; page < Pages(total); ++page) {
				const int rows = Rows(total, page), buttons = rows + (Pages(total) > 1) + 1;
				all1 &= rows > 0 && buttons <= 7;
				for (int b = 0; b < buttons; ++b) {
					const int n = Pick(b, total, page);
					if (n >= 0 && n < total)
						++seen[static_cast<std::size_t>(n)];
					else
						all1 &= n == (b == buttons - 1 ? kBack : kMore);
				}
			}
			for (int n : seen)
				all1 &= n == 1;
		}
		Is(all1, "1 to 40 pieces: each has its button, once; the last button is always Back");
		Is(Need(true, 3, 1) == 3 && Need(true, 0, 1) == 0 && Need(false, 3, 0) == 1 && Need(false, 0, 0) == 0, "the price: the recipe's, one leather strips without one, free when hardly worn");
		std::string accents;
		for (int i = 0; i < 40; ++i)
			accents += "Ã©";
		Is(Short(std::string(34, 'a')) == std::string(34, 'a') && Short(std::string(35, 'a')) == std::string(31, 'a') + "..." && Short(accents) == accents.substr(0, 62) + "...",
			"a long name is cut to fit, never inside an accented letter");
		std::vector<Item> list(3);
		list[0].worst.how = 20, list[1].worst.how = 300, list[2].worst.how = 90;
		Sort(list);
		Is(list[0].worst.how == 300 && list[2].worst.how == 20, "the most worn first");
		// as Kit.cpp steps: from one to the next the clock goes on, no blow lost or heard twice
		int n = 0, want = 0;
		std::size_t at = 0;
		for (const auto& j : all)
			want += j.turns * static_cast<int>(Beats(j.plan.gesture).size());
		for (float t = 0, dt = 0; at < all.size();) {
			t += dt = 0.0251f;
			n += Passed(all[at].plan.gesture, t - dt - (t - dt <= 0.0f ? 0.001f : 0.0f), std::fmin(t, kLoop * all[at].turns - 0.001f));
			if (t < kLoop * all[at].turns)
				continue;
			t -= kLoop * all[at++].turns;
			if (at < all.size())
				n += Passed(all[at].plan.gesture, -0.001f, t);
		}
		std::printf("      three in a row: %d blows, %d in the clips\n", n, want);
		Is(n == want, "three in a row: every blow once");
	}

	for (int g = 0; g < 3; ++g) {
		// two turns in uneven steps, as frames come: each blow once, none lost
		int   n = 0;
		float t = 0;
		for (int i = 0; t < 2 * kLoop - 0.001f; ++i) {
			const float to = std::fmin(t + 0.004f + 0.0137f * static_cast<float>(i % 7), 2 * kLoop - 0.001f);
			n += Passed(static_cast<Gesture>(g), i ? t : -0.001f, to);
			t = to;
		}
		std::printf("      gesture %d: %d blows in two turns\n", g, n);
		Is(n == 2 * static_cast<int>(Beats(static_cast<Gesture>(g)).size()), "every blow is heard once");
	}

	const auto near = [](const Point& p, float x, float y) { return std::fabs(p.x - x) < 0.01f && std::fabs(p.y - y) < 0.01f; };
	Is(near(ToWorld({ 100, 200, 0 }, 0.0f, 1, { 4, 43 }), 104, 243), "facing north: the kit is north, a little east");
	Is(near(ToWorld({ 100, 200, 0 }, 1.5707963f, 1, { 4, 43 }), 143, 196), "facing east: the kit is east, a little south");
	Is(near(ToWorld({ 0, 0, 0 }, 0.0f, 1.03f, { 0, 100 }), 0, 103), "a tall one: farther");

	Ways();
	if (argc > 1) {
		Real(std::string(argv[1]) + "/work/lab/lay.bin", argc > 2 ? argv[2] : nullptr);
		std::ifstream     in(std::string(argv[1]) + "/kit/gestures.py");
		const std::string s((std::istreambuf_iterator<char>(in)), {});
		std::smatch       m;
		std::string       line;
		if (std::regex_search(s, m, std::regex(R"(BL = \[(.*?)\]; HIT)")))
			line = m[1];
		std::vector<int> f;
		const std::regex one(R"(\((\d+),)");
		for (std::sregex_iterator i(line.begin(), line.end(), one), e; i != e; ++i)
			f.push_back(std::stoi((*i)[1]));
		bool same = f.size() == Beats(Gesture::kHammer).size();
		for (std::size_t i = 0; same && i < f.size(); ++i)
			same = std::fabs(Beats(Gesture::kHammer)[i] - static_cast<float>(f[i] - 1) / 30.0f) < 1e-4f;
		Is(same, "the hammer's blows are those of the clip");
		std::ifstream     e(std::string(argv[1]) + "/data/ProceduralArmorDestruction.esp", std::ios::binary);
		const std::string b((std::istreambuf_iterator<char>(e)), {});
		for (const char* tool : { "Hammer", "Awl", "Whetstone" }) {
			std::ifstream     h(std::string(argv[1]) + "/data/meshes/actors/character/animations/OpenAnimationReplacer/ProceduralArmorDestruction/" + tool + "/IdleKneelEnter.hkx", std::ios::binary);
			const std::string c((std::istreambuf_iterator<char>(h)), {});
			const std::string id = std::string("PAD_Kit") + (std::string(tool) == "Whetstone" ? "Stone" : tool);
			Is(c.find("AnimObjLoad." + id) != std::string::npos && c.find("AnimObjDraw." + id) != std::string::npos && b.find(id + '\0') != std::string::npos, (id + ": the clip takes in hand what the plugin names").c_str());
		}
	}
	std::printf(bad ? "%d FAILED\n" : "ALL OK\n", bad);
	return bad != 0;
}
