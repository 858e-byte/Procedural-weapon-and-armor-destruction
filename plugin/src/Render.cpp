// Procedural Armor Destruction, ENB edition - the wear marks on worn pieces and weapons, through their own textures
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Community Shaders edition gives each draw a list of numbers that its code, put into Lighting.hlsl, turns into marks. ENB has no such
// door. Here the same numbers and the same code (shaders\PAD\Wear.hlsli, not changed) draw the marks once into copies of the piece's own
// textures (MarkCore.h), and each draw of that piece gets the copies in place of its own: colour (t0), normal map (t1), mask of the
// reflections (t5). ENB then draws the piece as any other. Same interface as the other edition: Wear.cpp and Weapons.cpp are the same files.
//
// Threads: Publish, on the main thread, says what is needed and makes the textures (the device only); the drawing is queued and done on the
// render thread, on the game's own context, its state put back after. Never a deferred context: ENB wraps the game's Direct3D, and playing
// one crashed the game in ENB's d3d11.dll (Combat Scars ENB 0.2.0 and 0.2.1). The meshes are unfolded on a thread aside.
#include "Render.h"

#include "Cut.h"
#include "MarkCore.h"
#include "Noise.h"
#include "Rule.h"
#include "Settings.h"

#include <fstream>
#include <future>
#include <mutex>

namespace PAD::Rigid
{
	RE::BSTriShape* OriginalOf(const RE::BSGeometry* a_shown);  // Rigid.h (its WeaponCore.h and Noise.h do not go together)
}

namespace PAD::Render
{
	namespace
	{
		using Marks::ComPtr;
		using Clock = std::chrono::steady_clock;
		static_assert(std::is_same_v<WearData, Marks::Data>);

		constexpr std::array<std::uint32_t, 3> kSlots{ 0, 1, 5 };  // colour, normal, mask of the reflections (BSLightingShader)

		struct Shown
		{
			std::shared_ptr<const Marks::Merged> now, before;  // before: until now has been drawn
		};
		struct Drawn  // what the render thread reads
		{
			std::unordered_map<const RE::BSGeometry*, Shown> map;
			std::shared_ptr<const Snapshot>                  from;  // keeps the geometries
		};
		std::atomic<std::shared_ptr<const Drawn>> g_drawn;

		Marks::Merger     g_merger;
		std::atomic<bool> g_failed{ false };

		std::mutex              g_lock;
		std::deque<std::shared_ptr<Marks::Job>> g_due;  // what is to be drawn, in order
		std::atomic<bool>       g_some{ false };

		struct Swap  // render thread only: what is in the renderer's record in place of the piece's own; both kept alive
		{
			ComPtr<ID3D11ShaderResourceView> ours, own;
		};
		Swap              g_swap[3];
		Clock::time_point g_lastJob{}, g_lastRefresh{};

		std::atomic<std::uint64_t> g_markedDraws{ 0 }, g_allDraws{ 0 }, g_swapped[3]{}, g_foreign[3]{};
		std::atomic<int>           g_painted{ 0 }, g_paintFailed{ 0 };
		void (*g_refreshTask)() = nullptr;
		std::atomic<bool> g_refreshWanted{ false };

		ID3D11DeviceContext* Context()
		{
			auto rd = RE::BSGraphics::Renderer::GetRendererDataSingleton();
			return rd ? reinterpret_cast<ID3D11DeviceContext*>(rd->context) : nullptr;
		}

		// ---------------------------------------------------------------- the meshes, unfolded aside (main thread but for Unfold)
		struct Mesh
		{
			RE::NiPointer<RE::NiObject>          keep;  // what it was read from: its address is the key
			std::shared_ptr<const Marks::Loaded> loaded;
			bool                                 failed = false;
			Clock::time_point                    used{};
		};
		std::unordered_map<const void*, Mesh> g_meshes;

		std::mutex                                              g_asideLock;
		std::deque<std::pair<const void*, Marks::Shape>>        g_ask;
		std::vector<std::pair<const void*, Marks::Unfolded>>    g_answer;
		std::future<void>                                       g_aside;

