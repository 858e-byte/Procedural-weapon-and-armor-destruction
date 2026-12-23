// Procedural Armor Destruction - desk test of src\HairFit.h (0.22.0): hairs with and without physics tucked under helmets split in two.
// Usage: hair_test <export.bin> [fitted.bin]
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/HairFit.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>

using namespace PAD::HairFit;

struct M
{
	std::string      name;
	std::vector<V>   pos;
	std::vector<Tri> tris;
};
static std::ifstream g_in;
template <class T>
T Get()
{
	T t{};
	g_in.read(reinterpret_cast<char*>(&t), sizeof(T));
	return t;
}
static M Read()
{
	M m;
	m.name.resize(Get<std::uint32_t>());
	g_in.read(m.name.data(), static_cast<std::streamsize>(m.name.size()));
	m.pos.resize(Get<std::uint32_t>());
	m.tris.resize(Get<std::uint32_t>());
	g_in.read(reinterpret_cast<char*>(m.pos.data()), static_cast<std::streamsize>(m.pos.size() * 12));
	g_in.read(reinterpret_cast<char*>(m.tris.data()), static_cast<std::streamsize>(m.tris.size() * 6));
	return m;
}

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	int        bad = 0;
	const auto Check = [&](bool a_ok, const char* a_what) {
		if (!a_ok)
			++bad, std::printf("    BAD: %s\n", a_what);
	};
	// the tree of boxes against every triangle
	{
		std::vector<V>   p;
		std::vector<Tri> t;
		unsigned         s = 7;
		auto             u = [&] { s = s * 1664525u + 1013904223u; return static_cast<float>(s >> 8) / 8388608.0f - 1.0f; };
		for (int i = 0; i < 600; ++i) {
			const V c{ 10 * u(), 10 * u(), 10 * u() };
			for (int k = 0; k < 3; ++k)
				p.push_back(c + V{ 2 * u(), 2 * u(), 2 * u() });
			t.push_back({ static_cast<std::uint16_t>(3 * i), static_cast<std::uint16_t>(3 * i + 1), static_cast<std::uint16_t>(3 * i + 2) });
		}
		Surface all;
		all.Add(p, t);
		all.Build();
		std::vector<Surface> one(t.size());
		for (std::size_t i = 0; i < t.size(); ++i)
			one[i].Add(p, { t[i] }), one[i].Build();
		int wrong = 0;
		for (int i = 0; i < 2000; ++i) {
			V d{ u(), u(), u() };
			d = d * (1.0f / d.Len());
			const V o{ 3 * u(), 3 * u(), 3 * u() };
			float   n = kFar, f = -1;
			for (auto& x : one)
				n = (std::min)(n, x.Nearest(o, d)), f = (std::max)(f, x.Farthest(o, d));
			wrong += std::fabs(n - all.Nearest(o, d)) > 1e-3f || std::fabs(f - all.Farthest(o, d)) > 1e-3f ? 1 : 0;
		}
		Check(wrong == 0, "the rays");
	}
	// the weights: their sum is kept, a covered vertex follows the head only
	for (float keep : { 0.0f, 0.3f, 1.0f })
		for (auto b : { std::array<std::uint8_t, 4>{ 1, 2, 3, 4 }, std::array<std::uint8_t, 4>{ 9, 2, 0, 0 }, std::array<std::uint8_t, 4>{ 1, 2, 0, 0 } }) {
			std::array<float, 4> w = b[2] ? std::array<float, 4>{ 0.4f, 0.3f, 0.2f, 0.1f } : std::array<float, 4>{ 0.6f, 0.4f, 0, 0 };
			Lock(w, b, 9, keep);
			float head = 0;
			for (int k = 0; k < 4; ++k)
				head += b[k] == 9 ? w[k] : 0.0f;
			Check(std::fabs(w[0] + w[1] + w[2] + w[3] - 1.0f) < 1e-5f && (keep > 0 || std::fabs(head - 1.0f) < 1e-5f), "the weights");
		}

	g_in.open(argv[1], std::ios::binary);
	const M        head = Read();
	std::vector<M> hairs(Get<std::uint32_t>());
	for (auto& h : hairs)
		h = Read();
	std::ofstream fitted;
	if (argc > 2)
		fitted.open(argv[2], std::ios::binary);
	const auto helmets = Get<std::uint32_t>();
	Params     p;
	for (std::uint32_t k = 0; k < helmets; ++k) {
		const int side = Get<std::int32_t>();
		const M   helm = Read();
		Surface   shell, skull;
		shell.Add(helm.pos, helm.tris);
		skull.Add(head.pos, head.tris);
		const auto  t0 = std::chrono::steady_clock::now();
		const Scene scene(std::move(shell), std::move(skull), p);
		std::printf("%s (%s half gone, %zu triangles left, %.0f ms)\n", helm.name.c_str(), side < 0 ? "left" : "right", helm.tris.size(),
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		const auto bald = SkinThrough(scene, head.pos, head.tris);
		std::printf("  skin past the metal: %zu of %zu triangles\n", static_cast<std::size_t>(std::count(bald.begin(), bald.end(), std::uint8_t{ 1 })), bald.size());
		if (fitted)
			fitted.write(reinterpret_cast<const char*>(bald.data()), static_cast<std::streamsize>(bald.size()));
		for (auto& h : hairs) {
			const bool   smp = h.name.find("(smp)") != std::string::npos;
			const auto   t1 = std::chrono::steady_clock::now();
			const Result r = Fit(scene, h.pos, h.tris, smp, p.blend, p.ease);
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
			// what went through the metal before and after
			std::size_t before = 0, after = 0, farMoved = 0, nan = 0, grown = 0, locked = 0, free = 0;
			for (std::size_t v = 0; v < h.pos.size(); ++v) {
				before += scene.Outside(h.pos[v]) ? 1 : 0;
				nan += r.pos[v].Finite() ? 0 : 1;
				farMoved += h.pos[v].x * side > 5.0f && !scene.Covered(h.pos[v]) && (r.pos[v] - h.pos[v]).Len() > 2.0f ? 1 : 0;
				if (smp && !r.keep.empty())
					(r.keep[v] == 0.0f ? locked : free) += r.keep[v] == 0.0f || r.keep[v] == 1.0f ? 1 : 0;
			}
			for (std::size_t t = 0; t < h.tris.size(); ++t) {
				if (r.hide[t])
					continue;
				const auto& i = h.tris[t];
				after += scene.Outside(r.pos[i[0]]) || scene.Outside(r.pos[i[1]]) || scene.Outside(r.pos[i[2]]) ? 1 : 0;
				for (int e = 0; e < 3; ++e) {  // an edge stretched by the step between what is tucked and what is not
					const float was = (h.pos[i[e]] - h.pos[i[(e + 1) % 3]]).Len(), is = (r.pos[i[e]] - r.pos[i[(e + 1) % 3]]).Len();
					grown += is > was * 1.5f + 1.0f ? 1 : 0;
				}
			}
			std::printf("  %-28s %6zu vertices: covered %5zu, through the metal %5zu -> %zu, moved %5zu (at most %4.1f), hidden %4.1f %%, stretched %zu, far side moved %zu, %.0f ms%s\n",
				h.name.c_str(), h.pos.size(), r.covered, before, after, r.moved, r.most, 100.0 * static_cast<double>(r.hidden) / static_cast<double>((std::max)(h.tris.size(), std::size_t{ 1 })), grown, farMoved, ms,
				smp ? (" | physics: " + std::to_string(locked) + " held, " + std::to_string(free) + " free").c_str() : "");
			Check(nan == 0, "a position");
			Check(after == 0, "drawn through the metal");
			Check(r.hidden * 10 < h.tris.size(), "more than a tenth hidden");
			Check(grown * 10 < h.tris.size(), "stretched");  // at the broken edge only
			if (fitted) {
				const auto n = static_cast<std::uint32_t>(r.pos.size());
				fitted.write(reinterpret_cast<const char*>(&n), 4);
				fitted.write(reinterpret_cast<const char*>(r.pos.data()), static_cast<std::streamsize>(r.pos.size() * 12));
				const auto m = static_cast<std::uint32_t>(r.hide.size());
				fitted.write(reinterpret_cast<const char*>(&m), 4);
				fitted.write(reinterpret_cast<const char*>(r.hide.data()), static_cast<std::streamsize>(r.hide.size()));
			}
		}
	}
	// nothing to fit under, nothing changed
	{
		const Scene  none({}, {}, p);
		const Result r = Fit(none, head.pos, head.tris, true, p.blend);
		Check(r.moved == 0 && r.hidden == 0 && r.keep.empty(), "no helmet");
	}
	std::printf(bad || !helmets || hairs.empty() ? "%d BAD\n" : "ALL OK\n", bad);
	return bad ? 1 : 0;
}
