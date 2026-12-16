// Procedural Armor Destruction - one line per piece for a study of many armours (0.28.0, the study of 400 body armours): each piece of
// a .padm takes its blows one by one as in the game (local_bench: all the blows so far, the memory of the last time, the newest fresh),
// aimed where the armour has surface (a part's chance: its area). After blow 20 and blow 60: the time of that blow, the slowest so
// far, the holes, the share off, the body shown, the pieces that fell; then each part: its area share, the blows it took, its open
// holes, what fell of it. One JSON object per line. Usage: armour_survey <in.padm> [blows] [first piece] [last piece]
// SPDX-License-Identifier: GPL-3.0-or-later
#define PAD_LOCAL_PROFILE
#include <chrono>
#include <string>
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"

#include <random>

using namespace PAD;
using Rule::D3;

namespace
{
	std::string Esc(const std::string& s)
	{
		std::string o;
		for (unsigned char c : s) {
			if (c == '"' || c == '\\')
				o += '\\', o += static_cast<char>(c);
			else if (c < 32)
				o += ' ';
			else
				o += static_cast<char>(c);
		}
		return o;
	}
}

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	const int blows = argc > 2 ? std::atoi(argv[2]) : 60;
	const int first = argc > 3 ? std::atoi(argv[3]) : 0;
	const int last = argc > 4 ? std::atoi(argv[4]) : 1 << 30;
	auto      load = [](const std::string& f) {
        std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	int piece = -1;
	for (auto& p : Lab::Read(argv[1])) {
		++piece;
		if (piece < first || piece > last)
			continue;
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
		std::printf("{\"piece\":%d,\"kind\":\"%s\",\"path\":\"%s\"", piece, Esc(p.kind).c_str(), Esc(p.path).c_str());
		if (ask.parts.empty()) {
			std::printf(",\"empty\":1}\n");
			continue;
		}
		if (const auto sh = Lab::BodyShift(top); ask.body && (sh.x != 0.0f || sh.y != 0.0f || sh.z != 0.0f)) {  // 0.28.0: as the game places it, when told
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.x += sh.x, q.y += sh.y, q.z += sh.z;
			ask.body = b;
		}
		// the surface that can be struck: every triangle of a part that is not the armour's own skin
		std::vector<double>                     cum;
		std::vector<std::pair<int, std::size_t>> at;
		std::vector<double>                     area(ask.parts.size(), 0.0);
		double                                  sum = 0.0;
		for (std::size_t j = 0; j < ask.parts.size(); ++j) {
			const auto& src = *ask.parts[j].src;
			if (src.skin)
				continue;
			for (std::size_t k = 0; k < src.mesh.tris.size(); ++k) {
				const auto& t = src.mesh.tris[k];
				const double a = 0.5 * (src.pos[t[1]] - src.pos[t[0]]).Cross(src.pos[t[2]] - src.pos[t[0]]).Len();
				if (!(a > 0.0) || a > 1e4)
					continue;
				sum += a, area[j] += a;
				cum.push_back(sum), at.push_back({ static_cast<int>(j), k });
			}
		}
		std::printf(",\"parts\":%zu,\"body\":%d,\"area\":%.1f", ask.parts.size(), ask.body ? 1 : 0, sum);
		if (cum.empty()) {
			std::printf(",\"nothing_to_strike\":1}\n");
			continue;
		}
		ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.40f, ask.params.chunkScale = 1.5f;  // his settings of the 0.27.7 (local_bench)
		ask.params.maxNew = 16000;
		ask.memory = std::make_shared<Local::Memory>();
		std::mt19937                     rng(5);
		std::uniform_real_distribution<> u(0.0, sum);
		std::vector<int>                 struck(ask.parts.size(), 0), fellOf(ask.parts.size(), 0);
		double                           total = 0.0, slowest = 0.0;
		int                              fells = 0;
		std::vector<std::pair<std::string, double>> slowStages;
		for (int n = 0; n < blows; ++n) {
			const auto  pick = at[static_cast<std::size_t>(std::ranges::lower_bound(cum, u(rng)) - cum.begin())];
			const auto* hit = ask.parts[static_cast<std::size_t>(pick.first)].src.get();
			const auto& t = hit->mesh.tris[pick.second];
			++struck[static_cast<std::size_t>(pick.first)];
			const D3 w = Damage::Detail::Unit((hit->pos[t[1]] - hit->pos[t[0]]).Cross(hit->pos[t[2]] - hit->pos[t[0]]));
			ask.hits.push_back({ (hit->pos[t[0]] + hit->pos[t[1]] + hit->pos[t[2]]) * (1.0 / 3) + w * 2.0, w * -1.0, 3.5f, static_cast<std::uint8_t>(1 + rng() % 2) });
			ask.fresh = true;
			Local::g_stageMs.clear();
			const auto t0 = std::chrono::steady_clock::now();
			const auto a = Local::Work(ask, load, {});
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			total += ms;
			if (ms > slowest)
				slowest = ms, slowStages = Local::g_stageMs;
			if (a.fell)
				++fells;
			for (std::size_t j = 0; j < a.parts.size(); ++j)
				if (!a.parts[j].falls.empty())
					++fellOf[j];
			const int k = n + 1;
			if (k == 20 || k == 60 || k == blows) {
				std::size_t shown = 0, open = 0;
				for (auto v : a.show)
					shown += v ? 1 : 0;
				for (auto& o : a.parts)
					for (auto& s : o.r.sites)
						open += s.open && s.removed ? 1 : 0;
				std::printf(",\"b%d\":{\"ms\":%.1f,\"total\":%.0f,\"slowest\":%.1f,\"holes\":%zu,\"open\":%zu,\"gone\":%.4f,\"shown\":%zu,\"fells\":%d}", k, ms, total, slowest, a.holes.size(), open, a.gone, shown, fells);
			}
			if (k == blows) {
				std::printf(",\"stages\":{");
				std::ranges::sort(slowStages, [](auto& x, auto& y) { return x.second > y.second; });
				for (std::size_t q = 0; q < slowStages.size() && q < 6; ++q)
					std::printf("%s\"%s\":%.0f", q ? "," : "", Esc(slowStages[q].first).c_str(), slowStages[q].second);
				std::printf("},\"each\":[");
				for (std::size_t j = 0; j < a.parts.size(); ++j) {
					const auto& src = *ask.parts[j].src;
					const auto& o = a.parts[j];
					std::size_t open = 0, sites = o.r.sites.size(), mats[8]{};
					for (auto& s : o.r.sites)
						if (s.open && s.removed)
							++open, ++mats[s.material & 7];
					std::printf("%s{\"name\":\"%s\",\"skin\":%d,\"tris\":%zu,\"verts\":%zu,\"area\":%.3f,\"struck\":%d,\"touched\":%d,\"sites\":%zu,\"open\":%zu,\"fell\":%d,\"left\":%zu,\"made_of\":\"%s\",\"open_by\":[%zu,%zu,%zu,%zu,%zu,%zu,%zu]}",
						j ? "," : "", Esc(src.name).c_str(), src.skin ? 1 : 0, src.mesh.tris.size(), src.pos.size(), area[j] / sum, struck[j], o.touched ? 1 : 0, sites, open, fellOf[j],
						o.touched ? o.r.mesh.tris.size() : src.mesh.tris.size(), Esc(src.madeOf).c_str(), mats[0], mats[1], mats[2], mats[3], mats[4], mats[5], mats[6]);
				}
				std::printf("]");
			}
		}
		std::printf("}\n");
	}
	return 0;
}