		void Aside()
		{
			for (;;) {
				std::pair<const void*, Marks::Shape> one;
				{
					std::scoped_lock l(g_asideLock);
					if (g_ask.empty())
						return;
					one = std::move(g_ask.front());
					g_ask.pop_front();
				}
				auto u = Marks::Unfold(one.second);
				{
					std::scoped_lock l(g_asideLock);
					g_answer.emplace_back(one.first, std::move(u));
				}
				RequestRefresh();
			}
		}

		bool ReadVertices(const std::uint8_t* a_raw, RE::BSGraphics::VertexDesc a_desc, std::uint32_t a_n, const RE::BSShaderMaterial* a_mat, Marks::Shape& o)
		{
			const std::uint32_t stride = a_desc.GetSize(), p = a_desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION), t = a_desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_TEXCOORD0);
			if (!a_raw || !a_n || a_n > 65535 || !a_desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || !a_desc.HasFlag(RE::BSGraphics::Vertex::VF_UV) || !stride || stride > 256 ||
				p + Rule::kPositionBytes > stride || t + 4 > stride)
				return false;
			const auto &off = a_mat->texCoordOffset[0], &scale = a_mat->texCoordScale[0];
			o.pos.resize(a_n), o.uv.resize(a_n);
			for (std::uint32_t v = 0; v < a_n; ++v) {
				const auto*   at = a_raw + static_cast<std::size_t>(v) * stride;
				const auto    x = Rule::ReadPosition(at + p);
				std::uint16_t h[2];
				std::memcpy(h, at + t, 4);
				if (!Rule::IsSanePosition(x))
					return false;
				o.pos[v] = { static_cast<float>(x.x), static_cast<float>(x.y), static_cast<float>(x.z) };
				o.uv[v] = { Rule::HalfToFloat(h[0]) * scale.x + off.x, Rule::HalfToFloat(h[1]) * scale.y + off.y };
			}
			return true;
		}

		// the whole shape, as it was before anything came off it (what is missing is not drawn: its place on the texture does not matter),
		// so that it is unfolded once and not at each blow. Null: not to be read
		RE::NiPointer<RE::NiObject> SourceOf(RE::BSGeometry* a_g, const RE::BSShaderMaterial* a_mat, bool a_read, Marks::Shape& o)
		{
			auto& rd = a_g->GetGeometryRuntimeData();
			if (auto* skin = rd.skinInstance.get()) {
				auto* parts = Cut::OriginalOf(a_g);
				if (!parts)
					parts = skin->skinPartition.get();
				if (!parts || !parts->numPartitions || parts->numPartitions > 64)
					return nullptr;
				RE::NiPointer<RE::NiObject> keep(parts);
				if (!a_read)
					return keep;
				if (!parts->partitions[0].buffData || !ReadVertices(parts->partitions[0].buffData->rawVertexData, parts->partitions[0].buffData->vertexDesc, parts->vertexCount, a_mat, o))
					return nullptr;
				for (std::uint32_t j = 0; j < parts->numPartitions; ++j) {
					const auto& p = parts->partitions[j];
					if (p.strips || !p.buffData || !p.buffData->rawIndexData)
						return nullptr;
					for (std::uint32_t t = 0; t < p.triangles; ++t)
						o.tris.push_back({ p.buffData->rawIndexData[3 * t], p.buffData->rawIndexData[3 * t + 1], p.buffData->rawIndexData[3 * t + 2] });
				}
				return keep;
			}
			auto* whole = Rigid::OriginalOf(a_g);
			auto* s = netimmerse_cast<RE::BSTriShape*>(whole ? static_cast<RE::BSGeometry*>(whole) : a_g);
			auto* list = s ? s->GetGeometryRuntimeData().rendererData : nullptr;
			if (!list || !list->rawIndexData || netimmerse_cast<RE::BSDynamicTriShape*>(a_g))
				return nullptr;
			RE::NiPointer<RE::NiObject> keep(s);
			if (!a_read)
				return keep;
			const auto& n = s->GetTrishapeRuntimeData();
			if (!ReadVertices(list->rawVertexData, list->vertexDesc, n.vertexCount, a_mat, o))
				return nullptr;
			for (std::uint32_t t = 0; t < n.triangleCount; ++t)
				o.tris.push_back({ list->rawIndexData[3 * t], list->rawIndexData[3 * t + 1], list->rawIndexData[3 * t + 2] });
			return keep;
		}

		Mesh* MeshOf(RE::BSGeometry* a_g, const RE::BSShaderMaterial* a_mat, Clock::time_point a_now)
		{
			Marks::Shape none;
			const auto   from = SourceOf(a_g, a_mat, false, none);
			if (!from)
				return nullptr;
			auto [it, fresh] = g_meshes.try_emplace(from.get());
			auto& m = it->second;
			m.used = a_now;
			if (fresh) {
				m.keep = from;
				Marks::Shape s;
				if (!SourceOf(a_g, a_mat, true, s)) {
					m.failed = true;
					logger::info("render: '{}' cannot be unfolded (its lists are not as expected): no marks on it", a_g->name.c_str());
				} else {
					std::scoped_lock l(g_asideLock);
					g_ask.emplace_back(from.get(), std::move(s));
				}
			}
			return &m;
		}

		void Unfolded()
		{
			std::vector<std::pair<const void*, Marks::Unfolded>> got;
			bool                                                 more = false;
			{
				std::scoped_lock l(g_asideLock);
				got.swap(g_answer);
				more = !g_ask.empty();
			}
			for (auto& [key, u] : got)
				if (auto it = g_meshes.find(key); it != g_meshes.end()) {
					it->second.loaded = g_merger.Load(std::move(u));
					it->second.failed = !it->second.loaded;
				}
			if (more && (!g_aside.valid() || g_aside.wait_for(0s) == std::future_status::ready))
				g_aside = std::async(std::launch::async, Aside);
		}

		// ---------------------------------------------------------------- one set of copies per person, textures and state (main thread)
		// two people of one armour share its textures: each has copies. The shapes of one piece that share a texture share its copy
		using Key = std::tuple<const void*, const void*, const void*, const void*, float, const void*>;  // whose; colour, normal, mask; the piece's own number; a rigid one's node
		struct Group
		{
			std::shared_ptr<Marks::Merged> now, before;
			std::vector<std::pair<std::shared_ptr<const Marks::Loaded>, Marks::Data>> parts;  // what was painted
			Clock::time_point              painted{}, seen{};
		};
		std::map<Key, Group> g_groups;

		struct Want
		{
			Key                                                   key;
			Marks::Sources                                        from;
			std::vector<std::pair<RE::BSGeometry*, const WearData*>> shapes;
			const RE::BSShaderMaterial*                           material = nullptr;
			int                                                   rank = 2;  // 0 the player, 1 a follower, 2 others
			bool                                                  has = false;
			float                                                 far_ = 0.0f;
		};

		ID3D11ShaderResourceView* ViewOf(const RE::NiPointer<RE::NiSourceTexture>& a_t)
		{
			return a_t && a_t->rendererTexture ? reinterpret_cast<ID3D11ShaderResourceView*>(reinterpret_cast<RE::NiTexture::RendererData*>(a_t->rendererTexture)->resourceView) : nullptr;
		}

		// a material made by the game itself (as Cut.cpp): another mod's own objects may hold other things in the same places
		bool IsGameMaterial(const RE::BSShaderMaterial* a_mat)
		{
			static const auto range = []() {
				const auto base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
				const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
				return std::pair(base, base + nt->OptionalHeader.SizeOfImage);
			}();
			const auto vtable = a_mat ? *reinterpret_cast<const std::uintptr_t*>(a_mat) : 0;
			return vtable >= range.first && vtable < range.second;
		}

		// what a_g is drawn with, or false: not one to mark
		bool TexturesOf(RE::BSGeometry* a_g, Marks::Sources& o, const RE::BSShaderMaterial*& o_mat)
		{
			auto* lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(a_g->GetGeometryRuntimeData().shaderProperty.get());
			if (!lsp || !IsGameMaterial(lsp->material))
				return false;
			auto* m = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
			using F = RE::BSShaderMaterial::Feature;
			const auto f = m->GetFeature();
			if (f == F::kFaceGen || f == F::kFaceGenRGBTint || f == F::kHairTint || f == F::kEye)
				return false;
			if (Cut::DiffuseOf(a_g).find("\\blood\\") != std::string::npos)
				return false;  // the blood laid over a blade by the game
			o.colour = ViewOf(m->diffuseTexture);
			o.normal = ViewOf(m->normalTexture);
			o.modelSpace = lsp->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kModelSpaceNormals);
			if (f == F::kEnvironmentMap && Settings::Get().enbEnvMask)
				o.mask = ViewOf(static_cast<RE::BSLightingShaderMaterialEnvmap*>(m)->envMaskTexture);
			if (!o.normal)
				o.modelSpace = true;  // no normal map of its own to read: the colour only
			o_mat = m;
			return o.colour != nullptr;
		}

		std::vector<Want> Wanted(const Snapshot& a_s)
		{
			auto*                 player = RE::PlayerCharacter::GetSingleton();
			auto*                 first = player ? player->Get3D(true) : nullptr;
			std::map<Key, Want>   all;
			for (auto& [geom, data] : a_s.map) {
				auto* g = const_cast<RE::BSGeometry*>(geom);
				Marks::Sources              t;
				const RE::BSShaderMaterial* mat = nullptr;
				if (!Marks::Shows(data) || !TexturesOf(g, t, mat))
					continue;
				RE::TESObjectREFR* who = g->GetUserData();
				for (const RE::NiAVObject* o = g; !who && first && o; o = o->parent)
					if (o == first)
						who = player;
				const int rank = who && who == player ? 0 : who && who->As<RE::Actor>() && who->As<RE::Actor>()->IsPlayerTeammate() ? 1 : 2;
				const float far_ = rank && player && who ? player->GetPosition().GetDistance(who->GetPosition()) : 0.0f;
				if (rank == 2 && (!Settings::Get().enbOthers || far_ > 3000.0f))
					continue;
				const Key key{ who, t.colour, t.normal, t.mask, data[2], g->GetGeometryRuntimeData().skinInstance ? nullptr : static_cast<const void*>(g->parent) };
				auto&     w = all[key];
				w.key = key, w.from = t, w.material = mat, w.rank = rank, w.far_ = far_;
				w.shapes.emplace_back(g, &data);
			}
			std::vector<Want> out;
			for (auto& [k, w] : all) {
				w.has = g_groups.contains(k);
				std::ranges::sort(w.shapes, {}, [](auto& e) { return e.first; });  // always in the same order
				out.push_back(std::move(w));
			}
			// the player, the followers, then those who have theirs already (or copies would be made again as people come and go), the nearest
			std::ranges::sort(out, {}, [](const Want& w) { return std::tuple(w.rank, !w.has, w.far_); });
			return out;
		}

		std::vector<char> File(const char* a_name)
		{
			std::ifstream in(std::string("Data\\Shaders\\PADENB\\Merge_") + a_name + ".cso", std::ios::binary);
			return std::vector<char>(std::istreambuf_iterator<char>(in), {});
		}

		// ENBSeries' d3d11.dll exports these (its SDK, enbseries.h)
		void TellEnb()
		{
			auto* d3d = GetModuleHandleW(L"d3d11.dll");
			using Get = long (*)();
			const auto version = d3d ? reinterpret_cast<Get>(GetProcAddress(d3d, "ENBGetVersion")) : nullptr;
			const auto sdk = d3d ? reinterpret_cast<Get>(GetProcAddress(d3d, "ENBGetSDKVersion")) : nullptr;
			if (version) {
				const long v = version(), k = sdk ? sdk() : 0;
				logger::info("enb: ENBSeries {}.{:03} found (SDK {}.{:02})", v / 1000, v % 1000, k / 1000, k % 1000);
			} else
				logger::info("enb: no ENBSeries: the marks show the same way, through the pieces' textures");
		}

		void Start()
		{
			auto                             device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			std::array<std::vector<char>, 9> code;
			bool                             files = true;
			for (std::size_t k = 0; k < code.size(); ++k)
				files = !(code[k] = File(Marks::Merger::kCode[k])).empty() && files;
			const bool ok = files && device && g_merger.Start(device, code, Noise::Table(), Noise::kSize);
			g_failed = !ok;
			TellEnb();
			if (ok)
				logger::info("render: the marks' shaders are ready");
			else
				logger::error("render: no marks: {}", !files ? "Data\\Shaders\\PADENB\\Merge_*.cso not found" : !device ? "no Direct3D device" : "the shaders were refused");
		}

		// ---------------------------------------------------------------- render thread
		void PaintDue(ID3D11DeviceContext* a_ctx, Clock::time_point a_now)
		{
			if (!g_some.load(std::memory_order_acquire) || a_now - g_lastJob < 12ms)  // two squares a frame at most: many people hurt at once do not stop the game
				return;
			std::shared_ptr<Marks::Job> job;  // its squares are under the lock, the rest is not changed any more
			std::array<D3D11_RECT, 2>   squares{};
			std::size_t                 n = 0;
			bool                        last = true;
			{
				std::scoped_lock l(g_lock);
				if (!g_due.empty()) {
					job = g_due.front();
					while (n < squares.size() && job->squares.Next(squares[n]))
						++n;
					if (last = !job->squares.Any(); last)
						g_due.pop_front();
				}
				g_some.store(!g_due.empty(), std::memory_order_release);
			}
			if (!n)
				return;
			g_lastJob = a_now;
			const Marks::Saved saved(a_ctx);
			bool               ok = true;
			for (std::size_t k = 0; k < n; ++k)
				ok = g_merger.Draw(a_ctx, *job, squares[k], last && k + 1 == n) && ok;
			if (ok) {
				if (last)
					job->to->drawn.store(true, std::memory_order_release);
				g_painted.fetch_add(static_cast<int>(n), std::memory_order_relaxed);
			} else
				g_paintFailed.fetch_add(1, std::memory_order_relaxed);
		}

		struct SetupGeometryHook
		{
			static void thunk(RE::BSShader* a_this, RE::BSRenderPass* a_pass, std::uint32_t a_flags)
			{
				func(a_this, a_pass, a_flags);

				const auto now = Clock::now();
				if (now - g_lastRefresh > 1s || (g_refreshWanted.load(std::memory_order_relaxed) && now - g_lastRefresh > 250ms)) {
					g_lastRefresh = now;
					g_refreshWanted.store(false, std::memory_order_relaxed);
					if (g_refreshTask)
						if (auto tasks = SKSE::GetTaskInterface())
							tasks->AddTask(g_refreshTask);
				}
				if (auto ctx = Context())
					PaintDue(ctx, now);
				g_allDraws.fetch_add(1, std::memory_order_relaxed);

				std::shared_ptr<const Marks::Merged> m;
				if (a_pass && a_pass->geometry)
					if (auto all = g_drawn.load(std::memory_order_acquire); all && !all->map.empty())
						if (auto it = all->map.find(a_pass->geometry); it != all->map.end()) {
							if (it->second.now && it->second.now->drawn.load(std::memory_order_acquire))
								m = it->second.now;
							else if (it->second.before && it->second.before->drawn.load(std::memory_order_acquire))
								m = it->second.before;
						}
				if (!m && !g_swap[0].ours && !g_swap[1].ours && !g_swap[2].ours)
					return;
				// the renderer's own record of what is bound; it binds from it just before the draw
				auto& state = RE::BSGraphics::RendererShadowState::GetSingleton()->GetRuntimeData();
				for (std::size_t k = 0; k < 3; ++k) {
					auto&      bound = reinterpret_cast<ID3D11ShaderResourceView*&>(state.PSTexture[kSlots[k]]);
					auto&      sw = g_swap[k];
					const bool mine = sw.ours && bound == sw.ours.Get();
					auto*      own = mine ? sw.own.Get() : bound;  // what the game wants there
					auto*      ours = m ? m->copy[k].from.Get() : nullptr;
					if (ours && own == m->source[k].Get()) {
						g_swapped[k].fetch_add(1, std::memory_order_relaxed);
						if (bound != ours) {
							const ComPtr<ID3D11ShaderResourceView> keep(own);
							bound = ours;
							state.PSResourceModifiedBits |= 1u << kSlots[k];
							sw.ours = ours, sw.own = keep;
						}
						continue;
					}
					if (ours)
						g_foreign[k].fetch_add(1, std::memory_order_relaxed);  // another texture is there: it stays
					if (mine) {
						bound = own;
						state.PSResourceModifiedBits |= 1u << kSlots[k];
					}
					if (sw.ours && !mine)
						sw = {};
					else if (mine) {
						// the piece's own is in the record again; both let go at the next draw, once the record has moved on
						sw.ours.Reset();
					}
				}
				if (m)
					g_markedDraws.fetch_add(1, std::memory_order_relaxed);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	bool Failed() { return g_failed.load(std::memory_order_relaxed); }

	void Publish(std::shared_ptr<const Snapshot> a_snapshot)
	{
		const auto& s = Settings::Get();
		if (!s.shaderInject || !g_merger.Ok() || !a_snapshot)
			return;
		const auto start = Clock::now(), now = start;
		Unfolded();
		auto out = std::make_shared<Drawn>();
		out->from = a_snapshot;
		const std::size_t most = static_cast<std::size_t>((std::max)(s.enbMemory, 64)) << 20;
		std::size_t       used = 0, left = 0, waiting = 0;
		int               queued = 0;
		for (auto& w : Wanted(*a_snapshot)) {
			Marks::Plan plan;
			UINT        side = static_cast<UINT>(w.rank == 0 ? s.enbPlayerSide : s.enbOthersSide);
			bool        fits = Marks::PlanOf(w.from, side, plan);
			while (fits && used + plan.bytes > most && side > 256)
				fits = Marks::PlanOf(w.from, side = (std::max)((std::min)(side, (std::max)(plan.width, plan.height)) / 2, 256u), plan);
			if (!fits || used + plan.bytes > most) {
				++left;
				continue;
			}
			used += plan.bytes;
			// its shapes, unfolded
			Marks::Job    job;
			bool          ready = true;
			for (auto& [g, data] : w.shapes) {
				auto* mesh = MeshOf(g, w.material, now);
				if (!mesh || mesh->failed)
					continue;
				if (!mesh->loaded) {
					ready = false;
					continue;
				}
				job.parts.push_back({ mesh->loaded, *data, {} });
			}
			auto& group = g_groups[w.key];
			group.seen = now;
			if (group.before && group.now && group.now->drawn)
				group.before.reset();
			const bool same = group.now && group.now->width == plan.width && group.now->height == plan.height && group.now->bytes == plan.bytes;
			const bool alike = same && std::ranges::equal(group.parts, job.parts, [](auto& a, auto& b) { return a.first == b.mesh; });
			for (std::size_t k = 0; alike && k < job.parts.size(); ++k)
				Marks::Settle(job.parts[k].data, group.parts[k].second);
			if (!ready)
				++waiting;
			else if (!job.parts.empty() && (!alike || !std::ranges::equal(group.parts, job.parts, [](auto& a, auto& b) { return a.second == b.data; }))) {
				if (now - group.painted < (w.rank == 0 ? 240ms : w.rank == 1 ? 1000ms : 1500ms)) {
					if (w.rank == 0)
						RequestRefresh();
				} else {
					for (auto& p : job.parts)
						p.near_ = Marks::Reach(p.mesh->u, p.data, static_cast<float>(s.enbRepeats) + 0.2f);
					if (!same) {
						auto fresh = g_merger.Make(w.from, plan);
						if (!fresh) {
							static std::atomic<int> n{ 0 };
							if (const int i = ++n; i <= 5 || i % 100 == 0)
								logger::warn("render: copies of {} x {} not made (video memory?), {} time(s)", plan.width, plan.height, i);
							group.painted = now;
							continue;
						}
						if (group.now && group.now->drawn)
							group.before = group.now;
						group.now = std::move(fresh);
					}
					job.to = group.now;
					job.squares = Marks::Squares(*group.now, !alike);
					for (std::size_t k = 0; alike && k < job.parts.size(); ++k)
						Marks::Differ(job.parts[k].mesh->u, group.parts[k].second, job.parts[k].data, static_cast<float>(s.enbRepeats) + 0.2f, *group.now, job.squares);
					group.parts.clear();
					for (auto& p : job.parts)
						group.parts.emplace_back(p.mesh, p.data);
					group.painted = now;
					{
						std::scoped_lock l(g_lock);
						for (auto& j : g_due)
							if (j->to == job.to)
								job.squares.Add(j->squares);  // an older one, not all painted yet
						std::erase_if(g_due, [&](const auto& j) { return j->to == job.to; });
						if (job.squares.Any()) {
							auto it = std::make_shared<Marks::Job>(std::move(job));
							w.rank == 0 ? g_due.push_front(std::move(it)) : g_due.push_back(std::move(it));
						}
						g_some.store(!g_due.empty(), std::memory_order_release);
					}
					++queued;
				}
			}
			if (group.now)
				for (auto& [g, data] : w.shapes)
					out->map[g] = { group.now, group.before };
		}
		Unfolded();  // what has just been asked begins now
		std::erase_if(g_groups, [&](const auto& e) { return now - e.second.seen > 5s; });
		std::erase_if(g_meshes, [&](const auto& e) { return now - e.second.used > 60s && (e.second.loaded || e.second.failed); });
		g_drawn.store(std::move(out), std::memory_order_release);

		// for the log: what it takes, when it changes and once a minute at most
		static Clock::time_point said{};
		static std::size_t       saidUsed = 0;
		static float             worst = 0.0f;
		worst = (std::max)(worst, std::chrono::duration<float, std::milli>(Clock::now() - start).count());
		// ENB 0.1.2 (the first test's log ended before the minute): ten seconds after the first squares are painted, once
		static bool toldFirst = false;
		const bool  first = !toldFirst && g_painted.load() > 0;
		if (now - said > (first ? 10s : 60s) && (used != saidUsed || g_painted.load() > 0)) {
			said = now, saidUsed = used, toldFirst = toldFirst || first;
			logger::info("render: {} set(s) of copies, {} MB of {}; {} left out, {} being unfolded, {} asked; {:.1f} ms at most here", g_groups.size(), used >> 20, most >> 20, left, waiting, queued, worst);
			worst = 0.0f;
			LogStats();
		}
	}

	void SetRefreshTask(void (*a_task)()) { g_refreshTask = a_task; }

	void RequestRefresh() { g_refreshWanted.store(true, std::memory_order_relaxed); }

	void InstallHooks()
	{
		if (Settings::Get().shaderInject)
			Start();
		else
			logger::info("render: bShaderInject=0: no marks drawn into the textures");
		// always: the refresh of the wear is counted there
		REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_BSLightingShader[0] };
		SetupGeometryHook::func = vtbl.write_vfunc(0x6, SetupGeometryHook::thunk);
		logger::info("render: BSLightingShader::SetupGeometry hooked");
	}

	void LogStats()
	{
		logger::info("render: draws with marks {} of {}; squares painted {} ({} refused)", g_markedDraws.exchange(0), g_allDraws.exchange(0), g_painted.exchange(0), g_paintFailed.exchange(0));
		// where ours should go in, the game must have put the piece's own texture. Many "others": the slots are not those, or another mod
		// or ENB puts its own there: nothing of ours is shown then
		logger::info("render: slots: colour {} (others {}), normal {} ({}), mask {} ({})", g_swapped[0].exchange(0), g_foreign[0].exchange(0), g_swapped[1].exchange(0), g_foreign[1].exchange(0),
			g_swapped[2].exchange(0), g_foreign[2].exchange(0));
	}
}
