// Procedural Armor Destruction, ENB edition - puts the wear marks into copies of a piece's own textures (shaders\PAD\Merge.hlsl).
// Direct3D only, no game code: tools\merge_test runs this very file.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Community Shaders can be given code (Wear.hlsli) while it compiles; ENB has no such door. So the marks go into the textures: a copy of
// each, given to the draw in place of the piece's own (Render.cpp). The method is Combat Scars' ENB edition's (its MergeCore.h). What is
// different on armour: several shapes share one texture, sides are mirrored, small trims are repeated many times (Unfold).
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace PAD::Marks
{
	using Microsoft::WRL::ComPtr;

	inline constexpr std::uint32_t kMaxHits = 32, kFloat4s = 3 + 3 * kMaxHits;  // as Render.h, Wear.hlsli
	using Data = std::array<float, 4 * kFloat4s>;

	struct Shape  // one 3D part as the game holds it
	{
		std::vector<std::array<float, 3>>         pos;
		std::vector<std::array<float, 2>>         uv;  // where the texture is read (the material's own offset and scale applied)
		std::vector<std::array<std::uint32_t, 3>> tris;
	};
	struct Corner
	{
		float p[3], uv[2], aside[2];
	};
	struct Unfolded
	{
		struct Face
		{
			std::array<float, 3> middle{};
			float                radius = 0.0f;
			float                repeat = 1.0f;  // how many faces of this shape share its place in the texture
			std::uint32_t        skirt = 0, skirts = 0;  // its edges' own triangles, among the skirts
		};
		std::vector<Corner>        corners;
		std::vector<std::uint32_t> faces, skirts;  // three corners each
		std::vector<Face>          of;             // per face
	};

	// The shape laid on its texture. The game repeats a texture past 0..1: each triangle is brought back there, and drawn again at the next
	// place when it crosses an edge. Every open edge gets a skirt of a few texels, or a mark across a seam would show a line of bare texture
	inline Unfolded Unfold(const Shape& a_s)
	{
		Unfolded   out;
		const auto nv = a_s.pos.size();
		if (a_s.uv.size() != nv)
			return out;
		std::map<std::tuple<std::uint32_t, int, int>, std::uint32_t> made;
		const auto corner = [&](std::uint32_t v, int dx, int dy) {
			auto [it, fresh] = made.try_emplace({ v, dx, dy }, static_cast<std::uint32_t>(out.corners.size()));
			if (fresh)
				out.corners.push_back({ { a_s.pos[v][0], a_s.pos[v][1], a_s.pos[v][2] }, { a_s.uv[v][0] - static_cast<float>(dx), a_s.uv[v][1] - static_cast<float>(dy) }, { 0, 0 } });
			return it->second;
		};
		for (auto& t : a_s.tris) {
			if (t[0] >= nv || t[1] >= nv || t[2] >= nv)
				continue;
			float lo[2]{ 1e9f, 1e9f }, hi[2]{ -1e9f, -1e9f };
			bool  sane = true;
			for (auto v : t)
				for (int k = 0; k < 2; ++k) {
					const float x = a_s.uv[v][static_cast<std::size_t>(k)];
					sane = sane && std::isfinite(x) && std::fabs(x) < 256.0f;
					lo[k] = (std::min)(lo[k], x), hi[k] = (std::max)(hi[k], x);
				}
			const auto& a = a_s.uv[t[0]];
			const auto &b = a_s.uv[t[1]], &c = a_s.uv[t[2]];
			if (!sane || std::fabs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])) < 1e-12f)
				continue;  // no surface on the texture
			const int x0 = static_cast<int>(std::floor(lo[0] + 1e-4f)), y0 = static_cast<int>(std::floor(lo[1] + 1e-4f));
			// a face over many repeats covers the whole texture several times over: a few places are enough
			const int  x1 = (std::min)(x0 + 2, static_cast<int>(std::ceil(hi[0] - 1e-4f)) - 1), y1 = (std::min)(y0 + 2, static_cast<int>(std::ceil(hi[1] - 1e-4f)) - 1);
			Unfolded::Face f;
			for (std::size_t k = 0; k < 3; ++k)
				f.middle[k] = (a_s.pos[t[0]][k] + a_s.pos[t[1]][k] + a_s.pos[t[2]][k]) / 3.0f;
			for (auto v : t) {
				float d = 0;
				for (std::size_t k = 0; k < 3; ++k)
					d += (a_s.pos[v][k] - f.middle[k]) * (a_s.pos[v][k] - f.middle[k]);
				f.radius = (std::max)(f.radius, std::sqrt(d));
			}
			for (int y = y0; y <= (std::max)(y0, y1); ++y)
				for (int x = x0; x <= (std::max)(x0, x1); ++x) {
					for (auto v : t)
						out.faces.push_back(corner(v, x, y));
					out.of.push_back(f);
				}
		}

		// how many faces share each place, on a coarse grid
		float boxes = 0;  // a trim repeated all along covers the texture thousands of times (0.9 s for one shape): a coarser grid then
		for (std::size_t f = 0; f < out.of.size(); ++f) {
			const auto &a = out.corners[out.faces[3 * f]].uv, &b = out.corners[out.faces[3 * f + 1]].uv, &c = out.corners[out.faces[3 * f + 2]].uv;
			const auto  size = [&](int k) { return (std::min)(1.0f, (std::max)({ a[k], b[k], c[k] }) - (std::min)({ a[k], b[k], c[k] })); };
			boxes += size(0) * size(1);
		}
		const int                  kGrid = boxes < 60.0f ? 256 : boxes < 1000.0f ? 64 : 24;
		const float                kG = static_cast<float>(kGrid);
		std::vector<std::uint16_t> count(static_cast<std::size_t>(kGrid) * static_cast<std::size_t>(kGrid));
		const auto                 cells = [&](std::size_t f, auto&& a_do) {
			const auto &a = out.corners[out.faces[3 * f]], &b = out.corners[out.faces[3 * f + 1]], &c = out.corners[out.faces[3 * f + 2]];
			const float ax = a.uv[0] * kG, ay = a.uv[1] * kG, bx = b.uv[0] * kG, by = b.uv[1] * kG, cx = c.uv[0] * kG, cy = c.uv[1] * kG;
			const float area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
			const auto  in = [&](float v) { return std::clamp(static_cast<int>(v), 0, kGrid - 1); };
			bool        any = false;
			for (int y = in((std::min)({ ay, by, cy })); y <= in((std::max)({ ay, by, cy })); ++y)
				for (int x = in((std::min)({ ax, bx, cx })); x <= in((std::max)({ ax, bx, cx })); ++x) {
					const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
					const float u = ((bx - px) * (cy - py) - (cx - px) * (by - py)) / area, v = ((cx - px) * (ay - py) - (ax - px) * (cy - py)) / area;
					if (u >= 0 && v >= 0 && u + v <= 1)
						a_do(static_cast<std::size_t>(y * kGrid + x)), any = true;
				}
			return any;
		};
		for (std::size_t f = 0; f < out.of.size(); ++f)
			cells(f, [&](std::size_t c) { count[c] = static_cast<std::uint16_t>((std::min)(count[c] + 1, 60000)); });
		for (std::size_t f = 0; f < out.of.size(); ++f) {
			float      sum = 0, n = 0;
			const auto add = [&](std::size_t c) { sum += count[c], n += 1; };
			if (!cells(f, add)) {  // smaller than a cell: what covers the cell it is in
				float x = 0, y = 0;
				for (std::size_t k = 0; k < 3; ++k)
					x += out.corners[out.faces[3 * f + k]].uv[0] / 3.0f, y += out.corners[out.faces[3 * f + k]].uv[1] / 3.0f;
				add(static_cast<std::size_t>(std::clamp(static_cast<int>(y * kG), 0, kGrid - 1) * kGrid + std::clamp(static_cast<int>(x * kG), 0, kGrid - 1)));
			}
			out.of[f].repeat = (std::max)(1.0f, sum / n);
		}

		// the open edges: one face only along it on the texture (or two folded on the same side: the middle of a mirrored shape)
		using Place = std::array<std::int32_t, 5>;
		std::map<Place, std::uint32_t> places;
		std::vector<std::uint32_t>     place(out.corners.size());
		for (std::size_t i = 0; i < out.corners.size(); ++i) {
			const auto& c = out.corners[i];
			const auto  r = [](float v, float s) { return static_cast<std::int32_t>(std::lround(std::clamp(v * s, -2e9f, 2e9f))); };
			place[i] = places.try_emplace({ r(c.p[0], 256), r(c.p[1], 256), r(c.p[2], 256), r(c.uv[0], 8192), r(c.uv[1], 8192) }, static_cast<std::uint32_t>(places.size())).first->second;
		}
		struct Edge
		{
			std::uint32_t n = 0;
			int           sides = 0;  // bit 0: a face on the left of it, bit 1: on the right
		};
		std::unordered_map<std::uint64_t, Edge> edges;
		const auto                              key = [&](std::uint32_t a, std::uint32_t b) {
			const std::uint64_t x = place[a], y = place[b];
			return x < y ? x << 32 | y : y << 32 | x;
		};
		const auto side = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
			if (place[a] > place[b])
				std::swap(a, b);
			const auto &A = out.corners[a], &B = out.corners[b], &C = out.corners[c];
			return (B.uv[0] - A.uv[0]) * (C.uv[1] - A.uv[1]) - (C.uv[0] - A.uv[0]) * (B.uv[1] - A.uv[1]) > 0 ? 1 : 2;
		};
		for (std::size_t f = 0; f < out.of.size(); ++f)
			for (std::size_t k = 0; k < 3; ++k) {
				const auto a = out.faces[3 * f + k], b = out.faces[3 * f + (k + 1) % 3], c = out.faces[3 * f + (k + 2) % 3];
				auto&      e = edges[key(a, b)];
				++e.n, e.sides |= side(a, b, c);
			}
		constexpr float kWide = 3.0f;  // texels
		for (std::size_t f = 0; f < out.of.size(); ++f) {
			out.of[f].skirt = static_cast<std::uint32_t>(out.skirts.size() / 3);
			for (std::size_t k = 0; k < 3; ++k) {
				const auto a = out.faces[3 * f + k], b = out.faces[3 * f + (k + 1) % 3], c = out.faces[3 * f + (k + 2) % 3];
				if (edges[key(a, b)].sides == 3)
					continue;
				const Corner A = out.corners[a], B = out.corners[b], C = out.corners[c];
				float        t[2]{ B.uv[0] - A.uv[0], B.uv[1] - A.uv[1] };
				const float  l = std::hypot(t[0], t[1]);
				if (l < 1e-9f)
					continue;
				t[0] /= l, t[1] /= l;
				float n[2]{ -t[1], t[0] };
				if (n[0] * (C.uv[0] - A.uv[0]) + n[1] * (C.uv[1] - A.uv[1]) > 0)
					n[0] = -n[0], n[1] = -n[1];
				const auto   at = static_cast<std::uint32_t>(out.corners.size());
				Corner       a2 = A, b2 = B;  // wider than the edge, so that two skirts meet at a corner
				for (int i = 0; i < 2; ++i)
					a2.aside[i] = kWide * (n[i] - t[i]), b2.aside[i] = kWide * (n[i] + t[i]);
				out.corners.insert(out.corners.end(), { a2, b2 });
				for (auto i : { a, b, at, b, at + 1, at })
					out.skirts.push_back(i);
			}
			out.of[f].skirts = static_cast<std::uint32_t>(out.skirts.size() / 3) - out.of[f].skirt;
		}
		return out;
	}

	// the triangles a blow can reach (Wear.hlsli PAD_Field's own bound), those alone at their place, then those that share it. None where the
	// texture is repeated more than a_most times: the blow would show at each repeat (rings of a mail, a trim)
	struct Struck
	{
		std::vector<std::uint32_t> skirts, alone, shared;
	};
	inline Struck Reach(const Unfolded& a_u, const Data& a_d, float a_most)
	{
		Struck     s;
		const auto n = (std::min)(static_cast<std::uint32_t>((std::max)(a_d[3], 0.0f)), kMaxHits);
		for (std::size_t f = 0; n && f < a_u.of.size(); ++f) {
			const auto& face = a_u.of[f];
			if (face.repeat > a_most)
				continue;
			bool in = false;
			for (std::uint32_t i = 0; i < n && !in; ++i) {
				const float* p = &a_d[4 * (3 + 3 * i)];
				float        d = 0;
				for (std::size_t k = 0; k < 3; ++k)
					d += (p[k] - face.middle[k]) * (p[k] - face.middle[k]);
				const float r = std::sqrt(p[3] * p[3] * 2.4f + 1.0f) + face.radius;
				in = d <= r * r;
			}
			if (!in)
				continue;
			auto& to = face.repeat > 1.2f ? s.shared : s.alone;
			to.insert(to.end(), &a_u.faces[3 * f], &a_u.faces[3 * f] + 3);
			s.skirts.insert(s.skirts.end(), a_u.skirts.begin() + 3 * face.skirt, a_u.skirts.begin() + 3 * (face.skirt + face.skirts));
		}
		return s;
	}

	struct Loaded
	{
		ComPtr<ID3D11Buffer> corners, faces;  // the skirts first
		Unfolded             u;
	};
	struct Copy
	{
		ComPtr<ID3D11Texture2D>          texture;
		ComPtr<ID3D11RenderTargetView>   to;
		ComPtr<ID3D11ShaderResourceView> from;
	};
	struct Merged
	{
		std::array<Copy, 3>                             copy;    // colour, normal, mask of the reflections; empty: the piece's own stays
		std::array<ComPtr<ID3D11ShaderResourceView>, 3> source;  // what they were made from, kept alive
		UINT                                            width = 0, height = 0;
		std::size_t                                     bytes = 0;
		std::array<float, 3>                            lod{};
		bool                                            modelSpace = false;
		std::atomic<bool>                               drawn{ false };
	};
	struct Sources
	{
		ID3D11ShaderResourceView* colour = nullptr;
		ID3D11ShaderResourceView* normal = nullptr;
		ID3D11ShaderResourceView* mask = nullptr;
		bool                      modelSpace = false;  // its normal map is not along the surface: left as it is
	};
	struct Plan
	{
		UINT                       width = 0, height = 0;
		std::array<DXGI_FORMAT, 3> format{};
		std::array<float, 3>       lod{};
		std::size_t                bytes = 0;
	};

	inline bool DescOf(ID3D11ShaderResourceView* a_view, D3D11_TEXTURE2D_DESC& o_d)
	{
		if (!a_view)
			return false;
		ComPtr<ID3D11Resource> r;
		a_view->GetResource(&r);
		ComPtr<ID3D11Texture2D> t;
		if (!r || FAILED(r.As(&t)))
			return false;
		t->GetDesc(&o_d);
		return o_d.Width && o_d.Height && o_d.ArraySize == 1 && o_d.SampleDesc.Count == 1;
	}

	// the copies' size (one for the three: they are drawn together), formats and memory. a_most: their longest side at most
	inline bool PlanOf(const Sources& a_s, UINT a_most, Plan& o)
	{
		o = {};
		const std::array<ID3D11ShaderResourceView*, 3> all{ a_s.colour, a_s.modelSpace ? nullptr : a_s.normal, a_s.mask };
		std::array<D3D11_TEXTURE2D_DESC, 3>            d{};
		if (!DescOf(a_s.colour, d[0]))
			return false;
		for (std::size_t k = 1; k < 3; ++k)
			if (all[k] && !DescOf(all[k], d[k]))
				return false;
		o.width = (std::max)(d[0].Width, d[1].Width);  // a mask larger than the colour is brought down to it
		o.height = (std::max)(d[0].Height, d[1].Height);
		while ((std::max)(o.width, o.height) > (std::max)(a_most, 64u))
			o.width = (std::max)(o.width / 2, 1u), o.height = (std::max)(o.height / 2, 1u);
		for (std::size_t k = 0; k < 3; ++k) {
			if (!all[k])
				continue;
			const auto f = d[k].Format;
			const bool srgb = f == DXGI_FORMAT_BC1_UNORM_SRGB || f == DXGI_FORMAT_BC2_UNORM_SRGB || f == DXGI_FORMAT_BC3_UNORM_SRGB || f == DXGI_FORMAT_BC7_UNORM_SRGB ||
			                  f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB || f == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
			const bool one = k == 2 && (f == DXGI_FORMAT_BC4_UNORM || f == DXGI_FORMAT_BC4_TYPELESS || f == DXGI_FORMAT_R8_UNORM);
			o.format[k] = one ? DXGI_FORMAT_R8_UNORM : srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM;  // as the game reads it
			o.lod[k] = std::clamp(std::log2(static_cast<float>((std::max)(d[k].Width, d[k].Height)) / static_cast<float>((std::max)(o.width, o.height))), 0.0f,
				static_cast<float>((std::max)(d[k].MipLevels, 1u) - 1));
			o.bytes += static_cast<std::size_t>(o.width) * o.height * (one ? 1 : 4) * 4 / 3;  // with its mips
		}
		return true;
	}

	struct Part  // one shape to draw into the copies
	{
		std::shared_ptr<const Loaded> mesh;
		Data                          data{};
		Struck                        near_;
	};
	// a copy is painted by squares, one at a time (the whole of a 2048 one at once: 40 ms of a graphics card), and only those that change
	inline constexpr UINT kSquare = 256;
	struct Squares
	{
		UINT              across = 0, down = 0;
		std::vector<bool> due;
		Squares() = default;
		Squares(const Merged& a_m, bool a_all) : across((a_m.width + kSquare - 1) / kSquare), down((a_m.height + kSquare - 1) / kSquare), due(std::size_t{ across } * down, a_all) {}
		void Add(const Squares& a_o)
		{
			for (std::size_t i = 0; i < due.size() && i < a_o.due.size(); ++i)
				due[i] = due[i] || a_o.due[i];
		}
		bool Any() const { return std::find(due.begin(), due.end(), true) != due.end(); }
		// the next one, and it is no longer due. False: none left
		bool Next(D3D11_RECT& o)
		{
			const auto it = std::find(due.begin(), due.end(), true);
			if (it == due.end())
				return false;
			*it = false;
			const auto i = static_cast<UINT>(it - due.begin());
			const auto x = static_cast<LONG>(i % across * kSquare), y = static_cast<LONG>(i / across * kSquare);
			o = { x, y, x + static_cast<LONG>(kSquare), y + static_cast<LONG>(kSquare) };
			return true;
		}
	};
	struct Job
	{
		std::vector<Part>       parts;
		std::shared_ptr<Merged> to;
		Squares                 squares;
	};

	// what must be painted again of a_m, going from the numbers a_old to a_new of one part: where a blow came, went or changed; all of the
	// part when its wear did. a_most as Reach
	inline void Differ(const Unfolded& a_u, const Data& a_old, const Data& a_new, float a_most, const Merged& a_m, Squares& io)
	{
		Data only{};  // the blows that differ, those of before and those of now
		const auto blood = [](const Data& d) { return d[3] < 0.5f ? d[12] : 0.0f; };  // a weapon's: where the first blow would be
		bool       all = blood(a_old) != blood(a_new);
		for (std::size_t i = 0; i < 12; ++i)
			all = all || (i != 3 && a_old[i] != a_new[i]);
		const auto paint = [&](const std::vector<std::uint32_t>& a_f) {
			const float w = static_cast<float>(a_m.width), h = static_cast<float>(a_m.height), s = static_cast<float>(kSquare);
			for (std::size_t f = 0; f + 2 < a_f.size(); f += 3) {
				float lo[2]{ 1e9f, 1e9f }, hi[2]{ -1e9f, -1e9f };
				for (std::size_t k = 0; k < 3; ++k)
					for (std::size_t c = 0; c < 2; ++c)
						lo[c] = (std::min)(lo[c], a_u.corners[a_f[f + k]].uv[c]), hi[c] = (std::max)(hi[c], a_u.corners[a_f[f + k]].uv[c]);
				const auto in = [&](float v, UINT n) { return static_cast<UINT>(std::clamp(v / s, 0.0f, static_cast<float>(n - 1))); };
				for (UINT y = in(lo[1] * h - 6, io.down); y <= in(hi[1] * h + 6, io.down); ++y)  // 6: the skirt
					for (UINT x = in(lo[0] * w - 6, io.across); x <= in(hi[0] * w + 6, io.across); ++x)
						io.due[std::size_t{ y } * io.across + x] = true;
			}
		};
		if (all) {
			paint(a_u.faces);
			return;
		}
		const auto n = static_cast<std::size_t>(std::clamp((std::max)(a_old[3], a_new[3]), 0.0f, static_cast<float>(kMaxHits)));
		for (const Data* d : { &a_old, &a_new }) {
			only[3] = 0.0f;
			for (std::size_t i = 0; i < n; ++i) {
				const auto a = 12 + 12 * i;
				const bool here = static_cast<float>(i) < (*d)[3];
				if (here && (static_cast<float>(i) >= (std::min)(a_old[3], a_new[3]) || !std::equal(a_old.begin() + a, a_old.begin() + a + 12, a_new.begin() + a))) {
					std::copy_n(d->begin() + a, 12, only.begin() + 12 + 12 * static_cast<std::size_t>(only[3]));
					only[3] += 1.0f;
				}
			}
			const auto r = Reach(a_u, only, a_most);
			paint(r.alone), paint(r.shared);
		}
	}

	// all the game's context had that Draw changes, taken before and put back after: the game keeps its own record of what is bound and does
	// not bind again what it thinks is there (from Combat Scars' ENB edition 0.2.2, whose tests were run under ENB)
	struct Saved
	{
		ID3D11DeviceContext*             c;
		ComPtr<ID3D11InputLayout>        layout;
		D3D11_PRIMITIVE_TOPOLOGY         topology{};
		ComPtr<ID3D11Buffer>             vb, ib, vscb, pscb;
		UINT                             stride = 0, offset = 0, ibOffset = 0;
		DXGI_FORMAT                      ibFormat{};
		ComPtr<ID3D11VertexShader>       vs;
		ComPtr<ID3D11PixelShader>        ps;
		ComPtr<ID3D11GeometryShader>     gs;
		ComPtr<ID3D11HullShader>         hs;
		ComPtr<ID3D11DomainShader>       ds;
		ComPtr<ID3D11SamplerState>       sampler;
		ComPtr<ID3D11ShaderResourceView> low[3], high[2];  // t0 to t2, t120 and t121
		ComPtr<ID3D11RenderTargetView>   rt[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT];
		ComPtr<ID3D11DepthStencilView>   dsv;
		ComPtr<ID3D11BlendState>         blend;
		float                            factor[4]{};
		UINT                             mask = 0, ref = 0, viewports = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		ComPtr<ID3D11DepthStencilState>  depth;
		ComPtr<ID3D11RasterizerState>    raster;
		D3D11_VIEWPORT                   view[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
		UINT                             rects = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
		D3D11_RECT                       rect[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};

		explicit Saved(ID3D11DeviceContext* a_c) : c(a_c)
		{
			c->IAGetInputLayout(&layout);
			c->IAGetPrimitiveTopology(&topology);
			c->IAGetVertexBuffers(0, 1, &vb, &stride, &offset);
			c->IAGetIndexBuffer(&ib, &ibFormat, &ibOffset);
			c->VSGetShader(&vs, nullptr, nullptr);
			c->PSGetShader(&ps, nullptr, nullptr);
			c->GSGetShader(&gs, nullptr, nullptr);
			c->HSGetShader(&hs, nullptr, nullptr);
			c->DSGetShader(&ds, nullptr, nullptr);
			c->VSGetConstantBuffers(0, 1, &vscb);
			c->PSGetConstantBuffers(0, 1, &pscb);
			c->PSGetSamplers(0, 1, &sampler);
			c->PSGetShaderResources(0, 3, reinterpret_cast<ID3D11ShaderResourceView**>(low));
			c->PSGetShaderResources(120, 2, reinterpret_cast<ID3D11ShaderResourceView**>(high));
			c->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, reinterpret_cast<ID3D11RenderTargetView**>(rt), &dsv);
			c->OMGetBlendState(&blend, factor, &mask);
			c->OMGetDepthStencilState(&depth, &ref);
			c->RSGetState(&raster);
			c->RSGetViewports(&viewports, view);
			c->RSGetScissorRects(&rects, rect);
		}
		~Saved()
		{
			c->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, reinterpret_cast<ID3D11RenderTargetView* const*>(rt), dsv.Get());  // ours unbound first
			c->OMSetBlendState(blend.Get(), factor, mask);
			c->OMSetDepthStencilState(depth.Get(), ref);
			c->RSSetState(raster.Get());
			c->RSSetViewports(viewports, view);
			c->RSSetScissorRects(rects, rect);
			c->IASetInputLayout(layout.Get());
			c->IASetPrimitiveTopology(topology);
			c->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &stride, &offset);
			c->IASetIndexBuffer(ib.Get(), ibFormat, ibOffset);
			c->VSSetShader(vs.Get(), nullptr, 0);
			c->PSSetShader(ps.Get(), nullptr, 0);
			c->GSSetShader(gs.Get(), nullptr, 0);
			c->HSSetShader(hs.Get(), nullptr, 0);
			c->DSSetShader(ds.Get(), nullptr, 0);
			c->VSSetConstantBuffers(0, 1, vscb.GetAddressOf());
			c->PSSetConstantBuffers(0, 1, pscb.GetAddressOf());
			c->PSSetSamplers(0, 1, sampler.GetAddressOf());
			c->PSSetShaderResources(0, 3, reinterpret_cast<ID3D11ShaderResourceView* const*>(low));
			c->PSSetShaderResources(120, 2, reinterpret_cast<ID3D11ShaderResourceView* const*>(high));
		}
		Saved(const Saved&) = delete;
	};

	class Merger
	{
	public:
		// the compiled shaders, by name (Data\Shaders\PAD\Merge_<name>.cso)
		static constexpr std::array<const char*, 9> kCode{ "vs", "full", "copy", "wear", "near", "exact", "wear_msn", "near_msn", "exact_msn" };

		// a_noise: Noise::Table's numbers, a_side its side
		bool Start(ID3D11Device* a_device, const std::array<std::vector<char>, 9>& a_c, const std::vector<std::uint16_t>& a_noise, UINT a_side)
		{
			_device = a_device;
			for (auto& c : a_c)
				if (c.empty())
					return false;
			const D3D11_INPUT_ELEMENT_DESC e[]{ { "P", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "T", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
				{ "O", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
			bool ok = SUCCEEDED(a_device->CreateVertexShader(a_c[0].data(), a_c[0].size(), nullptr, &_vs)) && SUCCEEDED(a_device->CreateVertexShader(a_c[1].data(), a_c[1].size(), nullptr, &_full)) &&
			          SUCCEEDED(a_device->CreateInputLayout(e, 3, a_c[0].data(), a_c[0].size(), &_layout));
			for (std::size_t k = 0; k < _ps.size(); ++k)
				ok = ok && SUCCEEDED(a_device->CreatePixelShader(a_c[k + 2].data(), a_c[k + 2].size(), nullptr, &_ps[k]));
			D3D11_SAMPLER_DESC s{};
			s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
			s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
			s.MaxLOD = D3D11_FLOAT32_MAX;
			D3D11_RASTERIZER_DESC r{};
			r.FillMode = D3D11_FILL_SOLID;
			r.CullMode = D3D11_CULL_NONE;
			r.ScissorEnable = TRUE;
			D3D11_DEPTH_STENCIL_DESC d{};  // no depth, no stencil
			D3D11_BLEND_DESC         b{};
			for (auto& t : b.RenderTarget)
				t.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
			const D3D11_BUFFER_DESC cb{ 32, D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
			const D3D11_BUFFER_DESC wb{ sizeof(Data), D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE, D3D11_CPU_ACCESS_WRITE, 0, 0 };
			const D3D11_BUFFER_DESC ib{ kSome * 4, D3D11_USAGE_DYNAMIC, D3D11_BIND_INDEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
			D3D11_SHADER_RESOURCE_VIEW_DESC wv{};
			wv.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
			wv.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
			wv.Buffer.NumElements = kFloat4s;
			const D3D11_TEXTURE3D_DESC   nd{ a_side, a_side, a_side, 1, DXGI_FORMAT_R16G16B16A16_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
			const D3D11_SUBRESOURCE_DATA ni{ a_noise.data(), a_side * 8, a_side * a_side * 8 };
			ComPtr<ID3D11Texture3D>      noise;
			_ok = ok && SUCCEEDED(a_device->CreateSamplerState(&s, &_sampler)) && SUCCEEDED(a_device->CreateRasterizerState(&r, &_raster)) && SUCCEEDED(a_device->CreateDepthStencilState(&d, &_depth)) &&
			      SUCCEEDED(a_device->CreateBlendState(&b, &_blend)) && SUCCEEDED(a_device->CreateBuffer(&cb, nullptr, &_how)) && SUCCEEDED(a_device->CreateBuffer(&wb, nullptr, &_wear)) &&
			      SUCCEEDED(a_device->CreateBuffer(&ib, nullptr, &_some)) && SUCCEEDED(a_device->CreateShaderResourceView(_wear.Get(), &wv, &_wearView)) &&
			      SUCCEEDED(a_device->CreateTexture3D(&nd, &ni, &noise)) && SUCCEEDED(a_device->CreateShaderResourceView(noise.Get(), nullptr, &_noise));
			return _ok;
		}
		bool Ok() const { return _ok; }

		// any thread (the device only)
		std::shared_ptr<Loaded> Load(Unfolded a_u) const
		{
			auto out = std::make_shared<Loaded>();
			out->u = std::move(a_u);
			if (!_ok || out->u.faces.empty())
				return nullptr;
			auto all = out->u.skirts;
			all.insert(all.end(), out->u.faces.begin(), out->u.faces.end());
			const D3D11_BUFFER_DESC      vd{ static_cast<UINT>(out->u.corners.size() * sizeof(Corner)), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
			const D3D11_BUFFER_DESC      id{ static_cast<UINT>(all.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER, 0, 0, 0 };
			const D3D11_SUBRESOURCE_DATA v{ out->u.corners.data(), 0, 0 }, i{ all.data(), 0, 0 };
			if (FAILED(_device->CreateBuffer(&vd, &v, &out->corners)) || FAILED(_device->CreateBuffer(&id, &i, &out->faces)))
				return nullptr;
			return out;
		}

		// any thread: the copies, still empty
		std::shared_ptr<Merged> Make(const Sources& a_s, const Plan& a_p) const
		{
			auto                                           out = std::make_shared<Merged>();
			const std::array<ID3D11ShaderResourceView*, 3> all{ a_s.colour, a_s.normal, a_s.mask };
			for (std::size_t k = 0; k < 3; ++k) {
				out->source[k] = all[k];
				if (a_p.format[k] == DXGI_FORMAT_UNKNOWN)
					continue;
				D3D11_TEXTURE2D_DESC d{};
				d.Width = a_p.width;
				d.Height = a_p.height;
				d.ArraySize = 1;
				d.Format = a_p.format[k];
				d.SampleDesc.Count = 1;
				d.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
				d.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
				const D3D11_RENDER_TARGET_VIEW_DESC v{ d.Format, D3D11_RTV_DIMENSION_TEXTURE2D, {} };
				auto&                               c = out->copy[k];
				if (FAILED(_device->CreateTexture2D(&d, nullptr, &c.texture)) || FAILED(_device->CreateRenderTargetView(c.texture.Get(), &v, &c.to)) ||
					FAILED(_device->CreateShaderResourceView(c.texture.Get(), nullptr, &c.from)))
					return nullptr;
			}
			out->width = a_p.width;
			out->height = a_p.height;
			out->lod = a_p.lod;
			out->bytes = a_p.bytes;
			out->modelSpace = a_s.modelSpace;
			return out;
		}

		// the thread that draws, between a Saved's birth and its end: one square of the copies; a_last: their mips too
		bool Draw(ID3D11DeviceContext* c, const Job& a_j, const D3D11_RECT& a_square, bool a_last) const
		{
			if (!_ok || !a_j.to || !a_j.to->copy[0].to)
				return false;
			const auto&  m = *a_j.to;
			const float  how[8]{ 1.0f / static_cast<float>(m.width), 1.0f / static_cast<float>(m.height), 0, 0, m.lod[0], m.lod[1], m.lod[2], 0 };
			if (!Write(c, _how.Get(), how, sizeof(how)))
				return false;
			ID3D11ShaderResourceView* own[3]{ m.source[0].Get(), m.source[1] ? m.source[1].Get() : m.source[0].Get(), m.source[2] ? m.source[2].Get() : m.source[0].Get() };
			ID3D11RenderTargetView*   to[3]{ m.copy[0].to.Get(), m.copy[1].to.Get(), m.copy[2].to.Get() };
			ID3D11ShaderResourceView* wear[2]{ _noise.Get(), _wearView.Get() };
			const D3D11_VIEWPORT      view{ 0, 0, static_cast<float>(m.width), static_cast<float>(m.height), 0, 1 };
			c->OMSetRenderTargets(3, to, nullptr);
			c->OMSetBlendState(_blend.Get(), nullptr, 0xFFFFFFFF);
			c->OMSetDepthStencilState(_depth.Get(), 0);
			c->RSSetState(_raster.Get());
			c->RSSetViewports(1, &view);
			c->RSSetScissorRects(1, &a_square);
			c->IASetInputLayout(_layout.Get());
			c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			c->GSSetShader(nullptr, nullptr, 0);
			c->HSSetShader(nullptr, nullptr, 0);
			c->DSSetShader(nullptr, nullptr, 0);
			c->VSSetConstantBuffers(0, 1, _how.GetAddressOf());
			c->PSSetConstantBuffers(0, 1, _how.GetAddressOf());
			c->PSSetSamplers(0, 1, _sampler.GetAddressOf());
			c->PSSetShaderResources(0, 3, own);
			c->PSSetShaderResources(120, 2, wear);
			c->VSSetShader(_full.Get(), nullptr, 0);
			c->PSSetShader(_ps[0].Get(), nullptr, 0);
			c->Draw(3, 0);
			c->VSSetShader(_vs.Get(), nullptr, 0);

			const std::size_t set = m.modelSpace ? 4 : 1;
			bool              done = true;
			// the skirts of every shape first, or one's would cover the edge of another
			for (const bool skirts : { true, false }) {
				for (auto& p : a_j.parts) {
					Data d = p.data;
					if (d[3] > 0.5f) {  // the wear alone. (A weapon lists no blow: what follows is its blood, kept)
						d[3] = 0.0f;
						std::fill(d.begin() + 12, d.end(), 0.0f);
					}
					const auto ns = static_cast<UINT>(p.mesh->u.skirts.size()), nf = static_cast<UINT>(p.mesh->u.faces.size());
					done = Write(c, _wear.Get(), d.data(), sizeof(d)) && done;
					Bind(c, *p.mesh, p.mesh->faces.Get());
					c->PSSetShader(_ps[set].Get(), nullptr, 0);
					if (skirts && ns)
						c->DrawIndexed(ns, 0, 0);
					else if (!skirts)
						c->DrawIndexed(nf, ns, 0);
				}
				for (auto& p : a_j.parts) {
					if (p.near_.alone.empty() && p.near_.shared.empty())
						continue;
					done = Write(c, _wear.Get(), p.data.data(), sizeof(p.data)) && done;
					if (skirts) {
						Some(c, *p.mesh, p.near_.skirts, _ps[set + 1].Get());
					} else {
						Some(c, *p.mesh, p.near_.alone, _ps[set + 1].Get());
						Some(c, *p.mesh, p.near_.shared, _ps[set + 2].Get());
					}
				}
			}
			ID3D11RenderTargetView*   none[3]{};
			ID3D11ShaderResourceView* nothing[3]{};
			c->OMSetRenderTargets(3, none, nullptr);
			c->PSSetShaderResources(0, 3, nothing);
			c->PSSetShaderResources(120, 2, nothing);
			for (auto& k : m.copy)
				if (k.from && a_last)
					c->GenerateMips(k.from.Get());
			return done;
		}

	private:
		static constexpr UINT kSome = 65535 * 3;  // corners drawn at once from the moving list

		static bool Write(ID3D11DeviceContext* c, ID3D11Buffer* a_b, const void* a_d, std::size_t a_n)
		{
			D3D11_MAPPED_SUBRESOURCE ms{};
			if (FAILED(c->Map(a_b, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms)))
				return false;
			std::memcpy(ms.pData, a_d, a_n);
			c->Unmap(a_b, 0);
			return true;
		}
		static void Bind(ID3D11DeviceContext* c, const Loaded& a_m, ID3D11Buffer* a_faces)
		{
			const UINT stride = sizeof(Corner), off = 0;
			c->IASetVertexBuffers(0, 1, a_m.corners.GetAddressOf(), &stride, &off);
			c->IASetIndexBuffer(a_faces, DXGI_FORMAT_R32_UINT, 0);
		}
		void Some(ID3D11DeviceContext* c, const Loaded& a_m, const std::vector<std::uint32_t>& a_i, ID3D11PixelShader* a_ps) const
		{
			c->PSSetShader(a_ps, nullptr, 0);
			for (std::size_t at = 0; at < a_i.size(); at += kSome) {
				const auto n = (std::min)(a_i.size() - at, static_cast<std::size_t>(kSome));
				if (!Write(c, _some.Get(), a_i.data() + at, n * 4))
					return;
				Bind(c, a_m, _some.Get());
				c->DrawIndexed(static_cast<UINT>(n), 0, 0);
			}
		}

		ComPtr<ID3D11Device>                     _device;
		ComPtr<ID3D11VertexShader>               _vs, _full;
		std::array<ComPtr<ID3D11PixelShader>, 7> _ps;  // copy; wear, near, exact; the same for model-space normals
		ComPtr<ID3D11InputLayout>                _layout;
		ComPtr<ID3D11SamplerState>               _sampler;
		ComPtr<ID3D11RasterizerState>            _raster;
		ComPtr<ID3D11DepthStencilState>          _depth;
		ComPtr<ID3D11BlendState>                 _blend;
		ComPtr<ID3D11Buffer>                     _how, _wear, _some;
		ComPtr<ID3D11ShaderResourceView>         _wearView, _noise;
		bool                                     _ok = false;
	};

	// the slow changes (wear, rust, heat that fades) go by steps: a_new keeps the numbers a_old was painted with until they are a step away,
	// or each blow would have the whole piece painted again
	inline void Settle(Data& a_new, const Data& a_old)
	{
		static constexpr float kStep[12]{ 0.04f, 0, 0, 0, 0, 0, 0, 0, 0.05f, 0.25f, 0.25f, 0.05f };
		for (std::size_t i = 0; i < 12; ++i)
			if (std::fabs(a_new[i] - a_old[i]) < kStep[i] && a_new[i] > 0.0015f)
				a_new[i] = a_old[i];
		if (a_new[3] < 0.5f && a_old[3] < 0.5f && a_new[12] > 0.0f && std::fabs(a_new[12] - a_old[12]) < 0.05f)
			a_new[12] = a_old[12];
	}
	// anything to see at all
	inline bool Shows(const Data& a_d)
	{
		return a_d[0] > 0.02f || a_d[3] > 0.5f || a_d[8] > 0.01f || a_d[9] > 0.01f || a_d[10] > 0.01f || a_d[11] > 0.01f || a_d[12] > 0.01f;
	}
}
