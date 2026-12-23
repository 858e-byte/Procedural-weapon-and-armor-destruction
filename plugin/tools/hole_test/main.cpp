// Procedural Armor Destruction - what one sees through each hole (0.26.0). Each piece struck all
// over as in flesh_test, then rays from outside go straight in through every open hole, and the first thing each meets is counted: the lent skin
// (shown in the hole), the armour's own skin, another layer seen from its front, the back of a layer (its inside: dark in the game, or not drawn
// at all), or nothing. Usage: hole_test <in.padm> [blows]; PAD_SLANT=<degrees> (0.27.5): the rays lean, as an eye at the side
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"

#include <chrono>
#include <random>

using namespace PAD;
using Rule::D3;

namespace
{
	struct Tri
	{
		D3  a, b, c;
		int what;  // -1 the lent body, else the part
		int skin;  // 1: the armour's own skin
		int ours = 0;  // 1: added by the damage (the rim of the cuts, the inside drawn behind a hole, the flaps)
	};
	// distance along the ray to the triangle, or -1; o_front: the ray meets its front (the side its winding faces)
	double Hit(const D3& o, const D3& d, const Tri& t, bool& o_front)
	{
		const D3     e1 = t.b - t.a, e2 = t.c - t.a, p = d.Cross(e2);
		const double det = e1.Dot(p);
		if (std::fabs(det) < 1e-12)
			return -1;
		const double inv = 1.0 / det;
		const D3     s = o - t.a;
		const double u = s.Dot(p) * inv;
		if (u < 0 || u > 1)
			return -1;
		const D3     q = s.Cross(e1);
		const double v = d.Dot(q) * inv;
		if (v < 0 || u + v > 1)
			return -1;
		o_front = e1.Cross(e2).Dot(d) < 0;
		return e2.Dot(q) * inv;
	}
}

static double g_slant = 0.0;

