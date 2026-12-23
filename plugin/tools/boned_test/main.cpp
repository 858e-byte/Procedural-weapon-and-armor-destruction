// Procedural Armor Destruction - desk test of src\BonedCore.h (0.30.4): claws, flails and whips, worn and broken. Usage: boned_test <in.padm> <in.txt> [dump folder]
// (both by export.py). Checks: the same twice, nothing lost, every index and number sane, nicks where there must be, something falls and the handle stays
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/BonedCore.h"

#include <fstream>
#include <sstream>

using namespace PAD;
using Rule::D3;

static double Area(const Damage::Mesh& m, const std::vector<std::array<std::uint32_t, 3>>& t)
{
	const auto p = Damage::Positions(m);
	double     a = 0;
	for (auto& x : t)
		a += (p[x[1]] - p[x[0]]).Cross(p[x[2]] - p[x[0]]).Len() * 0.5;
	return a;
}

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	std::ifstream in(argv[2]);
	std::string   line;
	int           weapons = 0, bad = 0, by[3]{}, nicks[3]{}, noNick[3]{};
	double        worst = 0, ms = 0;
	for (auto& p : Lab::Read(argv[1])) {
		// kind weaponKind most neck grip name; then one line of ranks per part
		Boned::Ask  a;
		Weapon::Ask w;
		D3          grip;
		std::string name;
		int         parts = 0;
		if (!std::getline(in, line))
			return 3;
		std::istringstream head(line);
		head >> a.kind >> w.kind >> a.most >> a.neck.x >> a.neck.y >> a.neck.z >> grip.x >> grip.y >> grip.z >> parts;
		std::getline(head, name);
		std::vector<std::vector<std::uint8_t>> ranks;
		std::vector<std::uint8_t>              nickable;
		for (int i = 0; i < parts; ++i) {
			std::getline(in, line);
			std::istringstream l(line);
			int                x, ok;
			l >> ok;
			nickable.push_back(static_cast<std::uint8_t>(ok));
			ranks.emplace_back();
			while (l >> x)
				ranks.back().push_back(static_cast<std::uint8_t>(x));
		}
		std::vector<Damage::Mesh> m;
		for (auto& s : p.shapes) {
			Damage::Mesh x;
			x.stride = s.stride, x.desc = s.desc, x.raw = s.raw;
			if (!x.Has(6))
				continue;
			for (auto& t : s.tris)
				x.part.push_back(static_cast<std::uint32_t>(x.tris.size())), x.tris.push_back({ t[0], t[1], t[2] });
			m.push_back(std::move(x));
		}
		if (m.size() != ranks.size()) {
			std::printf("  parts %zu, ranks %zu: %s\n", m.size(), ranks.size(), name.c_str());
			++bad;
			continue;
		}
		a.rank = ranks;
		std::vector<const Damage::Mesh*> q;
		double                           whole = 0;
		for (auto& x : m)
			q.push_back(&x), whole += Area(x, x.tris);
		++weapons, ++by[a.kind];
		w.grip = grip, w.seed = static_cast<std::uint32_t>(weapons * 977);
		auto Say = [&](const char* what) { std::printf("  %s: %s\n", what, name.c_str()), ++bad; };
		for (int stage = 0; stage < 6; ++stage) {
			w.wear = stage == 5 ? 100.0f : 18.0f * static_cast<float>(stage + 1), w.broken = stage == 5;
			const auto t0 = std::chrono::steady_clock::now();
			const auto r = Boned::Make(q, nickable, w, a);
			ms = (std::max)(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			const auto r2 = Boned::Make(q, nickable, w, a);
			double     stay = 0, off = 0;
			bool       odd = false, differ = false;
			for (std::size_t i = 0; i < r.parts.size(); ++i) {
				const auto& o = r.parts[i];
				differ = differ || o.mesh.raw != r2.parts[i].mesh.raw || o.mesh.tris != r2.parts[i].mesh.tris || o.falls != r2.parts[i].falls;
				stay += Area(o.mesh, o.mesh.tris), off += Area(o.mesh, o.falls);
				odd = odd || o.mesh.part.size() != o.mesh.tris.size() || o.fallsPart.size() != o.falls.size() || o.mesh.Count() > 65535;
				for (auto& list : { o.mesh.tris, o.falls })
					for (auto& t : list)
						for (auto v : t)
							odd = odd || v >= o.mesh.Count();
				for (auto t : o.mesh.part)
					odd = odd || t >= q[i]->tris.size();
				for (auto& v : Damage::Positions(o.mesh))
					odd = odd || !std::isfinite(v.x + v.y + v.z);
				// a vertex made by the cut is held by bones too
				for (std::size_t v = q[i]->Count(); v < o.mesh.Count(); ++v) {  // (some authors' own do not add up to one)
					float sum = 0;
					for (int k = 0; k < 4; ++k) {
						std::uint16_t h;
						std::memcpy(&h, &o.mesh.raw[v * o.mesh.stride + o.mesh.At(6) + 2 * k], 2);
						sum += Rule::HalfToFloat(h);
					}
					odd = odd || sum < 0.5f || sum > 1.1f;
				}
			}
			if (odd)
				Say("odd lists");
			if (differ)
				Say("not the same twice");
			const double lost = 1.0 - (stay + off) / whole;
			worst = (std::max)(worst, lost);
			if (lost > 0.10)
				std::printf("  %.0f %% lost at stage %d: %s\n", lost * 100, stage, name.c_str()), ++bad;
			if (stage == 4) {
				nicks[a.kind] += r.nicks;
				if (r.nicks == 0 && a.kind != Boned::kWhip)
					++noNick[a.kind], std::printf("  no nick: %s\n", name.c_str());
			}
			if (stage == 5 && (!r.snapped || stay < 0.05 * whole || off < 0.02 * whole))
				std::printf("  break: %.0f %% stays, %.0f %% falls: %s\n", 100 * stay / whole, 100 * off / whole, name.c_str()), ++bad;
			if (argc > 3 && (stage == 4 || stage == 5)) {
				std::ofstream f(std::string(argv[3]) + "/" + std::to_string(weapons) + "_" + std::to_string(stage) + ".txt");
				f << name << "\n";
				for (auto& o : r.parts) {
					const auto P = Damage::Positions(o.mesh);
					for (int k = 0; k < 2; ++k)
						for (auto& t : k ? o.falls : o.mesh.tris) {
							f << k;
							for (auto v : t)
								f << ' ' << P[v].x << ' ' << P[v].y << ' ' << P[v].z;
							f << "\n";
						}
				}
			}
		}
	}
	std::printf("%d weapons (%d straight, %d flails, %d whips); nicks at 90: %d, %d; without any: %d, %d; most lost %.1f %%; longest %.1f ms\n", weapons, by[0], by[1], by[2], nicks[0], nicks[1], noNick[0], noNick[1], worst * 100, ms);
	std::printf(!bad ? "ALL OK\n" : "FAILED\n");
	return bad ? 1 : 0;
}
