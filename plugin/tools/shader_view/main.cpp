// Procedural Armor Destruction - the wear shader drawn out of the game (0.23.0): shaders\PAD\Wear.hlsli on flat plates of steel, leather and cloth,
// one column for each thing that can strike them. Usage: shader_view <folder of PAD\> <out.ppm>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/Noise.h"

#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3dcompiler.lib")

static const char* kMain = R"(
SamplerState SampColorSampler : register(s0);
#include "Wear.hlsli"
cbuffer C : register(b0) { float4 kind; };
void VS(uint id : SV_VertexID, out float4 p : SV_Position, out float2 uv : TEXCOORD) { uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }
float4 PS(float4 sp : SV_Position, float2 uv : TEXCOORD) : SV_Target
{
	float3 mp = float3((uv.x - 0.5) * 24.0, 0.0, (0.5 - uv.y) * 24.0);
	float g = PAD_Fbm(mp * 1.7) * 0.10;
	float4 base = float4(kind.x < 0.5 ? float3(0.20, 0.20, 0.21) + g : kind.x < 1.5 ? float3(0.17, 0.10, 0.06) + g * 0.5 : float3(0.22, 0.08, 0.07) + g * 0.5, 1);
	float4 n = float4(0.5, 0.5, 1.0, kind.x < 0.5 ? 0.6 : 0.15);
	PAD_Apply(mp, uv, base, n);
	float3 N = normalize(n.xyz * 2 - 1), L = normalize(float3(-0.5, 0.55, 0.75)), H = normalize(L + float3(0, 0, 1));
	float3 c = base.rgb * (0.35 + 1.3 * saturate(dot(N, L))) + n.a * 0.45 * pow(saturate(dot(N, H)), 24.0);
	return float4(pow(saturate(c), 1.0 / 2.2), 1);
}
)";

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

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	ID3D11Device*        dev = nullptr;
	ID3D11DeviceContext* ctx = nullptr;
	if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, &ctx)))
		return 3;
	Inc inc;
	inc.dir = argv[1];
	auto compile = [&](const char* a_entry, const char* a_as) {
		ID3DBlob *b = nullptr, *e = nullptr;
		if (FAILED(D3DCompile(kMain, strlen(kMain), "main", nullptr, &inc, a_entry, a_as, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &e)))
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
	{  // what Render.cpp gives the shader too: the table of random numbers (0.25.0), and the sampler the game has there
		using namespace PAD;
		const auto                table = Noise::Table();
		D3D11_TEXTURE3D_DESC      nd{ Noise::kSize, Noise::kSize, Noise::kSize, 1, DXGI_FORMAT_R16G16B16A16_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
		D3D11_SUBRESOURCE_DATA    sd{ table.data(), Noise::kSize * 8, Noise::kSize * Noise::kSize * 8 };
		ID3D11Texture3D*          t = nullptr;
		ID3D11ShaderResourceView* v = nullptr;
		D3D11_SAMPLER_DESC        sm{ D3D11_FILTER_ANISOTROPIC, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, 0, 8, D3D11_COMPARISON_NEVER, {}, 0, D3D11_FLOAT32_MAX };
		ID3D11SamplerState*       ss = nullptr;
		dev->CreateTexture3D(&nd, &sd, &t), dev->CreateShaderResourceView(t, nullptr, &v), dev->CreateSamplerState(&sm, &ss);
		ctx->PSSetShaderResources(120, 1, &v), ctx->PSSetSamplers(0, 1, &ss);
	}
	constexpr UINT       S = 300, cols = 10, rows = 6;  // 0.24.0: the last three rows: each matter more worn, other blows
	D3D11_TEXTURE2D_DESC td{ S, S, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
	ID3D11Texture2D *    rt = nullptr, *rd = nullptr;
	dev->CreateTexture2D(&td, nullptr, &rt);
	td.Usage = D3D11_USAGE_STAGING, td.BindFlags = 0, td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	dev->CreateTexture2D(&td, nullptr, &rd);
	ID3D11RenderTargetView* rtv = nullptr;
	dev->CreateRenderTargetView(rt, nullptr, &rtv);
	std::vector<unsigned char> out(S * cols * S * rows * 3);
	const float                kindsOf[2][cols]{ { -1, 1, 2, 3, 8, 9, 10, 11, 12, -2 }, { 1, 1, 1, 1, 2, 2, 2, 3, -2, -3 } };  // whole; blunt, blade, point; fire, frost, lightning, acid, decay; worn without a mark
	for (UINT row = 0; row < rows; ++row)
		for (UINT col = 0; col < cols; ++col) {
			float d[51 * 4]{};
			auto  put = [&](int i, float x, float z, float r, float ax, float az, float st, float k) {
                float* f = d + 4 * (3 + 3 * i);
                f[0] = x, f[2] = z, f[3] = r, f[4] = ax, f[6] = az, f[7] = st, f[9] = -1, f[11] = k;
			};
			const float k = kindsOf[row / 3][col], mat = static_cast<float>(row % 3), soft = mat > 0.5f && k < 4 ? 4.0f : 0.0f;
			const float dx = row > 2 ? 0.37f * static_cast<float>(col) : 0.0f;  // another place, another print
			int         n = 0;
			if (k > 0) {
				const float r = k > 4 ? 6.5f : 7.0f;
				put(n++, -3.5f + dx, 3.5f, r, 0.8f, 0.6f, 0.9f, k + soft);
				put(n++, 5.0f - dx, -4.0f, r * 0.8f, -0.3f, 0.95f, 0.75f, k + soft);
			}
			d[0] = k == -1 ? 0.001f : k == -2 ? 0.7f : k == -3 ? 1.0f : 0.25f, d[1] = mat, d[2] = 3.7f, d[3] = static_cast<float>(n);
			d[4] = 0.35f, d[5] = 1.1f, d[6] = 2.4f, d[7] = 0.6f;  // the INI's own values
			D3D11_BUFFER_DESC      bd{ sizeof(d), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0, 0 };
			D3D11_SUBRESOURCE_DATA sd{ d, 0, 0 };
			ID3D11Buffer *         buf = nullptr, *cb = nullptr;
			dev->CreateBuffer(&bd, &sd, &buf);
			D3D11_SHADER_RESOURCE_VIEW_DESC vd{};
			vd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, vd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER, vd.Buffer.NumElements = 51;
			ID3D11ShaderResourceView* srv = nullptr;
			dev->CreateShaderResourceView(buf, &vd, &srv);
			float kind[4]{ mat };
			bd = { 16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 }, sd.pSysMem = kind;
			dev->CreateBuffer(&bd, &sd, &cb);
			D3D11_VIEWPORT vp{ 0, 0, S, S, 0, 1 };
			ctx->RSSetViewports(1, &vp);
			ctx->OMSetRenderTargets(1, &rtv, nullptr);
			ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			ctx->VSSetShader(vs, nullptr, 0), ctx->PSSetShader(ps, nullptr, 0);
			ctx->PSSetShaderResources(121, 1, &srv), ctx->PSSetConstantBuffers(0, 1, &cb);
			ctx->Draw(3, 0);
			ctx->CopyResource(rd, rt);
			D3D11_MAPPED_SUBRESOURCE m{};
			ctx->Map(rd, 0, D3D11_MAP_READ, 0, &m);
			for (UINT y = 0; y < S; ++y)
				for (UINT x = 0; x < S; ++x)
					for (int c = 0; c < 3; ++c)
						out[((row * S + y) * S * cols + col * S + x) * 3 + static_cast<UINT>(c)] = static_cast<unsigned char*>(m.pData)[y * m.RowPitch + x * 4 + static_cast<UINT>(c)];
			ctx->Unmap(rd, 0);
			srv->Release(), buf->Release(), cb->Release();
		}
	std::ofstream f(argv[2], std::ios::binary);
	f << "P6 " << S * cols << " " << S * rows << " 255\n";
	f.write(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
	std::puts("ALL OK");
}
