// Procedural Armor Destruction - local damage on models without bones: shields (0.11.0), weapons (0.12.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// A rigid shape shares its vertex lists with every copy of the same model in the world: they are never written to. A clone of
// the shape (its own place and material) is given lists of its own, made by the engine itself (NiObject::CreateDeepCopy), then
// changed: the two exchange their lists, so each list still has one owner and the engine frees it as usual. The clone is shown
// beside the original, which is hidden; a repair takes the clone away and shows the original again.
#include "Rigid.h"

#include "Armor3D.h"
#include "Feel.h"
#include "Local.h"
#include "Piece.h"
#include "Watch.h"
#include "Settings.h"
#include "Split.h"
#include "Grade.h"

namespace PAD::Rigid
{
	namespace
	{
		struct State
		{
			std::uint32_t                               number = 0;
			std::vector<RE::NiPointer<RE::BSTriShape>>  originals;
			std::vector<RE::NiPointer<RE::BSTriShape>>  shown;  // per original; null: the original itself
			std::vector<std::shared_ptr<Local::Source>> sources;
			std::shared_ptr<Local::Memory>              memory = std::make_shared<Local::Memory>();
			std::shared_ptr<Local::Answer>              answer;
			std::uint64_t                               ready = 0, done = 0;
			std::uint32_t                               askedFresh = 0;
			bool                                        busy = false;
			// 0.30.3: 35 models are made at another size, which a node of theirs brings back (the steel war axe 90 times
			// too big, the daedric, dwarven and dragonbone warhammers...): a nick of three units could not be seen on them. A weapon is worked on at
			// the size it is drawn, and what comes out is put back at its own
			float                                       scale = 1.0f;
		};
		std::map<std::tuple<RE::FormID, RE::FormID, int>, State> g_state;  // the last: 1 first person, 2 a weapon in the left hand (0.20.0)
		std::uint32_t                                             g_number = 0;
		// taken away, kept a few seconds: a frame under way may still draw it
		std::deque<std::pair<std::chrono::steady_clock::time_point, RE::NiPointer<RE::BSTriShape>>> g_old;
		std::function<void(RE::FormID, RE::FormID, const RE::NiPoint3&, int)>                       g_fell;

		bool Close(const RE::NiTransform& a, const RE::NiTransform& b)
		{
			if (a.translate.GetDistance(b.translate) > 0.01f || std::fabs(a.scale - b.scale) > 1e-3f)
				return false;
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					if (std::fabs(a.rotate.entry[i][j] - b.rotate.entry[i][j]) > 1e-3f)
						return false;
			return true;
		}

		// the shapes that can be damaged: drawn, rigid, lists readable, all in the same frame (the biggest one's)
		bool IsSheath(const RE::NiAVObject* a_o, const RE::NiAVObject* a_root)
		{
			for (; a_o; a_o = a_o->parent) {
				std::string n = a_o->name.c_str();
				std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				if (n.starts_with("scb") || n.find("scabbard") != std::string::npos || n.find("sheath") != std::string::npos)
					return a_o != a_root;
				if (a_o == a_root)
					break;
			}
			return false;
		}

		// hidden by us, not by the game
		bool HiddenHere(const RE::BSGeometry* a_g)
		{
			for (auto& [key, st] : g_state)
				for (std::size_t i = 0; i < st.originals.size() && i < st.shown.size(); ++i)
					if (st.originals[i].get() == a_g && st.shown[i])
						return true;
			return false;
		}

