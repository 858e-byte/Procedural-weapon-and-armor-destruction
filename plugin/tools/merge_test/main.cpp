// Procedural Armor Destruction, ENB edition - runs MarkCore.h and the compiled shaders out of the game, on real pieces
// (work\lab\*.padm, written by damage_lab\mesh_export.py) and on made-up shapes. merge_test <shaders\PAD> <out> <padm...>
// SPDX-License-Identifier: GPL-3.0-or-later
#define NOMINMAX
#include "../../src/MarkCore.h"
#include "../../src/Noise.h"
#include "../damage_lab/Lab.h"

#include <random>

using namespace PAD;
using Marks::ComPtr;

int  g_bad = 0;
void Check(bool a_ok, const char* a_what, const std::string& a_more = "")
{
	printf("%s %s%s%s\n", a_ok ? "ok  " : "FAIL", a_what, a_more.empty() ? "" : ": ", a_more.c_str());
	g_bad += a_ok ? 0 : 1;
}

ComPtr<ID3D11Device>        dev;
ComPtr<ID3D11DeviceContext> ctx;
using Pixels = std::vector<std::uint8_t>;

ComPtr<ID3D11ShaderResourceView> Texture(UINT a_side, DXGI_FORMAT a_f, const Pixels& a_p, UINT a_bytes)
{
	const D3D11_TEXTURE2D_DESC       d{ a_side, a_side, 1, 1, a_f, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
	const D3D11_SUBRESOURCE_DATA     i{ a_p.data(), a_side * a_bytes, 0 };
	ComPtr<ID3D11Texture2D>          t;
	ComPtr<ID3D11ShaderResourceView> v;
	if (FAILED(dev->CreateTexture2D(&d, &i, &t)) || FAILED(dev->CreateShaderResourceView(t.Get(), nullptr, &v)))
		printf("FAIL a texture\n"), ++g_bad;
	return v;
}
Pixels Read(ID3D11Texture2D* a_t)
{
	D3D11_TEXTURE2D_DESC d{};
	a_t->GetDesc(&d);
	const UINT b = d.Format == DXGI_FORMAT_R8_UNORM ? 1 : 4;
	d.Usage = D3D11_USAGE_STAGING, d.BindFlags = 0, d.MiscFlags = 0, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ, d.MipLevels = 1;
	ComPtr<ID3D11Texture2D> s;
	dev->CreateTexture2D(&d, nullptr, &s);
	ctx->CopySubresourceRegion(s.Get(), 0, 0, 0, 0, a_t, 0, nullptr);
	D3D11_MAPPED_SUBRESOURCE m{};
	Pixels                   out(std::size_t{ d.Width } * d.Height * b);
	if (SUCCEEDED(ctx->Map(s.Get(), 0, D3D11_MAP_READ, 0, &m))) {
		for (UINT y = 0; y < d.Height; ++y)
			std::memcpy(&out[std::size_t{ y } * d.Width * b], static_cast<std::uint8_t*>(m.pData) + std::size_t{ y } * m.RowPitch, std::size_t{ d.Width } * b);
		ctx->Unmap(s.Get(), 0);
	}
	return out;
}
void Tga(const std::string& a_name, const Pixels& a_p, UINT a_side)
{
	std::ofstream      f(a_name, std::ios::binary);
	const std::uint8_t h[18]{ 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<std::uint8_t>(a_side), static_cast<std::uint8_t>(a_side >> 8), static_cast<std::uint8_t>(a_side), static_cast<std::uint8_t>(a_side >> 8), 24, 0x20 };
	f.write(reinterpret_cast<const char*>(h), 18);
	std::vector<char> o;
	for (std::size_t i = 0; i < a_p.size(); i += 4)
		o.insert(o.end(), { static_cast<char>(a_p[i + 2]), static_cast<char>(a_p[i + 1]), static_cast<char>(a_p[i]) });
	f.write(o.data(), static_cast<std::streamsize>(o.size()));
}

struct Set  // a piece's textures
{
	UINT                             side = 0;
	Pixels                           colour, normal, mask;
	ComPtr<ID3D11ShaderResourceView> c, n, m;
	Marks::Sources                   From(bool a_msn = false) const { return { c.Get(), n.Get(), m.Get(), a_msn }; }
};
Set Made(UINT a_side, const Dds::Image* a_real = nullptr)
{
	Set s;
	s.side = a_side;
	for (UINT y = 0; y < a_side; ++y)
		for (UINT x = 0; x < a_side; ++x) {
			std::uint8_t px[4]{ static_cast<std::uint8_t>(110 + (x * 7 + y * 3) % 30), static_cast<std::uint8_t>(112 + (x + y * 5) % 26), 118, static_cast<std::uint8_t>(200 + x % 50) };
			if (a_real && a_real->w && a_real->h)
				std::memcpy(px, &a_real->rgba[4 * (std::size_t{ y } * a_real->h / a_side * a_real->w + std::size_t{ x } * a_real->w / a_side)], 3);
			s.colour.insert(s.colour.end(), px, px + 4);
			s.normal.insert(s.normal.end(), { static_cast<std::uint8_t>(124 + x % 8), static_cast<std::uint8_t>(124 + y % 8), 250, 160 });
			s.mask.push_back(static_cast<std::uint8_t>(150 + (x ^ y) % 60));
		}
	s.c = Texture(a_side, DXGI_FORMAT_R8G8B8A8_UNORM, s.colour, 4);
	s.n = Texture(a_side, DXGI_FORMAT_R8G8B8A8_UNORM, s.normal, 4);
	s.m = Texture(a_side, DXGI_FORMAT_R8_UNORM, s.mask, 1);
	return s;
}

Marks::Data Wear(float a_wear, float a_rust = 0.0f)
{
	Marks::Data d{};
	d[0] = a_wear, d[2] = 3.7f, d[4] = 0.35f, d[5] = 1.0f, d[6] = 1.0f, d[7] = 1.0f, d[8] = a_rust;  // the INI's own numbers
	return d;
}
void Hit(Marks::Data& io, const std::array<float, 3>& a_at, float a_r, const std::array<float, 3>& a_along, const std::array<float, 3>& a_n, float a_kind)
{
	float* f = &io[4 * (3 + 3 * static_cast<std::size_t>(io[3]))];
	const float v[12]{ a_at[0], a_at[1], a_at[2], a_r, a_along[0], a_along[1], a_along[2], 0.9f, a_n[0], a_n[1], a_n[2], a_kind };
	std::copy_n(v, 12, f);
	io[3] += 1.0f;
}

Marks::Merger g_m;
struct Out
{
	std::shared_ptr<Marks::Merged> to;
	Pixels                         colour, normal, mask;
};
Out Run(const Set& a_s, const std::vector<std::pair<Marks::Shape, Marks::Data>>& a_parts, UINT a_most = 4096, float a_repeats = 3.2f, bool a_msn = false)
{
	Marks::Plan p;
	Out         o;
	if (!Marks::PlanOf(a_s.From(a_msn), a_most, p) || !(o.to = g_m.Make(a_s.From(a_msn), p))) {
		Check(false, "copies made");
		return o;
	}
	Marks::Job j;
	j.to = o.to;
	for (auto& [shape, data] : a_parts)
		if (auto l = g_m.Load(Marks::Unfold(shape)))
			j.parts.push_back({ l, data, Marks::Reach(l->u, data, a_repeats) });
	{
		const Marks::Saved saved(ctx.Get());
		j.squares = Marks::Squares(*j.to, true);
		for (D3D11_RECT r; j.squares.Next(r);)
			if (!g_m.Draw(ctx.Get(), j, r, !j.squares.Any()))
				Check(false, "drawn");
	}
	o.colour = Read(o.to->copy[0].texture.Get());
	if (o.to->copy[1].texture)
		o.normal = Read(o.to->copy[1].texture.Get());
	if (o.to->copy[2].texture)
		o.mask = Read(o.to->copy[2].texture.Get());
	return o;
}
bool Changed(const Pixels& a, const Pixels& b, std::size_t i, int a_by = 1)
{
	for (std::size_t k = 0; k < 4; ++k)
		if (std::abs(int(a[4 * i + k]) - int(b[4 * i + k])) >= a_by)
			return true;
	return false;
}
std::size_t Count(const Pixels& a, const Pixels& b, int a_by = 1)
{
	std::size_t n = 0;
	for (std::size_t i = 0; i < a.size() / 4; ++i)
		n += Changed(a, b, i, a_by);
	return n;
}

Marks::Shape Flat(float a_u0, float a_u1, float a_v0, float a_v1, float a_z, int a_n = 12, float a_size = 40.0f)
{
	Marks::Shape s;
	for (int y = 0; y <= a_n; ++y)
		for (int x = 0; x <= a_n; ++x) {
			const float fx = float(x) / float(a_n), fy = float(y) / float(a_n);
			s.pos.push_back({ fx * a_size, fy * a_size, a_z });
			s.uv.push_back({ a_u0 + (a_u1 - a_u0) * fx, a_v0 + (a_v1 - a_v0) * fy });
		}
	const auto at = [&](int x, int y) { return static_cast<std::uint32_t>(y * (a_n + 1) + x); };
	for (int y = 0; y < a_n; ++y)
		for (int x = 0; x < a_n; ++x)
			s.tris.push_back({ at(x, y), at(x + 1, y), at(x + 1, y + 1) }), s.tris.push_back({ at(x, y), at(x + 1, y + 1), at(x, y + 1) });
	return s;
}
Marks::Shape Join(const Marks::Shape& a, const Marks::Shape& b)
{
	auto       s = a;
	const auto n = static_cast<std::uint32_t>(a.pos.size());
	s.pos.insert(s.pos.end(), b.pos.begin(), b.pos.end());
	s.uv.insert(s.uv.end(), b.uv.begin(), b.uv.end());
	for (auto t : b.tris)
		s.tris.push_back({ t[0] + n, t[1] + n, t[2] + n });
	return s;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc < 3)
		return 2;
	bool debug = true;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_DEBUG, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx))) {
		debug = false;
		if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)) &&
			FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)))
			return 2;
	}
	std::array<std::vector<char>, 9> code;
	for (std::size_t k = 0; k < 9; ++k) {
		std::ifstream in(std::string(argv[1]) + "\\Merge_" + Marks::Merger::kCode[k] + ".cso", std::ios::binary);
		code[k].assign(std::istreambuf_iterator<char>(in), {});
	}
	Check(g_m.Start(dev.Get(), code, Noise::Table(), Noise::kSize), "shaders and buffers", debug ? "Direct3D's debug layer on" : "no debug layer here");
	const std::string out = std::string(argv[2]) + "\\";

	const auto   s = Made(512);
	const auto   flat = Flat(0.1f, 0.9f, 0.1f, 0.9f, 0.0f);
	const std::array<float, 3> up{ 0, 0, 1 }, along{ 1, 0.4f, 0 };
	{
		auto d = Wear(0.0f);
		d[2] = 0;
		const auto r = Run(s, { { flat, Marks::Data{} } });
		Check(r.colour == s.colour && r.mask == s.mask && Count(r.normal, s.normal, 6) == 0, "no wear: the copies are the textures (the normals brought to a length of one)");
	}
	{
		auto d = Wear(0.001f);
		const auto none = Run(s, { { flat, d } });
		Hit(d, { 20, 20, 0 }, 6, along, up, 2);
		const auto  r = Run(s, { { flat, d } });
		std::size_t outside = 0, in = 0;
		for (std::size_t i = 0; i < 512 * 512; ++i)
			if (Changed(r.colour, none.colour, i) || Changed(r.normal, none.normal, i)) {
				const float x = (float(i % 512) + 0.5f) / 512, y = (float(i / 512) + 0.5f) / 512, dx = (x - 0.1f) / 0.8f * 40 - 20, dy = (y - 0.1f) / 0.8f * 40 - 20;
				(dx * dx + dy * dy <= 36 * 2.4f + 1.5f ? in : outside)++;
			}
		Check(in > 200 && outside == 0, "one slash: seen, and only within its reach", std::format("{} texels in, {} out", in, outside));
		Check(Count(r.normal, none.normal, 4) > 100, "... in the normal map too", std::format("{} texels", Count(r.normal, none.normal, 4)));
		std::size_t corner = 0;
		for (std::size_t y = 0; y < 40; ++y)
			for (std::size_t x = 0; x < 40; ++x)
				corner += Changed(r.colour, s.colour, y * 512 + x);
		Check(corner == 0, "outside the unfolded piece: nothing changed");
		Tga(out + "slash.tga", r.colour, 512);

		// the same place of the texture for two sides, one of them struck, in both orders
		const auto other = Flat(0.1f, 0.9f, 0.1f, 0.9f, 60.0f);
		for (const bool first : { true, false }) {
			auto       w = Wear(0.001f);
			const auto both = first ? Join(flat, other) : Join(other, flat);
			const auto a = Run(s, { { both, w } });
			Hit(w, { 20, 20, 0 }, 6, along, up, 2);
			const auto b = Run(s, { { both, w } });
			Check(Count(a.colour, b.colour) > in / 3, first ? "mirrored sides, the struck one first: seen" : "mirrored sides, the struck one last: seen", std::format("{} texels", Count(a.colour, b.colour)));
			Hit(w, { 10, 30, 60 }, 6, along, up, 2);
			const auto c = Run(s, { { both, w } });
			std::size_t kept = 0, new_ = 0;
			for (std::size_t i = 0; i < 512 * 512; ++i) {
				const float x = (float(i % 512) + 0.5f) / 512, y = (float(i / 512) + 0.5f) / 512, px = (x - 0.1f) / 0.8f * 40, py = (y - 0.1f) / 0.8f * 40;
				if (std::hypot(px - 20, py - 20) < 3 && Changed(b.colour, a.colour, i, 8))
					kept += Changed(c.colour, a.colour, i, 8);
				if (std::hypot(px - 10, py - 30) < 3)
					new_ += Changed(c.colour, a.colour, i, 8);
			}
			Check(kept > 20 && new_ > 20, "... a blow on each side: both seen", std::format("{} and {} texels", kept, new_));
		}
		// repeated 6 times: no blow, but the wear. And 0..1 from uv 5.1..5.9: as at 0.1..0.9
		auto w = Wear(0.001f);
		const auto rep = Flat(0, 6, 0, 1, 0);
		const auto a = Run(s, { { rep, w } });
		Hit(w, { 20, 20, 0 }, 6, along, up, 2);
		Check(Run(s, { { rep, w } }).colour == a.colour, "texture repeated 6 times: the blow is left out");
		auto       h = Wear(0.7f);
		Check(Count(Run(s, { { rep, h } }).colour, s.colour, 3) > 2000, "... the overall wear is not");
		const auto moved = Run(s, { { Flat(5.1f, 5.9f, -2.9f, -2.1f, 0), d } });
		Check(Count(moved.colour, r.colour, 24) < 60, "texture coordinates past 1: the same place", std::format("{} texels differ", Count(moved.colour, r.colour, 24)));
		const auto across = Run(s, { { Flat(0.5f, 1.3f, 0.1f, 0.9f, 0), d } });
		std::size_t l = 0, rr = 0;
		for (std::size_t i = 0; i < 512 * 512; ++i)
			if (Changed(across.colour, s.colour, i, 8))
				(i % 512 < 160 ? l : rr)++;
		Check(l > 20 && rr > 20, "a piece across the texture's edge: marked on both sides of it", std::format("{} and {} texels", l, rr));
	}
	{
		auto d = Wear(0.8f, 0.8f);
		const auto r = Run(s, { { flat, d } });
		std::size_t less = 0, more = 0;
		for (std::size_t i = 0; i < r.mask.size(); ++i)
			less += r.mask[i] < s.mask[i], more += r.mask[i] > s.mask[i];
		Check(less > 5000 && more == 0, "worn and rusted: it reflects less, nowhere more", std::format("{} texels", less));
		Tga(out + "rust.tga", r.colour, 512);
		const auto m = Run(s, { { flat, d } }, 4096, 3.2f, true);
		Check(m.normal.empty() && Count(m.colour, s.colour, 3) > 5000, "model-space normals: the colour only");
		const auto half = Run(s, { { flat, d } }, 256);
		Check(half.to && half.to->width == 256 && half.to->lod[0] == 0.0f && half.colour.size() == 256 * 256 * 4, "a smaller copy (these textures have one mip: read at it)");
		// a weapon: its blood is where its first blow would be
		auto b = Wear(0.001f);
		const auto clean = Run(s, { { flat, b } });
		b[12] = 1.0f;
		Check(Count(Run(s, { { flat, b } }).colour, clean.colour, 4) > 500, "a weapon's blood shows");
		// the state of the context
		ID3D11RenderTargetView*   rt = clean.to->copy[0].to.Get();
		ID3D11ShaderResourceView* sr[3]{ s.n.Get(), s.c.Get(), s.m.Get() };
		const D3D11_VIEWPORT      vp{ 1, 2, 300, 200, 0, 1 };
		const float               fac[4]{ 0.1f, 0.2f, 0.3f, 0.4f };
		ctx->OMSetRenderTargets(1, &rt, nullptr);
		ctx->PSSetShaderResources(0, 3, sr);
		ctx->PSSetShaderResources(120, 1, &sr[2]);
		ctx->RSSetViewports(1, &vp);
		ctx->OMSetBlendState(nullptr, fac, 0x1234);
		ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
		Run(s, { { flat, d } });
		ComPtr<ID3D11RenderTargetView>   rt2;
		ComPtr<ID3D11ShaderResourceView> s2[3], hi;
		D3D11_VIEWPORT                   v2[16]{};
		UINT                             nv = 16, mask = 0;
		float                            f2[4]{};
		ComPtr<ID3D11BlendState>         bs;
		ComPtr<ID3D11VertexShader>       vs;
		D3D11_PRIMITIVE_TOPOLOGY         top{};
		ctx->OMGetRenderTargets(1, &rt2, nullptr);
		ctx->PSGetShaderResources(0, 3, reinterpret_cast<ID3D11ShaderResourceView**>(s2));
		ctx->PSGetShaderResources(120, 1, &hi);
		ctx->RSGetViewports(&nv, v2);
		ctx->OMGetBlendState(&bs, f2, &mask);
		ctx->IAGetPrimitiveTopology(&top);
		ctx->VSGetShader(&vs, nullptr, nullptr);
		Check(rt2.Get() == rt && s2[0].Get() == sr[0] && s2[1].Get() == sr[1] && s2[2].Get() == sr[2] && hi.Get() == sr[2] && nv == 1 && v2[0].Width == 300 && !bs && mask == 0x1234 && f2[1] == 0.2f &&
				  top == D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP && !vs,
			"the context's state is put back");
		ctx->ClearState();
	}

	// real pieces
	std::size_t shapes = 0, none = 0, unseen = 0, stray = 0, tried = 0, many = 0;
	double      unfold = 0, worstUnfold = 0, reach = 0, worstReach = 0;
	std::string worst;
	std::mt19937 rnd(7);
	int          pictures = 0;
	for (int a = 3; a < argc; ++a) {
		auto pieces = Lab::Read(argv[a]);
		Check(!pieces.empty(), "read", argv[a]);
		const std::size_t step = (std::max)(pieces.size() / 14, std::size_t{ 1 });
		for (std::size_t pi = 0; pi < pieces.size(); pi += step)
			for (auto& sh : pieces[pi].shapes) {
				if (sh.skin || sh.tris.empty())
					continue;
				Marks::Shape m;
				for (auto& p : sh.Positions())
					m.pos.push_back({ static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) });
				m.uv = sh.Uv();
				for (auto& t : sh.tris)
					m.tris.push_back({ t[0], t[1], t[2] });
				++shapes;
				const auto t0 = std::chrono::steady_clock::now();
				const auto u = Marks::Unfold(m);
				const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
				unfold += ms;
				if (ms > worstUnfold)
					worstUnfold = ms, worst = std::format("{} ({} triangles)", sh.name, sh.tris.size());
				if (u.faces.empty()) {
					++none;
					continue;
				}
				// a blow on a triangle taken by chance
				const auto& t = m.tris[rnd() % m.tris.size()];
				std::array<float, 3> at{}, e1{}, e2{}, n{};
				for (std::size_t k = 0; k < 3; ++k)
					at[k] = (m.pos[t[0]][k] + m.pos[t[1]][k] + m.pos[t[2]][k]) / 3, e1[k] = m.pos[t[1]][k] - m.pos[t[0]][k], e2[k] = m.pos[t[2]][k] - m.pos[t[0]][k];
				n = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
				const auto* real = Lab::Texture(sh.files[0]);
				const auto  tex = Made(512, real);
				auto        d = Wear(0.001f);
				const auto  before = Run(tex, { { m, d } });
				Hit(d, at, 6, e1, n, 2);
				const auto t1 = std::chrono::steady_clock::now();
				const auto near_ = Marks::Reach(u, d, 3.2f);
				const double rs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
				reach += rs, worstReach = (std::max)(worstReach, rs);
				if (near_.alone.empty() && near_.shared.empty()) {
					++many;
					continue;
				}
				++tried;
				const auto after = Run(tex, { { m, d } });
				if (Count(after.colour, before.colour, 6) < 4)
					++unseen;
				// every changed texel must be near a triangle within reach, on the texture
				std::vector<std::uint8_t> ok(512 * 512);
				const auto paint = [&](const std::vector<std::uint32_t>& f) {
					for (std::size_t i = 0; i < f.size(); i += 3) {
						float lo[2]{ 9, 9 }, hi[2]{ -9, -9 };
						for (std::size_t k = 0; k < 3; ++k)
							for (std::size_t q = 0; q < 2; ++q)
								lo[q] = (std::min)(lo[q], u.corners[f[i + k]].uv[q]), hi[q] = (std::max)(hi[q], u.corners[f[i + k]].uv[q]);
						for (int y = (std::max)(0, int(lo[1] * 512) - 6); y <= (std::min)(511, int(hi[1] * 512) + 6); ++y)
							for (int x = (std::max)(0, int(lo[0] * 512) - 6); x <= (std::min)(511, int(hi[0] * 512) + 6); ++x)
								ok[std::size_t(y) * 512 + std::size_t(x)] = 1;
					}
				};
				paint(near_.alone), paint(near_.shared);
				for (std::size_t i = 0; i < ok.size(); ++i)
					stray += !ok[i] && Changed(after.colour, before.colour, i, 2);
				if (real && pictures < 6 && sh.tris.size() > 1500) {
					for (int q = 0; q < 10; ++q) {
						const auto& f = m.tris[rnd() % m.tris.size()];
						Hit(d, m.pos[f[0]], 5, e2, n, static_cast<float>(q % 4));
					}
					d[0] = 0.4f;
					Tga(out + "piece" + std::to_string(pictures++) + ".tga", Run(tex, { { m, d } }).colour, 512);
				}
			}
	}
	if (shapes) {
		Check(none * 20 < shapes, "real shapes unfolded", std::format("{} of {}", shapes - none, shapes));
		Check(unseen * 12 < tried, "a slash at a place taken by chance is seen", std::format("{} of {} (another {} on textures repeated more than 3 times)", tried - unseen, tried, many));
		Check(stray == 0, "no mark away from the blow", std::format("{} texels", stray));
		printf("     unfolding %.1f ms a shape, at most %.1f: %s; choosing the triangles %.2f ms, at most %.2f\n", unfold / double(shapes), worstUnfold, worst.c_str(), reach / double(shapes), worstReach);
	}
	// what one painting costs the graphics card: 32 blows, 2048
	{
		const auto big = Made(2048);
		auto       d = Wear(0.6f, 0.4f);
		for (int k = 0; k < 32; ++k)
			Hit(d, { float(5 + k % 6 * 6), float(5 + k / 6 * 6), 0 }, 6, along, up, float(k % 4));
		Marks::Plan p;
		Marks::PlanOf(big.From(), 4096, p);
		Marks::Job j;
		j.to = g_m.Make(big.From(), p);
		auto l = g_m.Load(Marks::Unfold(flat));
		j.parts.push_back({ l, d, Marks::Reach(l->u, d, 3.2f) });
		ComPtr<ID3D11Query> q[3];
		D3D11_QUERY_DESC    qd{ D3D11_QUERY_TIMESTAMP, 0 }, dd{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
		dev->CreateQuery(&qd, &q[0]), dev->CreateQuery(&qd, &q[1]), dev->CreateQuery(&dd, &q[2]);
		double sum = 0, top = 0;
		int    squares = 0;
		j.squares = Marks::Squares(*j.to, true);
		for (D3D11_RECT r; j.squares.Next(r); ++squares) {
			ctx->Begin(q[2].Get()), ctx->End(q[0].Get());
			g_m.Draw(ctx.Get(), j, r, !j.squares.Any());
			ctx->End(q[1].Get()), ctx->End(q[2].Get());
			UINT64                              t[2]{};
			D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};
			while (ctx->GetData(q[2].Get(), &f, sizeof(f), 0) == S_FALSE) {}
			while (ctx->GetData(q[0].Get(), &t[0], 8, 0) == S_FALSE) {}
			while (ctx->GetData(q[1].Get(), &t[1], 8, 0) == S_FALSE) {}
			const double ms = double(t[1] - t[0]) / double(f.Frequency) * 1000.0;
			sum += ms;
			if (squares == 0 || !j.squares.Any())
				printf("     square %d: %.2f ms\n", squares, ms);  // the first wakes the card up, the last makes the smaller sizes
			else
				top = (std::max)(top, ms);
		}
		printf("     a set of 2048 x 2048 (%.1f MB), 32 blows: %.2f ms of the graphics card in %d squares, two a frame, %.2f at most for one between\n", double(p.bytes) / 1048576.0, sum, squares, top);
		// one blow more, then the wear: only the squares that change, and the same picture as painted whole
		const auto whole = [&](const Marks::Data& a_d) {
			Marks::Job w;
			w.to = g_m.Make(big.From(), p);
			w.parts.push_back({ l, a_d, Marks::Reach(l->u, a_d, 3.2f) });
			w.squares = Marks::Squares(*w.to, true);
			for (D3D11_RECT r; w.squares.Next(r);)
				g_m.Draw(ctx.Get(), w, r, !w.squares.Any());
			return Read(w.to->copy[0].texture.Get());
		};
		auto old = Wear(0.6f, 0.4f);
		for (const int step : { 0, 1, 2, 3, 4 }) {
			auto now = old;
			if (step < 2)
				Hit(now, { step ? 33.0f : 8.0f, 8, 0 }, 6, along, up, 2);
			else if (step == 2)
				now[12 + 3] = 4.0f, now[12 + 1] = 30.0f;  // the first blow is another one
			else if (step == 3)
				now[0] = 0.8f;
			else
				now = Wear(0.8f, 0.4f);  // mended
			Marks::Job w;
			w.to = g_m.Make(big.From(), p);
			const auto go = [&](const Marks::Data& a_d) {
				w.parts = { { l, a_d, Marks::Reach(l->u, a_d, 3.2f) } };
				for (D3D11_RECT r; w.squares.Next(r);)
					g_m.Draw(ctx.Get(), w, r, !w.squares.Any());
			};
			w.squares = Marks::Squares(*w.to, true);
			go(old);
			w.squares = Marks::Squares(*w.to, false);
			Marks::Differ(l->u, old, now, 3.2f, *w.to, w.squares);
			const auto n = std::ranges::count(w.squares.due, true);
			go(now);
			static constexpr const char* kStep[]{ "a first blow", "a second one", "a blow changed", "more wear", "the blows gone" };
			Check(Read(w.to->copy[0].texture.Get()) == whole(now) && (step == 3 ? n >= 49 : n > 0 && n < 49), std::format("{}: painted again only where it changes, the same as whole", kStep[step]).c_str(), std::format("{} squares of 64", n));
			old = now;
		}
	}
	if (debug) {
		ComPtr<ID3D11InfoQueue> iq;
		dev.As(&iq);
		std::size_t n = 0;
		for (UINT64 i = 0; iq && i < iq->GetNumStoredMessages(); ++i) {
			SIZE_T len = 0;
			iq->GetMessage(i, nullptr, &len);
			std::vector<char> b(len);
			auto*             m = reinterpret_cast<D3D11_MESSAGE*>(b.data());
			if (SUCCEEDED(iq->GetMessage(i, m, &len)) && m->Severity <= D3D11_MESSAGE_SEVERITY_WARNING && ++n <= 5)
				printf("     debug layer: %s\n", m->pDescription);
		}
		Check(n == 0, "Direct3D's debug layer has nothing to say");
	}
	printf(g_bad ? "%d FAILED\n" : "ALL OK\n", g_bad);
	return g_bad ? 1 : 0;
}
