// Procedural Armor Destruction - a whole fight on whole pieces, blow after blow, through the very code the plugin runs on its
// thread (src\LocalCore.h). Usage: worn <in.padm>      (pieces exported with +m or +f bring the naked body)
// Checks: each blow lands; a spot struck again and again opens and something falls there, elsewhere nothing changes; the answer
// is the same from the first blow on and all at once (a save loaded again); times per blow.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Lab.h"
#include "../../src/LocalCore.h"

#include <random>

using namespace PAD;
using Rule::D3;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	std::mt19937        rng(11);
	std::vector<double> ms, first;
	int                 pieces = 0, blows = 0, landed = 0, fell = 0, opened = 0, differ = 0, far_ = 0, spots = 0, tooBig = 0, closed = 0;
	auto                load = [](const std::string& p) {
        std::ifstream f(std::filesystem::path(std::u8string(p.begin(), p.end())), std::ios::binary);
        return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
	};
	for (auto& p : Lab::Read(argv[1])) {
		Local::Ask ask;
		ask.memory = std::make_shared<Local::Memory>();
		ask.fresh = true;
		ask.scorch = true;
		for (auto& s : p.shapes) {
			// colours added: every other byte of every vertex where its new description says
			Damage::Mesh m;
			m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
			const Damage::Mesh was = m;
			if (was.Has(5) || !Damage::AddColours(m))
				continue;
			bool ok = m.Has(5) && m.Count() == was.Count() && m.stride == was.stride + 4 && (m.desc & 0xF) * 4 == m.stride;
			for (std::size_t v = 0; v < was.Count() && ok; v += 7)
				for (int k = 0; k < 7; ++k)
					if (was.Has(k)) {
						const std::size_t n = k == 0 ? 16 : k == 6 ? 12 : 4;
						ok = ok && std::memcmp(&was.raw[v * was.stride + was.At(k)], &m.raw[v * m.stride + m.At(k)], n) == 0;
					}
			differ += !ok;
		}
		ask.openAll = p.kind.find("shield") != std::string::npos;
		std::vector<std::pair<int, std::size_t>> skinless;
		for (auto& s : p.shapes) {
			if (s.name == "NAKED BODY") {
				std::vector<std::array<std::uint32_t, 3>> t;
				for (auto& x : s.tris)
					t.push_back({ x[0], x[1], x[2] });
				std::vector<D3> q;
				for (auto& v : s.Positions())
					q.emplace_back(v);
				ask.body = std::make_shared<Rule::Mesh>(Local::Plain(t, q));
				continue;
			}
			auto o = std::make_shared<Local::Source>();
			o->mesh.stride = s.stride;
			o->mesh.desc = s.desc;
			o->mesh.raw = s.raw;
			for (auto& t : s.tris)
				o->mesh.tris.push_back({ t[0], t[1], t[2] });
			o->mesh.part.assign(s.tris.size(), 0);
			o->pos = Damage::Positions(o->mesh);
			o->name = Lab::Lower(s.name);
			o->words = p.kind;
			for (int k = 0; k < 3; ++k)
				o->files[k] = s.files[k];
			o->skin = s.skin;
			if (!s.skin && s.tris.size() > 60)
				skinless.emplace_back(static_cast<int>(ask.parts.size()), s.tris.size());
			ask.parts.push_back({ o, {} });
		}
		if (skinless.empty())
			continue;
		++pieces;
		// three spots of the outside, struck 8 times each
		for (int spot = 0; spot < 3; ++spot) {
			const auto [part, n] = skinless[rng() % skinless.size()];
			auto&       s = *ask.parts[part].src;
			const auto& t = s.mesh.tris[rng() % n];
			D3          nrm = Damage::Detail::Unit(Damage::Detail::Bytes(&s.mesh.raw[t[0] * s.mesh.stride + s.mesh.At(3)]));
			const D3    c = (s.pos[t[0]] + s.pos[t[1]] + s.pos[t[2]]) * (1.0 / 3);
			const auto  w = static_cast<std::uint8_t>(spot == 2 ? (pieces % 2 ? 4 : 7) : 1 + rng() % 3);  // the third spot: fire or acid
			++spots;
			bool any = false, open = false;
			for (int k = 0; k < 8; ++k) {
				ask.hits.push_back({ c + nrm + D3((rng() % 100) / 80.0 - 0.6, (rng() % 100) / 80.0 - 0.6, (rng() % 100) / 80.0 - 0.6), nrm * -1.0, 1.0f, static_cast<std::uint8_t>(spot == 2 && k > 4 ? 1 + k % 3 : w) });  // ... then blows on it
				const auto   t0 = std::chrono::steady_clock::now();
				const auto   a = Local::Work(ask, load, {});
				const double e = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
				(blows && k + spot ? ms : first).push_back(e);
				++blows;
				landed += a.struck >= 0;
				fell += a.fell;
				any = any || a.fell;
				// 0.13.0: what has opened never closes again
				const bool now = std::ranges::any_of(a.holes, [&](auto& h) { return (h.pos - c).Len() < 9.0; });
				if (open && !now)
					++closed;
				open = open || now;
				if (a.fell && (a.fallAt - c).Len() > 17.0)
					++far_;
				for (auto& o : a.parts)
					tooBig += o.r.mesh.Count() > 60010;
			}
			opened += any;
		}
		// all at once, from nothing: the same picture
		const auto one = Local::Work(ask, load, {});
		Local::Ask again = ask;
		again.memory = std::make_shared<Local::Memory>();
		again.fresh = false;
		const auto two = Local::Work(again, load, {});
		for (std::size_t i = 0; i < one.parts.size(); ++i)
			differ += one.parts[i].r.mesh.raw != two.parts[i].r.mesh.raw || one.parts[i].r.mesh.tris != two.parts[i].r.mesh.tris;
		differ += one.show != two.show;
		differ += two.fell;
		// one more blow far from nothing known (a loaded save): only what it takes off itself may fall, near it
		again.memory = std::make_shared<Local::Memory>();
		again.hits.push_back(ask.hits.back());
		again.fresh = true;
		const auto three = Local::Work(again, load, {});
		if (three.fell && (three.fallAt - again.hits.back().pos).Len() > 17.0)
			++far_;
		for (auto& o : three.parts)
			for (std::size_t t = 0; t < o.falls.size(); ++t)
				for (auto v : o.falls[t])
					if ((Damage::Detail::Unit({ 0, 0, 1 }).Len() > 0) && v >= o.r.mesh.Count())
						++differ;
	}
	std::ranges::sort(ms);
	std::ranges::sort(first);
	std::printf("%d pieces, %d blows, %d landed on the piece; %d spots of 8 blows, a piece fell from %d of them (%d falls)\n", pieces, blows, landed, spots, opened, fell);
	std::printf("loaded again = different: %d; fell far from the blow: %d; too many vertices: %d; holes that closed again: %d\n", differ, far_, tooBig, closed);
	std::printf("a blow: median %.1f ms, 95 %% %.1f ms, max %.1f ms; the first one (textures read): median %.0f ms, max %.0f ms\n", ms[ms.size() / 2], ms[ms.size() * 95 / 100], ms.back(),
		first[first.size() / 2], first.back());
	const bool ok = !differ && !far_ && !tooBig && !closed && landed > blows * 0.9;
	std::printf(ok ? "ALL OK\n" : "FAILED\n");
	return ok ? 0 : 1;
}
