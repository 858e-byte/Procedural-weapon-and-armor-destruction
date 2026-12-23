// Procedural Armor Destruction - is the body there wherever one sees in, from any side (0.30.8)
// ? Each piece is struck, with or without half its breastplate gone, then looked at from all around. A look that goes in through
// what is gone must not meet a place of the body that is not shown, unless the armour's own skin is there.
// Usage: gap_test <in.padm> [blows] [chest 0/1]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"

#include <chrono>
#include <random>

using namespace PAD;
using Rule::D3;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	const int  blows = argc > 2 ? std::atoi(argv[2]) : 20;
	const bool chest = argc > 3 && std::atoi(argv[3]) != 0;
	auto       load = [](const std::string& f) {
        std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	std::size_t all[2][3]{};
	for (auto& p : Lab::Read(argv[1])) {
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
		if (!ask.body || ask.parts.empty())
			continue;
		if (const auto sh = Lab::BodyShift(top); sh.x != 0.0f || sh.y != 0.0f || sh.z != 0.0f) {
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.x += sh.x, q.y += sh.y, q.z += sh.z;
			ask.body = b;
		}
		std::mt19937 rng(5);
		if (chest)  // about Cut.cpp's split: the front, one side of the middle
			for (auto& x : ask.parts)
				if (!x.src->skin) {
					x.removed.assign(x.src->mesh.tris.size(), 0);
					for (std::size_t t = 0; t < x.removed.size(); ++t) {
						const auto& T = x.src->mesh.tris[t];
						const D3    c = (x.src->pos[T[0]] + x.src->pos[T[1]] + x.src->pos[T[2]]) * (1.0 / 3);
						const double z = c.z - top;
						x.removed[t] = c.y > -1.0 && z < -10.0 && z > -42.0 && c.x > 1.6 * std::sin(c.z * 0.55) && c.x < 15.0;
					}
				}
		ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.85f;
		for (int n = 0; n < blows; ++n) {
			const auto& src = *ask.parts[rng() % ask.parts.size()].src;
			if (src.skin || src.mesh.tris.empty())
				continue;
			const auto& t = src.mesh.tris[rng() % src.mesh.tris.size()];
			const D3    w = Damage::Detail::Unit((src.pos[t[1]] - src.pos[t[0]]).Cross(src.pos[t[2]] - src.pos[t[0]]));
			ask.hits.push_back({ (src.pos[t[0]] + src.pos[t[1]] + src.pos[t[2]]) * (1.0 / 3) + w * 2.0, w * -1.0, 3.5f, static_cast<std::uint8_t>(1 + rng() % 2) });
		}
		std::printf("%-40.40s", (p.kind + " " + p.shapes[0].name).c_str());
		for (int how = 0; how < 2; ++how) {
			ask.fillSeen = how == 1;
			ask.memory = std::make_shared<Local::Memory>();
			Local::Work(ask, load, {});  // what is kept from one blow to the next is worked out
			const auto   t0 = std::chrono::steady_clock::now();
			const auto   a = Local::Work(ask, load, {});
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			HairFit::Surface gone, stay, own, shown, hidden;
			const auto       Put = [](HairFit::Surface& o, const auto& pos, const auto& tris, auto&& want) {
                std::vector<HairFit::V>   at;
                std::vector<HairFit::Tri> x;
                for (auto& q : pos)
                    at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
                for (std::size_t t = 0; t < tris.size(); ++t)
                    if (want(t))
                        x.push_back({ static_cast<std::uint16_t>(tris[t][0]), static_cast<std::uint16_t>(tris[t][1]), static_cast<std::uint16_t>(tris[t][2]) });
                o.Add(at, x);
			};
			for (std::size_t j = 0; j < ask.parts.size(); ++j) {
				const auto& q = ask.parts[j];
				const auto& o = a.parts[j];
				auto&       to = q.src->skin ? own : stay;
				const auto  Off = [&](std::size_t t) { return t < q.removed.size() && q.removed[t]; };
				if (!q.src->skin)
					Put(gone, q.src->pos, q.src->mesh.tris, Off);
				if (o.touched) {
					const auto at = Damage::Positions(o.r.mesh);
					Put(to, at, o.r.mesh.tris, [&](std::size_t t) { return t < o.r.rim; });
					if (!q.src->skin)
						Put(gone, at, o.r.gone, [](std::size_t) { return true; });
				} else
					Put(to, q.src->pos, q.src->mesh.tris, [&](std::size_t t) { return !Off(t); });
			}
			auto at = ask.body->pos;
			for (std::size_t v = 0; v < at.size() && v < a.sunk.size(); ++v)
				at[v].x += a.sunk[v].x, at[v].y += a.sunk[v].y, at[v].z += a.sunk[v].z;
			const auto Shown = [&](std::size_t t) { return t < a.show.size() && a.show[t]; };
			Put(shown, at, ask.body->tris, Shown);
			Put(hidden, at, ask.body->tris, [&](std::size_t t) { return !Shown(t); });
			for (auto* s : { &gone, &stay, &own, &shown, &hidden })
				if (!s->Empty())
					s->Build();
			// looks: from a place of the body, outward: the same line as an eye out there, looking at it
			std::mt19937 look(11);
			std::uniform_real_distribution<double> U(-1.0, 1.0);
			std::size_t  in = 0, empty = 0, poke = 0, tries = 0;
			for (; tries < 300000; ++tries) {
				const auto& T = ask.body->tris[look() % ask.body->tris.size()];
				const D3    q0(at[T[0]]), n = Damage::Detail::Unit((D3(at[T[1]]) - q0).Cross(D3(at[T[2]]) - q0)), c = (q0 + D3(at[T[1]]) + D3(at[T[2]])) * (1.0 / 3) + n * 0.03;
				const D3    d = Damage::Detail::Unit(D3(U(look), U(look), 0.7 * U(look)));
				if (d.Dot(n) < 0.1)
					continue;
				const HairFit::V o{ static_cast<float>(c.x), static_cast<float>(c.y), static_cast<float>(c.z) }, w{ static_cast<float>(d.x), static_cast<float>(d.y), static_cast<float>(d.z) };
				constexpr float  far_ = 80.0f;
				if (stay.Hides(o, w, far_) || own.Hides(o, w, far_) || shown.Hides(o, w, far_) || hidden.Hides(o, w, far_))
					continue;  // something is seen before it
				const bool isShown = Shown(static_cast<std::size_t>(&T - ask.body->tris.data()));
				if (gone.Empty() || !gone.Hides(o, w, far_)) {
					poke += isShown;  // seen beside the armour, not through what is gone
					continue;
				}
				++in;
				// the armour's own skin there, where the body was before the dents pressed it in
				const D3         was = (D3(ask.body->pos[T[0]]) + D3(ask.body->pos[T[1]]) + D3(ask.body->pos[T[2]])) * (1.0 / 3) + n * 5.0;
				const HairFit::V u{ static_cast<float>(was.x), static_cast<float>(was.y), static_cast<float>(was.z) }, back{ static_cast<float>(-n.x), static_cast<float>(-n.y), static_cast<float>(-n.z) };
				if (!isShown && (own.Empty() || own.Nearest(u, back, 0.0f, 10.0f) >= 10.0f))
					++empty;
			}
			all[how][0] += in, all[how][1] += empty, all[how][2] += poke;
			std::printf(" | %s: %5.1f %% empty of %6zu, beside %5zu, skin %5zu, %4.0f ms", how ? "now" : "before", in ? 100.0 * static_cast<double>(empty) / static_cast<double>(in) : 0.0, in, poke,
				static_cast<std::size_t>(std::ranges::count(a.show, std::uint8_t{ 1 })), ms);
		}
		std::printf("\n");
		std::fflush(stdout);
	}
	for (int how = 0; how < 2; ++how)
		std::printf("ALL %s: %.2f %% empty of %zu looks in, %zu beside\n", how ? "now" : "before", all[how][0] ? 100.0 * static_cast<double>(all[how][1]) / static_cast<double>(all[how][0]) : 0.0, all[how][0], all[how][2]);
	const bool ok = all[1][1] * 100 <= all[1][0] * 2;
	std::printf("%s\n", ok ? "ALL OK" : "FAILED: more than 2 % empty");
	return ok ? 0 : 1;
}