int main(int argc, char** argv)
{
	char*       env = nullptr;
	std::size_t envLen = 0;
	if (_dupenv_s(&env, &envLen, "PAD_SLANT") == 0 && env) {
		g_slant = std::atof(env);
		std::free(env);
	}
	if (argc < 2)
		return 2;
	const int blows = argc > 2 ? std::atoi(argv[2]) : 60;
	bool      noBody = false;
	if (_dupenv_s(&env, &envLen, "PAD_NOBODY") == 0 && env) {
		noBody = true;
		std::free(env);
	}
	auto      load = [](const std::string& f) {
        std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	static const char* kNames[6]{ "skin shown", "armour's skin", "layer, front", "dark inside", "world", "plate" };
	std::size_t        total[8]{};
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	int g_piece = -1;  // the piece's number in the file (work\\lab\\etude_noms.txt)
	for (auto& p : Lab::Read(argv[1])) {
		++g_piece;
		Local::Ask ask;
		double     top = -1e9;
		for (auto& s : p.shapes) {
			Damage::Mesh m;
			m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
			for (auto& t : s.tris)
				m.tris.push_back({ t[0], t[1], t[2] });
			if (s.name == "NAKED BODY") {
				ask.body = std::make_shared<Rule::Mesh>(Local::Plain(m.tris, Damage::Positions(m)));
				continue;
			}
			auto o = std::make_shared<Local::Source>();
			m.part.assign(m.tris.size(), 0);
			o->pos = Damage::Positions(m);
			for (auto& q : o->pos)
				top = (std::max)(top, q.z);
			o->mesh = std::move(m);
			o->name = Lab::Lower(s.name), o->words = p.kind, o->skin = s.skin;
			for (int k = 0; k < 3; ++k)
				o->files[k] = s.files[k];
			ask.parts.push_back({ o, {} });
		}
		// 0.30.8: PAD_NOBODY: gauntlets, boots, helmets: the game lends no body under them
		if (ask.parts.empty() || (!ask.body && !noBody))
			continue;
		if (noBody)
			ask.body = nullptr;
		if (const auto sh = Lab::BodyShift(top); ask.body && (sh.x != 0.0f || sh.y != 0.0f || sh.z != 0.0f)) {  // 0.28.0: as the game places it, when told
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.x += sh.x, q.y += sh.y, q.z += sh.z;
			ask.body = b;
		}
		const Rule::Mesh  none;  // once the body is in its place: it may be another one by now
		const Rule::Mesh& flesh = ask.body ? *ask.body : none;
		ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.85f; if (getenv("PAD_ISLANDS")) ask.params.islands = static_cast<float>(std::atof(getenv("PAD_ISLANDS")));  // 0.33.0
		ask.memory = std::make_shared<Local::Memory>();
		std::mt19937 rng(5);
		for (int n = 0; n < blows; ++n) {
			const auto& src = *ask.parts[rng() % ask.parts.size()].src;
			if (src.skin || src.mesh.tris.empty())
				continue;
			const auto& t = src.mesh.tris[rng() % src.mesh.tris.size()];
			const D3    w = Damage::Detail::Unit((src.pos[t[1]] - src.pos[t[0]]).Cross(src.pos[t[2]] - src.pos[t[0]]));
			ask.hits.push_back({ (src.pos[t[0]] + src.pos[t[1]] + src.pos[t[2]]) * (1.0 / 3) + w * 2.0, w * -1.0, 3.5f, static_cast<std::uint8_t>(1 + rng() % 2) });
		}
		if (noBody && p.kind.find("helmet") != std::string::npos)
			ask.params.dentDepth *= 0.5f, ask.params.bulge *= 0.5f;  // as Cut.cpp
		const auto t0 = std::chrono::steady_clock::now();
		const auto a = Local::Work(ask, load, {});
		if (noBody) {
			std::size_t odd = 0, left = 0, all = 0;
			for (std::size_t j = 0; j < a.parts.size(); ++j) {
				if (a.parts[j].touched)
					for (auto& q : Damage::Positions(a.parts[j].r.mesh))
						odd += std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::fabs(q.x) < 500 && std::fabs(q.z) < 500 ? 0 : 1;
				const auto& src = *ask.parts[j].src;  // the half of a split helmet that goes (Cut.cpp): past the middle of the head
				for (auto& t : src.mesh.tris)
					++all, left += (src.pos[t[0]].x + src.pos[t[1]].x + src.pos[t[2]].x) < 0 ? 1 : 0;
			}
			std::printf("piece: %.0f ms, odd %zu, gone %.3f, left %zu of %zu\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), odd, a.gone, left, all);
		}
		// the scene as drawn: every part as it is now, and the lent body where it is shown
		std::vector<Tri> scene;
		for (std::size_t j = 0; j < ask.parts.size(); ++j) {
			const auto& src = *ask.parts[j].src;
			const auto& o = a.parts[j];
			if (o.touched) {
				const auto q = Damage::Positions(o.r.mesh);
				for (std::size_t k = 0; k < o.r.mesh.tris.size(); ++k) {
					const auto& t = o.r.mesh.tris[k];
					scene.push_back({ q[t[0]], q[t[1]], q[t[2]], static_cast<int>(j), src.skin ? 1 : 0, k >= o.r.rim ? 1 : 0 });
				}
			} else
				for (auto& t : src.mesh.tris)
					scene.push_back({ src.pos[t[0]], src.pos[t[1]], src.pos[t[2]], static_cast<int>(j), src.skin ? 1 : 0 });
		}
		std::size_t shown = 0;
		for (std::size_t t = 0; t < a.show.size() && t < flesh.tris.size(); ++t)
			if (a.show[t]) {
				++shown;
				D3 c[3];
				for (int k = 0; k < 3; ++k) {
					const auto v = flesh.tris[t][k];
					c[k] = D3(flesh.pos[v]) + (v < a.sunk.size() ? D3(a.sunk[v]) : D3());
				}
				scene.push_back({ c[0], c[1], c[2], -1, 0 });
			}
		// the whole body, shown or not, as it lies under the armour (sunk where it is pushed in): would a ray that sees no skin have met it?
		std::vector<Tri> whole;
		for (std::size_t t = 0; t < flesh.tris.size(); ++t) {
			D3 c[3];
			for (int k = 0; k < 3; ++k) {
				const auto v = flesh.tris[t][k];
				c[k] = D3(flesh.pos[v]) + (v < a.sunk.size() ? D3(a.sunk[v]) : D3());
			}
			whole.push_back({ c[0], c[1], c[2], -2, static_cast<int>(t) });
		}
		std::size_t here[6]{}, holes = 0, front = 0, plate = 0, wouldBody = 0, wouldShown = 0, missed = 0, bodyBehind = 0, near_[4]{}, insideOurs = 0;
		for (std::size_t i = 0; i < a.parts.size(); ++i)
			for (auto& s : a.parts[i].r.sites) {
				if (!s.open || s.removed == 0)
					continue;
				++holes;
				const auto   f = Damage::Detail::ShapeOf(s, ask.params, true);
				const double r = 0.35 * (std::min)(f.cutLong, f.cutWide > 0 ? f.cutWide : f.cutLong);
				const D3     side = s.normal.Cross(s.along);
				for (int k = 0; k < 7; ++k) {
					const D3 at = s.pos + (k ? s.along * (r * std::cos(k * 1.0471976)) + side * (r * std::sin(k * 1.0471976)) : D3());
					// 0.27.5: PAD_SLANT (degrees): the rays lean, each its own way round the hole, as an eye that looks at it from the side
					const double tilt = g_slant * 0.0174533, turn = k * 2.0943951;
					const D3     lean = s.along * std::cos(turn) + side * std::sin(turn);
					const D3     d = s.normal * -std::cos(tilt) + lean * std::sin(tilt), o = at - d * 8.0;
					double   best = 60.0;
					int      kind = 4, byUs = 0;
					// as the game draws: the back of a face is not drawn (but by a part drawn from both sides); what the damage added as the inside is
					// drawn dark, from its front
					for (auto& t : scene) {
						bool         fr = false;
						const double x = Hit(o, d, t, fr);
						if (x <= 0.01 || x >= best)
							continue;
						const bool both = t.what >= 0 && ask.parts[static_cast<std::size_t>(t.what)].src->twoSided;
						if (!fr && !both)  // 0.30.1: the lent body too (a hole in a lining looks out from inside the body)
							continue;  // culled
						best = x;
						byUs = t.ours;
						kind = t.what < 0 ? 0 : t.ours ? 3 : t.skin ? 1 : fr ? 2 : 3;
						if (t.what == static_cast<int>(i) && std::fabs(x - 8.0) < 1.5)
							kind = 5;  // the plate itself around the hole, or the rim of the cut: the ray was not in the hole
					}
					if (kind == 5) {
						++plate, ++front;
						continue;
					}
					++here[kind];
					if (kind == 3 || kind == 4) {  // the body there, before what is seen?
						++missed;
						if (kind == 3)
							++near_[best - 8.0 < 1.0 ? 0 : best - 8.0 < 3.0 ? 1 : best - 8.0 < 8.0 ? 2 : 3], insideOurs += byUs;
						for (auto& t : whole) {  // ... or anywhere behind
							bool fr = false;
							if (Hit(o, d, t, fr) > 0.01) {
								++bodyBehind;
								break;
							}
						}
						for (auto& t : whole) {
							bool         fr = false;
							const double x = Hit(o, d, t, fr);
							if (fr && x > 0.01 && x < best) {
								++wouldBody;
								wouldShown += t.skin < static_cast<int>(a.show.size()) && a.show[static_cast<std::size_t>(t.skin)] ? 1 : 0;
								break;
							}
						}
					}
				}
			}
		std::size_t rays = 0;
		for (int k = 0; k < 5; ++k)
			rays += here[k], total[k] += here[k];
		total[5] += plate;
		std::printf("#%-3d %-41.41s %3zu holes, skin %5zu: ", g_piece, (p.kind + " " + p.shapes[0].name).c_str(), holes, shown);
		for (int k = 0; k < 5; ++k)
			std::printf("%s %3.0f%%  ", kNames[k], rays ? 100.0 * here[k] / rays : 0.0);
		std::printf("| inside or nothing: body there %zu of %zu, body anywhere behind %zu; inside at <1 %zu, 1-3 %zu, 3-8 %zu, >8 %zu units, %zu of them added by us\n", wouldBody, missed, bodyBehind, near_[0], near_[1],
			near_[2], near_[3], insideOurs);
		total[6] += wouldBody, total[7] += missed;
	}
	std::size_t rays = 0;
	for (int k = 0; k < 5; ++k)
		rays += total[k];
	std::printf("\nALL %zu rays through holes:", rays);
	for (int k = 0; k < 5; ++k)
		std::printf("  %s %.1f%%", kNames[k], rays ? 100.0 * total[k] / rays : 0.0);
	std::printf("\nrays that see the inside or nothing, and would have met the body before it: %zu of %zu\n", total[6], total[7]);
	std::printf("(rays that met the plate itself, the hole being narrower there: %zu)\n", total[5]);
	return 0;
}