		std::vector<RE::BSTriShape*> ShapesOf(RE::NiAVObject* a_root)
		{
			std::vector<RE::BSTriShape*> out;
			RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* g) {
				auto* s = netimmerse_cast<RE::BSTriShape*>(g);
				auto& rd = g->GetGeometryRuntimeData();
				if (!s || netimmerse_cast<RE::BSDynamicTriShape*>(g) || g->name == kName || g->name == kOwnBodyName || rd.skinInstance || !rd.rendererData || !rd.rendererData->rawVertexData || !rd.rendererData->rawIndexData ||
					!netimmerse_cast<RE::BSLightingShaderProperty*>(rd.shaderProperty.get()) || Cut::IsCollisionShape(g) || IsSheath(g, a_root) || (g->GetAppCulled() && !HiddenHere(g)))
					return RE::BSVisit::BSVisitControl::kContinue;
				auto                       desc = rd.rendererData->vertexDesc;
				const auto&                n = s->GetTrishapeRuntimeData();
				const bool fits = desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) && desc.HasFlag(RE::BSGraphics::Vertex::VF_NORMAL) && !desc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED) &&
				                  desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) == 0 && desc.GetSize() >= 16 && desc.GetSize() <= 128;
				if (fits && n.vertexCount > 3 && n.vertexCount < 50000 && n.triangleCount > 0)
					out.push_back(s);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			if (out.empty())
				return out;
			const auto* big = *std::ranges::max_element(out, {}, [](auto* s) { return s->GetTrishapeRuntimeData().triangleCount; });
			const auto  frame = big->world;
			std::erase_if(out, [&](auto* s) { return !Close(s->world, frame); });
			return out;
		}

		void Resize(std::vector<std::uint8_t>& io_raw, std::uint32_t a_stride, double a_by)
		{
			for (std::size_t at = 0; a_stride && at + a_stride <= io_raw.size(); at += a_stride) {
				const auto p = Rule::ReadPosition(&io_raw[at]);
				Rule::WritePosition(&io_raw[at], static_cast<float>(p.x * a_by), static_cast<float>(p.y * a_by), static_cast<float>(p.z * a_by));
			}
		}

		std::shared_ptr<Local::Source> Read(RE::BSTriShape* a_s, RE::TESObjectARMO* a_armor)
		{
			auto*                      list = a_s->GetGeometryRuntimeData().rendererData;
			const auto&                n = a_s->GetTrishapeRuntimeData();
			RE::BSGraphics::VertexDesc desc = list->vertexDesc;
			auto                       s = std::make_shared<Local::Source>();
			s->mesh.stride = desc.GetSize();
			std::memcpy(&s->mesh.desc, &desc, sizeof(desc));
			s->mesh.raw.assign(list->rawVertexData, list->rawVertexData + static_cast<std::size_t>(n.vertexCount) * s->mesh.stride);
			for (std::uint32_t t = 0; t < n.triangleCount; ++t) {
				const std::array<std::uint32_t, 3> tri{ list->rawIndexData[3 * t], list->rawIndexData[3 * t + 1], list->rawIndexData[3 * t + 2] };
				if (tri[0] >= n.vertexCount || tri[1] >= n.vertexCount || tri[2] >= n.vertexCount)
					return nullptr;
				s->mesh.tris.push_back(tri);
			}
			for (std::uint32_t v = 0; v < n.vertexCount; ++v) {
				const auto p = Rule::ReadPosition(&s->mesh.raw[static_cast<std::size_t>(v) * s->mesh.stride]);
				if (!Rule::IsSanePosition(p))
					return nullptr;
				s->pos.emplace_back(p);
			}
			if (a_armor) {
				Cut::NameSource(a_s, a_armor, *s);
			} else {
				// a weapon: its materials are not asked; the blood laid over its blade gets no nick of its own
				s->name = a_s->name.c_str();
				std::ranges::transform(s->name, s->name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				// 0.30.3: the texture says it, not the name: 103 weapons have their blood under another name ("Bld",
				// "Effectblade"...) and took their nicks on it, unseen; 6 have "blood" in the name of a real part (Bloodthirst)
				const std::string tex = Cut::DiffuseOf(a_s);
				s->skin = tex.empty() ? s->name.find("blood") != std::string::npos :
				                        tex.find("\\blood\\") != std::string::npos || tex.find("bloodedge") != std::string::npos || tex.find("bloodhitdecals") != std::string::npos;
			}
			return s;
		}

		const char*    g_why = "";  // why the last copy could not be made, for the log
		std::nullptr_t No(const char* a_why)
		{
			g_why = a_why;
			return nullptr;
		}

		// a clone of a_s drawing a_tris on the vertices a_raw
		RE::NiPointer<RE::BSTriShape> Make(RE::BSTriShape* a_s, const std::vector<std::uint8_t>& a_raw, std::uint32_t a_stride, const std::vector<std::array<std::uint32_t, 3>>& a_tris)
		{
			auto              device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			const std::size_t count = a_stride ? a_raw.size() / a_stride : 0;
			if (!device || count == 0 || count > 65535 || a_tris.empty() || a_tris.size() > 65535)
				return No("counts out of bounds");
			std::vector<std::uint16_t> idx;
			idx.reserve(a_tris.size() * 3);
			for (auto& t : a_tris)
				for (auto v : t) {
					if (v >= count)
						return No("a vertex out of the list");
					idx.push_back(static_cast<std::uint16_t>(v));
				}
			RE::NiPointer<RE::NiObject> cloned(a_s->Clone());
			auto*                       clone = cloned ? netimmerse_cast<RE::BSTriShape*>(cloned.get()) : nullptr;
			if (!clone || clone == a_s)
				return No("no clone");
			auto& rd = clone->GetGeometryRuntimeData();
			// lists of its own, by the engine's own load; without the material (no texture is read again)
			RE::NiPointer<RE::NiObject> copied;
			{
				const auto alpha = rd.alphaProperty;
				const auto shader = rd.shaderProperty;
				rd.alphaProperty = nullptr;
				rd.shaderProperty = nullptr;
				clone->CreateDeepCopy(copied);
				rd.alphaProperty = alpha;
				rd.shaderProperty = shader;
			}
			auto* deep = copied ? netimmerse_cast<RE::BSTriShape*>(copied.get()) : nullptr;
			if (!deep || deep == clone)
				return No("the engine made no copy");
			auto& dd = deep->GetGeometryRuntimeData();
			auto* own = dd.rendererData;
			auto* shared = rd.rendererData;
			if (!own || !shared || own == shared || own == a_s->GetGeometryRuntimeData().rendererData || own->refCount != 1 || !own->rawVertexData || !own->rawIndexData ||
				own->rawVertexData == shared->rawVertexData || own->rawIndexData == shared->rawIndexData || own->vertexDesc.GetSize() != a_stride)
				return No("the copy shares its lists, or another vertex size");  // only lists that are ours alone are changed
			D3D11_BUFFER_DESC bd{};
			bd.Usage = D3D11_USAGE_DEFAULT;
			bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
			bd.ByteWidth = static_cast<UINT>(a_raw.size());
			D3D11_SUBRESOURCE_DATA init{ a_raw.data(), 0, 0 };
			ID3D11Buffer *         vertices = nullptr, *indices = nullptr;
			bool                   ok = SUCCEEDED(device->CreateBuffer(&bd, &init, &vertices)) && vertices;
			bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
			bd.ByteWidth = static_cast<UINT>(idx.size() * 2);
			init.pSysMem = idx.data();
			ok = ok && SUCCEEDED(device->CreateBuffer(&bd, &init, &indices)) && indices;
			auto* rawV = ok ? static_cast<std::uint8_t*>(RE::malloc(a_raw.size())) : nullptr;
			auto* rawI = ok ? static_cast<std::uint16_t*>(RE::malloc(idx.size() * 2)) : nullptr;
			if (!rawV || !rawI) {
				if (vertices)
					vertices->Release();
				if (indices)
					indices->Release();
				if (rawV)
					RE::free(rawV);
				if (rawI)
					RE::free(rawI);
				return No("no memory or buffer");
			}
			std::memcpy(rawV, a_raw.data(), a_raw.size());
			std::memcpy(rawI, idx.data(), idx.size() * 2);
			RE::free(own->rawVertexData);
			RE::free(own->rawIndexData);
			own->rawVertexData = rawV;
			own->rawIndexData = rawI;
			if (own->vertexBuffer)
				reinterpret_cast<ID3D11Buffer*>(own->vertexBuffer)->Release();
			if (own->indexBuffer)
				reinterpret_cast<ID3D11Buffer*>(own->indexBuffer)->Release();
			own->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(vertices);
			own->indexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(indices);
			// each takes the other's lists: the deep copy, thrown away here, lets go of the shared ones
			std::swap(rd.rendererData, dd.rendererData);
			auto& n = clone->GetTrishapeRuntimeData();
			n.vertexCount = static_cast<std::uint16_t>(count);
			n.triangleCount = static_cast<std::uint16_t>(a_tris.size());
			clone->name = kName;
			clone->SetAppCulled(false);  // 0.15.3: the original is hidden by the time the fallen piece is made
			clone->local = a_s->local;
			clone->world = a_s->world;
			return RE::NiPointer<RE::BSTriShape>(clone);
		}

		void Take(State& a_st)
		{
			for (std::size_t i = 0; i < a_st.originals.size(); ++i) {
				if (i < a_st.shown.size() && a_st.shown[i]) {
					if (a_st.shown[i]->parent)
						a_st.shown[i]->parent->DetachChild2(a_st.shown[i].get());
					g_old.emplace_back(std::chrono::steady_clock::now(), a_st.shown[i]);
					a_st.originals[i]->SetAppCulled(false);
				}
			}
			a_st.shown.assign(a_st.originals.size(), nullptr);
		}

		RE::NiAVObject* WeaponRoot(RE::Actor* a_actor, RE::TESObjectWEAP* a_w, bool a_first, bool a_left)
		{
			const auto& biped = a_actor->GetBiped(a_first);
			if (biped) {
				// the left hand's weapon is in the shield's place
				const auto& other = biped->objects[RE::BIPED_OBJECT::kShield];
				const bool  there = other.item == a_w && other.partClone;
				if (a_left && there)
					return other.partClone.get();
				for (auto& o : biped->objects)
					if (&o != &other && o.item == a_w && o.partClone)
						return a_left ? nullptr : o.partClone.get();
				if (there && !a_left)
					return other.partClone.get();
			}
			return nullptr;
		}

		// a_armor with a_look's blows, or a_weapon as a_wear says. True: shown as asked
		bool ShowOne(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Cut::Look& a_look, bool a_first, RE::TESObjectWEAP* a_weapon = nullptr, const Weapon::Ask* a_wear = nullptr, bool a_left = false)
		{
			const auto  key = std::tuple(a_actor->GetFormID(), a_weapon ? a_weapon->GetFormID() : a_armor->GetFormID(), (a_first ? 1 : 0) | (a_left ? 2 : 0));
			const char* name = a_weapon ? a_weapon->GetName() : a_armor->GetName();
			auto       it = g_state.find(key);
			if (a_weapon ? !a_wear->broken && a_wear->wear < 4.0f && a_wear->heat < 3.0f && a_wear->eaten < 2.0f && a_wear->arc < 2.0f : !a_look.blows || a_look.blows->empty()) {
				if (it != g_state.end()) {
					Take(it->second);
					g_state.erase(it);
				}
				if (a_weapon)
					Cut::TakeBoned(a_actor, a_weapon, std::get<2>(key));
				return true;
			}
			auto* root = a_weapon ? WeaponRoot(a_actor, a_weapon, a_first, a_left) : RootOf(a_actor, a_armor, a_first);
			if (!root)
				return false;
			auto shapes = ShapesOf(root);
			// 0.30.4: a flail or a whip, or a claw (nothing of it without bones): the way of the worn pieces
			if (a_weapon)
				if (const int kind = Cut::BonedKind(root); kind > 0 || (kind == 0 && shapes.empty()))
					return Cut::ShowBoned(a_actor, a_weapon, root, std::get<2>(key), *a_wear, a_look.freshKey);
			if (shapes.empty())
				return true;
			auto& st = g_state[key];
			if (!std::ranges::equal(st.originals, shapes, {}, [](auto& p) { return p.get(); })) {
				// another 3D (equipped again, a reload)
				const auto asked = st.askedFresh;
				Take(st);
				st = State{};
				st.askedFresh = asked;
				st.number = ++g_number;
				if (a_weapon)
					if (auto* body = a_actor->Get3D(a_first); body && body->world.scale > 1e-4f)
						if (const float k = shapes.front()->world.scale / body->world.scale; std::isfinite(k) && k > 1e-4f && (k < 0.8f || k > 1.25f)) {
							st.scale = k;
							logger::info("rigid: {}: its model is made {:.2f} times its size - worked on at the size it is drawn", name, 1.0f / k);
						}
				for (auto* s : shapes) {
					auto src = Read(s, a_armor);
					if (!src) {
						logger::info("rigid: '{}' of {} keeps its shape: lists not as expected", s->name.c_str(), name);
						src = std::make_shared<Local::Source>();
						src->skin = true;  // seen, never marked
					}
					if (st.scale != 1.0f) {
						Resize(src->mesh.raw, src->mesh.stride, st.scale);
						for (auto& p : src->pos)
							p = p * static_cast<double>(st.scale);
					}
					st.originals.emplace_back(s);
					st.sources.push_back(src);
				}
				st.shown.assign(shapes.size(), nullptr);
			}
			const auto&   s = Settings::Get();
			// 0.27.9
			// an enemy's weapon changes its look by steps 2.5 times as large (the player's and followers' as before)
			const bool    ours = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate();
			const float   wearStep = ours ? 4.0f : 10.0f, spellStep = ours ? 2.0f : 5.0f;
			std::uint64_t print = a_weapon ? (static_cast<std::uint64_t>(a_wear->wear / wearStep) * 2 + (a_wear->broken ? 1 : 0) + 1) * 977 +  // 6 up to the 0.20.1: the new nicks waited
			                                          (static_cast<std::uint64_t>(a_wear->heat / spellStep) + static_cast<std::uint64_t>(a_wear->eaten / spellStep) * 64 + static_cast<std::uint64_t>(a_wear->arc / spellStep) * 4096) * 1000003 : a_look.dentKey;
			for (float f : { s.localDepth, s.localChunk, s.localToughness, s.localBulge })
				print = (print ^ std::bit_cast<std::uint32_t>(f)) * 1099511628211ull;
			print |= 1;
			if (st.done == print)
				return true;
			if (st.ready != print) {
				if (st.busy)
					return false;
				if (a_weapon && !ours && !a_wear->broken && st.done && Watch::Strained())
					return false;  // 0.27.9: under strain an enemy's weapon already marked waits (a snapped one does not)
				Local::Ask ask;
				for (auto& src : st.sources)
					ask.parts.push_back({ src, {} });
				const RE::NiTransform toShape = shapes.front()->world.Invert() * root->world;
				if (a_weapon) {
					ask.weapon = *a_wear;
					ask.weapon->grip = Rule::D3(toShape.translate) * static_cast<double>(st.scale);
				}
				for (std::size_t i = 0; !a_weapon && i < a_look.blows->size(); ++i)
					if (auto& b = (*a_look.blows)[i]; b.bone == kFrame)
						ask.hits.push_back({ Rule::D3(toShape * b.local), Rule::D3(toShape.rotate * b.dirLocal), b.strength,
							static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(b.radius)) - 1, 0, 8)), Cut::EdgeOf(b.radius) });
				ask.params.dentDepth = s.localDepth; ask.params.bulge = s.localBulge;
				ask.params.chunkScale = s.localChunk;
				ask.params.toughness = s.localToughness;
				ask.params.maxNew = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate() ? 16000 : Watch::Strained() ? 3000 : 6000;  // 0.27.9
				ask.memory = st.memory;
				ask.openAll = true;  // through a hole in a shield one sees the world
				ask.fresh = !a_first && a_look.freshKey && a_look.freshKey != st.askedFresh;
				st.askedFresh = a_look.freshKey;
				st.busy = true;
				Local::Submit(std::move(ask), [key, print, number = st.number, isWeapon = a_weapon != nullptr](std::shared_ptr<Local::Answer> a_answer, double a_ms) {
					auto found = g_state.find(key);
					if (found == g_state.end() || found->second.number != number)
						return;
					auto& mine = found->second;
					mine.busy = false;
					mine.ready = print;
					if (a_answer && mine.scale != 1.0f) {
						const double back = 1.0 / mine.scale;
						for (auto& out : a_answer->parts)
							if (out.touched)
								Resize(out.r.mesh.raw, out.r.mesh.stride, back);
						a_answer->fallAt = a_answer->fallAt * back;
					}
					mine.answer = a_answer;
					auto actor = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key));
					auto item = RE::TESForm::LookupByID(std::get<1>(key));
					if (!actor || !item || !actor->Is3DLoaded() || std::ranges::any_of(mine.originals, [](auto& o) { return !o->parent; })) {
						mine.ready = 0;  // asked again when it is there
						return;
					}
					Take(mine);
					mine.done = print;
					int made = 0;
					for (std::size_t i = 0; a_answer && i < mine.originals.size() && i < a_answer->parts.size(); ++i) {
						const auto& out = a_answer->parts[i];
						auto*       g = mine.originals[i].get();
						if (!out.touched)
							continue;
						auto tris0 = out.r.mesh.tris;
						if (tris0.empty())
							tris0.push_back({ 0, 0, 0 });  // all of this shape was past the break: nothing of it is drawn
						auto shape = Make(g, out.r.mesh.raw, out.r.mesh.stride, tris0);
						if (!shape) {
							logger::warn("rigid: '{}': its copy could not be made: {} - left whole", g->name.c_str(), g_why);
							continue;
						}
						g->parent->AttachChild(shape.get(), true);
						g->SetAppCulled(true);
						RE::NiUpdateData ud{};
						shape->Update(ud);
						mine.shown[i] = shape;
						++made;
						if (!out.falls.empty()) {
							const RE::NiPoint3 at = g->world * RE::NiPoint3(static_cast<float>(a_answer->fallAt.x), static_cast<float>(a_answer->fallAt.y), static_cast<float>(a_answer->fallAt.z));
							// 0.29.2: a blade of glass or bone flies in shards: what falls is cut across its longest size, a little ragged
							std::vector<std::vector<std::array<std::uint32_t, 3>>> bits(1, out.falls);
							if (a_answer->shards > 1) {
								const auto P = Damage::Positions(out.r.mesh);
								Rule::D3   lo(1e30, 1e30, 1e30), hi(-1e30, -1e30, -1e30);
								for (auto& t : out.falls)
									for (auto v : t)
										lo = Rule::D3((std::min)(lo.x, P[v].x), (std::min)(lo.y, P[v].y), (std::min)(lo.z, P[v].z)), hi = Rule::D3((std::max)(hi.x, P[v].x), (std::max)(hi.y, P[v].y), (std::max)(hi.z, P[v].z));
								const Rule::D3 size = hi - lo;
								const int ax = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
								const auto c = [&](const Rule::D3& p) { return ax == 0 ? p.x : ax == 1 ? p.y : p.z; };
								const double from = c(lo), span = (std::max)(1e-3, c(hi) - from);
								bits.assign(static_cast<std::size_t>(a_answer->shards), {});
								for (auto& t : out.falls) {
									const Rule::D3 m = (P[t[0]] + P[t[1]] + P[t[2]]) * (1.0 / 3.0);
									const double u = (c(m) - from) / span + 0.06 * std::sin(m.x * 1.7 + m.y * 2.3 + m.z * 1.1);
									bits[static_cast<std::size_t>(std::clamp(static_cast<int>(u * a_answer->shards), 0, a_answer->shards - 1))].push_back(t);
								}
							}
							int n_ = 0;
							for (auto& tris : bits) {
								if (tris.empty())
									continue;
								const auto raw = Cut::Compact(out.r.mesh, tris);
								if (auto bit = Make(g, raw, out.r.mesh.stride, tris))
									Piece::DropRigid(actor, bit.get(), RE::NiPoint3(0.0f, 0.0f, 0.15f * static_cast<float>(n_++)), &at, isWeapon ? Material::kMetal : a_answer->fellOf, std::get<1>(key));
							}
							if (g_fell && !isWeapon)
								g_fell(std::get<0>(key), std::get<1>(key), at, a_answer->fellOf);
							if (isWeapon)
								Feel::Bits(actor, Material::kMetal, at);
						}
					}
					if (Settings::Get().debugLog)
						logger::info("rigid: {} of {}{}: worked out in {:.1f} ms, {} shape(s) changed, {} hole(s){}", item->GetName(), actor->GetDisplayFullName(),
							(std::get<2>(key) & 1) ? " (first person)" : (std::get<2>(key) & 2) ? " (left hand)" : "", a_ms, made, a_answer ? a_answer->holes.size() : 0, !a_answer ? " - FAILED" : a_answer->fell ? ", a piece falls" : "");
				});
				return true;
			}
			return false;
		}
	}

	RE::NiAVObject* RootOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_firstPerson)
	{
		RE::NiAVObject* root = nullptr;
		if (a_actor && a_armor)
			for (auto arma : a_armor->armorAddons)
				if (arma && !root)
					a_actor->VisitArmorAddon(a_armor, arma, [&](bool a_first, RE::NiAVObject& a_obj) {
						if (a_first == a_firstPerson && !root)
							root = &a_obj;
					});
		return root;
	}

	bool ToFrame(RE::NiAVObject* a_root, const RE::NiPoint3& a_at, const RE::NiPoint3& a_dir, Cut::Dent& o_blow)
	{
		if (!a_root || a_root->worldBound.radius < 1.0f)
			return false;
		RE::NiPoint3 dir = a_dir;
		if (dir.Length() < 1e-4f)
			dir = RE::NiPoint3(0, 0, -1);
		dir.Unitize();
		// beside its middle as the blow was, but never off its edge
		RE::NiPoint3 aside = a_at - a_root->worldBound.center;
		aside = aside - dir * aside.Dot(dir);
		if (const float l = aside.Length(), most = a_root->worldBound.radius * 0.55f; l > most)
			aside = aside * (most / l);
		o_blow.bone = kFrame;
		o_blow.local = a_root->world.Invert() * (a_root->worldBound.center + aside);
		o_blow.dirLocal = a_root->world.rotate.Transpose() * dir;
		return true;
	}

	void Show(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Cut::Look& a_look)
	{
		if (!a_actor || !a_armor)
			return;
		ShowOne(a_actor, a_armor, a_look, false);
		if (a_actor->IsPlayerRef())
			ShowOne(a_actor, a_armor, a_look, true);
	}

	bool ShowWeapon(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, Weapon::Ask a_ask, bool a_snapped, bool a_left)
	{
		if (!a_actor || !a_weapon)
			return false;
		Cut::Look look;
		if (a_snapped) {
			static std::uint32_t serial = 0;
			look.freshKey = ++serial;
		}
		const bool shown = ShowOne(a_actor, nullptr, look, false, a_weapon, &a_ask, a_left);
		if (a_actor->IsPlayerRef())
			ShowOne(a_actor, nullptr, Cut::Look{}, true, a_weapon, &a_ask, a_left);
		return shown;
	}

	RE::BSTriShape* OriginalOf(const RE::BSGeometry* a_shown)
	{
		for (auto& [key, st] : g_state)
			for (std::size_t i = 0; i < st.originals.size() && i < st.shown.size(); ++i)
				if (st.shown[i].get() == a_shown)
					return st.originals[i].get();
		return nullptr;
	}

	void EachShown(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, bool a_left, const std::function<void(RE::BSGeometry*)>& a_do)
	{
		for (const bool first : { false, true }) {
			if (first && !a_actor->IsPlayerRef())
				break;
			auto* root = WeaponRoot(a_actor, a_weapon, first, a_left);
			if (!root)
				continue;
			const auto it = g_state.find(std::tuple(a_actor->GetFormID(), a_weapon->GetFormID(), (first ? 1 : 0) | (a_left ? 2 : 0)));
			for (auto* s : ShapesOf(root)) {
				RE::BSTriShape* use = s;
				if (it != g_state.end())
					for (std::size_t i = 0; i < it->second.originals.size() && i < it->second.shown.size(); ++i)
						if (it->second.originals[i].get() == s && it->second.shown[i])
							use = it->second.shown[i].get();
				a_do(use);
			}
			for (auto* g : Cut::BonedShapes(root))  // 0.30.4
				a_do(g);
		}
	}

	void OnFell(std::function<void(RE::FormID, RE::FormID, const RE::NiPoint3&, int)> a_call) { g_fell = std::move(a_call); }

	namespace
	{
		std::deque<RE::NiPointer<RE::BSTriShape>> g_halves;  // the halves' own lists, kept while their falling clones may draw them
	}

	bool DropHalves(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const RE::NiPoint3& a_push, const RE::NiPoint3& a_centre, int a_kind)
	{
		auto* root = a_actor && a_armor ? RootOf(a_actor, a_armor, false) : nullptr;
		if (!root)
			return false;
		const auto shapes = ShapesOf(root);
		if (shapes.empty())
			return false;
		// as it looks now: the damaged copy where there is one
		const auto                                  it = g_state.find(std::tuple(a_actor->GetFormID(), a_armor->GetFormID(), 0));
		std::vector<RE::BSTriShape*>                from;
		std::vector<std::shared_ptr<Local::Source>> src;
		for (auto* s : shapes) {
			RE::BSTriShape* use = s;
			if (it != g_state.end())
				for (std::size_t i = 0; i < it->second.originals.size() && i < it->second.shown.size(); ++i)
					if (it->second.originals[i].get() == s && it->second.shown[i])
						use = it->second.shown[i].get();
			auto r = Read(use, a_armor);
			if (!r)
				return false;
			from.push_back(use);
			src.push_back(r);
		}
		std::vector<std::vector<Split::P>>                       pos(src.size());
		std::vector<std::vector<std::array<std::uint32_t, 3>>> tris(src.size());
		for (std::size_t i = 0; i < src.size(); ++i) {
			for (auto& p : src[i]->pos)
				pos[i].push_back({ static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) });
			tris[i] = src[i]->mesh.tris;
		}
		// 0.29.2: a shield of glass, stalhrim or bone flies in shards round its middle; any other splits in two as before
		const int  g_ = Grade::OfForm(a_armor, 0);
		const bool brittle = g_ == Grade::kGlass || g_ == Grade::kStalhrim || g_ == Grade::kBone;
		const int  pieces = brittle ? 4 + static_cast<int>(a_armor->GetFormID() % 2) : 2;
		const auto halves = brittle ? Split::Shards(pos, tris, static_cast<float>(a_armor->GetFormID() % 31) * 0.21f, pieces) : Split::Halves(pos, tris, static_cast<float>(a_armor->GetFormID() % 31) * 0.21f);
		int        dropped = 0;
		for (int half = 0; half < pieces; ++half) {
			auto node = RE::NiPointer<RE::NiNode>(RE::NiNode::Create());
			node->local = from.front()->world;
			node->world = from.front()->world;
			bool any = false;
			for (std::size_t i = 0; i < src.size(); ++i) {
				std::vector<std::array<std::uint32_t, 3>> mine;
				for (std::size_t t = 0; t < tris[i].size(); ++t)
					if (halves[i][t] == half)
						mine.push_back(tris[i][t]);
				if (mine.empty())
					continue;
				auto made = Make(from[i], src[i]->mesh.raw, src[i]->mesh.stride, mine);
				if (!made) {
					logger::info("rigid: half of {} could not be made: {}", a_armor->GetName(), g_why);
					continue;
				}
				made->local = RE::NiTransform();
				node->AttachChild(made.get(), true);
				g_halves.push_back(made);
				any = true;
			}
			if (!any)
				continue;
			RE::NiUpdateData ud{};
			node->Update(ud);
			// the two halves go apart; shards each their own way
			RE::NiPoint3 push = a_push;
			push.z += half ? 0.4f : -0.1f;
			if (pieces > 2) {
				const float a = 6.2832f * static_cast<float>(half) / static_cast<float>(pieces);
				push = a_push * 0.6f + RE::NiPoint3(std::cos(a), std::sin(a), 0.3f) * 0.5f;
				Piece::DropRigid(a_actor, node.get(), push, &a_centre, a_kind, a_armor->GetFormID());
			} else {
				Piece::DropRigid(a_actor, node.get(), push * (half ? 1.0f : -1.0f), &a_centre, a_kind, a_armor->GetFormID());
			}
			++dropped;
		}
		while (g_halves.size() > 160)
			g_halves.pop_front();
		logger::info("rigid: {} of {} {}, {} piece(s) falling", a_armor->GetName(), a_actor->GetDisplayFullName(), brittle ? "shattered" : "split in two", dropped);
		return dropped > 0;
	}

	void Housekeeping()
	{
		const auto now = std::chrono::steady_clock::now();
		while (!g_old.empty() && now - g_old.front().first > 5s)
			g_old.pop_front();
		std::erase_if(g_state, [](const auto& e) {
			auto a = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(e.first));
			return !a || !a->Is3DLoaded() || std::ranges::all_of(e.second.originals, [](auto& o) { return !o->parent; });
		});
	}

	void Clear()
	{
		for (auto& [key, st] : g_state)
			Take(st);  // 0.15.3: the originals are shown again, should the 3D outlive the loading
		g_state.clear();
	}
}
