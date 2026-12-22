// Procedural Armor Destruction - weapons worn and broken (src\WeaponCore.h), on files.
// Usage: weapon <in.padm> <out.padv> <wear> <broken 0|1>   the first weapon, for preview_damage.py (view u)
//        weapon <in.padm> --check                          every weapon at 8 stages
// The kind of a piece: "axe", "mace", "hammer" in its words, else a blade.
// Checks: nothing lost when it snaps but what falls (area), the stump holds the grip, odd numbers, the same result twice,
// and what is far from the edge untouched by the nicks.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _CRT_SECURE_NO_WARNINGS  // getenv
#include "Lab.h"
#include "../../src/WeaponCore.h"

using namespace PAD;
using Rule::D3;

namespace
{
	int KindOf(const std::string& k)
	{
		return k.find("mace") != std::string::npos || k.find("hammer") != std::string::npos ? Weapon::kBlunt : k.find("axe") != std::string::npos ? Weapon::kAxe : Weapon::kEdged;
	}
	// 0.30.4: as Rigid.cpp Read: the blood laid over a blade takes no nick
	std::vector<std::uint8_t> Nickable(const auto& p)
	{
		std::vector<std::uint8_t> out;
		for (auto& s : p.shapes) {
			std::string f = Lab::Lower(s.files[0]);
			std::ranges::replace(f, '/', '\\');
			out.push_back(f.find("\\blood\\") == std::string::npos && f.find("bloodedge") == std::string::npos && f.find("bloodhitdecals") == std::string::npos);
		}
		return out;
	}
	std::vector<Damage::Mesh> Meshes(const auto& p)
	{
		std::vector<Damage::Mesh> out;
		for (auto& s : p.shapes) {
			Damage::Mesh m;
			m.stride = s.stride;
			m.desc = s.desc;
			m.raw = s.raw;
			for (auto& t : s.tris)
				m.tris.push_back({ t[0], t[1], t[2] });
			out.push_back(std::move(m));
		}
		return out;
	}
	double Area(const Damage::Mesh& m, const auto& T)
	{
		const auto p = Damage::Positions(m);
		double     a = 0;
		for (auto& t : T)
			a += (p[t[1]] - p[t[0]]).Cross(p[t[2]] - p[t[0]]).Len() / 2;
		return a;
	}
}

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	auto pieces = Lab::Read(argv[1]);
	if (std::string_view(argv[2]) == "--check") {
		int                 weapons = 0, noFrame = 0, odd = 0, differ = 0, lost = 0, notSnapped = 0, gripGone = 0, tooMuch = 0, nicks = 0, big = 0;
		std::vector<double> ms;
		for (auto& p : pieces) {
			const auto                       store = Meshes(p);
			std::vector<const Damage::Mesh*> m;
			double                           whole = 0;
			for (auto& x : store)
				m.push_back(&x), whole += Area(x, x.tris);
			++weapons;
			for (int stage = 0; stage < 8; ++stage) {
				Weapon::Ask a;
				a.wear = stage == 7 ? 100.0f : 10.0f + 14.0f * static_cast<float>(stage);
				a.broken = stage == 7;
				a.seed = static_cast<std::uint32_t>(weapons * 977);
				a.kind = KindOf(p.kind);
				if (const char* t_ = std::getenv("PAD_TEMPER"))  // 0.29.2
					a.temper = std::atoi(t_);
				if (stage % 2)  // 0.21.0: with what spells left
					a.heat = 6.0f * static_cast<float>(stage % 5), a.eaten = 4.0f * static_cast<float>(stage % 4), a.arc = 3.0f * static_cast<float>(stage % 3);
				const auto t0 = std::chrono::steady_clock::now();
				const auto r = Weapon::Make(m, Nickable(p), a);
				ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
				const auto r2 = Weapon::Make(m, Nickable(p), a);
				double     stay = 0, off = 0;
				bool       frame = false;
				for (std::size_t i = 0; i < r.parts.size(); ++i) {
					const auto& o = r.parts[i];
					if (o.mesh.stride == 0)
						continue;
					frame = true;
					stay += Area(o.mesh, o.mesh.tris);
					off += Area(o.mesh, o.falls);
					big += o.mesh.Count() > 65000;
					differ += o.mesh.raw != r2.parts[i].mesh.raw || o.mesh.tris != r2.parts[i].mesh.tris || o.falls != r2.parts[i].falls;
					for (auto& v : Damage::Positions(o.mesh))
						odd += !std::isfinite(v.x + v.y + v.z) || v.Len() > 1000;
					for (auto& t : o.mesh.tris)
						for (auto v : t)
							odd += v >= o.mesh.Count();
					for (auto& t : o.falls)
						for (auto v : t)
							odd += v >= o.mesh.Count();
				}
				if (!frame) {
					if (stage == 0) {
						++noFrame;
						std::printf("  no frame: %s\n", p.path.c_str());
					}
					continue;
				}
				nicks += r.nicks;
				if (stage < 7 && stay < 0.93 * whole)
					++tooMuch;  // nicks are small
				if (stage == 7) {
					// the caps add a little; nothing may be missing but the nicks
					if (stay + off < 0.90 * whole)
						++lost;
					if (!r.snapped) {
						++notSnapped;
						std::printf("  does not snap: %s\n", p.path.c_str());
					}
					if (stay < 0.08 * whole || off < 0.05 * whole) {
						++gripGone;
						std::printf("  a bad share stays (%.0f %%): %s\n", 100 * stay / whole, p.path.c_str());
					}
				}
			}
		}
		std::ranges::sort(ms);
		std::printf("%d weapons x 8 stages, %d nicks; without a frame %d, not snapped %d, bad share %d\n", weapons, nicks, noFrame, notSnapped, gripGone);
		std::printf("odd numbers %d, not repeatable %d, surface lost %d, nicks too big %d, too many vertices %d; median %.1f ms, max %.1f ms\n", odd, differ, lost, tooMuch, big, ms[ms.size() / 2], ms.back());
		const bool ok = !odd && !differ && !lost && !big && !tooMuch && noFrame + notSnapped + gripGone <= weapons / 10;
		std::printf(ok ? "ALL OK\n" : "FAILED\n");
		return ok ? 0 : 1;
	}
	if (argc < 5 || pieces.empty())
		return 2;
	auto&                            p = pieces[0];
	const auto                       store = Meshes(p);
	std::vector<const Damage::Mesh*> m;
	for (auto& x : store)
		m.push_back(&x);
	Weapon::Ask a;
	a.wear = static_cast<float>(std::atof(argv[3]));
	a.broken = std::atoi(argv[4]) != 0;
	a.seed = 4711;
	a.kind = KindOf(p.kind);
	if (const char* t_ = std::getenv("PAD_TEMPER"))  // 0.29.2
		a.temper = std::atoi(t_);
	for (int k = 5; k < argc; ++k)  // 0.20.1: --grip=x,y,z: where the hand is, for a file whose origin is elsewhere
		if (std::string_view(argv[k]).starts_with("--grip="))
			sscanf_s(argv[k] + 7, "%lf,%lf,%lf", &a.grip.x, &a.grip.y, &a.grip.z);
	for (int k = 5; k < argc; ++k) {  // 0.21.0: what spells left
		const std::string_view o = argv[k];
		if (o.starts_with("--heat="))
			a.heat = static_cast<float>(std::atof(argv[k] + 7));
		if (o.starts_with("--eaten="))
			a.eaten = static_cast<float>(std::atof(argv[k] + 8));
		if (o.starts_with("--arc="))
			a.arc = static_cast<float>(std::atof(argv[k] + 6));
	}
	const auto    r = Weapon::Make(m, Nickable(p), a);
	std::ofstream out(argv[2], std::ios::binary);
	auto          put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
	put(static_cast<std::uint32_t>(m.size()));
	std::printf("%s: %d nicks%s\n", p.kind.c_str(), r.nicks, r.snapped ? ", snapped" : "");
	for (std::size_t i = 0; i < m.size(); ++i) {
		const auto& q = r.parts[i].mesh.stride ? r.parts[i].mesh : store[i];
		put(std::uint8_t{ 0 });
		put(static_cast<std::uint32_t>(q.Count()));
		for (auto& v : Damage::Positions(q)) {
			const float f[3]{ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
			put(f);
		}
		for (std::size_t v = 0; v < q.Count(); ++v) {
			const D3    n = Damage::Detail::Bytes(&q.raw[v * q.stride + q.At(3)]);
			const float f[3]{ static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z) };
			put(f);
		}
		for (std::size_t v = 0; v < q.Count(); ++v) {
			std::uint16_t h[2];
			std::memcpy(h, &q.raw[v * q.stride + q.At(1)], 4);
			const float f[2]{ Rule::HalfToFloat(h[0]), Rule::HalfToFloat(h[1]) };
			put(f);
		}
		auto T = q.tris;
		if (argc > 5 && a.broken && std::string_view(argv[5]) == "apart")  // "apart": the far end too, moved aside is not needed to see the break
			T.insert(T.end(), r.parts[i].falls.begin(), r.parts[i].falls.end());
		put(static_cast<std::uint32_t>(T.size()));
		out.write(reinterpret_cast<const char*>(T.data()), static_cast<std::streamsize>(T.size()) * 12);
		put(std::uint32_t{ 0 });
		const auto& f = p.shapes[i].files[0];
		put(static_cast<std::uint32_t>(f.size()));
		out.write(f.data(), static_cast<std::streamsize>(f.size()));
	}
}
