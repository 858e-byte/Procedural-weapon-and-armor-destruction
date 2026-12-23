// Procedural Armor Destruction - study "C++ vs Python" and "cost": runs the plugin's own rule (src\Rule.h, the very code
// Cut.cpp compiles) on the meshes exported by tools\rule_export.py, writes its results in the same form as python.tsv,
// and times what a blow that breaks a zone costs in the game, mesh by mesh.
// Usage: rule_check <meshes.bin> <cpp.tsv> <timing.tsv> [--welded]   (--welded: the welded-parts option on, as bWeldedParts=1
// or the first person of 0.8.8)
// SPDX-License-Identifier: GPL-3.0-or-later
#define PAD_RULE_STANDALONE
#include "../../src/Rule.h"

#include <chrono>
#include <cstdio>
#include <fstream>

using namespace PAD::Rule;
using namespace std::literals;

namespace
{
	struct Reader
	{
		std::ifstream in;
		bool          ok = true;
		template <class T>
		T Get()
		{
			T v{};
			in.read(reinterpret_cast<char*>(&v), sizeof(T));
			ok = ok && static_cast<bool>(in);
			return v;
		}
		std::string Str()
		{
			const auto  n = Get<std::uint32_t>();
			std::string s(n, '\0');
			in.read(s.data(), n);
			ok = ok && static_cast<bool>(in);
			return s;
		}
	};

	struct Shape
	{
		std::string name;
		bool        skin = false;
		Mesh        m;
	};

	// as Cut.cpp ApplyOne: the zone's own armour, by the 3D part's name or the piece's kind
	bool Own(const std::string& a_name, int a_kind, int a_z)
	{
		const int   chain = a_z / 2;
		std::string lower = a_name;
		std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return (chain == 1 && a_kind == 1) || (chain == 3 && a_kind == 2) || IsOwnName(lower, chain);
	}

	// the rule as the game runs it for the zones in a_zones (bits): parts, then what has something under it.
	// o_sel[shape][zone] = the kept selection (empty when none), o_cov = coverage
	void Run(std::vector<Shape>& a_shapes, int a_kind, std::uint32_t a_zones, const Params& a_p,
		std::vector<std::array<std::vector<std::uint8_t>, kZones>>& o_sel, std::vector<std::array<float, kZones>>& o_cov)
	{
		o_sel.assign(a_shapes.size(), {});
		o_cov.assign(a_shapes.size(), {});
		std::vector<std::vector<std::uint8_t>> remove(a_shapes.size());
		for (std::size_t i = 0; i < a_shapes.size(); ++i) {
			auto& sh = a_shapes[i];
			remove[i].assign(sh.m.tris.size(), 0);
			if (sh.skin)
				continue;
			for (int z = 0; z < kZones; ++z) {
				if (!(a_zones & (1u << z)))
					continue;
				std::string how;
				o_sel[i][z] = SelectParts(sh.m, z, Own(sh.name, a_kind, z), how, a_p);
				for (std::size_t t = 0; t < o_sel[i][z].size(); ++t)
					remove[i][t] |= o_sel[i][z][t];
			}
		}
		Grid grid;
		grid.r = a_p.coverRadius;
		for (std::size_t i = 0; i < a_shapes.size(); ++i)
			grid.AddKept(a_shapes[i].m, remove[i]);
		for (std::size_t i = 0; i < a_shapes.size(); ++i) {
			for (int z = 0; z < kZones; ++z) {
				auto& sel = o_sel[i][z];
				if (sel.empty() || std::ranges::none_of(sel, [](auto v) { return v != 0; }))
					continue;
				o_cov[i][z] = Coverage(a_shapes[i].m, grid, sel);
			}
		}
	}
}

static std::size_t         g_bodyAsked = 0;  // separate parts looked at with --body=<body.bin>
static std::size_t         g_bodyOk = 0;
static std::vector<double> g_tearMs;  // six tears at once
static std::vector<double> g_zoneMs;  // the dearest zone of each mesh

