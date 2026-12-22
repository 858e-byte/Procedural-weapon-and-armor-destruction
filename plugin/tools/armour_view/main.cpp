// Procedural Armor Destruction - a whole armour as the mod shows it once struck, out of the game (0.24.0): the damage of src\LocalCore.h, the marks handed to
// the shader as Cut.cpp and Wear.cpp do, and shaders\PAD\Wear.hlsli itself, on the armour's own textures. The light is ours, not the game's.
// Usage: armour_view <in.padm> <folder of PAD\> <out.ppm> <kind> <count> <class 0 metal 1 leather 2 cloth> <f|b> <centre z> <height> [seed] [centre x]
// kind: none blunt blade pierce fire frost shock acid poison shadow stone arcane wind water sun; count: how many plain ones
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../damage_lab/Lab.h"
#include "../../src/LocalCore.h"
#include "../../src/Element.h"
#include "../../src/Noise.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <cstdlib>
#include <random>
#undef min
#undef max
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

using namespace PAD;
using Rule::D3;

static const char* kMain = R"(
SamplerState SampColorSampler : register(s0);
#include "Wear.hlsli"
cbuffer C : register(b0) { row_major float4x4 view; float4 light, flags; };
Texture2D T0 : register(t0); Texture2D T1 : register(t1); 
struct V { float4 p : SV_Position; float3 mp : MP; float3 n : N; float2 uv : UV; float4 c : C; };
V VS(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD, float4 c : COLOR) { V o; o.p = mul(view, float4(p, 1)); o.mp = p; o.n = n; o.uv = uv; o.c = c; return o; }
float4 PS(V i, bool ff : SV_IsFrontFace) : SV_Target
{
	float4 base = flags.x > 0.5 ? T0.Sample(SampColorSampler, i.uv) : float4(0.50, 0.41, 0.36, 1);
	if (light.w > 0.5 && !ff) {  // 0.27.5, PAD_PADDING: the inside of the armour seen through a hole, as a quilted lining
		float2 q = float2(i.mp.x + i.mp.z * 0.7 + i.mp.y * 0.5, i.mp.x - i.mp.z * 0.7 - i.mp.y * 0.5) / 1.6;
		float2 f = abs(frac(q) - 0.5);
		float  seam = smoothstep(0.40, 0.48, max(f.x, f.y));
		float  puff = 1.0 - 0.35 * dot(f, f) * 4.0;
		float  weave = 0.93 + 0.07 * sin(i.mp.x * 9.0) * sin(i.mp.z * 9.0 + i.mp.y * 7.0);
		float3 linen = float3(0.40, 0.33, 0.24) * puff * weave;
		return float4(saturate(lerp(linen, linen * 0.45, seam) * (0.55 + 0.45 * saturate(dot(-normalize(i.n), normalize(light.xyz)) * 0.5 + 0.5))), 1);
	}
	if (flags.w > 0.5) clip(base.a - 0.5);
	float4 nc = flags.y > 0.5 ? T1.Sample(SampColorSampler, i.uv) : float4(0.5, 0.5, 1, 0.1);
	if (flags.z < 0.5 && PADWear[0].x > 0) PAD_Apply(i.mp, i.uv, base, nc);
	float3 dp1 = ddx(i.mp), dp2 = ddy(i.mp), N = flags.z > 0.5 ? normalize(cross(dp2, dp1)) : normalize(i.n);
	if (flags.z > 0.5 && dot(N, view[2].xyz) > 0) N = -N;
	float2 d1 = ddx(i.uv), d2 = ddy(i.uv);
	float3 a = cross(dp2, N), b = cross(N, dp1), T = a * d1.x + b * d2.x, B = a * d1.y + b * d2.y;
	float m = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-12));
	float3 t = nc.xyz * 2 - 1;
	N = normalize(T * m * t.x + B * m * t.y + N * max(t.z, 0.15));
	float3 E = -view[2].xyz / length(view[2].xyz), L = normalize(light.xyz), L2 = normalize(float3(-light.x, light.y, 0.25)), H = normalize(L + E);
	float3 lit = float3(0.40, 0.42, 0.47) * (0.75 + 0.25 * N.z) + 1.05 * saturate(dot(N, L)) * float3(1, 0.97, 0.9) + 0.35 * saturate(dot(N, L2));
	float3 c = base.rgb * i.c.rgb * lit + (flags.z > 0.5 ? 0.0 : nc.a * 0.55) * (pow(saturate(dot(N, H)), 22.0) + 0.25 * pow(saturate(dot(N, normalize(L2 + E))), 14.0));
	return float4(saturate(c), 1);
}
)";

