// Procedural Armor Destruction - outfits in many pieces (0.37.1, the author's test: a belt piece in ruins without one hole). Each piece of an outfit worn whole
// (mesh_export.py, the body piece first) but the first is struck all over, alone as before, then with what is worn under it (Ask::under). Rays go
// straight in through every open hole: a surface that faces the eye must be there. Usage: under_test <outfit.padm> [blows]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"

#include <random>

using namespace PAD;
using Rule::D3;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	const int blows = argc > 2 ? std::atoi(argv[2]) : 60;
	auto      load = [](const std::string& f) {
        std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	const auto  pieces = Lab::Read(argv[1]);
	std::size_t before = 0, after = 0, rays = 0, nothing = 0, dark = 0;
	bool        ok = pieces.size() > 1;
	for (std::size_t me = 1; me < pieces.size(); ++me) {
		auto& p = pieces[me];
		auto  under = std::make_shared<std::vector<Rule::Mesh>>();
		for (std::size_t o = 0; o < pieces.size(); ++o)
			if (o != me)
				for (auto& s : pieces[o].shapes) {
					Rule::Mesh m;
					m.pos = s.Positions();
					m.tris = s.tris;
					under->push_back(std::move(m));
				}
		HairFit::Surface worn;
		for (auto& m : *under) {
			std::vector<HairFit::V>   at;
			std::vector<HairFit::Tri> tris;
			for (auto& q : m.pos)
				at.push_back({ q.x, q.y, q.z });
			for (auto& t : m.tris)
				tris.push_back({ t[0], t[1], t[2] });
			worn.Add(at, tris);
		}
		worn.Build();
		std::size_t holes[2]{};
		double      gone[2]{}, ms[2]{};
		std::size_t r0 = 0, n0 = 0, d0 = 0;
		for (int with = 0; with < 2; ++with) {
			Local::Ask ask;
			for (auto& s : p.shapes) {
				Damage::Mesh m;
				m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
				for (auto& t : s.tris)
					m.tris.push_back({ t[0], t[1], t[2] });
				auto o = std::make_shared<Local::Source>();
				m.part.assign(m.tris.size(), 0);
				o->pos = Damage::Positions(m);
				o->mesh = std::move(m);
				o->name = Lab::Lower(s.name), o->words = p.kind, o->skin = s.skin;
				for (int k = 0; k < 3; ++k)
					o->files[k] = s.files[k];
				ask.parts.push_back({ o, {} });
			}
			if (ask.parts.empty())
				continue;
			if (with)
				ask.under = under, ask.underPrint = 77;
			ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.85f;
			ask.memory = std::make_shared<Local::Memory>();
			std::mt19937 rng(5);
			for (int n = 0; n < blows; ++n) {
				const auto& src = *ask.parts[rng() % ask.parts.size()].src;
				if (src.skin || src.mesh.tris.empty())
					continue;
				const auto& t = src.mesh.tris[rng() % src.mesh.tris.size()];
				const D3    w = Damage::Detail::Unit((src.pos[t[1]] - src.pos[t[0]]).Cross(src.pos[t[2]] - src.pos[t[0]]));
				// blows come from outside: not on the sheet turned to the body (its way back would meet another sheet of the piece, or the skin)
				const D3 c = (src.pos[t[0]] + src.pos[t[1]] + src.pos[t[2]]) * (1.0 / 3);
				if (worn.Nearest({ static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.z) }, { static_cast<float>(w.x), static_cast<float>(w.y), static_cast<float>(w.z) }, 0.3f, 9.0f) < 9.0f)
					continue;
				// a sword, an axe, fire
				ask.hits.push_back({ (src.pos[t[0]] + src.pos[t[1]] + src.pos[t[2]]) * (1.0 / 3) + w * 2.0, w * -1.0, 3.5f, static_cast<std::uint8_t>(n % 3 == 2 ? Damage::kFire : 1 + rng() % 2) });
			}
			const auto t0 = std::chrono::steady_clock::now();
			const auto a = Local::Work(ask, load, {});
			ms[with] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			gone[with] = a.gone * 100.0;
			for (std::size_t i = 0; i < a.parts.size(); ++i)
				for (auto& q : a.parts[i].r.sites)
					holes[with] += q.open && q.removed ? 1 : 0;
			if (with && argc > 3) {  // what became of each place
				std::size_t sites = 0, cut = 0;
				double      most = 0;
				for (std::size_t i = 0; i < a.parts.size(); ++i) {
					std::printf("  '%s' %s:", p.shapes[i].name.c_str(), a.parts[i].touched ? "touched" : "not touched");
					for (auto& q : a.parts[i].r.sites) {
						const auto f = Damage::Detail::ShapeOf(q, ask.params, true);
						++sites, cut += f.cutLong > 0, most = (std::max)(most, f.cutLong);
					}
					std::printf(" %zu places, %zu could open (widest %.1f), matter %s\n", sites, cut, most, ask.parts[i].src->madeOf.c_str());
				}
			}
			if (!with)
				continue;
			// asked again, the same; the outfit taken off, closed again
			const auto again = Local::Work(ask, load, {});
			if (again.holes.size() != a.holes.size())
				ok = false, std::printf("  ASKED AGAIN: %zu holes, not %zu\n", again.holes.size(), a.holes.size());
			ask.under = nullptr, ask.underPrint = 0;
			if (const auto off = Local::Work(ask, load, {}); true) {
				std::size_t n = 0;
				for (auto& part : off.parts)
					for (auto& q : part.r.sites)
						n += q.open && q.removed ? 1 : 0;
				if (n != holes[0])
					ok = false, std::printf("  THE REST TAKEN OFF: %zu holes, not %zu\n", n, holes[0]);
			}
			// what is drawn: this piece as it is now, the others
			struct Tri
			{
				D3   a, e1, e2;
				bool mine, ours, both;
			};
			std::vector<Tri> scene;
			for (std::size_t j = 0; j < a.parts.size(); ++j) {
				const auto& src = *ask.parts[j].src;
				const auto& o = a.parts[j];
				const auto  q = o.touched ? Damage::Positions(o.r.mesh) : src.pos;
				const auto& T = o.touched ? o.r.mesh.tris : src.mesh.tris;
				for (std::size_t k = 0; k < T.size(); ++k)
					scene.push_back({ q[T[k][0]], q[T[k][1]] - q[T[k][0]], q[T[k][2]] - q[T[k][0]], true, o.touched && k >= o.r.rim, src.twoSided });
			}
			for (auto& m : *under)
				for (auto& t : m.tris) {
					const D3 x(m.pos[t[0]]);
					scene.push_back({ x, D3(m.pos[t[1]]) - x, D3(m.pos[t[2]]) - x, false, false, false });
				}
			for (std::size_t i = 0; i < a.parts.size(); ++i)
				for (auto& s : a.parts[i].r.sites) {
					if (!s.open || s.removed == 0)
						continue;
					const auto   f = Damage::Detail::ShapeOf(s, ask.params, true);
					const double r = 0.35 * (std::min)(f.cutLong, f.cutWide > 0 ? f.cutWide : f.cutLong);
					const D3     side = s.normal.Cross(s.along), d = s.normal * -1.0;
					for (int k = 0; k < 7; ++k) {
						const D3 o = s.pos + (k ? s.along * (r * std::cos(k * 1.0471976)) + side * (r * std::sin(k * 1.0471976)) : D3()) + s.normal * 1.5;
						double   best = 60.0;
						int      kind = 0;  // 1 seen well, 2 the dark inside, 3 the piece itself around the hole
						for (auto& t : scene) {
							const D3     pv = d.Cross(t.e2);
							const double det = t.e1.Dot(pv);
							if (std::fabs(det) < 1e-12 || (!t.both && t.e1.Cross(t.e2).Dot(d) >= 0))
								continue;
							const D3     sv = o - t.a;
							const double u = sv.Dot(pv) / det;
							if (u < 0 || u > 1)
								continue;
							const D3     qv = sv.Cross(t.e1);
							const double v = d.Dot(qv) / det, x = t.e2.Dot(qv) / det;
							if (v < 0 || u + v > 1 || x < 0.01 || x >= best)
								continue;
							best = x;
							kind = t.mine && std::fabs(x - 1.5) < 1.5 ? 3 : t.ours ? 2 : 1;
						}
						if (kind == 3)
							continue;
						++r0, n0 += kind == 0, d0 += kind == 2;
					}
				}
		}
		std::printf("%-26.26s holes %3zu -> %3zu, off %5.1f -> %5.1f %%, %4.0f -> %4.0f ms | rays %4zu, nothing seen %3zu, dark inside %3zu\n",
			std::filesystem::path(p.path).filename().string().c_str(), holes[0], holes[1], gone[0], gone[1], ms[0], ms[1], r0, n0, d0);
		ok = ok && holes[1] >= holes[0];
		before += holes[0], after += holes[1], rays += r0, nothing += n0, dark += d0;
	}
	std::printf("ALL holes %zu -> %zu; rays %zu, nothing seen %.1f %%, dark inside %.1f %%\n", before, after, rays, rays ? 100.0 * nothing / rays : 0.0, rays ? 100.0 * dark / rays : 0.0);
	ok = ok && after > before && rays && nothing * 100 <= rays * 5;  // one ray in twenty at most
	std::printf("%s\n", ok ? "ALL OK" : "FAILED");
	return ok ? 0 : 1;
}
