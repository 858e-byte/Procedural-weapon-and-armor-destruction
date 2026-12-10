// Procedural Armor Destruction - pictures and checks of a hanging pauldron (src\Hang.h), on files.
// Usage: hang <in.padm> <out.padv> <amount 0..1>   the first armour, its left pauldron loose, for preview_damage.py
//        hang <in.padm> --check                    every armour: the part keeps its size, its low end goes down or stays, nothing odd
// The pauldron is guessed from places (separate pieces on the left shoulder); the plugin asks Rule::DecideZone, which needs the bones.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Lab.h"
#include "../../src/Hang.h"

using namespace PAD;
using Rule::D3;

namespace
{
	// per shape, per vertex: part of the pauldron
	std::vector<std::vector<std::uint8_t>> Pauldron(const Lab::Piece& p)
	{
		std::vector<std::vector<std::uint8_t>> out;
		for (auto& s : p.shapes) {
			const auto                 pos = s.Positions();
			const auto                 place = Rule::Weld(pos);
			std::vector<std::uint32_t> up(pos.size());
			for (std::uint32_t v = 0; v < up.size(); ++v)
				up[v] = v;
			auto root = [&](std::uint32_t v) {
				while (up[v] != v)
					v = up[v] = up[up[v]];
				return v;
			};
			for (auto& t : s.tris) {
				up[root(place[t[1]])] = root(place[t[0]]);
				up[root(place[t[2]])] = root(place[t[0]]);
			}
			struct Box
			{
				double lo[3]{ 1e9, 1e9, 1e9 }, hi[3]{ -1e9, -1e9, -1e9 };
				int    n = 0;
			};
			std::map<std::uint32_t, Box> box;
			for (std::uint32_t v = 0; v < pos.size(); ++v) {
				auto&        b = box[root(place[v])];
				const double q[3]{ pos[v].x, pos[v].y, pos[v].z };
				for (int k = 0; k < 3; ++k)
					b.lo[k] = (std::min)(b.lo[k], q[k]), b.hi[k] = (std::max)(b.hi[k], q[k]);
				++b.n;
			}
			std::vector<std::uint8_t> f(pos.size(), 0);
			if (!s.skin && s.name != "NAKED BODY")
				for (std::uint32_t v = 0; v < pos.size(); ++v) {
					const auto& b = box[root(place[v])];
					f[v] = b.lo[0] > 6.0 && (b.lo[0] + b.hi[0]) / 2 > 11.0 && (b.lo[0] + b.hi[0]) / 2 < 24.0 && b.lo[2] > 80.0 && (b.lo[2] + b.hi[2]) / 2 > 92.0 && b.hi[0] - b.lo[0] < 24.0;
				}
			out.push_back(std::move(f));
		}
		return out;
	}
}

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	auto       pieces = Lab::Read(argv[1]);
	const bool check = std::string_view(argv[2]) == "--check";
	int        with = 0, odd = 0, size = 0, rises = 0, small = 0;
	for (auto& p : pieces) {
		const auto      flag = Pauldron(p);
		std::vector<D3> all;
		for (std::size_t i = 0; i < flag.size(); ++i) {
			const auto pos = p.shapes[i].Positions();
			for (std::size_t v = 0; v < pos.size(); ++v)
				if (flag[i][v])
					all.emplace_back(pos[v]);
		}
		const auto h = Hang::Find(all, 7, check ? 1.0 : std::atof(argv[3]));
		if (check) {
			if (!h)
				continue;
			++with;
			double was = 1e9, now = 1e9, move = 0;
			D3     c0, c1;
			for (auto& q : all) {
				const D3 r = h->Place(q);
				odd += !std::isfinite(r.x + r.y + r.z);
				was = (std::min)(was, q.z), now = (std::min)(now, r.z);
				move = (std::max)(move, (r - q).Len());
				c0 = c0 + q, c1 = c1 + r;
			}
			size += std::fabs((h->Place(all.front()) - h->Place(all.back())).Len() - (all.front() - all.back()).Len()) > 1e-6;
			rises += c1.z > c0.z;  // its middle never goes up
			small += move < 1.5;
			continue;
		}
		std::ofstream out(argv[2], std::ios::binary);
		auto          put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
		put(static_cast<std::uint32_t>(p.shapes.size()));
		std::printf("%zu vertices hang\n", all.size());
		for (std::size_t i = 0; i < p.shapes.size(); ++i) {
			auto&        s = p.shapes[i];
			Damage::Mesh m;
			m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
			if (h)
				Hang::Apply(m.raw, m.stride, m.desc, flag[i], *h);
			put(static_cast<std::uint8_t>(s.skin || s.name == "NAKED BODY"));
			put(static_cast<std::uint32_t>(m.Count()));
			for (auto& v : Damage::Positions(m)) {
				const float f[3]{ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
				put(f);
			}
			for (std::size_t v = 0; v < m.Count(); ++v) {
				const D3    n = Damage::Detail::Bytes(&m.raw[v * m.stride + m.At(3)]);
				const float f[3]{ static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z) };
				put(f);
			}
			for (std::size_t v = 0; v < m.Count(); ++v) {
				std::uint16_t u[2];
				std::memcpy(u, &m.raw[v * m.stride + m.At(1)], 4);
				const float f[2]{ Rule::HalfToFloat(u[0]), Rule::HalfToFloat(u[1]) };
				put(f);
			}
			std::vector<std::array<std::uint32_t, 3>> T;
			for (auto& t : s.tris)
				T.push_back({ t[0], t[1], t[2] });
			put(static_cast<std::uint32_t>(T.size()));
			out.write(reinterpret_cast<const char*>(T.data()), static_cast<std::streamsize>(T.size()) * 12);
			put(std::uint32_t{ 0 });
			put(static_cast<std::uint32_t>(s.files[0].size()));
			out.write(s.files[0].data(), static_cast<std::streamsize>(s.files[0].size()));
		}
		return 0;
	}
	std::printf("%d armours with a separate pauldron: odd numbers %d, size changed %d, went up %d, hardly moved %d\n", with, odd, size, rises, small);
	const bool ok = with > 5 && !odd && !size && !rises && small <= with / 10;
	std::printf(ok ? "ALL OK\n" : "FAILED\n");
	return ok ? 0 : 1;
}
