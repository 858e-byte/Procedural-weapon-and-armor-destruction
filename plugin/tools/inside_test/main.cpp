// Procedural Armor Destruction - desk test of Local::Inside (0.23.0): the naked body lent under a damaged armour, as it is and swollen by two
// units, must stay under the armour. Usage: inside_test <in.padm> (pieces exported with the body)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"

#include <chrono>

using namespace PAD;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	int    pieces = 0, bad = 0;
	double worst = 0.0;
	for (auto& p : Lab::Read(argv[1])) {
		std::vector<Local::Part>    parts;
		std::shared_ptr<Rule::Mesh> body;
		for (auto& s : p.shapes) {
			auto src = std::make_shared<Local::Source>();
			src->mesh.stride = s.stride, src->mesh.desc = s.desc, src->mesh.raw = s.raw;
			for (auto& t : s.tris)
				src->mesh.tris.push_back({ t[0], t[1], t[2] });
			src->pos = Damage::Positions(src->mesh);
			if (s.name == "NAKED BODY")
				body = std::make_shared<Rule::Mesh>(Local::Plain(src->mesh.tris, src->pos));
			else {
				src->skin = s.skin;
				parts.push_back({ src, {} });
			}
		}
		if (!body || parts.empty())
			continue;
		++pieces;
		for (const float fat : { 0.0f, 2.0f }) {
			auto b = *body;
			if (fat > 0) {
				std::map<std::uint64_t, Rule::D3> way;
				for (auto& t : b.tris) {
					const Rule::D3 a(b.pos[t[0]]), c = (Rule::D3(b.pos[t[1]]) - a).Cross(Rule::D3(b.pos[t[2]]) - a);
					for (auto v : t)
						way[Local::Print(Rule::D3(body->pos[v]))] = way[Local::Print(Rule::D3(body->pos[v]))] + c;
				}
				for (auto& q : b.pos) {
					const auto w = Damage::Detail::Unit(way[Local::Print(Rule::D3(q))]) * fat;
					q = { q.x + static_cast<float>(w.x), q.y + static_cast<float>(w.y), q.z + static_cast<float>(w.z) };
				}
			}
			const auto   t0 = std::chrono::steady_clock::now();
			std::vector<float>        limit;
			std::vector<std::uint8_t> out;
			const auto                in = Local::Inside(parts, b, &limit, &out);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			worst = (std::max)(worst, ms);
			auto moved = b;
			float most = 0;
			std::size_t went = 0;
			for (std::size_t v = 0; v < in.size(); ++v) {
				moved.pos[v] = { b.pos[v].x + in[v].x, b.pos[v].y + in[v].y, b.pos[v].z + in[v].z };
				const float l = std::sqrt(in[v].x * in[v].x + in[v].y * in[v].y + in[v].z * in[v].z);
				most = (std::max)(most, l), went += l > 0.05f ? 1 : 0;
			}
			// 0.24.0: how many edges are drawn out to more than twice their length (a body that looks stretched)
			std::size_t pulled = 0, edges = 0;
			for (auto& t : b.tris)
				for (int k = 0; k < 3; ++k) {
					const auto &p0 = b.pos[t[k]], &p1 = b.pos[t[(k + 1) % 3]], &q0 = moved.pos[t[k]], &q1 = moved.pos[t[(k + 1) % 3]];
					const float l0 = std::hypot(p0.x - p1.x, p0.y - p1.y, p0.z - p1.z), l1 = std::hypot(q0.x - q1.x, q0.y - q1.y, q0.z - q1.z);
					++edges, pulled += l1 > 2.0f * l0 + 0.4f ? 1 : 0;
				}
			const auto  Out = [&](const Rule::Mesh& m, bool a_seen) {
                const auto  d = Local::Inside(parts, m);
                std::size_t n = 0;
                for (std::size_t v = 0; v < d.size(); ++v)  // what is not drawn does not count
                    n += (!a_seen || !out[v]) && std::sqrt(d[v].x * d[v].x + d[v].y * d[v].y + d[v].z * d[v].z) > 0.55f ? 1 : 0;
                return n;
			};
			const auto was = Out(b, false), is = Out(moved, true);
			std::printf("%-44.44s %s body: outside %5zu of %zu -> %4zu, moved %5zu, at most %.1f, pulled %zu, hidden %zu, %.0f ms\n", (p.kind.empty() ? p.shapes[0].name : p.kind).c_str(), fat > 0 ? "swollen" : "own    ", was, b.pos.size(), is, went, most, pulled, static_cast<std::size_t>(std::ranges::count(out, std::uint8_t{ 1 })), ms);
			if (is * 4 > was + 900 || most > 4.9f /* 0.30.10: kDeep is 4.5, 3 before */ || pulled > 20)
				++bad, std::printf("    BAD\n");
		}
	}
	std::printf(bad || !pieces ? "%d BAD of %d\n" : "ALL OK: %d %d pieces\n", bad, pieces);
	return bad ? 1 : 0;
}