static double g_ms[2]{};

struct Inc : ID3DInclude
{
	std::string dir, text;
	HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR a_name, LPCVOID, LPCVOID* o_data, UINT* o_n) override
	{
		std::ifstream f(dir + "\\" + a_name, std::ios::binary);
		text.assign(std::istreambuf_iterator<char>(f), {});
		*o_data = text.data(), *o_n = static_cast<UINT>(text.size());
		return text.empty() ? E_FAIL : S_OK;
	}
	HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

static std::vector<std::uint8_t> Load(const std::string& f)
{
	std::ifstream in(std::filesystem::path(std::u8string(f.begin(), f.end())), std::ios::binary);
	return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

int main(int argc, char** argv)
{
	if (argc < 10)
		return 2;
	const std::string kind = argv[4];
	const int         count = std::atoi(argv[5]), classOf = std::atoi(argv[6]);
	int               cls = classOf;
	const float       front = argv[7][0] == 'b' ? -1.0f : 1.0f, midZ = static_cast<float>(std::atof(argv[8])), tall = static_cast<float>(std::atof(argv[9]));
	const float       midX = argc > 11 ? static_cast<float>(std::atof(argv[11])) : 0.0f;
	std::mt19937      rng(argc > 10 ? std::atoi(argv[10]) : 7);
	auto              U = [&]() { return static_cast<double>(rng() % 20001) / 10000.0 - 1.0; };
	// the picture
	ID3D11Device*        dev = nullptr;
	ID3D11DeviceContext* ctx = nullptr;
	if (FAILED(D3D11CreateDevice(nullptr, (getenv("PAD_GPU") ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP), nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)))
		return 3;
	Inc inc;
	inc.dir = argv[2];
	auto compile = [&](const char* a_entry, const char* a_as) {
		ID3DBlob *b = nullptr, *e = nullptr;
		if (FAILED(D3DCompile(kMain, strlen(kMain), "main", nullptr, &inc, a_entry, a_as, D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, &b, &e)))
			std::printf("%s\n", e ? static_cast<const char*>(e->GetBufferPointer()) : "?");
		return b;
	};
	auto *vb = compile("VS", "vs_5_0"), *pb = compile("PS", "ps_5_0");
	if (!vb || !pb)
		return 4;
	ID3D11VertexShader* vs = nullptr;
	ID3D11PixelShader*  ps = nullptr;
	dev->CreateVertexShader(vb->GetBufferPointer(), vb->GetBufferSize(), nullptr, &vs);
	dev->CreatePixelShader(pb->GetBufferPointer(), pb->GetBufferSize(), nullptr, &ps);
	D3D11_INPUT_ELEMENT_DESC el[4]{ { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 }, { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 } };
	ID3D11InputLayout* il = nullptr;
	dev->CreateInputLayout(el, 4, vb->GetBufferPointer(), vb->GetBufferSize(), &il);
	constexpr UINT       S = 1200;
	D3D11_TEXTURE2D_DESC td{ S, S, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
	ID3D11Texture2D *    rt = nullptr, *rd = nullptr, *zt = nullptr;
	dev->CreateTexture2D(&td, nullptr, &rt);
	td.Usage = D3D11_USAGE_STAGING, td.BindFlags = 0, td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	dev->CreateTexture2D(&td, nullptr, &rd);
	td = { S, S, 1, 1, DXGI_FORMAT_D32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL, 0, 0 };
	dev->CreateTexture2D(&td, nullptr, &zt);
	ID3D11RenderTargetView* rtv = nullptr;
	ID3D11DepthStencilView* dsv = nullptr;
	dev->CreateRenderTargetView(rt, nullptr, &rtv);
	dev->CreateDepthStencilView(zt, nullptr, &dsv);
	D3D11_SAMPLER_DESC sm{ D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 8, D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX };
	ID3D11SamplerState* ss = nullptr;
	dev->CreateSamplerState(&sm, &ss);
	D3D11_RASTERIZER_DESC rs{ D3D11_FILL_SOLID, D3D11_CULL_BACK, TRUE, 0, 0, 0, TRUE, FALSE, FALSE, FALSE };
	ID3D11RasterizerState *one = nullptr, *two = nullptr;
	dev->CreateRasterizerState(&rs, &one);
	rs.CullMode = D3D11_CULL_NONE;
	dev->CreateRasterizerState(&rs, &two);
	const float    grey[4]{ 0.13f, 0.135f, 0.15f, 1 };
	D3D11_VIEWPORT vp{ 0, 0, S, S, 0, 1 };
	ctx->RSSetViewports(1, &vp);
	ctx->OMSetRenderTargets(1, &rtv, dsv);
	ctx->ClearRenderTargetView(rtv, grey);
	ctx->ClearDepthStencilView(dsv, D3D11_CLEAR_DEPTH, 1, 0);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ctx->IASetInputLayout(il);
	ctx->VSSetShader(vs, nullptr, 0), ctx->PSSetShader(ps, nullptr, 0), ctx->PSSetSamplers(0, 1, &ss);

	{
		const auto               noise = Noise::Table();
		D3D11_TEXTURE3D_DESC     nd{ Noise::kSize, Noise::kSize, Noise::kSize, 1, DXGI_FORMAT_R16G16B16A16_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
		D3D11_SUBRESOURCE_DATA   sd{ noise.data(), Noise::kSize * 8, Noise::kSize * Noise::kSize * 8 };
		ID3D11Texture3D*          t = nullptr;
		ID3D11ShaderResourceView* v = nullptr;
		dev->CreateTexture3D(&nd, &sd, &t), dev->CreateShaderResourceView(t, nullptr, &v);
		ctx->PSSetShaderResources(120, 1, &v);
	}
	auto texture = [&](const std::string& a_f) -> ID3D11ShaderResourceView* {
		Dds::Image im;
		if (a_f.empty() || Dds::Decode(Load(a_f), 2048, im) || im.Empty())
			return nullptr;
		D3D11_TEXTURE2D_DESC t{ static_cast<UINT>(im.w), static_cast<UINT>(im.h), 0, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, D3D11_RESOURCE_MISC_GENERATE_MIPS };
		ID3D11Texture2D*          x = nullptr;
		ID3D11ShaderResourceView* v = nullptr;
		dev->CreateTexture2D(&t, nullptr, &x);
		ctx->UpdateSubresource(x, 0, nullptr, im.rgba.data(), static_cast<UINT>(im.w) * 4, 0);
		dev->CreateShaderResourceView(x, nullptr, &v);
		ctx->GenerateMips(v);
		return v;
	};
	auto buffer = [&](const void* a_p, std::size_t a_n, UINT a_bind) {
		D3D11_BUFFER_DESC      bd{ static_cast<UINT>(a_n), D3D11_USAGE_DEFAULT, a_bind, 0, 0, 0 };
		D3D11_SUBRESOURCE_DATA sd{ a_p, 0, 0 };
		ID3D11Buffer*          b = nullptr;
		dev->CreateBuffer(&bd, &sd, &b);
		return b;
	};
	auto draw = [&](const Damage::Mesh& m, const std::vector<std::array<std::uint32_t, 3>>& a_tris, const std::vector<D3>& a_pos, const Lab::Shape& s, bool a_skin, const std::vector<float>& a_wear) {
		if (a_tris.empty())
			return;
		struct Vx
		{
			float        p[3], n[3], uv[2];
			std::uint8_t c[4];
		};
		std::vector<Vx> v(m.Count());
		for (std::size_t k = 0; k < v.size(); ++k) {
			const auto* at = &m.raw[k * m.stride];
			const D3    n = Damage::Detail::Bytes(at + m.At(3));
			std::uint16_t h[2];
			std::memcpy(h, at + m.At(1), 4);
			v[k] = { { static_cast<float>(a_pos[k].x), static_cast<float>(a_pos[k].y), static_cast<float>(a_pos[k].z) }, { static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z) }, { Rule::HalfToFloat(h[0]), Rule::HalfToFloat(h[1]) }, { 255, 255, 255, 255 } };
			if (m.Has(5))
				std::memcpy(v[k].c, at + m.At(5), 4);
		}
		struct
		{
			float view[4][4], light[4], flags[4];
		} c{};
		const float k = 2.0f / tall;
		const float yaw = getenv("PAD_YAW") ? static_cast<float>(std::atof(getenv("PAD_YAW"))) * 0.0174533f : front > 0 ? 0.0f : 3.14159265f;
		const float cx = std::sin(yaw), cy = std::cos(yaw);  // from the wearer towards the eye; PAD_YAW: 0 front, 90 its side, 180 back
		c.view[0][0] = -cy * k, c.view[0][1] = cx * k;
		c.view[0][3] = cy * k * midX;
		c.view[1][2] = k, c.view[1][3] = -midZ * k;
		c.view[2][0] = -cx / 400.0f, c.view[2][1] = -cy / 400.0f, c.view[2][3] = 0.5f;
		c.view[3][3] = 1;
		c.light[0] = cy * 0.75f + cx * 0.62f, c.light[1] = -cx * 0.75f + cy * 0.62f, c.light[2] = 0.70f;
		auto *t0 = texture(s.files[0]), *t1 = a_skin ? nullptr : texture(s.files[1]);
		c.flags[0] = t0 ? 1.0f : 0.0f, c.flags[1] = t1 ? 1.0f : 0.0f, c.flags[2] = a_skin ? 1.0f : 0.0f, c.flags[3] = cls ? 1.0f : 0.0f;
		c.light[3] = getenv("PAD_PADDING") && !a_skin ? 1.0f : 0.0f;
		ID3D11ShaderResourceView* tex[2]{ t0, t1 };
		ctx->PSSetShaderResources(0, 2, tex);
		auto *b = buffer(v.data(), v.size() * sizeof(Vx), D3D11_BIND_VERTEX_BUFFER), *ib = buffer(a_tris.data(), a_tris.size() * 12, D3D11_BIND_INDEX_BUFFER), *cb = buffer(&c, sizeof(c), D3D11_BIND_CONSTANT_BUFFER),
		     *w = buffer(a_wear.data(), a_wear.size() * 4, D3D11_BIND_SHADER_RESOURCE);
		D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
		vd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, vd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER, vd.Buffer.NumElements = static_cast<UINT>(a_wear.size() / 4);
		ID3D11ShaderResourceView* srv = nullptr;
		dev->CreateShaderResourceView(w, &vd, &srv);
		ctx->PSSetShaderResources(121, 1, &srv);
		ctx->VSSetConstantBuffers(0, 1, &cb), ctx->PSSetConstantBuffers(0, 1, &cb);
		const UINT stride = sizeof(Vx), zero = 0;
		ctx->IASetVertexBuffers(0, 1, &b, &stride, &zero);
		ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
		ctx->RSSetState(c.light[3] > 0.5f ? two : one);
		ctx->DrawIndexed(static_cast<UINT>(a_tris.size() * 3), 0, 0);
		if (getenv("PAD_GPU")) {  // what the marks cost on this machine's card: the same part drawn 300 times, with them and without
			D3D11_QUERY_DESC qd{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 }, qt{ D3D11_QUERY_TIMESTAMP, 0 };
			D3D11_DEPTH_STENCIL_DESC ds{ TRUE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_LESS_EQUAL };
			ID3D11DepthStencilState* eq = nullptr;
			dev->CreateDepthStencilState(&ds, &eq);
			ctx->OMSetDepthStencilState(eq, 0);
			for (int with = 0; with < 2; ++with) {
				ID3D11ShaderResourceView* nosrv = nullptr;
				ctx->PSSetShaderResources(121, 1, with ? &srv : &nosrv);
				ID3D11Query *dj, *t0q, *t1q;
				dev->CreateQuery(&qd, &dj), dev->CreateQuery(&qt, &t0q), dev->CreateQuery(&qt, &t1q);
				ctx->Begin(dj), ctx->End(t0q);
				for (int k = 0; k < 300; ++k)
					ctx->DrawIndexed(static_cast<UINT>(a_tris.size() * 3), 0, 0);
				ctx->End(t1q), ctx->End(dj);
				D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dd{};
				UINT64 a = 0, b2 = 0;
				while (ctx->GetData(dj, &dd, sizeof(dd), 0) != S_OK) {}
				while (ctx->GetData(t0q, &a, 8, 0) != S_OK) {}
				while (ctx->GetData(t1q, &b2, 8, 0) != S_OK) {}
				g_ms[with] += double(b2 - a) / double(dd.Frequency) * 1000.0 / 300.0;
			}
			ctx->OMSetDepthStencilState(nullptr, 0);
		}
	};
	// 0.25.0 (his idea): a whole person, every piece of the file. A kind says more: "SKIN" a hand, a foot or a head, drawn as it is; "LEFT" or "RIGHT": of a
	// pair, only that side is left, the other came off (then the wearer's own forearm or calf is shown there: Cut.cpp ShowLimb)
	HairFit::Surface worn;   // everything drawn but the naked body, at its height
	const Lab::Shape* nude = nullptr;
	int holes = 0, marks = 0;
	std::size_t shown = 0;
	std::string made;
	float       lastEnergy = 0.0f;
	auto        pieces = Lab::Read(argv[1]);
	const auto  Wear_ = [&](const std::vector<D3>& a_pos, const std::vector<std::array<std::uint32_t, 3>>& a_tris, double a_up) {
        std::vector<HairFit::V>   at;
        std::vector<HairFit::Tri> tris;
        if (a_pos.size() > 65535)
            return;
        for (auto& q : a_pos)
            at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z + a_up) });
        for (auto& x : a_tris)
            tris.push_back({ static_cast<std::uint16_t>(x[0]), static_cast<std::uint16_t>(x[1]), static_cast<std::uint16_t>(x[2]) });
        worn.Add(at, tris);
	};
	for (auto& piece : pieces) {
		const int  side = piece.kind.find("LEFT") != std::string::npos ? -1 : piece.kind.find("RIGHT") != std::string::npos ? 1 : 0;
		if (piece.kind.find("SKIN") != std::string::npos) {
			for (auto& s : piece.shapes) {
				Damage::Mesh m;
				m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
				std::vector<std::array<std::uint32_t, 3>> x;
				for (auto& q : s.tris)
					x.push_back({ q[0], q[1], q[2] });
				const auto p = Damage::Positions(m);
				draw(m, x, p, s, true, std::vector<float>(16, 0.0f));
				Wear_(p, x, 0.0);
			}
			continue;
		}

	if (const char* fat = getenv("PAD_FAT"))  // 0.30.1: the lent body bigger than the armour was made for, by so many units (another BodySlide preset)
		for (auto& s : piece.shapes)
			if (s.name == "NAKED BODY") {
				Damage::Mesh m;
				m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
				const auto at = Damage::Positions(m);
				for (std::size_t v = 0; v < at.size(); ++v) {
					const D3 q = at[v] + Damage::Detail::Unit(Damage::Detail::Bytes(&s.raw[v * s.stride + m.At(3)])) * std::atof(fat);
					Rule::WritePosition(&s.raw[v * s.stride], static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z));
				}
			}
	// the plugin's own question
	Local::Ask       ask;
	std::vector<int> from;
	for (auto& s : piece.shapes) {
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
		o->mesh = std::move(m);
		o->name = Lab::Lower(s.name), o->words = piece.kind, o->skin = s.skin;
		if (getenv("PAD_PLAIN"))  // 0.29.1: nameless steel, as the 0.29.0 saw glass, elven, ebony (the texture still tells bone)
			o->name = "shape", o->words = "steel";
		for (int k = 0; k < 3; ++k)
			o->files[k] = s.files[k];
		from.push_back(static_cast<int>(&s - piece.shapes.data()));
		ask.parts.push_back({ o, {} });
	}
	// the armours of the game are built 120 units lower than its naked body (Cut.cpp BodyToArmour finds it by a bone)
	double sink = 0.0;
	if (ask.body) {
		double top = -1e9;
		for (auto& p : ask.parts)
			for (auto& q : p.src->pos)
				top = (std::max)(top, q.z);
		if (top < 60.0) {
			sink = -120.3436;
			auto b = std::make_shared<Rule::Mesh>(*ask.body);
			for (auto& q : b->pos)
				q.z += static_cast<float>(sink);
			ask.body = b;
		}
	}
	// ProceduralArmorDestruction.ini, 0.24.0
	ask.params.dentDepth = 4.5f, ask.params.bulge = 2.3f, ask.params.toughness = 0.85f;
	ask.scorch = ask.grime = true;
	ask.memory = std::make_shared<Local::Memory>();
	// what strikes: Wear.cpp OnBlow and OnElement, a plain blow, a spell of 40
	int   weapon = kind == "blunt" ? 1 : kind == "blade" ? 2 : kind == "pierce" ? 3 : 0;
	float energy = 1.0f;
	bool  blow = weapon != 0;
	if (!blow && kind != "none") {
		int el = 0;
		for (auto& [n, k] : Element::kNames)
			if (n == (kind == "shock" ? "lightning" : kind))
				el = k;
		const auto deed = Element::DeedOf(el);
		weapon = deed.weapon;
		static constexpr float kBy[3][5]{ { 0.9f, 1.0f, 1.35f, 1.2f, 0.7f }, { 1.1f, 0.7f, 0.5f, 1.2f, 1.3f }, { 1.2f, 0.4f, 0.4f, 1.2f, 1.3f } };  // steel, hide, cloth
		const float e = 40.0f / 30.0f;
		blow = weapon <= 2;
		energy = blow ? deed.force * 3.0f * std::clamp(std::sqrt(e), 0.7f, 1.6f) : e * deed.force * kBy[cls][weapon - 4] * 3.0f;
	}
	std::map<int, Rule::RayTri> none;
	auto Meet = [&](const D3& a_o, const D3& a_d, D3& o_at) {
		double best = 1e9;
		bool   skin = false;
		for (auto& p : ask.parts)
			for (auto& t : p.src->mesh.tris) {
				const D3     a = p.src->pos[t[0]], u = p.src->pos[t[1]] - a, v = p.src->pos[t[2]] - a, pv = a_d.Cross(v);
				const double det = u.Dot(pv);
				if (det < 1e-9)
					continue;
				const D3     tv = a_o - a, q = tv.Cross(u);
				const double x = tv.Dot(pv) / det, y = q.Dot(a_d) / det, d = v.Dot(q) / det;
				if (x >= 0 && y >= 0 && x + y <= 1 && d > 0 && d < best)
					best = d, skin = p.src->skin;
			}
		o_at = a_o + a_d * best;
		return best < 1e8 && !skin;
	};
	for (int n = 0, tries = 0; weapon && n < count && tries < count * 60; ++tries) {
		const double all = getenv("PAD_YAW") ? U() * 3.14159 : front > 0 ? 0.0 : 3.14159;  // ... then struck from all around
		const D3     d = Damage::Detail::Unit(D3(-std::sin(all) + 0.4 * U(), -std::cos(all) + 0.4 * U(), 0.25 * U()));
		D3       at;
		if (const double a_ = getenv("PAD_YAW") ? 26.0 * U() : tall * (tall < 45 ? 0.26 : 0.33) * U() + midX;
			!Meet(D3(-d.y * a_, d.x * a_, midZ + tall * (tall < 45 ? 0.28 : 0.40) * U()) - d * 90.0, d, at))
			continue;
		++n;
		D3         slid = Damage::Detail::Unit(D3(U(), 0, U() * 0.8));
		const bool blade = weapon == 2;
		if (blow && weapon != 3)
			for (int k = 0; k < 3; ++k) {  // small ones beside
				D3 away = Damage::Detail::Unit(D3(U(), 0, U()));
				const double w = U();
				ask.hits.push_back({ at - d * 2.0 + away * (6.5 + 3.0 * U()), d, energy * static_cast<float>((cls == 0 ? 0.40 : 0.50) + 0.15 * w), static_cast<std::uint8_t>((cls == 0 ? blade && k % 2 == 0 : blade || k == 0) ? 2 : 1) });
			}
		ask.hits.push_back({ at - d * 2.0, blow && weapon != 3 ? d * (blade ? 0.60 : 0.92) + slid * (blade ? 0.80 : 0.39) : d, energy, static_cast<std::uint8_t>(weapon) });
	}
	double lo = 1e9, hi = -1e9;
	for (auto& p : ask.parts)
		for (auto& q : p.src->pos)
			lo = (std::min)(lo, q.z), hi = (std::max)(hi, q.z);
	std::fprintf(stderr, "height %.1f to %.1f, %zu hits\n", lo, hi, ask.hits.size());
	if (getenv("PAD_NOFLAPS"))
		ask.params.flaps = false;
	if (getenv("PAD_ISLANDS"))  // 0.33.0: 0: the pieces cut off all round stay, as before
		ask.params.islands = static_cast<float>(std::atof(getenv("PAD_ISLANDS")));
	if (getenv("PAD_OPENALL"))  // 0.29.1: a shield, as Rigid.cpp asks it: a hole may open on nothing
		ask.openAll = true;
	if (const char* e = getenv("PAD_ENERGY"))  // 0.29.1: stronger blows
		for (auto& h : ask.hits)
			h.energy *= static_cast<float>(std::atof(e));
	// 0.30.3: PAD_CHEST: the front right half of the breastplate gone, as Cut.cpp does in ruins (about the same rule); "old": the lent body was not added
	// there when the armour has a skin of its own; "new": added but where that skin is
	const char* chest = getenv("PAD_CHEST");
	const auto  Chest = [](const D3& m, double top, double more) {
		const double s = m.x, z = m.z - top, wave = 1.6 * std::sin(m.z * 0.55) + 0.8 * std::sin(m.z * 1.9) - more;
		return m.y > -1.0 - more && z < -10.0 + more && z > -42.0 - more && s > wave && s < 15.0 + 2.0 * more;
	};
	double top = -1e9;
	for (auto& p : ask.parts)
		for (auto& q : p.src->pos)
			top = (std::max)(top, q.z);
	if (chest)
		for (auto& p : ask.parts)
			if (!p.src->skin) {
				p.removed.assign(p.src->mesh.tris.size(), 0);
				for (std::size_t t = 0; t < p.removed.size(); ++t) {
					const auto& T = p.src->mesh.tris[t];
					p.removed[t] = Chest((p.src->pos[T[0]] + p.src->pos[T[1]] + p.src->pos[T[2]]) * (1.0 / 3), top, 0.0);
				}
			}
	auto answer = Local::Work(ask, Load, {});
	if (chest && ask.body && std::string_view(chest) == "new") {
		HairFit::Surface own;
		for (auto& p : ask.parts)
			if (p.src->skin) {
				std::vector<HairFit::V>   at;
				std::vector<HairFit::Tri> tris;
				for (auto& q : p.src->pos)
					at.push_back({ static_cast<float>(q.x), static_cast<float>(q.y), static_cast<float>(q.z) });
				for (auto& t : p.src->mesh.tris)
					tris.push_back({ static_cast<std::uint16_t>(t[0]), static_cast<std::uint16_t>(t[1]), static_cast<std::uint16_t>(t[2]) });
				own.Add(at, tris);
			}
		own.Build();
		auto over = Local::OverOwnSkin(own, *ask.body);
		Local::Overlap(over, *ask.body, 4);
		answer.show.resize(ask.body->tris.size(), 0);
		std::size_t in = 0, added = 0;
		for (std::size_t t = 0; t < ask.body->tris.size(); ++t) {
			const auto& T = ask.body->tris[t];
			if (!Chest((D3(ask.body->pos[T[0]]) + D3(ask.body->pos[T[1]]) + D3(ask.body->pos[T[2]])) * (1.0 / 3), top, 1.5))
				continue;
			++in;
			if (t >= over.size() || !over[t])
				answer.show[t] = 1, ++added;
		}
		std::fprintf(stderr, "chest: %zu triangles of the body there, %zu not over the armour's own skin\n", in, added);
	}

		holes += static_cast<int>(answer.holes.size()), lastEnergy = energy;
	const float wear = weapon ? (std::min)(1.0f, 0.06f * static_cast<float>(count)) : 0.0f;
	for (std::size_t i = 0; i < ask.parts.size(); ++i) {
		const auto& s = piece.shapes[static_cast<std::size_t>(from[i])];
		const auto& o = answer.parts[i];
		const auto& m = o.touched ? o.r.mesh : ask.parts[i].src->mesh;
		std::vector<float> d(4 * (3 + 3 * 32), 0.0f);
		int                n = 0;
		auto               put = [&](const D3& p, double r, const D3& a, double st, const D3& nr, int k) {
            const double v[12]{ p.x, p.y, p.z, r, a.x, a.y, a.z, st, nr.x, nr.y, nr.z, static_cast<double>(k) };
            for (int q = 0; q < 12; ++q)
                d[static_cast<std::size_t>(4 * (3 + 3 * n) + q)] = static_cast<float>(v[q]);
            ++n;
		};
		std::vector<const Damage::Site*> order;
		if (o.touched)
			for (auto& site : o.r.sites)
				if (!site.marks.empty())
					order.push_back(&site);
		std::ranges::sort(order, [](auto* a, auto* b) { return a->lastHit > b->lastHit; });
		const int spells = i < answer.spells.size() ? static_cast<int>(answer.spells[i].size()) : 0, room = 32 - (std::min)(spells, 12);
		for (std::size_t back = 0; back < 12 && n < room; ++back)
			for (auto* site : order)
				if (site->marks.size() > back && n < room) {
					const auto& k = site->marks[site->marks.size() - 1 - back];
					const bool  soft = site->material != Material::kMetal && site->material != Material::kMail && site->material != Material::kWood && site->material != Material::kBone;
					put(k.pos, 7.0 * std::clamp(0.80f + 0.15f * k.energy, 0.7f, 1.5f), k.along, std::clamp(0.50f + 0.40f * k.energy, 0.4f, 1.0f), site->normal, (k.weapon <= 3 ? k.weapon : 0) + (soft ? 4 : 0));
				}
		for (int k = 0; k < spells && n < 32; ++k) {
			const auto& t = answer.spells[i][static_cast<std::size_t>(k)];
			put(t.pos, std::clamp(4.2f + 2.2f * std::sqrt(t.energy), 4.0f, 11.0f), D3(1, 0, 0), std::clamp(0.60f + 0.25f * t.energy, 0.6f, 1.0f), t.normal, 4 + t.element);
		}
		marks += n;
		d[0] = getenv("PAD_WORN") ? static_cast<float>(std::atof(getenv("PAD_WORN"))) : weapon ? (std::max)(wear, 0.001f) : 0.0f, d[1] = static_cast<float>(cls) + (getenv("PAD_GRADE") ? 0.03f * static_cast<float>(std::atoi(getenv("PAD_GRADE"))) : 0.0f), d[2] = 91.3f, d[3] = static_cast<float>(n);
		d[4] = 0.35f, d[5] = 1.1f, d[6] = 2.4f, d[7] = 0.6f;
		if (cls == 0 && (kind == "acid" || kind == "poison"))
			d[8] = (std::min)(0.8f, 0.10f + 0.01f * energy * static_cast<float>(count));
		auto tris = m.tris;
		if (chest && !o.touched && !ask.parts[i].removed.empty()) {
			std::size_t k = 0;
			for (std::size_t t = 0; t < tris.size(); ++t)
				if (!ask.parts[i].removed[t])
					tris[k++] = tris[t];
			tris.resize(k);
		}
		const auto at = Damage::Positions(m);
		if (side)
			std::erase_if(tris, [&](auto& x) { return (at[x[0]].x + at[x[1]].x + at[x[2]].x) * side < 0; });
		draw(m, tris, at, s, s.skin, d);
		Wear_(at, tris, -sink);
	}
	if (ask.body && !answer.show.empty())
		for (auto& s : piece.shapes)
			if (s.name == "NAKED BODY") {
				Damage::Mesh m;
				m.stride = s.stride, m.desc = s.desc, m.raw = s.raw;
				std::vector<std::array<std::uint32_t, 3>> t;
				for (std::size_t k = 0; k < answer.show.size(); ++k)
					if (answer.show[k])
						t.push_back({ s.tris[k][0], s.tris[k][1], s.tris[k][2] });
				shown += t.size();
				nude = &s;
				auto p = Damage::Positions(m);
				for (std::size_t v = 0; v < answer.sunk.size(); ++v)
					p[v] = p[v] + D3(answer.sunk[v]);
				for (auto& q : p)
					q.z += sink;
				draw(m, t, p, s, true, std::vector<float>(16, 0.0f));
			}
		for (auto& p : ask.parts)
			made += p.src->skin ? "" : p.src->name + ": " + p.src->madeOf + "; ";
	}
	if (nude && pieces.size() > 1) {
		// the forearm and the calf of the sides gone, where nothing covers them
		Damage::Mesh m;
		m.stride = nude->stride, m.desc = nude->desc, m.raw = nude->raw;
		const auto p = Damage::Positions(m);
		worn.Build();
		std::vector<D3> way(p.size());
		for (auto& q : nude->tris) {
			const D3 f = (p[q[1]] - p[q[0]]).Cross(p[q[2]] - p[q[0]]);
			for (auto v : q)
				way[v] = way[v] + f;
		}
		std::vector<std::array<std::uint32_t, 3>> x;
		for (auto& q : nude->tris) {
			const D3 c = (p[q[0]] + p[q[1]] + p[q[2]]) * (1.0 / 3);
			bool     gone = false;
			for (auto& one_ : pieces) {
				const int left = one_.kind.find("LEFT") != std::string::npos ? -1 : one_.kind.find("RIGHT") != std::string::npos ? 1 : 0;
				if (left && c.x * left < 0)
					gone = gone || (one_.kind.find("hands") != std::string::npos ? std::fabs(c.x) > 19.0 && c.z > 55.0 : c.z < 46.0);
			}
			if (!gone)
				continue;
			const bool covered = std::ranges::all_of(q, [&](auto v) {
				const D3 u = Damage::Detail::Unit(way[v]), o = p[v] - u * 0.8;
				return worn.Nearest({ static_cast<float>(o.x), static_cast<float>(o.y), static_cast<float>(o.z) }, { static_cast<float>(u.x), static_cast<float>(u.y), static_cast<float>(u.z) }, 0.0f, 6.0f) < 6.0f;
			});
			if (!covered)
				x.push_back({ q[0], q[1], q[2] });
		}
		draw(m, x, p, *nude, true, std::vector<float>(16, 0.0f));
		std::printf("limbs: %zu triangles\n", x.size());
	}
	ctx->CopyResource(rd, rt);
	D3D11_MAPPED_SUBRESOURCE mp{};
	ctx->Map(rd, 0, D3D11_MAP_READ, 0, &mp);
	std::vector<std::uint8_t> out(S * S * 3);
	for (UINT y = 0; y < S; ++y)
		for (UINT x = 0; x < S; ++x)
			for (UINT k = 0; k < 3; ++k)
				out[(y * S + x) * 3 + k] = static_cast<std::uint8_t*>(mp.pData)[y * mp.RowPitch + x * 4 + k];
	std::ofstream f(argv[3], std::ios::binary);
	f << "P6 " << S << " " << S << " 255\n";
	f.write(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
	if (getenv("PAD_GPU"))
		std::printf("card: %.3f ms without the marks, %.3f ms with them, %u x %u\n", g_ms[0], g_ms[1], S, S);
	std::printf("%s x%d: energy %.1f, %d marks, %d holes, %.1f %% off, body %zu | %s\n", kind.c_str(), count, lastEnergy, marks, holes, 0.0f, shown, made.c_str());
	return 0;
}
