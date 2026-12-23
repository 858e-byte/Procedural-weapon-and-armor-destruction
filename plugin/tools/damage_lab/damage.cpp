// Procedural Armor Destruction - the local damage (src\Damage.h) on whole pieces, outside the game: checks, and meshes for the
// pictures of preview_damage.py.
// Usage: damage <in.padm> --check                       every piece struck at many places: geometry checks and times
//        damage <in.padm> --growth [n]                    0.26.0: blows piling up on the biggest part, 10 to 100: time and a print of the mesh
//                                                      at each step (a faster Build must give the same prints)
//        damage <in.padm> <out.padv> <blows.txt>       blows.txt: one line per piece, "weapon energy count x z side; ..." where
//                                                      the blow comes from the front (side f), the back (b), left (l), right (r)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Lab.h"
#include "../../src/LocalCore.h"

#include <random>
#include <set>
#include <sstream>

#define NOMINMAX
#include <windows.h>
// 0.26.0: the processor time of the whole program, all its threads (a wall clock says nothing while the machine is busy)
static double CpuMs()
{
	FILETIME c, e, k, u;
	GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
	auto ms = [](const FILETIME& f) { return ((static_cast<unsigned long long>(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 10000.0; };
	return ms(k) + ms(u);
}

static bool g_elements = false;  // --check --elements: the eight kinds of damage
static int  g_helpers = 0;      // --growth <n>: threads that help Build (0.26.0)

using namespace PAD;
using Rule::D3;

static Damage::Mesh ToMesh(const Lab::Piece& a_p, const Lab::Shape& a_s)
{
	Damage::Mesh m;
	m.stride = a_s.stride;
	m.desc = a_s.desc;
	m.raw = a_s.raw;
	for (auto& t : a_s.tris)
		m.tris.push_back({ t[0], t[1], t[2] });
	m.material = Lab::Materials(a_p, a_s);
	m.part.assign(m.tris.size(), 0);
	m.grain = Material::Grain(a_s.Uv(), a_s.tris, a_s.Positions(), m.material, Lab::Texture(a_s.files[0]));
	return m;
}

using Edge = std::pair<std::uint32_t, std::uint32_t>;
static std::vector<Edge> Boundary(const std::vector<D3>& a_pos, const std::vector<std::array<std::uint32_t, 3>>& a_tris)
{
	std::vector<Rule::Vec3> p;
	for (auto& v : a_pos)
		p.push_back({ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) });
	// finer than the rule's weld: 1/2000 unit
	std::map<std::array<long, 3>, std::uint32_t> at;
	std::vector<std::uint32_t>                   w(p.size());
	for (std::uint32_t v = 0; v < p.size(); ++v)
		w[v] = at.try_emplace({ std::lround(p[v].x * 2000.0), std::lround(p[v].y * 2000.0), std::lround(p[v].z * 2000.0) }, v).first->second;
	// places a hair apart (rounding of a float) that fell in two cells: joined
	std::map<std::array<long, 3>, std::vector<std::uint32_t>> cell;
	for (std::uint32_t v = 0; v < p.size(); ++v)
		if (w[v] == v)
			cell[{ std::lround(p[v].x * 20.0), std::lround(p[v].y * 20.0), std::lround(p[v].z * 20.0) }].push_back(v);
	std::vector<std::uint32_t> to(p.size());
	for (std::uint32_t v = 0; v < p.size(); ++v) {
		to[v] = w[v];
		if (w[v] != v)
			continue;
		for (int k = 0; k < 27; ++k)
			if (auto it = cell.find({ std::lround(p[v].x * 20.0) + k % 3 - 1, std::lround(p[v].y * 20.0) + (k / 3) % 3 - 1, std::lround(p[v].z * 20.0) + k / 9 - 1 }); it != cell.end())
				for (auto u : it->second)
					if (u < to[v] && p[u].GetSquaredDistance(p[v]) < 0.0021f * 0.0021f)
						to[v] = u;
	}
	for (auto& x : w)
		x = to[x];
	std::map<Edge, int> n;
	for (auto& t : a_tris)
		for (int k = 0; k < 3; ++k) {
			auto a = w[t[k]], b = w[t[(k + 1) % 3]];
			if (a != b)
				++n[{ (std::min)(a, b), (std::max)(a, b) }];
		}
	std::vector<Edge> o;
	for (auto& [e, c] : n)
		if (c == 1)
			o.push_back(e);
	return o;
}

static int Check(std::vector<Lab::Piece>& a_pieces)
{
	std::mt19937        rng(4);
	std::size_t         shapes = 0, cracks = 0, weights = 0, changed = 0, nan = 0, order = 0, lost = 0, sites = 0, chunks = 0, overBudget = 0, moved = 0, own0 = 0;
	std::vector<double> ms;
	std::size_t         added = 0;
	for (auto& p : a_pieces)
		for (auto& s : p.shapes) {
			if (s.skin || s.tris.size() < 60)
				continue;
			const auto m = ToMesh(p, s);
			const auto pos = Damage::Positions(m);
			std::vector<Damage::Hit> hits;
			for (int i = 0; i < 24; ++i) {
				const auto& t = m.tris[rng() % m.tris.size()];
				const D3    n = Damage::Detail::Bytes(&m.raw[t[0] * m.stride + m.At(3)]);
				const D3    c = (pos[t[0]] + pos[t[1]] + pos[t[2]]) * (1.0 / 3);
				const int   times = 1 + static_cast<int>(rng() % 6);
				for (int k = 0; k < times && i < 24; ++k, ++i)
					hits.push_back({ c + n * 2.0, n * -1.0 + D3((rng() % 100) / 70.0 - 0.7, (rng() % 100) / 70.0 - 0.7, (rng() % 100) / 70.0 - 0.7), 1.0f + (rng() % 2) * 0.7f,
						static_cast<std::uint8_t>(1 + rng() % (g_elements ? 8 : 3)) });  // 0.19.0: spells too
			}
			auto near_ = [&](D3& q, D3& n, int& k) { return Damage::Nearest(m, pos, q, n, k); };
			const auto       t0 = std::chrono::steady_clock::now();
			auto             st = Damage::Sites(hits, near_);
			Damage::Edges(m, pos, st);
			auto             r = Damage::Build(m, st, {});
			ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			++shapes;
			sites += r.sites.size();
			added += r.mesh.Count() - r.own;
			for (auto& x : r.sites)
				chunks += x.chunk > 0;
			overBudget += r.full;
			// the same blows give the same mesh
			auto st2 = Damage::Sites(hits, near_);
			Damage::Edges(m, pos, st2);
			auto again = Damage::Build(m, st2, {});
			order += again.mesh.raw != r.mesh.raw || again.mesh.tris != r.mesh.tris;
			// geometry alone (no dent), site by site: what stays + what goes = the mesh, with no crack. (Two holes that meet share
			// a side that only the first cut: nothing to see there, so sites are looked at one at a time)
			Damage::Params flat;
			flat.dentDepth = 0;
			const auto was = Boundary(pos, m.tris);
			auto       area = [&](const std::vector<D3>& q, const auto& T) {
                double o = 0;
                for (auto& t : T)
                    o += (q[t[1]] - q[t[0]]).Cross(q[t[2]] - q[t[0]]).Len() / 2;
                return o;
			};
			const double a0 = area(pos, m.tris);
			for (auto& only : st) {
				auto f = Damage::Build(m, { only }, flat);
				auto fp = Damage::Positions(f.mesh);
				auto all = std::vector(f.mesh.tris.begin(), f.mesh.tris.begin() + static_cast<std::ptrdiff_t>(f.rim));
				all.insert(all.end(), f.gone.begin(), f.gone.end());
				all.insert(all.end(), f.hung.begin(), f.hung.end());  // 0.17.4: a flap is what was cut away, hung again
				const auto now = Boundary(fp, all);
				for (auto& e : now) {
					const D3 c = (fp[e.first] + fp[e.second]) * 0.5;
					bool     on = false;
					for (auto& b : was) {
						const D3     d = pos[b.second] - pos[b.first];
						const double t = std::clamp((c - pos[b.first]).Dot(d) / (std::max)(d.Dot(d), 1e-12), 0.0, 1.0);
						if ((c - (pos[b.first] + d * t)).Len() < 0.01) {
							on = true;
							break;
						}
					}
					// fur cards laid on one another, a thousandth of a unit apart: their cuts run side by side, nothing opens
					for (auto& b : now) {
						if (on)
							break;
						if (b == e)
							continue;
						const D3     d = fp[b.second] - fp[b.first];
						const double t = std::clamp((c - fp[b.first]).Dot(d) / (std::max)(d.Dot(d), 1e-12), 0.0, 1.0);
						on = (c - (fp[b.first] + d * t)).Len() < 0.02;
					}
					if (!on && cracks++ < 6)
						std::printf("crack: %s, %s site, %.2f from it, length %.3f\n", s.name.c_str(), Material::kNames[only.material], (c - only.pos).Len(), (fp[e.first] - fp[e.second]).Len());
				}
				lost += std::fabs(a0 - area(fp, all)) > a0 * 0.002;
			}
			// vertices: own ones in order, weights that add up, no odd number
			const auto rp = Damage::Positions(r.mesh);
			for (std::size_t v = 0; v < r.mesh.Count(); ++v) {
				if (!std::isfinite(rp[v].x + rp[v].y + rp[v].z) || std::fabs(rp[v].x) > 2000)
					++nan;
				if (v < r.own) {
					const bool same = std::memcmp(&r.mesh.raw[v * m.stride], &m.raw[v * m.stride], m.stride) == 0;
					moved += !same;
					bool near2 = false;
					for (auto& x : r.sites)
						near2 = near2 || (pos[v] - x.pos).Len() < 13.0 + (x.edge < 20 ? x.edge : 0.0);
					changed += (rp[v] - pos[v]).Len() > 1e-4 && !near2;
					if ((rp[v] - pos[v]).Len() > 3.05)
						++changed;
				}
				if (m.Has(6)) {
					float sum = 0;
					for (int k = 0; k < 4; ++k) {
						std::uint16_t h;
						std::memcpy(&h, &r.mesh.raw[v * m.stride + m.At(6) + 2 * k], 2);
						sum += Rule::HalfToFloat(h);
					}
					own0 += v < r.own && sum < 0.5f;
					weights += v >= r.own && std::fabs(sum - 1.0f) > 0.01f;
				}
			}
			for (auto& t : r.mesh.tris)
				for (auto v : t)
					nan += v >= r.mesh.Count();
		}
	std::ranges::sort(ms);
	std::printf("(vertices of the files themselves without weight: %zu)\n", own0);
	std::printf("%zu 3D parts, %zu sites, %zu pieces off; %zu own vertices moved, %.0f added per part\n", shapes, sites, chunks, moved, static_cast<double>(added) / static_cast<double>(shapes));
	std::printf("cracks %zu, area lost %zu, bad weights %zu, odd numbers %zu, far vertices changed %zu, not repeatable %zu; vertex budget reached %zu\n", cracks, lost, weights, nan, changed,
		order, overBudget);
	std::printf("time (24 blows at once): median %.1f ms, 95 %% %.1f ms, max %.1f ms\n", ms[ms.size() / 2], ms[ms.size() * 95 / 100], ms.back());
	const bool ok = !cracks && !lost && !weights && !nan && !changed && !order;
	std::printf(ok ? "ALL OK\n" : "FAILED\n");
	return ok ? 0 : 1;
}

// 0.26.0 (idea 18): the author's helmet took 193 ms at 55 blows and 580 at 76. Blows pile up on the biggest part, as in a long fight; the
// print of each result lets an older build be compared with a newer one
static int Growth(std::vector<Lab::Piece>& a_pieces)
{
	const Lab::Piece* bp = nullptr;
	const Lab::Shape* bs = nullptr;
	for (auto& p : a_pieces)
		for (auto& s : p.shapes)
			if (!s.skin && (!bs || s.tris.size() > bs->tris.size()))
				bp = &p, bs = &s;
	if (!bs)
		return 1;
	const auto   m = ToMesh(*bp, *bs);
	const auto   pos = Damage::Positions(m);
	std::mt19937 rng(7);
	std::vector<Damage::Hit> hits;
	// as in the game (LocalCore.h, Memory::landed): where a blow landed is found once, then kept
	struct Was
	{
		D3   p, n;
		int  k = 0;
		bool ok = false;
	};
	std::vector<Was> landed;
	std::size_t      at = 0;
	auto near_ = [&](D3& q, D3& n, int& k) {
		if (at >= landed.size()) {
			Was x{ q };
			x.ok = Damage::Nearest(m, pos, x.p, x.n, x.k);
			landed.push_back(x);
		}
		const auto& x = landed[at++];
		q = x.p, n = x.n, k = x.k;
		return x.ok;
	};
	std::printf("%s (%zu triangles)\n", bs->name.c_str(), m.tris.size());
	double total = 0;
	for (int step = 1; step <= 10; ++step) {
		while (hits.size() < static_cast<std::size_t>(step * 10)) {
			const auto& t = m.tris[rng() % m.tris.size()];
			const D3    n = Damage::Detail::Bytes(&m.raw[t[0] * m.stride + m.At(3)]);
			const D3    c = (pos[t[0]] + pos[t[1]] + pos[t[2]]) * (1.0 / 3);
			hits.push_back({ c + n * 2.0, n * -1.0 + D3((rng() % 100) / 70.0 - 0.7, (rng() % 100) / 70.0 - 0.7, (rng() % 100) / 70.0 - 0.7), 1.0f + (rng() % 2) * 0.7f,
				static_cast<std::uint8_t>(1 + rng() % 3) });
		}
		Damage::Params p;
		p.maxNew = 16000;
		p.helpers = g_helpers;
		at = 0;
		for (auto& h : hits)  // the new blows land first (not timed: the game keeps them)
			if (at < landed.size())
				++at;
			else {
				D3  q = h.pos, n;
				int k = 0;
				near_(q, n, k);
			}
		// the best of 5: the machine may be busy with something else
		double         ms = 1e30, cpu = 1e30;
		Damage::Result r;
		for (int again = 0; again < 5; ++again) {
			at = 0;
			const double c0 = CpuMs();
			const auto   t0 = std::chrono::steady_clock::now();
			auto         st = Damage::Sites(hits, near_);
			Damage::Edges(m, pos, st);
			r = Damage::Build(m, st, p);
			ms = (std::min)(ms, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			cpu = (std::min)(cpu, CpuMs() - c0);
		}
		total += ms;
		std::uint64_t h = 1469598103934665603ull;
		for (auto b : r.mesh.raw)
			h = (h ^ b) * 1099511628211ull;
		for (auto& t : r.mesh.tris)
			for (auto v : t)
				h = (h ^ v) * 1099511628211ull;
		std::printf("%3zu blows, %3zu sites: %7.1f ms (cpu %7.1f), %6zu vertices, %6zu triangles, %3zu gone, print %016llx\n", hits.size(), r.sites.size(), ms, cpu, r.mesh.Count(), r.mesh.tris.size(),
			r.gone.size(), static_cast<unsigned long long>(h));
	}
	std::printf("total %.0f ms\n", total);
	return 0;
}

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	auto pieces = Lab::Read(argv[1]);
	g_elements = argc > 3 && std::string_view(argv[3]) == "--elements";
	if (std::string_view(argv[2]) == "--growth") {
		g_helpers = argc > 3 ? std::atoi(argv[3]) : 0;
		return Growth(pieces);
	}
	if (std::string_view(argv[2]) == "--check")
		return Check(pieces);
	std::ofstream out(argv[2], std::ios::binary);
	std::ifstream blows(argv[3]);
	auto          put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
	for (auto& p : pieces) {
		std::string line;
		std::getline(blows, line);
		std::vector<Damage::Mesh>    ms;
		std::vector<std::vector<D3>> ps;
		for (auto& s : p.shapes) {
			ms.push_back(ToMesh(p, s));
			ps.push_back(Damage::Positions(ms.back()));
		}
		// each blow: a ray from outside; the first 3D part met takes it
		std::vector<std::vector<Damage::Hit>> hits(ms.size());
		std::stringstream                     ss(line);
		std::string                           one;
		while (std::getline(ss, one, ';')) {
			std::stringstream b(one);
			std::string       w, side;
			double            e = 1, n = 1, x = 0, z = 0;
			b >> w >> e >> n >> x >> z >> side;
			if (side.empty())
				continue;
			const D3 from = side == "u" ? D3(x, z, -80) : side == "f" ? D3(x, 80, z) : side == "b" ? D3(x, -80, z) : side == "r" ? D3(80, x, z) : D3(-80, x, z);
			const D3 d = side == "u" ? D3(0, 0, 1) : side == "f" ? D3(0, -1, 0) : side == "b" ? D3(0, 1, 0) : side == "r" ? D3(-1, 0, 0) : D3(1, 0, 0);
			double   best = 1e9;
			int      who = -1;
			for (std::size_t i = 0; i < ms.size(); ++i)
				for (auto& t : p.shapes[i].name == "NAKED BODY" ? std::vector<std::array<std::uint32_t, 3>>{} : ms[i].tris) {
					Rule::RayTri r;
					r.a = ps[i][t[0]];
					r.u = ps[i][t[1]] - r.a;
					r.v = ps[i][t[2]] - r.a;
					const D3     pv = d.Cross(r.v);
					const double det = r.u.Dot(pv);
					if (det < 1e-9)
						continue;
					const D3     tv = from - r.a;
					const double uu = tv.Dot(pv) / det;
					const D3     q = tv.Cross(r.u);
					const double vv = q.Dot(d) / det, dist = r.v.Dot(q) / det;
					if (uu >= 0 && vv >= 0 && uu + vv <= 1 && dist > 0 && dist < best)
						best = dist, who = static_cast<int>(i);
				}
			if (who < 0 || p.shapes[who].skin) {
				std::printf("  '%s' meets %s\n", one.c_str(), who < 0 ? "nothing" : "the skin");
				continue;
			}
			const D3 at = from + d * best;
			const D3 swing = w == "blade" ? Damage::Detail::Unit(d + (side == "f" || side == "b" ? D3(0.8, 0, -0.6) : D3(0, 0.8, -0.6)) * 1.4) : d;
			for (int k = 0; k < n; ++k)
				hits[who].push_back({ at + D3(((k * 37) % 11 - 5) * 0.12, 0, ((k * 53) % 11 - 5) * 0.12), swing, static_cast<float>(e),
					static_cast<std::uint8_t>(w == "blunt" ? 1 : w == "blade" ? 2 : w == "fire" ? 4 : w == "frost" ? 5 : w == "shock" ? 6 : w == "acid" ? 7 : w == "rot" ? 8 : 3) });
		}
		// 0.13.0: worked out by the plugin's own code
		Local::Ask                  ask;
		std::vector<int>            of(ms.size(), -1);
		int                         naked = -1;
		for (std::size_t i = 0; i < ms.size(); ++i) {
			if (p.shapes[i].name == "NAKED BODY") {
				naked = static_cast<int>(i);
				ask.body = std::make_shared<Rule::Mesh>(Local::Plain(ms[i].tris, ps[i]));
				continue;
			}
			auto o = std::make_shared<Local::Source>();
			o->mesh = ms[i];
			o->pos = ps[i];
			o->name = Lab::Lower(p.shapes[i].name);
			o->words = p.kind;
			for (int k = 0; k < 3; ++k)
				o->files[k] = p.shapes[i].files[k];
			o->skin = p.shapes[i].skin;
			of[i] = static_cast<int>(ask.parts.size());
			ask.parts.push_back({ o, {} });
		}
		for (auto& h : hits)
			ask.hits.insert(ask.hits.end(), h.begin(), h.end());
		ask.memory = std::make_shared<Local::Memory>();
		ask.openAll = p.kind.find("shield") != std::string::npos;
		ask.scorch = true;
		for (int k = 4; k < argc; ++k) {
			ask.grime = ask.grime || std::string_view(argv[k]) == "--grime";  // 0.17.2: pictures of the grime (work\lab\salissure.py)
			if (std::string_view(argv[k]).starts_with("--depth="))  // 0.18.0: the plugin's own settings (work\lab\bosses_0180.py)
				ask.params.dentDepth = static_cast<float>(std::atof(argv[k] + 8));
			if (std::string_view(argv[k]).starts_with("--bulge="))
				ask.params.bulge = static_cast<float>(std::atof(argv[k] + 8));
			if (std::string_view(argv[k]) == "--noflaps")
				ask.params.flaps = false;
			if (std::string_view(argv[k]) == "--nofill")
				ask.fillBody = false;  // 0.20.1: pictures before FillBody
			if (std::string_view(argv[k]) == "--noflaps")
				ask.params.flaps = false;  // 0.17.4: pictures before the flaps (work\lab\lambeaux.py)
		}
		// 0.20.1: --off=x0,x1,z0,z1: what is whole in that box is taken off first, as a part is, with the body lent in its place
		std::vector<std::uint8_t> zoneShow;
		for (int k = 4; k < argc; ++k) {
			float                  b[4]{ 1, 0, 1, 0 };
			std::map<std::string, std::set<std::size_t>> listed;  // --sel=<file>: "shape<TAB>triangle numbers", from pad_rule.py
			if (std::string_view(argv[k]).starts_with("--sel=") && ask.body) {
				std::ifstream in(argv[k] + 6);
				for (std::string row; std::getline(in, row);) {
					std::stringstream s(row.substr(row.find('\t') + 1));
					for (std::size_t t; s >> t;)
						listed[row.substr(0, row.find('\t'))].insert(t);
				}
			} else if (!std::string_view(argv[k]).starts_with("--off=") || !ask.body || sscanf_s(argv[k] + 6, "%f,%f,%f,%f", &b[0], &b[1], &b[2], &b[3]) != 4)
				continue;
			std::vector<Rule::Mesh>                store(ask.parts.size());
			std::vector<Rule::Shape3D>             in;
			std::vector<std::vector<std::uint8_t>> sel;
			for (std::size_t i = 0; i < ms.size(); ++i) {
				if (of[i] < 0)
					continue;
				store[static_cast<std::size_t>(of[i])] = Local::Plain(ms[i].tris, ps[i]);
				in.push_back({ &store[static_cast<std::size_t>(of[i])], p.shapes[i].skin, false, false });
				auto& q = sel.emplace_back(ms[i].tris.size(), std::uint8_t{ 0 });
				for (std::size_t t = 0; t < q.size() && !p.shapes[i].skin; ++t)
					q[t] = std::ranges::all_of(ms[i].tris[t], [&](auto v) { const auto& x = ps[i][v]; return x.x > b[0] && x.x < b[1] && x.z > b[2] && x.z < b[3]; }) || listed[p.shapes[i].name].contains(t) ? 1 : 0;
			}
			auto patch = Rule::BodyUnder(in, sel, *ask.body);
			std::printf("  off: %s\n", patch.how.c_str());
			zoneShow = std::move(patch.show);
			const auto had = std::ranges::count(zoneShow, std::uint8_t{ 1 });
			const auto t0 = std::chrono::steady_clock::now();
			const auto more = ask.fillBody ? Rule::FillBody(in, sel, *ask.body, zoneShow) : 0;
			std::printf("  off: %lld triangles of the body, %zu added in %.1f ms\n", static_cast<long long>(had), more, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			for (std::size_t i = 0; i < sel.size(); ++i)
				ask.parts[i].removed = sel[i];
		}
		auto answer = Local::Work(ask, [](const std::string& f) {
			std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
			return std::vector<std::uint8_t>{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		}, {});
		std::vector<Damage::Result> res(ms.size());
		for (std::size_t i = 0; i < ms.size(); ++i) {
			if (of[i] >= 0 && answer.parts[static_cast<std::size_t>(of[i])].touched)
				res[i] = std::move(answer.parts[static_cast<std::size_t>(of[i])].r);
			else
				res[i].mesh = ms[i];
			if (of[i] >= 0 && !answer.parts[static_cast<std::size_t>(of[i])].touched && !ask.parts[static_cast<std::size_t>(of[i])].removed.empty()) {
				auto& rem = ask.parts[static_cast<std::size_t>(of[i])].removed;
				std::size_t t = 0;
				std::erase_if(res[i].mesh.tris, [&](auto&) { return rem[t++] != 0; });
			}
		}
		if (!zoneShow.empty()) {
			answer.show.resize(zoneShow.size(), 0);
			for (std::size_t t = 0; t < zoneShow.size(); ++t)
				answer.show[t] |= zoneShow[t];
		}
		if (naked >= 0) {
			auto& m = res[naked].mesh;
			m.tris.clear();
			for (std::size_t k = 0; k < answer.show.size(); ++k)
				if (answer.show[k])
					m.tris.push_back(ms[naked].tris[k]);
			for (std::size_t v = 0; v < answer.sunk.size(); ++v)
				Rule::WritePosition(&m.raw[v * m.stride], static_cast<float>(ps[naked][v].x) + answer.sunk[v].x, static_cast<float>(ps[naked][v].y) + answer.sunk[v].y, static_cast<float>(ps[naked][v].z) + answer.sunk[v].z);
		}
		put(static_cast<std::uint32_t>(ms.size()));
		for (std::size_t i = 0; i < ms.size(); ++i) {
			auto& r = res[i];
			for (auto& s : r.sites)
				std::printf("  %-16.16s %-7s energy %.1f (%d blows): %s, %zu triangles off\n", p.shapes[i].name.c_str(), Material::kNames[s.material], s.energy, s.hits,
					s.chunk > 0 ? "a piece comes off" : s.open ? "slit" : "marked", s.removed);
			put(static_cast<std::uint8_t>(p.shapes[i].skin));
			put(static_cast<std::uint32_t>(r.mesh.Count()));
			for (auto& v : Damage::Positions(r.mesh)) {
				const float f[3]{ static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) };
				put(f);
			}
			for (std::size_t v = 0; v < r.mesh.Count(); ++v) {
				const D3    n = Damage::Detail::Bytes(&r.mesh.raw[v * r.mesh.stride + r.mesh.At(3)]);
				const float f[3]{ static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z) };
				put(f);
			}
			for (std::size_t v = 0; v < r.mesh.Count(); ++v) {
				std::uint16_t h[2];
				std::memcpy(h, &r.mesh.raw[v * r.mesh.stride + r.mesh.At(1)], 4);
				const float f[2]{ Rule::HalfToFloat(h[0]), Rule::HalfToFloat(h[1]) };
				put(f);
			}
			put(static_cast<std::uint32_t>(r.mesh.tris.size()));
			out.write(reinterpret_cast<const char*>(r.mesh.tris.data()), static_cast<std::streamsize>(r.mesh.tris.size()) * 12);
			put(static_cast<std::uint32_t>(r.gone.size()));
			out.write(reinterpret_cast<const char*>(r.gone.data()), static_cast<std::streamsize>(r.gone.size()) * 12);
			const auto& f = p.shapes[i].files[0];
			put(static_cast<std::uint32_t>(f.size()));
			out.write(f.data(), static_cast<std::streamsize>(f.size()));
		}
		// vertex colours, at the end (older readers stop before)
		for (auto& r : res) {
			put(static_cast<std::uint32_t>(r.mesh.Has(5) ? r.mesh.Count() : 0));
			for (std::size_t v = 0; r.mesh.Has(5) && v < r.mesh.Count(); ++v)
				out.write(reinterpret_cast<const char*>(&r.mesh.raw[v * r.mesh.stride + r.mesh.At(5)]), 4);
		}
	}
}
