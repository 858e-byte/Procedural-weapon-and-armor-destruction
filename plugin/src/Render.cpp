// Procedural Armor Destruction - per-draw wear data for the Lighting shader (texture slot t121)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// After BSLightingShader::SetupGeometry has set a draw up, a damaged armour piece gets its data in a small typed buffer
// (float4 x kFloat4s) bound to pixel shader slot t121; on the next other draw the slot gets back what it held (none with
// Community Shaders), so the shader reads 0 there and does nothing. Community Shaders 1.9.1, 2.0.6 and Lite use texture slots up to t100: t121 is free. Bottled Shaders uses
// t120 and t121 for its landscape seams (0.27.6): what was there is given back after ours, never emptied.
#include "Render.h"

#include "Noise.h"
#include "Settings.h"
#include "Vr.h"
#include "ShaderHook.h"

namespace PAD::Render
{
	namespace
	{
		std::atomic<std::shared_ptr<const Snapshot>> g_snapshot;

		ID3D11Buffer*             g_buffer = nullptr;
		ID3D11ShaderResourceView* g_srv = nullptr;
		ID3D11ShaderResourceView* g_noise = nullptr;  // 0.25.0: the random numbers the shader reads (Noise.h)
		bool                      g_d3dFailed = false;
		bool                      g_bound = false;  // render thread only
		ID3D11ShaderResourceView* g_before[2]{};  // 0.27.6: what t120 and t121 held before ours (render thread only)

		std::atomic<std::uint64_t> g_markedDraws{ 0 }, g_allDraws{ 0 };
		void (*g_refreshTask)() = nullptr;
		std::atomic<bool> g_refreshWanted{ false };  // 0.27.8: the check was put off: asked again within a quarter of a second
		std::chrono::steady_clock::time_point g_lastRefresh{};

		bool EnsureBuffer()
		{
			if (g_srv)
				return true;
			if (g_d3dFailed)
				return false;
			auto device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device)
				return false;
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = sizeof(WearData);
			desc.Usage = D3D11_USAGE_DYNAMIC;
			desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			if (FAILED(device->CreateBuffer(&desc, nullptr, &g_buffer))) {
				g_d3dFailed = true;
			} else {
				D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
				sd.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
				sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
				sd.Buffer.FirstElement = 0;
				sd.Buffer.NumElements = kFloat4s;
				if (FAILED(device->CreateShaderResourceView(g_buffer, &sd, &g_srv)))
					g_d3dFailed = true;
				const auto               table = Noise::Table();
				D3D11_TEXTURE3D_DESC     nd{ Noise::kSize, Noise::kSize, Noise::kSize, 1, DXGI_FORMAT_R16G16B16A16_UNORM, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
				D3D11_SUBRESOURCE_DATA   init{ table.data(), Noise::kSize * 8, Noise::kSize * Noise::kSize * 8 };
				ID3D11Texture3D*          noise = nullptr;
				if (FAILED(device->CreateTexture3D(&nd, &init, &noise)) || FAILED(device->CreateShaderResourceView(noise, nullptr, &g_noise)))
					g_d3dFailed = true;
				if (noise)
					noise->Release();
			}
			logger::info("render: wear buffer {}", g_d3dFailed ? "FAILED" : "ok");
			return !g_d3dFailed;
		}

		ID3D11DeviceContext* Context()
		{
			auto rd = RE::BSGraphics::Renderer::GetRendererDataSingleton();
			return rd ? reinterpret_cast<ID3D11DeviceContext*>(rd->context) : nullptr;
		}

		void AskRefresh()  // by one thread only: the render thread's hook, or the game's when there is none
		{
			const auto now = std::chrono::steady_clock::now();
			if (now - g_lastRefresh > 1s || (g_refreshWanted.load(std::memory_order_relaxed) && now - g_lastRefresh > 250ms)) {
				g_lastRefresh = now;
				g_refreshWanted.store(false, std::memory_order_relaxed);
				if (g_refreshTask)
					if (auto tasks = SKSE::GetTaskInterface())
						tasks->AddTask(g_refreshTask);
			}
		}
		bool g_hooked = false;

		struct SetupGeometryHook
		{
			static void thunk(RE::BSShader* a_this, RE::BSRenderPass* a_pass, std::uint32_t a_flags)
			{
				func(a_this, a_pass, a_flags);

				AskRefresh();

				auto ctx = Context();
				if (!ctx || !EnsureBuffer())
					return;
				g_allDraws.fetch_add(1, std::memory_order_relaxed);
				const WearData* data = nullptr;
				if (a_pass && a_pass->geometry && !ShaderHook::CacheKept()) {
					auto snap = g_snapshot.load(std::memory_order_acquire);
					if (snap && !snap->map.empty())
						if (auto it = snap->map.find(a_pass->geometry); it != snap->map.end())
							data = &it->second;
				}
				if (data) {
					D3D11_MAPPED_SUBRESOURCE ms{};
					if (SUCCEEDED(ctx->Map(g_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &ms))) {
						std::memcpy(ms.pData, data->data(), sizeof(WearData));
						ctx->Unmap(g_buffer, 0);
						ID3D11ShaderResourceView* both[2]{ g_noise, g_srv };
						if (!g_bound)  // 0.27.6: kept, to be given back (another shader pack may use these slots: Bottled Shaders, its landscape seams)
							ctx->PSGetShaderResources(kNoiseSlot, 2, g_before);
						ctx->PSSetShaderResources(kNoiseSlot, 2, both);
						g_bound = true;
						g_markedDraws.fetch_add(1, std::memory_order_relaxed);
						return;
					}
				}
				if (g_bound) {
					// 0.27.6: what was there is given back, where ours still is (if the shader pack bound its own since, it stays)
					ID3D11ShaderResourceView* held[2]{};
					ctx->PSGetShaderResources(kNoiseSlot, 2, held);
					if (held[0] == g_noise)
						ctx->PSSetShaderResources(kNoiseSlot, 1, &g_before[0]);
					if (held[1] == g_srv)
						ctx->PSSetShaderResources(kSlot, 1, &g_before[1]);
					for (auto*& v : held)
						if (v)
							v->Release(), v = nullptr;
					for (auto*& v : g_before)
						if (v)
							v->Release(), v = nullptr;
					g_bound = false;
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void Publish(std::shared_ptr<const Snapshot> a_snapshot) { g_snapshot.store(std::move(a_snapshot), std::memory_order_release); }

	void SetRefreshTask(void (*a_task)()) { g_refreshTask = a_task; }

	void RequestRefresh() { g_refreshWanted.store(true, std::memory_order_relaxed); }

	void TickUnhooked()
	{
		if (!g_hooked)
			AskRefresh();
	}

	void InstallHooks()
	{
		if (Vr::Is() && !Settings::Get().shaderInject) {
			logger::info("render: the game's drawing is left alone (marks off): the pieces are looked at again from the player's update");
			return;
		}
		g_hooked = true;
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BSLightingShader[0] };
		SetupGeometryHook::func = vtbl.write_vfunc(0x6, SetupGeometryHook::thunk);
		logger::info("render: BSLightingShader::SetupGeometry hooked");
	}

	void LogStats()
	{
		logger::info("render: draws with marks {} of {}", g_markedDraws.exchange(0), g_allDraws.exchange(0));
	}
}
