// the body's own physics, plate by plate (src/BounceCore.h), on real armours. bounce_test.exe data.bin
#define PAD_RULE_STANDALONE
#include "../../src/BounceCore.h"
#include "../../src/Rule.h"

#include <chrono>
#include <cstdio>
#include <fstream>

using namespace PAD;
using Bounce::V;

template <class T>
std::vector<T> Take(std::istream& f, std::size_t n)
{
	std::vector<T> a(n);
	f.read(reinterpret_cast<char*>(a.data()), static_cast<std::streamsize>(n * sizeof(T)));
	return a;
}
std::string Name(std::istream& f)
{
	const auto  n = Take<std::uint32_t>(f, 1)[0];
	std::string s(n, ' ');
	f.read(s.data(), n);
	return s;
}

int main(int argc, char** argv)
{
	int  bad = 0;
	auto check = [&](bool ok, const char* what) { if (!ok) ++bad, std::printf("BAD %s\n", what); };
	{  // the weights always add up to what they were, every case of a full vertex
		const std::vector<int> firm{ -1, -1, 0, 0, 1, 0, 1 };
		for (int a = 0; a < 7; ++a)
			for (int b = 0; b < 7; ++b)
				for (int c = 0; c < 7; ++c)
					for (int d = 0; d < 7; ++d)
						for (float keep : { 0.0f, 0.3f, 1.0f }) {
							if (a == b || a == c || a == d || b == c || b == d || c == d)
								continue;
							for (int full = 1; full <= 4; ++full) {
								std::array<float, 4>        w{ 0.4f, 0.3f, 0.2f, 0.1f };
								std::array<std::uint8_t, 4> i{ static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(c), static_cast<std::uint8_t>(d) };
								float                       was = 0, before = 0, sum = 0, soft = 0;
								for (int k = 0; k < 4; ++k) {
									if (k >= full) w[k] = 0;
									was += w[k], before += firm[i[k]] >= 0 ? w[k] : 0;
								}
								Bounce::Hold(w, i, firm, keep);
								bool neg = false;
								for (int k = 0; k < 4; ++k)
									sum += w[k], soft += w[k] > 0 && firm[i[k]] >= 0 ? w[k] : 0, neg |= w[k] < -1e-6f;
								check(std::fabs(sum - was) < 1e-4f && !neg, "the weights do not add up");
								check(soft <= before * keep + 0.101f, "too much is left on the soft bones");
							}
						}
	}
	if (argc < 2) {
		std::printf(bad ? "%d BAD\n" : "ALL OK (no armour given)\n", bad);
		return bad != 0;
	}
	std::ifstream f(argv[1], std::ios::binary);
	auto          head = Take<std::uint32_t>(f, 2);
	const auto    n = head[0];
	Bounce::Skin  body;
	body.pos = Take<V>(f, n), body.tris = Take<Bounce::Tri>(f, head[1]);
	const auto  w = Take<std::array<float, 4>>(f, n);
	const auto  bi = Take<std::array<std::uint8_t, 4>>(f, n);
	std::vector<std::string> names(Take<std::uint32_t>(f, 1)[0]);
	for (auto& s : names) s = Name(f);
	std::vector<int> firm(names.size(), -1);
	for (std::size_t i = 0; i < names.size(); ++i)
		if (Rule::IsSoftBone(names[i]))
			if (auto it = std::ranges::find(names, Bounce::FirmName(names[i])); it != names.end())
				firm[i] = static_cast<int>(it - names.begin());
			else
				std::printf("no firm bone for %s\n", names[i].c_str());
	const auto SoftOf = [&](const std::array<float, 4>& a, const std::array<std::uint8_t, 4>& b) {
		float s = 0;
		for (int k = 0; k < 4; ++k) s += a[k] > 0 && b[k] < names.size() && Rule::IsSoftBone(names[b[k]]) ? a[k] : 0;
		return s;
	};
	for (std::uint32_t v = 0; v < n; ++v) body.soft.push_back(SoftOf(w[v], bi[v]));
	std::vector<V> nor(n);
	for (auto& t : body.tris) {
		const V c = (body.pos[t[1]] - body.pos[t[0]]).Cross(body.pos[t[2]] - body.pos[t[0]]);
		for (auto k : t) nor[k] = nor[k] + c;
	}
	for (auto& x : nor) x = x * (1.0f / (x.Len() + 1e-9f));
	const std::array<V, 5> ways{ V{ 0, 2.5f, 0 }, V{ 0, 1.8f, 1.8f }, V{ 0, 1.8f, -1.8f }, V{ 1.8f, 1.8f, 0 }, V{ -1.8f, 1.8f, 0 } };
	double sumBefore[2]{}, sumAfter[2]{}, sumHole = 0, ms = 0, worst = 0;
	int    num[2]{}, holes = 0, all = 0;
	char   tag[4];
	while (f.read(tag, 4) && std::string_view(tag, 4) == "ARMR") {
		const auto                  what = Name(f);
		std::vector<Bounce::Plates> plates(Take<std::uint32_t>(f, 1)[0]);
		for (auto& p : plates) {
			const auto h = Take<std::uint32_t>(f, 2);
			p.pos = Take<V>(f, h[0]), p.tris = Take<Bounce::Tri>(f, h[1]), p.soft = Take<float>(f, h[0]), p.loose = Take<float>(f, h[0]);
		}
		++all;
		// the whole armour, then the same with its left breast gone
		for (const bool broken : { false, true }) {
			auto left = plates;
			V    mid{};
			int  m = 0;
			for (std::uint32_t v = 0; v < n; ++v)
				if (body.soft[v] > 0.5f && body.pos[v].z > 88 && body.pos[v].x > 0 && body.pos[v].y > 3) mid = mid + body.pos[v], ++m;
			mid = mid * (1.0f / (std::max)(m, 1));
			if (broken)
				for (auto& p : left)
					std::erase_if(p.tris, [&](const Bounce::Tri& t) { return ((p.pos[t[0]] + p.pos[t[1]] + p.pos[t[2]]) * (1.0f / 3) - mid).Len() < 11.0f; });
			const auto t0 = std::chrono::steady_clock::now();
			const auto keep = Bounce::Keep(body, left);
			const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			ms += took, worst = (std::max)(worst, took);
			std::vector<float> soft(n);
			for (std::uint32_t v = 0; v < n; ++v) {
				auto a = w[v];
				auto b = bi[v];
				Bounce::Hold(a, b, firm, keep[v]);
				soft[v] = SoftOf(a, b);
				check(keep[v] >= 0 && keep[v] <= 1.0001f, "a share out of range");
				if (body.soft[v] < Bounce::kLoose) check(keep[v] == 1.0f, "a firm point was changed");
			}
			if (broken) {  // in the middle of the hole, are its physics back?
				double was = 0, now = 0;
				if (all == 1) std::printf("the hole is around %.1f %.1f %.1f (%d points)\n", mid.x, mid.y, mid.z, m);
				const Bounce::Near near_(left);
				for (std::uint32_t v = 0; v < n; ++v)
					if (auto h = near_.Find(body.pos[v]); (body.pos[v] - mid).Len() < 5.0f && (!h.any || h.d2 > 25.0f)) was += body.soft[v], now += soft[v];
				if (was > 5) sumHole += now / was, ++holes;
				continue;
			}
			// what comes through, in the worst of five ways to swing
			const Bounce::Near near_(left);
			std::vector<std::pair<std::uint32_t, Bounce::Near::Hit>> in;
			double plateSoft = 0, ownSoft = 0;
			for (std::uint32_t v = 0; v < n; ++v)
				if (body.soft[v] > 0.15f && body.pos[v].z > 88 && body.pos[v].y > 0)
					if (auto h = near_.Find(body.pos[v]); h.any && h.loose < 0.5f && h.d2 < 25 && (h.at - body.pos[v]).Dot(nor[v]) > 0.05f)
						in.emplace_back(v, h), plateSoft += h.soft, ownSoft += body.soft[v];
			if (in.size() < 60) continue;
			double before = 0, after = 0;
			for (auto& d : ways) {
				int x = 0, y = 0;
				for (auto& [v, h] : in) {
					const float gap = (h.at - body.pos[v]).Dot(nor[v]), out = d.Dot(nor[v]);
					x += (body.soft[v] - h.soft) * out > gap + 0.1f, y += (soft[v] - h.soft) * out > gap + 0.1f;
				}
				before = (std::max)(before, 100.0 * x / in.size()), after = (std::max)(after, 100.0 * y / in.size());
			}
			const int k = plateSoft / ownSoft < 0.3 ? 0 : 1;
			sumBefore[k] += before, sumAfter[k] += after, ++num[k];
			if (after > 5) std::printf("  %5.1f%% -> %5.1f%%  %s\n", before, after, what.c_str());
			check(after <= before + 1.0, ("worse than before: " + what).c_str());
		}
	}
	for (int k = 0; k < 2; ++k)
		if (num[k]) std::printf("%s: %d armours, comes through: %.1f%% -> %.1f%%\n", k ? "moving" : "rigid", num[k], sumBefore[k] / num[k], sumAfter[k] / num[k]);
	std::printf("in a hole: %.0f%% of its physics kept (%d armours); %.1f ms each, %.1f at worst\n", holes ? 100 * sumHole / holes : 0, holes, ms / (std::max)(2 * all, 1), worst);
	check(!num[0] || sumAfter[0] / num[0] < 5, "a rigid plate is still crossed");
	check(!holes || sumHole / holes > 0.9, "the hole did not get its physics back");
	std::printf(bad ? "%d BAD\n" : "ALL OK\n", bad);
	return bad != 0;
}
