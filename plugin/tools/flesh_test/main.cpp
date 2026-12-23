// Procedural Armor Destruction - desk test of the body lent under a holed armour (0.25.0): each piece struck all over, then the skin shown in its
// holes looked at, trunk, arms and legs apart: no edge of it drawn out, and nothing missing right behind a hole. Usage: flesh_test <in.padm>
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
	auto load = [](const std::string& f) {
		std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
		return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	const char* kWhere[3]{ "trunk", "arms", "legs" };
	std::size_t pulled[3]{}, edges[3]{}, worstN = 0, swollen = 0, places = 0;
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	int         pieces = 0;
	double      ms = 0.0;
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
		if (!ask.body || ask.parts.empty())
			continue;
		if (const auto sh = Lab::BodyShift(top); ask.body && (sh.x != 0.0f || sh.y != 0.0f || sh.z != 0.0f)) {  // 0.28.0: as the game places it, when told
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.x += sh.x, q.y += sh.y, q.z += sh.z;
			ask.body = b;
		}
		ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.85f;
		ask.memory = std::make_shared<Local::Memory>();
		std::mt19937 rng(5);
		for (int n = 0; n < 60; ++n) {  // all over, arms and legs as much as the trunk: a triangle of the armour, struck from outside
			const auto& src = *ask.parts[rng() % ask.parts.size()].src;
			if (src.skin || src.mesh.tris.empty())
				continue;
			const auto& t = src.mesh.tris[rng() % src.mesh.tris.size()];
			const D3    w = Damage::Detail::Unit((src.pos[t[1]] - src.pos[t[0]]).Cross(src.pos[t[2]] - src.pos[t[0]]));
			ask.hits.push_back({ (src.pos[t[0]] + src.pos[t[1]] + src.pos[t[2]]) * (1.0 / 3) + w * 2.0, w * -1.0, 3.5f, static_cast<std::uint8_t>(1 + rng() % 2) });
		}
		const auto t0 = std::chrono::steady_clock::now();
		const auto a = Local::Work(ask, load, {});
		ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		++pieces;
		const float off = Lab::BodyShift(top).z;
		std::size_t here = 0;
		{  // nothing of it outside of where the body has it (a limb pushed from its other side)
			std::vector<D3>           way(ask.body->pos.size());
			std::vector<std::uint8_t> used(way.size(), 0);
			for (std::size_t t = 0; t < ask.body->tris.size(); ++t) {
				const auto& x = ask.body->tris[t];
				const D3    f = (D3(ask.body->pos[x[1]]) - D3(ask.body->pos[x[0]])).Cross(D3(ask.body->pos[x[2]]) - D3(ask.body->pos[x[0]]));
				for (auto v : x)
					way[v] = way[v] + f, used[v] |= t < a.show.size() && a.show[t] ? 1 : 0;
			}
			for (std::size_t v = 0; v < a.sunk.size(); ++v)
				if (used[v])
					++places, swollen += D3(a.sunk[v]).Dot(Damage::Detail::Unit(way[v])) > 0.45 ? 1 : 0;
		}
		for (std::size_t t = 0; t < a.show.size() && !a.sunk.empty(); ++t)
			if (a.show[t])
				for (int k = 0; k < 3; ++k) {
					const auto  v = ask.body->tris[t][k], o = ask.body->tris[t][(k + 1) % 3];
					const auto &q = ask.body->pos[v], &r = ask.body->pos[o], &dq = a.sunk[v], &dr = a.sunk[o];
					const int   w = q.z - off < 66.0f ? 2 : std::fabs(q.x) > 15.5f ? 1 : 0;
					const float was = std::hypot(q.x - r.x, q.y - r.y, q.z - r.z), is = std::hypot(q.x + dq.x - r.x - dr.x, q.y + dq.y - r.y - dr.y, q.z + dq.z - r.z - dr.z);
					++edges[w];
					if (is > 1.6f * was + 0.35f)
						++pulled[w], ++here;
				}
		worstN = (std::max)(worstN, here);
		std::printf("#%-3d %-36.36s %2zu holes, skin shown %5lld, drawn out %zu\n", g_piece, (p.kind + " " + p.shapes[0].name).c_str(), a.holes.size(), static_cast<long long>(std::ranges::count(a.show, std::uint8_t{ 1 })), here);
	}
	for (int k = 0; k < 3; ++k)
		std::printf("%s: %zu edges drawn out of %zu\n", kWhere[k], pulled[k], edges[k]);
	std::printf("outside of the body: %zu places of %zu\n", swollen, places);
	const bool ok = pieces && swollen * 500 <= places && pulled[0] + pulled[1] + pulled[2] <= (edges[0] + edges[1] + edges[2]) / 2000;
	std::printf("%d pieces, %.0f ms each, the worst %zu\n%s\n", pieces, ms / (std::max)(1, pieces), worstN, ok ? "ALL OK" : "BAD");
	return ok ? 0 : 1;
}
