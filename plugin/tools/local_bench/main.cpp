// Procedural Armor Destruction - how long the local damage of one piece takes as its blows add up (0.27.9, his log of the
// 0.27.7: the Wind Ruler cuirass, 1 to 1.5 s a blow past 60 blows). Each blow is worked out as the game does: all the blows
// so far, the memory kept from the last time, the newest blow fresh. Usage: local_bench <in.padm> [blows] [piece]
// SPDX-License-Identifier: GPL-3.0-or-later
#define PAD_LOCAL_PROFILE
#include <chrono>
#include <string>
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
	const int blows = argc > 2 ? std::atoi(argv[2]) : 120;
	const int want = argc > 3 ? std::atoi(argv[3]) : 0;
	auto      load = [](const std::string& f) {
        std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
	};
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	int piece = -1;
	for (auto& p : Lab::Read(argv[1])) {
		if (++piece != want)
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
		if (ask.parts.empty())
			continue;
		if (ask.body && top < 60.0) {
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.z -= 120.3436f;
			ask.body = b;
		}
		// 0.28.1: PAD_SHIFT=<part> <dz>: that part is made dz units off (as some armours are), and told its way back into the common pose.
		// The answer must be the same as without (the body print, and every part's vertices once that part is put back)
		int    shiftPart = -1;
		double shiftZ = 0.0;
		if (const char* e = std::getenv("PAD_SHIFT"); e && std::sscanf(e, "%d %lf", &shiftPart, &shiftZ) == 2 && shiftPart >= 0 && shiftPart < static_cast<int>(ask.parts.size())) {
			auto  moved = std::make_shared<Local::Source>();
			auto& from = *ask.parts[shiftPart].src;
			moved->mesh = from.mesh, moved->pos = from.pos, moved->name = from.name, moved->words = from.words, moved->skin = from.skin;
			for (int k = 0; k < 3; ++k)
				moved->files[k] = from.files[k];
			for (auto& q : moved->pos)
				q.z += shiftZ;
			for (std::size_t v = 0; v < moved->mesh.Count(); ++v) {
				auto* at = &moved->mesh.raw[v * moved->mesh.stride];
				auto  q = Rule::ReadPosition(at);
				Rule::WritePosition(at, q.x, q.y, static_cast<float>(q.z + shiftZ));
			}
			ask.parts[shiftPart].src = moved;
			if (!std::getenv("PAD_SHIFT_UNTOLD"))  // set: as the 0.28.0 did, the part not moved back
				ask.parts[shiftPart].shift = D3(0, 0, -shiftZ);
			std::printf("  part %d '%s' made %.1f units off, shifted back for the work\n", shiftPart, moved->name.c_str(), shiftZ);
		}
		std::size_t tris = 0;
		for (auto& part : ask.parts)
			tris += part.src->mesh.tris.size();
		std::printf("piece %d: %zu part(s), %zu triangles%s\n", piece, ask.parts.size(), tris, ask.body ? ", with the body" : "");
		ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.40f, ask.params.chunkScale = 1.5f;  // his settings of the 0.27.7
		ask.params.maxNew = 16000;
		ask.memory = std::make_shared<Local::Memory>();
		std::mt19937 rng(5);
		double       sum = 0.0;
		for (int n = 0; n < blows; ++n) {
			std::size_t at = rng() % ask.parts.size();
			const auto* src = ask.parts[at].src.get();
			for (int tries = 0; (src->skin || src->mesh.tris.empty()) && tries < 20; ++tries)
				src = ask.parts[at = rng() % ask.parts.size()].src.get();
			if (src->skin || src->mesh.tris.empty())
				break;
			const auto& t = src->mesh.tris[rng() % src->mesh.tris.size()];
			const D3    w = Damage::Detail::Unit((src->pos[t[1]] - src->pos[t[0]]).Cross(src->pos[t[2]] - src->pos[t[0]]));
			ask.hits.push_back({ (src->pos[t[0]] + src->pos[t[1]] + src->pos[t[2]]) * (1.0 / 3) + w * 2.0 - D3(0, 0, static_cast<int>(at) == shiftPart ? shiftZ : 0.0), w * -1.0, 3.5f,
				static_cast<std::uint8_t>(1 + rng() % 2) });  // in the common pose (0.28.1)
			ask.fresh = true;
			Local::g_stageMs.clear();
			const auto t0 = std::chrono::steady_clock::now();
			const auto a = Local::Work(ask, load, {});
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			sum += ms;
			const int k = n + 1;
			if (k <= 5 || k % 10 == 0 || k == blows)
{
				std::uint64_t print = 1469598103934665603ull;  // of the body shown, to compare two builds
				std::size_t   shown = 0;
				for (auto v : a.show)
					print = (print ^ v) * 1099511628211ull, shown += v ? 1 : 0;
				std::uint64_t parts = 1469598103934665603ull;  // every touched part's vertices, in the pose of the unmoved armour
				for (std::size_t j = 0; j < a.parts.size(); ++j)
					if (a.parts[j].touched)
						for (std::size_t v = 0; v < a.parts[j].r.mesh.Count(); ++v) {
							auto q = Rule::ReadPosition(&a.parts[j].r.mesh.raw[v * a.parts[j].r.mesh.stride]);
							const double z = q.z - (static_cast<int>(j) == shiftPart ? shiftZ : 0.0);
							for (double c : { static_cast<double>(q.x), static_cast<double>(q.y), z })
								parts = (parts ^ static_cast<std::uint64_t>(std::llround(c * 100.0))) * 1099511628211ull;
						}
				if (const char* dump = std::getenv("PAD_DUMP"); dump && k == blows) {  // every touched part's vertices, as above, for a compare
					std::ofstream f(dump);
					for (std::size_t j = 0; j < a.parts.size(); ++j)
						if (a.parts[j].touched)
							for (std::size_t v = 0; v < a.parts[j].r.mesh.Count(); ++v) {
								auto q = Rule::ReadPosition(&a.parts[j].r.mesh.raw[v * a.parts[j].r.mesh.stride]);
								f << j << ' ' << q.x << ' ' << q.y << ' ' << (q.z - (static_cast<int>(j) == shiftPart ? shiftZ : 0.0)) << '\n';
							}
				}
				std::printf("  blow %3d: %7.1f ms  (%zu hole(s), %.1f %% off, body %zu shown, print %016llx, parts %016llx)\n   ", k, ms, a.holes.size(), a.gone * 100.0, shown, static_cast<unsigned long long>(print), static_cast<unsigned long long>(parts));
				auto st = Local::g_stageMs;
				std::ranges::sort(st, [](auto& x, auto& y) { return x.second > y.second; });
				for (std::size_t q = 0; q < st.size() && q < 5; ++q)
					std::printf(" %s %.0f;", st[q].first.c_str(), st[q].second);
				std::printf("\n");
			}
		}
		std::printf("  all: %.0f ms\n", sum);
		break;
	}
	return 0;
}