int main(int argc, char** argv)
{
	if (argc < 4) {
		std::printf("usage: rule_check <meshes.bin> <cpp.tsv> <timing.tsv>\n");
		return 2;
	}
	Reader r;
	r.in.open(argv[1], std::ios::binary);
	char magic[4]{};
	r.in.read(magic, 4);
	if (std::string_view(magic, 4) != "PADX") {
		std::printf("not a PADX file\n");
		return 1;
	}
	std::ofstream out(argv[2], std::ios::binary), tim(argv[3], std::ios::binary);
	tim << "path\tshapes\tverts\ttris\tzone\tcold_ms\twarm_ms\tread_ms\tlists_ms\tdents_ms\n";
	Params p;
	p.weldedParts = argc > 4 && std::string_view(argv[4]) == "--welded";
	std::size_t  files = 0;
	Mesh         body;
	for (int i = 4; i < argc; ++i)
		if (const std::string_view a = argv[i]; a.starts_with("--body=")) {
			Reader b;
			b.in.open(std::string(a.substr(7)), std::ios::binary);
			body.pos.resize(b.Get<std::uint32_t>());
			for (auto& v : body.pos) {
				v.x = b.Get<float>();
				v.y = b.Get<float>();
				v.z = b.Get<float>();
			}
			body.tris.resize(b.Get<std::uint32_t>());
			for (auto& t : body.tris)
				for (auto& k : t)
					k = b.Get<std::uint16_t>();
		}
	while (r.in.peek() != EOF) {
		const std::string path = r.Str();
		const int         kind = r.Get<std::uint8_t>();
		const auto        nShapes = r.Get<std::uint32_t>();
		std::vector<Shape> shapes(nShapes);
		std::size_t        totalV = 0, totalT = 0;
		for (auto& sh : shapes) {
			sh.name = r.Str();
			sh.skin = r.Get<std::uint8_t>() != 0;
			const auto nv = r.Get<std::uint32_t>();
			sh.m.pos.resize(nv);
			for (auto& v : sh.m.pos) {
				v.x = r.Get<float>();
				v.y = r.Get<float>();
				v.z = r.Get<float>();
			}
			const auto nt = r.Get<std::uint32_t>();
			sh.m.tris.resize(nt);
			for (auto& t : sh.m.tris)
				for (auto& i : t)
					i = r.Get<std::uint16_t>();
			sh.m.partEnd = { nt };
			sh.m.zoneW.assign(nv, {});
			const auto nb = r.Get<std::uint32_t>();
			for (std::uint32_t b = 0; b < nb; ++b) {
				const std::string bone = r.Str();
				const float       jx = r.Get<float>(), jy = r.Get<float>(), jz = r.Get<float>();
				const int         zone = ZoneIndexOfBone(bone);
				for (int s = 0; s < 2; ++s) {  // as Cut.cpp ReadMesh
					const int k = JointRank(bone, s);
					if (k >= 0 && k < sh.m.jointRank[s] && !std::isnan(jx)) {
						sh.m.joint[s] = { jx, jy, jz };
						sh.m.hasJoint[s] = true;
						sh.m.jointRank[s] = k;
					}
				}
				const auto nw = r.Get<std::uint32_t>();
				for (std::uint32_t k = 0; k < nw; ++k) {
					const auto v = r.Get<std::uint32_t>();
					const auto w = r.Get<float>();
					if (zone >= 0 && v < nv && w > 0.0f)
						sh.m.zoneW[v][zone] += w;
				}
			}
			totalV += nv;
			totalT += nt;
		}
		if (!r.ok)
			break;
		++files;

		// 1. the same question as python.tsv: every zone at once
		for (auto& sh : shapes)
			FindPieces(sh.m);
		std::vector<std::array<std::vector<std::uint8_t>, kZones>> sel;
		std::vector<std::array<float, kZones>>                     cov;
		Run(shapes, kind, 0xFF, p, sel, cov);
		int firstZone = -1;
		if (!p.weldedParts) {
			// 0.9.2: the whole rule, zone by zone, as Cut.cpp (plates allowed); sel is then what the timings below use
			double zoneMs = 0.0;
			for (auto& q : sel)
				for (auto& v : q)
					v.clear();
			for (int z = 0; z < kZones; ++z) {
				std::vector<Shape3D> in;
				for (auto& sh : shapes) {
					std::string lower = sh.name;
					std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
					in.push_back({ &sh.m, sh.skin, Own(sh.name, kind, z), (z / 2) % 2 == 0 && IsOwnName(lower, z / 2) });
				}
				std::string how;
				const auto  t0 = std::chrono::steady_clock::now();
				const bool useBody = !body.tris.empty() && kind == 0 && totalT <= 12000;  // as rule_export.py
				auto       res = DecideZone(in, z, true, p, useBody ? &body : nullptr, true);
				how = res.how;
				auto& got = res.sel;
				zoneMs = (std::max)(zoneMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
				if (useBody && how.starts_with("separate")) {
					++g_bodyAsked;
					g_bodyOk += !res.show.empty();
				}
				if (!res.show.empty()) {
					std::size_t n = 0, sum = 0;
					for (std::size_t t = 0; t < res.show.size(); ++t)
						if (res.show[t]) {
							++n;
							sum += t;
						}
					out << path << "\t999\tbody\t" << z << '\t' << n << '\t' << sum << "\t0.0000\t1\n";
				}
				for (std::size_t i = 0; i < got.size(); ++i) {
					sel[i][z] = std::move(got[i]);
					cov[i][z] = how.starts_with("welded") ? 1.0f : 0.0f;
				}
			}
			// 0.9.3: tears at six fixed points of the largest armour shape, as rule_export.py (written as zone 8)
			std::unordered_set<std::string> names;
			const Shape*                    big = nullptr;
			for (auto& sh : shapes) {
				names.insert(sh.name);
				if (!sh.skin && !sh.m.tris.empty() && (!big || sh.m.pos.size() > big->m.pos.size()))
					big = &sh;
			}
			if (big && names.size() == shapes.size()) {  // timed on all; written for the light ones, as rule_export.py
				std::vector<Shape3D>                   in;
				std::vector<std::vector<std::uint8_t>> off(shapes.size());
				for (std::size_t i = 0; i < shapes.size(); ++i) {
					const auto& m = shapes[i].m;
					in.push_back({ &m, shapes[i].skin, false, false });
					off[i].assign(m.tris.size(), 0);
					double lo[3]{ 1e30, 1e30, 1e30 }, hi[3]{ -1e30, -1e30, -1e30 };
					for (auto& q : m.pos) {
						const double c[3]{ q.x, q.y, q.z };
						for (int k = 0; k < 3; ++k) {
							lo[k] = (std::min)(lo[k], c[k]);
							hi[k] = (std::max)(hi[k], c[k]);
						}
					}
					if (shapes[i].skin || (std::max)({ hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2] }) < p.minPartSize)
						continue;
					std::size_t count = 0;
					for (int k = 0; k < 6; ++k) {
						const D3                   c(big->m.pos[big->m.pos.size() * (k + 1) / 7]);
						std::vector<std::uint32_t> add;
						bool                       some = false;
						for (std::uint32_t t = 0; t < m.tris.size(); ++t) {
							const D3 d = (D3(m.pos[m.tris[t][0]]) + D3(m.pos[m.tris[t][1]]) + D3(m.pos[m.tris[t][2]])) * (1.0 / 3.0) - c;
							if (d.Dot(d) <= 5.25 * 5.25) {
								some = true;
								if (!off[i][t])
									add.push_back(t);
							}
						}
						if (some && count + add.size() <= m.tris.size() * 0.35) {
							for (auto t : add)
								off[i][t] = 1;
							count += add.size();
						}
					}
				}
				const auto t0 = std::chrono::steady_clock::now();
				KeepOpenTears(in, off);
				g_tearMs.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
				for (std::size_t i = 0; i < shapes.size(); ++i) {
					std::size_t n = 0, sum = 0;
					for (std::size_t t = 0; t < off[i].size(); ++t)
						if (off[i][t]) {
							++n;
							sum += t;
						}
					if (n && totalT <= 12000)
						out << path << '\t' << i << '\t' << shapes[i].name << "\t8\t" << n << '\t' << sum << "\t0.0000\t1\n";
				}
			}
			g_zoneMs.push_back(zoneMs);
		}
		for (std::size_t i = 0; i < shapes.size(); ++i) {
			for (int z = 0; z < kZones; ++z) {
				const auto& s = sel[i][z];
				std::size_t n = 0, sum = 0;
				for (std::size_t t = 0; t < s.size(); ++t)
					if (s[t]) {
						++n;
						sum += t;
					}
				if (!n)
					continue;
				if (firstZone < 0)
					firstZone = z;
				char line[64];
				std::snprintf(line, sizeof(line), "\t%d\t%zu\t%zu\t%.4f\t%d\n", z, n, sum, cov[i][z], !p.weldedParts || cov[i][z] >= p.coverMin ? 1 : 0);
				out << path << '\t' << i << '\t' << shapes[i].name << line;
			}
		}

		// 2. the cost of one blow that breaks a zone, as the game does it: cold = the mesh not read yet (pieces found),
		// warm = already in the cache (Cut.cpp MeshOf). Best of 5. Reading the vertices from the GPU-side lists, the
		// private copy and the new buffers are not in it (game only).
		const int zone = firstZone >= 0 ? firstZone : 1;
		double    cold = 1e9, warm = 1e9;
		for (int rep = 0; rep < 5; ++rep) {
			auto t0 = std::chrono::steady_clock::now();
			for (auto& sh : shapes)
				FindPieces(sh.m);
			auto t1 = std::chrono::steady_clock::now();
			Run(shapes, kind, 1u << zone, p, sel, cov);
			auto t2 = std::chrono::steady_clock::now();
			cold = (std::min)(cold, std::chrono::duration<double, std::milli>(t2 - t0).count());
			warm = (std::min)(warm, std::chrono::duration<double, std::milli>(t2 - t1).count());
		}
		// 3. what the game also does on that blow (Cut.cpp), CPU side; GPU buffer creation is game only.
		//    read : decoding every vertex as the game stores it (floats: position; half floats: 4 weights) - first time only (cache)
		//    lists: the new triangle lists of every part (Reduce) and the copy of the vertex data (PrivateCopy)
		//    dents: 24 dents pressed into the vertices of every part (PressDents' loop), written back as floats
		constexpr std::size_t                  kStride = 40;
		std::vector<std::vector<std::uint8_t>> packed(shapes.size());
		for (std::size_t i = 0; i < shapes.size(); ++i) {
			auto& b = packed[i];
			b.assign(shapes[i].m.pos.size() * kStride, 0);
			for (std::size_t v = 0; v < shapes[i].m.pos.size(); ++v) {
				const auto&         q = shapes[i].m.pos[v];
				WritePosition(&b[v * kStride], q.x, q.y, q.z);
				const std::uint16_t w[4]{ FloatToHalf(0.7f), FloatToHalf(0.3f), 0, 0 };
				std::memcpy(&b[v * kStride + 28], w, 8);
			}
		}
		double         readMs = 1e9, listsMs = 1e9, dentsMs = 1e9;
		volatile float sink = 0.0f;
		for (int rep = 0; rep < 3; ++rep) {
			auto t0 = std::chrono::steady_clock::now();
			for (std::size_t i = 0; i < shapes.size(); ++i) {
				const auto& b = packed[i];
				float       acc = 0.0f;
				for (std::size_t v = 0; v < shapes[i].m.pos.size(); ++v) {
					std::uint16_t w[4];
					const Vec3    q = ReadPosition(&b[v * kStride]);
					std::memcpy(w, &b[v * kStride + 28], 8);
					acc += q.x + q.y + q.z + HalfToFloat(w[0]) + HalfToFloat(w[1]) + HalfToFloat(w[2]) +
					       HalfToFloat(w[3]);
				}
				sink = sink + acc;
			}
			auto                                   t1 = std::chrono::steady_clock::now();
			std::vector<std::vector<std::uint8_t>> copies(shapes.size());
			for (std::size_t i = 0; i < shapes.size(); ++i) {
				copies[i] = packed[i];  // the private copy's vertex data
				std::vector<std::uint16_t> idx;
				idx.reserve(shapes[i].m.tris.size() * 3);
				const auto& rem = sel[i][zone];
				for (std::size_t t = 0; t < shapes[i].m.tris.size(); ++t)
					if (rem.empty() || !rem[t])
						for (auto k : shapes[i].m.tris[t])
							idx.push_back(k);
				sink = sink + static_cast<float>(idx.size());
			}
			auto t2 = std::chrono::steady_clock::now();
			for (std::size_t i = 0; i < shapes.size(); ++i) {
				const auto& pos = shapes[i].m.pos;
				if (pos.empty() || shapes[i].skin)
					continue;
				Vec3 c[24];
				for (int d = 0; d < 24; ++d)
					c[d] = pos[(pos.size() * (d + 1)) / 25];
				Vec3 lo{ 1e30f, 1e30f, 1e30f }, hi{ -1e30f, -1e30f, -1e30f };  // as Cut.cpp PressDents: the dents' box
				for (auto& d : c) {
					lo = { (std::min)(lo.x, d.x - 5.0f), (std::min)(lo.y, d.y - 5.0f), (std::min)(lo.z, d.z - 5.0f) };
					hi = { (std::max)(hi.x, d.x + 5.0f), (std::max)(hi.y, d.y + 5.0f), (std::max)(hi.z, d.z + 5.0f) };
				}
				std::vector<float> push(pos.size(), 0.0f);
				for (std::size_t v = 0; v < pos.size(); ++v) {
					const Vec3& pv = pos[v];
					if (pv.x < lo.x || pv.y < lo.y || pv.z < lo.z || pv.x > hi.x || pv.y > hi.y || pv.z > hi.z)
						continue;
					for (int d = 0; d < 24; ++d) {
						const float dd = pv.GetSquaredDistance(c[d]);
						if (dd < 25.0f) {
							const float q = 1.0f - dd / 25.0f;
							push[v] += q * q;
						}
					}
				}
				for (std::size_t v = 0; v < pos.size(); ++v) {
					if (push[v] > 0.0f) {
						WritePosition(&copies[i][v * kStride], pos[v].x, pos[v].y, pos[v].z - push[v]);
					}
				}
			}
			auto t3 = std::chrono::steady_clock::now();
			readMs = (std::min)(readMs, std::chrono::duration<double, std::milli>(t1 - t0).count());
			listsMs = (std::min)(listsMs, std::chrono::duration<double, std::milli>(t2 - t1).count());
			dentsMs = (std::min)(dentsMs, std::chrono::duration<double, std::milli>(t3 - t2).count());
		}
		char line[160];
		std::snprintf(line, sizeof(line), "\t%zu\t%zu\t%zu\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\n", shapes.size(), totalV, totalT, zone, cold, warm, readMs,
			listsMs, dentsMs);
		tim << path << line;
		if (files % 500 == 0)
			std::printf("%zu files\n", files);
	}
	if (!g_zoneMs.empty()) {
		std::ranges::sort(g_zoneMs);
		std::printf("a zone decided (once, then kept): median %.2f ms, 95 %% %.2f ms, max %.2f ms\n", g_zoneMs[g_zoneMs.size() / 2], g_zoneMs[g_zoneMs.size() * 95 / 100], g_zoneMs.back());
	}
	if (g_bodyAsked)
		std::printf("own body shown for %zu of %zu separate parts\n", g_bodyOk, g_bodyAsked);
	if (!g_tearMs.empty()) {
		std::ranges::sort(g_tearMs);
		std::printf("six tears checked: median %.2f ms, 95 %% %.2f ms, max %.2f ms\n", g_tearMs[g_tearMs.size() / 2], g_tearMs[g_tearMs.size() * 95 / 100], g_tearMs.back());
	}
	std::printf("done: %zu files%s\n", files, r.ok ? "" : " (stopped on a read error)");
	return r.ok ? 0 : 1;
}
