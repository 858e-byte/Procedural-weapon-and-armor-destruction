// Procedural Armor Destruction - desk test of src\Remorph.h on a synthetic plate: a grid, dents pressed into it, then a
// "body morph" (smooth, like a weight change) applied either to OUR dented copy or to the clean base. In both cases the
// result must be: clean original + morph (our dents taken out), within half-float precision.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <cstdio>

#include "../../src/Remorph.h"

using namespace PAD::Remorph;

int main()
{
	const int                                  W = 40, H = 40;
	std::vector<P3>                            orig;
	std::vector<std::array<std::uint16_t, 3>> tris;
	for (int y = 0; y < H; ++y)
		for (int x = 0; x < W; ++x)
			orig.push_back({ x * 0.5f, y * 0.5f, 0.0f });
	for (int y = 0; y + 1 < H; ++y)
		for (int x = 0; x + 1 < W; ++x) {
			const auto a = static_cast<std::uint16_t>(y * W + x), b = static_cast<std::uint16_t>(a + 1), c = static_cast<std::uint16_t>(a + W),
					   d = static_cast<std::uint16_t>(a + W + 1);
			tris.push_back({ a, b, d });
			tris.push_back({ a, d, c });
		}
	// two dents (pushed along -z, depth 1, radius 2.5)
	std::vector<P3> shown = orig;
	const P3        centres[2]{ { 6, 6, 0 }, { 13, 11, 0 } };
	for (auto& p : shown)
		for (auto& c : centres) {
			const float dist = Len(Sub(p, c));
			if (dist < 2.5f) {
				const float q = 1.0f - dist * dist / 6.25f;
				p.z -= q * q;
			}
		}
	auto morph = [](const P3& p) { return P3{ p.x * 1.03f, p.y, p.z + 0.4f * std::sin(p.x * 0.2f) + 0.2f * p.y * 0.05f }; };
	int  fails = 0;
	for (int c = 0; c < 3; ++c) {
		std::vector<P3> fresh(orig.size());
		const char*     name = "";
		for (std::size_t v = 0; v < orig.size(); ++v) {
			if (c == 0) {
				name = "morph applied to OUR dented copy";
				const P3 m = Sub(morph(orig[v]), orig[v]);
				fresh[v] = { shown[v].x + m.x, shown[v].y + m.y, shown[v].z + m.z };
			} else if (c == 1) {
				name = "morph applied to a CLEAN base";
				fresh[v] = morph(orig[v]);
			} else {
				name = "no morph, our copy handed back as it was";
				fresh[v] = shown[v];
			}
		}
		const Result r = Decide(orig, shown, fresh, tris);
		float        worst = 0.0f;
		for (std::size_t v = 0; v < orig.size(); ++v) {
			const P3 want = c == 2 ? orig[v] : morph(orig[v]);
			worst = std::fmax(worst, Len(Sub(r.pos[v], want)));
		}
		const bool ok = worst < 1e-3f;
		fails += ok ? 0 : 1;
		std::printf("%-42s mode %d  votes ours %u / clean %u / undecided %u  worst error %.5f  %s\n", name, static_cast<int>(r.mode), r.votesOurs,
			r.votesClean, r.undecided, worst, ok ? "OK" : "FAIL");
	}
	// 0.31.1: what brings nothing new is seen as such (and a real morph, a small one too, is not)
	{
		const auto moved = [&](const std::vector<P3>& a_from, float a_by) {
			auto o = a_from;
			for (auto& p : o)
				p.y += a_by;
			return o;
		};
		std::vector<P3> morphed;
		for (auto& p : orig)
			morphed.push_back(morph(p));
		auto one = orig;
		one[777].z += 0.3f;  // a single vertex
		auto odd = orig;
		odd[5].x = std::nanf("");
		const bool ok = Unchanged(orig, shown, orig) && Unchanged(orig, shown, shown) && Unchanged(orig, shown, moved(orig, 0.005f)) && !Unchanged(orig, shown, moved(orig, 0.05f)) &&
		                !Unchanged(orig, shown, morphed) && !Unchanged(orig, shown, one) && !Unchanged(orig, shown, odd) && !Unchanged({}, {}, {});
		fails += ok ? 0 : 1;
		std::printf("%-42s %s\n", "the same shape given back", ok ? "OK" : "FAIL");
	}
	// 0.36.4: what RaceMenu keeps against what is drawn, with the sizes of the author's crash (2473 vertices of 44 bytes; 18834 in ruins)
	{
		const std::size_t own = 2473 * 44, ours = 18834 * 44;
		bool              ok = KeptTooShort(own, ours) && !KeptTooShort(ours, ours) && !KeptTooShort(ours, own) && !KeptTooShort(0, ours) && ours == 828696;
		// a piece's life, in every order of 6 steps: ours shown, the original given back, RaceMenu's work asked for and done later. What it keeps,
		// as Cut.cpp settles it (KeepShapeData, then GuardKept every frame), is never too short when RaceMenu is asked
		int crashes = 0, before = 0;
		for (const bool guard : { false, true })
			for (int k = 0; k < 4096; ++k) {
				std::size_t drawn = own, kept = own, late = 0;
				for (int n = 0, x = k; n < 6; ++n, x /= 4) {
					const std::size_t was = drawn;
					switch (x % 4) {
					case 0:  // ours shown
						drawn = ours;
						if (guard ? !KeptStays(kept, was, drawn) : was != drawn)
							kept = drawn;
						break;
					case 1:  // the original given back
						drawn = own, kept = own;
						break;
					case 2:  // RaceMenu asked: copies what it keeps into a copy of what is drawn
						if (KeptTooShort(kept, drawn))
							++(guard ? crashes : before);
						late = drawn;
						break;
					case 3:  // ... and puts it on the piece
						if (late)
							drawn = late, late = 0;
						break;
					}
					if (guard && KeptTooShort(kept, drawn))
						kept = drawn;
				}
			}
		ok = ok && crashes == 0 && before > 0;
		fails += ok ? 0 : 1;
		std::printf("%-42s %d reads past the end before, %d now  %s\n", "what RaceMenu keeps, 4096 orders", before, crashes, ok ? "OK" : "FAIL");
	}
	// 0.36.4: the shapes refused
	{
		std::vector<P3> morphed, longer = orig, wild = orig, nan = orig, moved = orig;
		for (auto& p : orig)
			morphed.push_back(morph(p));
		longer.push_back({ 1, 1, 1 });
		wild[9].y = 31000.0f;
		nan[9].z = std::nanf("");
		moved[9].x += 120.0f;
		const bool ok = Acceptable(orig, morphed) && Acceptable(orig, orig) && Acceptable({}, longer) && !Acceptable(orig, longer) && !Acceptable(orig, wild) && !Acceptable({}, wild) &&
		                !Acceptable({}, nan) && !Acceptable(orig, moved) && Acceptable({}, moved) && !Acceptable(orig, {});
		fails += ok ? 0 : 1;
		std::printf("%-42s %s\n", "a shape that cannot be right is refused", ok ? "OK" : "FAIL");
	}
	std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails;
}
