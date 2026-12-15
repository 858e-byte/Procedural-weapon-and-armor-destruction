// Procedural Armor Destruction - desk test of src\CopyBook.h (which copy has which wear) and src\Prologue.h.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <random>
#include <set>

#include "../../src/CopyBook.h"
#include "../../src/Prologue.h"
using namespace PAD::CopyBook;

struct S
{
	float wear = 0;
	Id    copy = 0;
};
int  fails = 0;
void Check(const char* a, bool ok)
{
	std::printf("%-70s %s\n", a, ok ? "OK" : "FAIL");
	fails += ok ? 0 : 1;
}

int main()
{
	constexpr std::uint32_t you = 0x14, bandit = 0xFF000801, chest = 0xFF000900, iron = 0x12E49;
	{
		Bag<S> b;
		std::map<Key, S> w;
		w[{ you, iron }] = { 40, 0 };
		const Id a = Make(you, 3), c = Make(you, 4);
		Check("an old save's state takes the number of the copy worn", b.Match(w, you, iron, a) == Change::kTagged && w[{ you, iron }].copy == a && w[{ you, iron }].wear == 40);
		Check("the same copy: nothing to do", b.Match(w, you, iron, a) == Change::kNone);
		Check("a new copy put on is whole", b.Match(w, you, iron, 0) == Change::kWhole && !w.contains({ you, iron }) && b.bag.size() == 1);
		w[{ you, iron }] = { 10, c };
		Check("the first one back on: its own wear", b.Match(w, you, iron, a) == Change::kOther && w[{ you, iron }].wear == 40 && b.bag.at(c).state.wear == 10);
		Check("and the second again", b.Match(w, you, iron, c) == Change::kOther && w[{ you, iron }].wear == 10 && b.bag.at(a).state.wear == 40);
		Check("stored in a chest, the number changes", b.Renamed(w, a, Make(chest, 1)) && b.bag.contains(Make(chest, 1)) && !b.bag.contains(a));
		Check("taken back", b.Renamed(w, Make(chest, 1), Make(you, 9)) && b.Match(w, you, iron, Make(you, 9)) == Change::kOther && w[{ you, iron }].wear == 40);
		Check("sold while worn: its state goes with it", b.Renamed(w, Make(you, 9), Make(chest, 2)) && !w.contains({ you, iron }) && b.bag.at(Make(chest, 2)).state.wear == 40);
	}
	{
		Bag<S> b;
		std::map<Key, S> w;
		w[{ bandit, iron }] = { 70, Make(bandit, 1) };
		Check("looted from a bandit", b.Renamed(w, Make(bandit, 1), Make(you, 5)) && !w.contains({ bandit, iron }) && b.Match(w, you, iron, Make(you, 5)) == Change::kOther &&
		                                  w[{ you, iron }].wear == 70);
		w.clear(), b.bag.clear();
		w[{ bandit, iron }] = { 70, Make(bandit, 1) };
		Check("looted, the number unchanged", b.Match(w, you, iron, Make(bandit, 1)) == Change::kOther && w[{ you, iron }].wear == 70 && w.size() == 1);
		Check("a number we do not know", !b.Renamed(w, Make(bandit, 7), Make(you, 8)));
		Check("another kind of piece with that number", b.Match(w, you, iron + 1, Make(bandit, 9)) == Change::kNone && w.size() == 1);
	}
	{  // a long life: whatever happens, a state stays with its copy and none is lost or doubled
		std::mt19937 rng(3);
		bool         ok = true;
		for (int run = 0; run < 300 && ok; ++run) {
			Bag<S>                b;
			std::map<Key, S>      w;
			std::map<int, Id>     id;     // copy -> its number now
			std::map<int, float>  truth;  // copy -> wear
			std::map<std::uint32_t, int> wearing;
			std::uint16_t         next = 1;
			const std::uint32_t   who[]{ you, bandit, chest, 0xFF000777 };
			for (int c = 0; c < 8; ++c)
				id[c] = 0, truth[c] = 0;
			std::map<int, std::uint32_t> at;
			for (int c = 0; c < 8; ++c)
				at[c] = who[rng() % 4];
			for (int step = 0; step < 400 && ok; ++step) {
				const int c = static_cast<int>(rng() % 8);
				switch (rng() % 3) {
				case 0:  // put on
					if (at[c] != chest) {
						wearing[at[c]] = c;
						b.Match(w, at[c], iron, id[c]);
					}
					break;
				case 1:  // struck
					if (auto o = wearing.find(at[c]); o != wearing.end() && o->second == c) {
						auto& s = w[{ at[c], iron }];
						if (!s.copy)
							s.copy = id[c] = id[c] ? id[c] : Make(at[c], next++);
						s.wear += 1, truth[c] += 1;
					}
					break;
				default: {  // changes hands
					const auto to = who[rng() % 4];
					if (to == at[c])
						break;
					if (auto o = wearing.find(at[c]); o != wearing.end() && o->second == c)
						wearing.erase(o);
					at[c] = to;
					if (id[c]) {
						const Id n = Make(to, next++);
						b.Renamed(w, id[c], n);
						id[c] = n;
					}
				}
				}
				std::map<Id, float> found;
				for (auto& [k, s] : w)
					if (s.copy)
						ok = ok && found.emplace(s.copy, s.wear).second;
				for (auto& [k, s] : b.bag)
					ok = ok && found.emplace(k, s.state.wear).second;
				for (auto& [k, t] : truth)
					if (t > 0)
						ok = ok && found.contains(id[k]) && found[id[k]] == t;
			}
		}
		Check("300 lives of 400 events: each copy keeps its own wear", ok);
	}
	{
		Bag<S> b;
		for (std::uint16_t k = 1; k <= 50; ++k)
			b.Put(Make(k % 2 ? you : bandit, k), iron, { 1, 0 });
		b.Trim(10, [](Id i) { return Base(i) == 0x14; });
		Check("the oldest of the others are forgotten, yours never", b.bag.size() == 35 && b.bag.contains(Make(bandit, 50)) && !b.bag.contains(Make(bandit, 2)) && b.bag.contains(Make(you, 1)));
	}
	using namespace PAD::Prologue;
	const std::uint8_t a[]{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20 };
	const std::uint8_t c[]{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9 };
	const std::uint8_t r[]{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08 };
	const std::uint8_t d[]{ 0x48, 0x8B, 0x05, 1, 2, 3, 4, 0x57 };
	const std::uint8_t j[]{ 0x40, 0x53, 0xE8, 1, 2, 3, 4 };
	const std::uint8_t g[]{ 0x48, 0x83, 0x3D, 1, 2, 3, 4, 0 };
	const std::uint8_t l[]{ 0x48, 0x85, 0xC9, 0x74, 0x10, 0x90 };
	Check("usual starts of functions", Movable(a, 5) == 5 && Movable(c, 5) == 6 && Movable(r, 5) == 7);
	Check("addressed from the code, calls, jumps: refused", !Movable(d, 5) && !Movable(j, 5) && !Movable(g, 5) && !Movable(l, 5));
	std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails;
}
