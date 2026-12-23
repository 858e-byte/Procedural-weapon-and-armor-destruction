// Procedural Armor Destruction - the field repair kit: what needs no game (0.35.0), shared with tools\kit_test
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace PAD::KitCore
{
	enum class Gesture : int { kHammer, kAwl, kStone };  // as the clips of kit\gestures.py, and the animation folders
	enum class Work : int { kPlate, kShield, kBlade, kHide, kReal };  // what lies on the anvil; kReal: the player's own weapon

	struct Worst
	{
		float how = 0.0f;     // 0: nothing to mend; the higher, the worse
		int   matter = 0;     // armour: 0 metal, 1 leather, 2 cloth and fur
		bool  shield = false;
		bool  bladed = false;   // weapon: sword, dagger, axe
		bool  snapped = false;
	};

	struct Plan
	{
		Gesture gesture = Gesture::kHammer;
		Work    work = Work::kPlate;
		bool    ofWeapon = false;  // the worst is a weapon
	};

	inline Plan Choose(const Worst& a_armor, const Worst& a_weapon)
	{
		Plan p;
		if (a_weapon.how > a_armor.how) {
			p.ofWeapon = true;
			if (a_weapon.bladed && !a_weapon.snapped)
				p.gesture = Gesture::kStone, p.work = Work::kReal;
			else
				p.work = a_weapon.bladed ? Work::kBlade : Work::kPlate;  // a mace, a bow, a staff: a fitting is hammered
			return p;
		}
		if (a_armor.shield)
			p.work = Work::kShield;
		else if (a_armor.matter > 0)
			p.gesture = Gesture::kAwl, p.work = Work::kHide;
		return p;
	}

	// 0.35.2 (his question: "and for the swords with a shield?"): one gesture for each kind of worn thing: the armour, the shield, the weapon
	struct Job
	{
		Plan plan;
		int  from = 0;   // whose: 0 the armour, 1 the shield, 2 the weapon
		int  turns = 1;  // of the clip; the asked ones shared, at least one each
	};
	inline std::vector<Job> Jobs(const Worst& a_armor, const Worst& a_shield, const Worst& a_weapon, int a_turns)
	{
		std::vector<Job> o;
		const Worst*     all[3]{ &a_armor, &a_shield, &a_weapon };
		for (int i = 0; i < 3; ++i)
			if (all[i]->how > 0.0f)
				o.push_back({ i == 2 ? Choose({}, *all[i]) : Choose(*all[i], {}), i, 1 });
		for (int left = a_turns - static_cast<int>(o.size()), i = 0; left > 0 && !o.empty(); --left, ++i)
			++o[static_cast<std::size_t>(i) % o.size()].turns;
		return o;
	}
	// Open Animation Replacer looks at its conditions again 0.3 s before a loop ends, and the next clip begins with the loop: the marker
	// of the next gesture is there this long before (the scripts that take the old one away may be slow)
	inline constexpr float kAhead = 1.2f;

	inline constexpr float kLoop = 6.0f;  // seconds of one turn of each clip
	// when something is heard in one turn, in seconds; the frames of kit\gestures.py (30 a second, the first is 1)
	inline const std::vector<float>& Beats(Gesture a_g)
	{
		static const std::array<std::vector<float>, 3> t = []() {
			const std::array<std::vector<int>, 3> f{ { { 12, 34, 56, 78, 90, 128, 150, 172 }, { 26, 60, 114, 148 }, { 1, 46, 91, 136 } } };
			std::array<std::vector<float>, 3>     o;
			for (std::size_t i = 0; i < 3; ++i)
				for (int x : f[i])
					o[i].push_back(static_cast<float>(x - 1) / 30.0f);
			return o;
		}();
		return t[static_cast<int>(a_g)];
	}
	// how many beats passed between two moments of the loop (a_from < a_to, seconds since it began)
	inline int Passed(Gesture a_g, float a_from, float a_to)
	{
		const auto count = [&](float a_t) {
			if (a_t < 0.0f)
				return 0;
			const int turns = static_cast<int>(a_t / kLoop);
			int       n = turns * static_cast<int>(Beats(a_g).size());
			for (float b : Beats(a_g))
				n += b <= a_t - static_cast<float>(turns) * kLoop;
			return n;
		};
		return count(a_to) - count(a_from);
	}

	// 0.37.0 (his idea: "like the smithing table, but only to mend, with categories"): one thing of the player's that can be mended
	enum class Kind : int { kArmor, kClothes, kWeapon };
	struct Item
	{
		Worst         worst;
		Kind          kind = Kind::kArmor;
		std::uint32_t form = 0;
		std::uint64_t copy = 0;     // which of two of the same (0: one without a number)
		std::string   name;
		int           percent = 0;  // its wear
		bool          gone = false; // destroyed, in ruins, snapped
		int           units = 0;    // of its material, as at the benches
	};
	inline void Sort(std::vector<Item>& a_items)
	{
		std::ranges::stable_sort(a_items, [](const Item& x, const Item& y) { return x.worst.how != y.worst.how ? x.worst.how > y.worst.how : x.name < y.name; });
	}
	// what it takes: the recipe's material; without a recipe one leather strip, free where the benches are free too
	inline int Need(bool a_recipe, int a_units, int a_per)
	{
		return a_units <= 0 ? 0 : a_recipe ? a_units * a_per : 1;
	}
	// 0.37.0 (his wish: "so that it fits the screen"): a long name cut, between two letters (UTF-8), with "..."
	inline std::string Short(const std::string& a_name, std::size_t a_most = 34)
	{
		std::size_t letters = 0, at = a_name.size();
		for (std::size_t i = 0; i < a_name.size(); ++i)
			if ((static_cast<unsigned char>(a_name[i]) & 0xC0) != 0x80 && ++letters == a_most - 2)
				at = i;
		return letters <= a_most ? a_name : a_name.substr(0, at) + "...";
	}
	// the list lies in the text of the game's message box, the buttons only say its numbers: some interfaces lay every button on one line
	inline constexpr int kRows = 5;
	inline int           Pages(int a_total) { return (std::max)(1, (a_total + kRows - 1) / kRows); }
	inline int           Rows(int a_total, int a_page) { return std::clamp(a_total - a_page * kRows, 0, kRows); }
	inline constexpr int kMore = -1, kBack = -2;
	// a button of the list: the item it stands for, or More (only there with several pages), or Back
	inline int Pick(int a_button, int a_total, int a_page)
	{
		const int rows = Rows(a_total, a_page);
		if (a_button >= 0 && a_button < rows)
			return a_page * kRows + a_button;
		return a_button == rows && Pages(a_total) > 1 ? kMore : kBack;
	}

	struct Point { float x = 0, y = 0, z = 0; };
	inline constexpr Point kKit{ 4.0f, 46.0f, 0.0f };   // the foot of the block, before the one who kneels (gestures.py KIT)
	inline constexpr float kTop = 21.6825f;             // the anvil's face (.30975 m x 70; 0.35.1: half as big again)
	// a place said from the one who kneels (x right, y before) -> the world, their heading a_z in radians (the game's: clockwise)
	inline Point ToWorld(const Point& a_feet, float a_z, float a_scale, const Point& a_local)
	{
		const float s = std::sin(a_z), c = std::cos(a_z);
		return { a_feet.x + a_scale * (a_local.x * c + a_local.y * s), a_feet.y + a_scale * (a_local.y * c - a_local.x * s), a_feet.z + a_scale * a_local.z };
	}

	// 0.36.0: where one kneels before a kit that lies on the ground
	inline Point Spot(const Point& a_kit, float a_z, float a_scale)
	{
		return ToWorld(a_kit, a_z, a_scale, { -kKit.x, -kKit.y, -kKit.z });
	}

	// a turn brought between -pi and pi
	inline float Turn(float a)
	{
		return std::remainder(a, 6.2831853f);
	}

	// the way there, round the kit: from its other side, first a step beside it. The last is the spot itself
	inline std::vector<Point> Way(const Point& a_from, const Point& a_kit, float a_z, float a_scale)
	{
		const Point spot = Spot(a_kit, a_z, a_scale);
		const float s = std::sin(a_z), c = std::cos(a_z), dx = a_from.x - a_kit.x, dy = a_from.y - a_kit.y;
		const float side = dx * c - dy * s, ahead = dx * s + dy * c;  // as seen by the one who will kneel
		std::vector<Point> way;
		const float vx = spot.x - a_from.x, vy = spot.y - a_from.y, long2 = vx * vx + vy * vy;
		const float t = long2 > 1.0f ? std::clamp((-dx * vx - dy * vy) / long2, 0.0f, 1.0f) : 0.0f;
		const float near2 = std::hypot(dx + vx * t, dy + vy * t);  // how near the straight way passes
		if (ahead > -10.0f && near2 < 34.0f * a_scale)
			way.push_back(ToWorld(a_kit, a_z, a_scale, { side < 0.0f ? -62.0f : 62.0f, -8.0f, 0.0f }));
		way.push_back(spot);
		return way;
	}

	// where the look sets a thing down: as far as it meets the ground, not under one's feet, not out of reach
	inline float Reach(float a_pitch, float a_near)
	{
		const float far_ = a_pitch > 0.14f ? 105.0f / std::tan(a_pitch) : 220.0f;
		return std::clamp(far_, a_near, 220.0f);
	}
}
