// Procedural Armor Destruction - parts taken off a worn mesh by removing their triangles
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// No shader, no Community Shaders: the worn mesh draws fewer triangles.
//   1. Read the skin: every partition holds all the vertices (same order) and its own triangle list.
//   2. Find the parts of a zone (shoulders, arms, thighs, legs; left and right): the mesh is split into pieces that touch
//      (vertices at the same place count as one, so UV seams do not split a plate). A piece weighted enough on one zone's
//      bones, nearly not on the same zone of the other side (and, for a pauldron, not under the shoulder joint) is a part.
//      A welded mesh with no separate part is left alone (no holes at random). The body inside an armour is never cut.
//   3. A part with nothing under it in the same armour stays: a gauntlet that is the hand itself, a boot that is the foot,
//      a sleeve with no arm under it (else the hand, foot or arm would vanish: the game hides the body under the armour).
//   Same rule as tools\pad_rule.py; pictures of it on his mods by tools\preview_blender.py (plugin\work\preview).
//   4. A private copy of the partition (NiObject::CreateDeepCopy: everything in it made by the engine's own load) gets
//      new triangle lists without those triangles and new index buffers; the worn mesh's skin points at it. The original
//      is kept to show the piece whole again; a replaced partition stays alive a few seconds (a frame under way may use it).
// The idea of drawing a private copy of the partition with fewer triangles was learned from reading Dismemberment 0.1
// (inspiration only). PrivateCopy and Reduce were written anew in 0.16.0 with their own structure; no code of it is here.
#include "Cut.h"

#include "Armor3D.h"
#include "Exclusions.h"
#include "Hang.h"
#include "Local.h"
#include "Remorph.h"
#include "Rule.h"
#include "Settings.h"

#include <bit>
#include <numeric>
#include <unordered_set>

namespace PAD::Cut
{
	namespace
	{
		struct Tracked
		{
			RE::NiPointer<RE::BSGeometry>      geom;
			RE::NiPointer<RE::NiSkinPartition> original;
			RE::NiPointer<RE::NiSkinPartition> shown;  // our copy, or null when the original is shown
			std::uint32_t                      zones = 0;
			std::uint32_t                      dentKey = 0;
			int                                colours = -1;  // 0.15.0: whether its shader read vertex colours before us (-1: never changed)
		};
		std::deque<Tracked> g_tracked;  // a deque: Apply keeps pointers into it while it adds

		struct Retired
		{
			std::chrono::steady_clock::time_point     at;
			RE::NiPointer<RE::NiSkinPartition>        partition;
		};
		std::deque<Retired> g_retired;

		// step 19: a piece whose private copy fails twice, or whose lists are not as expected, is not cut again this session
		// (it still wears down and gets destroyed)
		std::unordered_map<RE::FormID, int> g_failures;
		std::unordered_map<RE::FormID, std::string> g_disabled;
		void Fail(RE::TESObjectARMO* a_armor, const char* a_why, bool a_now = false)
		{
			if (!a_armor || g_disabled.contains(a_armor->GetFormID()))
				return;
			if (a_now || ++g_failures[a_armor->GetFormID()] >= 2) {
				g_disabled[a_armor->GetFormID()] = std::format("{} ({})", a_armor->GetName(), a_why);
				logger::warn("safety: {} - cutting switched off for this session ({}); it still wears down", a_armor->GetName(), a_why);
			}
		}

		void Retire(RE::NiPointer<RE::NiSkinPartition> a_p)
		{
			if (a_p)
				g_retired.push_back({ std::chrono::steady_clock::now(), std::move(a_p) });
		}

		using Rule::HalfToFloat;

		using Rule::Mesh;  // the rule itself (pieces, parts, what is under them) is in Rule.h, shared with tools\rule_check

		// the rule's settings, from the INI / the menu
		Rule::Params RuleParams()
		{
			const auto&  s = Settings::Get();
			Rule::Params p;
			p.plateWeightShare = s.plateWeightShare;
			p.plateOtherMax = s.plateOtherMax;
			p.plateBelowJoint = s.plateBelowJoint;
			p.plateMaxShare = s.plateMaxShare;
			p.minPartSize = s.minPartSize;
			p.minPartShare = s.minPartShare;
			p.coverRadius = s.coverRadius;
			p.coverMin = s.coverMin;
			return p;
		}

		const char* ReadMesh(RE::BSGeometry* a_geom, RE::NiSkinInstance* a_skin, RE::NiSkinPartition* a_parts, Mesh& o_mesh)
		{
			if (netimmerse_cast<RE::BSDynamicTriShape*>(a_geom))
				return "a dynamic shape (head)";
			auto*               data = a_skin->skinData.get();
			const std::uint32_t nBones = data->GetBoneCount();
			const std::uint32_t total = a_parts->vertexCount;
			if (total == 0 || total > 65535 || a_parts->numPartitions == 0 || a_parts->numPartitions > 64)
				return "unexpected counts";
			for (std::uint32_t j = 0; j < a_parts->numPartitions; ++j) {
				const auto& p = a_parts->partitions[j];
				if (p.strips != 0)
					return "triangle strips";
				if (!p.buffData || !p.buffData->rawVertexData || !p.buffData->rawIndexData)
					return "no raw lists";
			}
			RE::BSGraphics::VertexDesc desc = a_parts->partitions[0].buffData->vertexDesc;
			if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || !desc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED))
				return "unknown vertex format";
			const std::uint32_t stride = desc.GetSize();
			const std::uint32_t posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			const std::uint32_t skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING);
			if (stride == 0 || stride > 256 || skinAt + 12 > stride || posAt + Rule::kPositionBytes > stride)
				return "vertex size does not fit";

			// which zone each bone is
			std::vector<std::int8_t> zoneOf(nBones, -1);
			for (std::uint32_t b = 0; b < nBones; ++b) {
				auto bone = a_skin->bones[b];
				if (!bone)
					continue;
				zoneOf[b] = static_cast<std::int8_t>(Index(ZoneOfBone(bone->name.c_str())));
				const std::string_view n = bone->name.c_str();
				for (int s = 0; s < 2; ++s) {
					const int k = Rule::JointRank(n, s);  // the upper arm, else its twist bones, else the clavicle
					if (k >= 0 && k < o_mesh.jointRank[s]) {
						o_mesh.joint[s] = data->GetBoneData()[b].skinToBone.Invert().translate;
						o_mesh.hasJoint[s] = true;
						o_mesh.jointRank[s] = k;
					}
				}
			}

			const std::uint8_t* raw = a_parts->partitions[0].buffData->rawVertexData;
			o_mesh.pos.resize(total);
			o_mesh.zoneW.assign(total, {});
			for (std::uint32_t v = 0; v < total; ++v) {
				const std::uint8_t* vx = raw + static_cast<std::size_t>(v) * stride;
				o_mesh.pos[v] = Rule::ReadPosition(vx + posAt);
				if (!Rule::IsSanePosition(o_mesh.pos[v]))
					return "positions out of range";  // not read as they are stored: never write into this one
				std::uint16_t w[4];
				std::memcpy(w, vx + skinAt, 8);
				const std::uint8_t* bi = vx + skinAt + 8;
				for (int k = 0; k < 4; ++k) {
					const float wk = HalfToFloat(w[k]);
					if (wk <= 0.0f || bi[k] >= nBones)
						continue;
					if (zoneOf[bi[k]] >= 0)
						o_mesh.zoneW[v][zoneOf[bi[k]]] += wk;
				}
			}
			for (std::uint32_t j = 0; j < a_parts->numPartitions; ++j) {
				const auto& p = a_parts->partitions[j];
				const std::uint16_t* idx = p.buffData->rawIndexData;
				for (std::uint32_t t = 0; t < p.triangles; ++t) {
					std::array<std::uint16_t, 3> tri{ idx[3 * t], idx[3 * t + 1], idx[3 * t + 2] };
					if (tri[0] >= total || tri[1] >= total || tri[2] >= total)
						return "an index out of range";
					o_mesh.tris.push_back(tri);
				}
				o_mesh.partEnd.push_back(static_cast<std::uint32_t>(o_mesh.tris.size()));
			}
			return nullptr;
		}

		using Rule::FindPieces;

		// 0.16.0: our own partition to draw from. The engine's deep copy gives every partition new vertex and index lists
		// and a new GPU index buffer; we only accept it when nothing of it is still shared with the source (changing a
		// shared list would change every actor wearing the same armour).
		bool SharesNothing(const RE::NiSkinPartition* a_copy, const RE::NiSkinPartition* a_src)
		{
			if (a_copy == a_src || a_copy->numPartitions != a_src->numPartitions || a_copy->vertexCount != a_src->vertexCount)
				return false;
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				const auto* mine = a_copy->partitions[j].buffData;
				const auto* source = a_src->partitions[j].buffData;
				const bool  sameCount = a_copy->partitions[j].triangles == a_src->partitions[j].triangles;
				if (!sameCount || !mine || mine == source || !mine->rawIndexData || !mine->indexBuffer || (source && mine->indexBuffer == source->indexBuffer))
					return false;
			}
			return true;
		}

		RE::NiPointer<RE::NiSkinPartition> PrivateCopy(RE::NiSkinPartition* a_src)
		{
			RE::NiPointer<RE::NiObject> object;
			a_src->CreateDeepCopy(object);
			RE::NiPointer<RE::NiSkinPartition> ours(object ? netimmerse_cast<RE::NiSkinPartition*>(object.get()) : nullptr);
			return ours && SharesNothing(ours.get(), a_src) ? ours : nullptr;
		}

		bool HasColours(RE::NiSkinPartition* a_p)
		{
			return a_p && a_p->numPartitions && a_p->partitions[0].buffData && a_p->partitions[0].buffData->vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_COLORS);
		}

		// 0.15.0: a_geom draws a_p. Its shader must read vertex colours exactly when a_p has some that we added
		void Give(Tracked& io_tr, RE::NiSkinInstance* a_skin, const RE::NiPointer<RE::NiSkinPartition>& a_p)
		{
			a_skin->skinPartition = a_p;
			const bool added = HasColours(a_p.get()) && !HasColours(io_tr.original.get());
			if (!added && io_tr.colours < 0)
				return;
			auto* lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(io_tr.geom->GetGeometryRuntimeData().shaderProperty.get());
			if (!lsp)
				return;
			using F = RE::BSShaderProperty::EShaderPropertyFlag;
			if (io_tr.colours < 0)
				io_tr.colours = lsp->flags.any(F::kVertexColors) ? 1 : 0;
			const bool want = added || io_tr.colours == 1;
			if (lsp->flags.any(F::kVertexColors) != want) {
				lsp->SetFlags(RE::BSShaderProperty::EShaderPropertyFlag8::kVertexColors, want);
				lsp->lastRenderPassState = (std::numeric_limits<std::int32_t>::max)();  // its passes are made again
			}
		}

		// 0.16.0: a GPU index buffer holding a_list, put in place of a_shape's (which is ours: PrivateCopy)
		bool PutIndexBuffer(ID3D11Device* a_device, RE::BSGraphics::TriShape* a_shape, const std::vector<std::uint16_t>& a_list)
		{
			D3D11_BUFFER_DESC desc{};
			desc.ByteWidth = static_cast<UINT>(a_list.size() * sizeof(std::uint16_t));
			desc.Usage = D3D11_USAGE_IMMUTABLE;  // never written again: a new list gets a new buffer
			desc.BindFlags = D3D11_BIND_INDEX_BUFFER;
			const D3D11_SUBRESOURCE_DATA data{ a_list.data(), 0, 0 };
			ID3D11Buffer*                made = nullptr;
			if (FAILED(a_device->CreateBuffer(&desc, &data, &made)) || !made)
				return false;
			if (auto* old = reinterpret_cast<ID3D11Buffer*>(a_shape->indexBuffer))
				old->Release();
			a_shape->indexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(made);
			return true;
		}

		// 0.16.0: a_copy draws only the triangles of a_m whose flag in a_remove is a_keepRemoved. Each partition's list is
		// made aside, then written to its CPU lists and to a new GPU buffer; a partition left empty draws one empty triangle
		bool Reduce(RE::NiSkinPartition* a_copy, const Mesh& a_m, const std::vector<std::uint8_t>& a_remove, bool a_keepRemoved)
		{
			auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device || a_m.partEnd.size() != a_copy->numPartitions)
				return false;
			std::vector<std::uint16_t> list;
			for (std::uint32_t j = 0, from = 0; j < a_copy->numPartitions; from = a_m.partEnd[j], ++j) {
				const std::uint32_t to = a_m.partEnd[j];
				if (to == from)
					continue;  // nothing drawn here in the source either
				list.clear();
				for (std::uint32_t t = from; t < to; ++t)
					if ((a_remove[t] != 0) == a_keepRemoved)
						list.insert(list.end(), a_m.tris[t].begin(), a_m.tris[t].end());
				if (list.empty())
					list.assign(3, 0);
				auto& part = a_copy->partitions[j];
				std::ranges::copy(list, part.buffData->rawIndexData);
				if (part.triList)
					std::ranges::copy(list, part.triList);
				if (!PutIndexBuffer(device, part.buffData, list))
					return false;
				part.triangles = static_cast<std::uint16_t>(list.size() / 3);
			}
			return true;
		}

		// the part shows what a_zones asks: our copy, or its own partition when nothing of it is removed
		// what ReadMesh + FindPieces learned of a partition: the same for every actor wearing the same 3D (clones share
		// their partitions), so read once. Kept while the engine still holds the partition.
		struct Cached
		{
			RE::NiPointer<RE::NiSkinPartition> keep;
			std::shared_ptr<const Mesh>        mesh;     // null when it could not be read
			const char*                        why = nullptr;
		};
		std::unordered_map<RE::NiSkinPartition*, Cached> g_meshCache;

		std::shared_ptr<const Mesh> MeshOf(RE::BSGeometry* a_geom, RE::NiSkinInstance* a_skin, RE::NiSkinPartition* a_parts, bool a_pieces, const char*& o_why)
		{
			if (auto it = g_meshCache.find(a_parts); it != g_meshCache.end()) {
				o_why = it->second.why;
				return it->second.mesh;
			}
			auto m = std::make_shared<Mesh>();
			o_why = ReadMesh(a_geom, a_skin, a_parts, *m);
			if (!o_why && a_pieces)
				FindPieces(*m);
			Cached c{ RE::NiPointer<RE::NiSkinPartition>(a_parts), o_why ? nullptr : std::shared_ptr<const Mesh>(m), o_why };
			g_meshCache.emplace(a_parts, std::move(c));
			return o_why ? nullptr : std::shared_ptr<const Mesh>(m);
		}

		constexpr std::uint32_t kWaiting = 0xFFFFFFFFu;  // shown without its last blow, still being worked out: never up to date

		std::uint32_t DentKey(const Look& a_look)
		{
			const bool dents = a_look.depth > 0.0f && a_look.dents && !a_look.dents->empty();
			const bool tears = a_look.tears && !a_look.tears->empty();
			const bool chips = a_look.chips && !a_look.chips->empty();
			const bool blows = a_look.blows && !a_look.blows->empty();
			return dents || tears || chips || blows ? a_look.dentKey : 0;
		}

		// a mark's point in the mesh's rest pose (its bone's skinToBone, inverted); false when the bone is not in this skin
		bool ToRest(RE::NiSkinInstance* a_skin, const Dent& a_mark, RE::NiPoint3& o_point)
		{
			const auto* boneData = a_skin->skinData->GetBoneData();
			const auto  nb = a_skin->skinData->GetBoneCount();
			for (std::uint32_t b = 0; b < nb; ++b) {
				if (a_skin->bones[b] && a_skin->bones[b]->name == a_mark.bone) {
					o_point = boneData[b].skinToBone.Invert() * a_mark.local;
					return true;
				}
			}
			return false;
		}

		std::uint32_t ZoneKey(const Look& a_look) { return (a_look.zones & 0xFF) | ((a_look.hang & 0xFF) << 8) | ((a_look.hangMore & 0xFF) << 16); }

		bool UpToDate(const Tracked* a_tr, RE::NiSkinInstance* a_skin, const Look& a_look)
		{
			if (!a_tr)
				return ZoneKey(a_look) == 0 && DentKey(a_look) == 0;
			const auto* want = a_tr->shown ? a_tr->shown.get() : a_tr->original.get();
			return a_tr->zones == ZoneKey(a_look) && a_tr->dentKey == DentKey(a_look) && a_skin->skinPartition.get() == want;
		}

		// the dents of a_look pressed into a private copy of a part: vertices pushed in along their normal, normals tilted
		// towards each dent's middle so the light shows the hollow. Positions are read from a_m (rest pose); the copy's own
		// vertex lists are rewritten and given new vertex buffers. Returns the vertices moved (0: nothing done).
		std::uint32_t PressDents(RE::NiSkinPartition* a_copy, RE::NiSkinPartition* a_src, RE::NiSkinInstance* a_skin, const Mesh& a_m, const Look& a_look)
		{
			const auto& s = Settings::Get();
			if (!a_look.dents || a_look.dents->empty() || a_look.depth <= 0.0f)
				return 0;
			auto device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device || a_copy->numPartitions == 0)
				return 0;
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				auto* mine = a_copy->partitions[j].buffData;
				auto* theirs = a_src->partitions[j].buffData;
				if (!mine || !mine->rawVertexData || mine == theirs || mine->rawVertexData == theirs->rawVertexData)
					return 0;  // never write into the engine's own lists
			}
			RE::BSGraphics::VertexDesc desc = a_copy->partitions[0].buffData->vertexDesc;
			if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_NORMAL))
				return 0;
			const std::uint32_t stride = desc.GetSize();
			const std::uint32_t posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			const std::uint32_t nrmAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_NORMAL);
			const std::size_t   nv = a_m.pos.size();

			// the dents in the mesh's rest pose
			struct D
			{
				RE::NiPoint3 c;
				float        r, depth;
			};
			std::vector<D> dents;
			const auto*    boneData = a_skin->skinData->GetBoneData();
			const auto     nb = a_skin->skinData->GetBoneCount();
			for (auto& d : *a_look.dents) {
				for (std::uint32_t b = 0; b < nb; ++b) {
					if (a_skin->bones[b] && a_skin->bones[b]->name == d.bone) {
						dents.push_back({ boneData[b].skinToBone.Invert() * d.local, d.radius, a_look.depth * d.strength });
						break;
					}
				}
			}
			if (dents.empty())
				return 0;

			// the normals, from the first list (every list holds the same vertices)
			const std::uint8_t* raw0 = a_copy->partitions[0].buffData->rawVertexData;
			auto                nrm = [&](std::size_t v) {
                const std::uint8_t* b = raw0 + v * stride + nrmAt;
                RE::NiPoint3        n(b[0] / 127.5f - 1.0f, b[1] / 127.5f - 1.0f, b[2] / 127.5f - 1.0f);
                const float         l = n.Length();
                return l > 1e-4f ? n / l : RE::NiPoint3(0, 0, 1);
			};
			std::vector<float>        push(nv, 0.0f);
			std::vector<RE::NiPoint3> tilt(nv);
			std::uint32_t             moved = 0;
			// the box around every dent: a vertex outside it is not touched (cheap; helps when the dents are grouped, as they
			// are on the zones hit. A grid of cells was tried on 09/12 and measured slower: tools\rule_check)
			RE::NiPoint3 lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
			for (auto& d : dents) {
				lo = { (std::min)(lo.x, d.c.x - d.r), (std::min)(lo.y, d.c.y - d.r), (std::min)(lo.z, d.c.z - d.r) };
				hi = { (std::max)(hi.x, d.c.x + d.r), (std::max)(hi.y, d.c.y + d.r), (std::max)(hi.z, d.c.z + d.r) };
			}
			for (std::size_t v = 0; v < nv; ++v) {
				const RE::NiPoint3& pv = a_m.pos[v];
				if (pv.x < lo.x || pv.y < lo.y || pv.z < lo.z || pv.x > hi.x || pv.y > hi.y || pv.z > hi.z)
					continue;
				const RE::NiPoint3 n = nrm(v);
				for (auto& d : dents) {
					const RE::NiPoint3 off = a_m.pos[v] - d.c;
					const float        dist = off.Length();
					if (dist >= d.r)
						continue;
					const float q = 1.0f - (dist * dist) / (d.r * d.r);
					push[v] += d.depth * q * q;
					// the slope of the hollow, along the surface, away from the middle
					RE::NiPoint3 u = off - n * off.Dot(n);
					const float  ul = u.Length();
					if (ul > 1e-4f)
						tilt[v] += (u / ul) * (d.depth * 4.0f * q * dist / (d.r * d.r)) * s.dentShade;
				}
				if (push[v] > 0.0f)
					++moved;
			}
			if (!moved)
				return 0;
			const float maxPush = a_look.depth * 1.6f;

			std::unordered_map<void*, ID3D11Buffer*> remade;  // a list's old vertex buffer -> the new one
			std::unordered_set<std::uint8_t*>        pressed;  // a list two partitions share is pressed once (the normals would tilt twice)
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				auto*         shape = a_copy->partitions[j].buffData;
				std::uint8_t* raw = shape->rawVertexData;
				const bool    first = pressed.insert(raw).second;
				for (std::size_t v = 0; first && v < nv; ++v) {
					if (push[v] <= 0.0f)
						continue;
					std::uint8_t*      vx = raw + v * stride;
					std::uint8_t*      nb8 = vx + nrmAt;
					const RE::NiPoint3 n0(nb8[0] / 127.5f - 1.0f, nb8[1] / 127.5f - 1.0f, nb8[2] / 127.5f - 1.0f);
					RE::NiPoint3       n = n0;
					if (const float l = n.Length(); l > 1e-4f)
						n = n / l;
					const RE::NiPoint3 p = a_m.pos[v] - n * (std::min)(push[v], maxPush);
					Rule::WritePosition(vx + posAt, p.x, p.y, p.z);
					RE::NiPoint3 nn = n - tilt[v];  // towards the middle of the hollow
					if (const float l = nn.Length(); l > 1e-4f)
						nn = nn / l;
					auto enc = [](float c) { return static_cast<std::uint8_t>(std::clamp(std::lround((c + 1.0f) * 127.5f), 0l, 255l)); };
					nb8[0] = enc(nn.x);
					nb8[1] = enc(nn.y);
					nb8[2] = enc(nn.z);
				}
				void* old = shape->vertexBuffer;
				auto  it = remade.find(old);
				ID3D11Buffer* fresh = nullptr;
				if (it != remade.end()) {
					fresh = it->second;
					fresh->AddRef();
				} else {
					D3D11_BUFFER_DESC bd{};
					bd.ByteWidth = static_cast<UINT>(nv * stride);
					bd.Usage = D3D11_USAGE_DEFAULT;
					bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
					D3D11_SUBRESOURCE_DATA init{ raw, 0, 0 };
					if (FAILED(device->CreateBuffer(&bd, &init, &fresh)) || !fresh)
						return 0;  // what is already written stays in the raw lists only: harmless, the old buffer still draws
					remade.emplace(old, fresh);
				}
				if (old)
					reinterpret_cast<ID3D11Buffer*>(old)->Release();
				shape->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(fresh);
			}
			return moved;
		}

		// the rest-pose positions of a partition's vertices (first list: every list holds the same vertices)
		bool ReadPositions(RE::NiSkinPartition* a_parts, std::vector<Remorph::P3>& o_pos, std::uint32_t& o_stride)
		{
			if (!a_parts || a_parts->numPartitions == 0 || !a_parts->partitions[0].buffData || !a_parts->partitions[0].buffData->rawVertexData)
				return false;
			RE::BSGraphics::VertexDesc desc = a_parts->partitions[0].buffData->vertexDesc;
			if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX))
				return false;
			o_stride = desc.GetSize();
			const std::uint32_t posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			const std::uint8_t* raw = a_parts->partitions[0].buffData->rawVertexData;
			o_pos.resize(a_parts->vertexCount);
			for (std::uint32_t v = 0; v < a_parts->vertexCount; ++v) {
				const std::uint8_t* vx = raw + static_cast<std::size_t>(v) * o_stride + posAt;
				const RE::NiPoint3  p = Rule::ReadPosition(vx);
				o_pos[v] = { p.x, p.y, p.z };
			}
			return true;
		}

		// A new partition another mod gave a part we had cut or dented (see the call). Returns our own clean original with
		// the newcomer's vertices (its morph) and our complete triangles, or null to take the newcomer as it is.
		RE::NiPointer<RE::NiSkinPartition> Reconcile(RE::BSGeometry* a_geom, RE::NiSkinInstance* a_skin, RE::NiSkinPartition* a_orig,
			RE::NiSkinPartition* a_shown, RE::NiSkinPartition* a_fresh)
		{
			const bool log = Settings::Get().debugLog;
			auto       device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device || !a_orig || !a_shown || !a_fresh || a_shown->vertexCount < a_orig->vertexCount ||
				(a_fresh->vertexCount != a_orig->vertexCount && a_fresh->vertexCount != a_shown->vertexCount) || a_fresh->numPartitions != a_orig->numPartitions)
				return nullptr;
			std::vector<Remorph::P3> orig, shown, fresh;
			std::uint32_t            so = 0, ss = 0, sf = 0;
			if (!ReadPositions(a_orig, orig, so) || !ReadPositions(a_shown, shown, ss) || !ReadPositions(a_fresh, fresh, sf) || (so != ss && so + 4 != ss) || (so != sf && so + 4 != sf))
				return nullptr;
			// 0.15.0: one of ours may hold colours the original has not: each vertex without them
			const auto Plain = [&](RE::NiSkinPartition* a_p, std::uint32_t a_j, std::uint32_t a_stride) {
				std::vector<std::uint8_t> out;
				auto*                     list = a_p->partitions[a_j].buffData;
				if (!list || !list->rawVertexData)
					return out;
				const std::size_t n = a_orig->vertexCount;
				if (a_stride == so) {
					out.assign(list->rawVertexData, list->rawVertexData + n * so);
					return out;
				}
				const std::size_t at = list->vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_COLOR);
				if (at + 4 > a_stride)
					return out;
				out.resize(n * so);
				for (std::size_t v = 0; v < n; ++v) {
					std::memcpy(&out[v * so], list->rawVertexData + v * a_stride, at);
					std::memcpy(&out[v * so + at], list->rawVertexData + v * a_stride + at + 4, so - at);
				}
				return out;
			};
			// 0.10.0: local damage adds vertices after the original's own, which keep their places: only those are looked at
			shown.resize(orig.size());
			fresh.resize(orig.size());
			const char* why = nullptr;
			auto        m = MeshOf(a_geom, a_skin, a_orig, true, why);  // with its pieces: the cache keeps the first reading
			if (!m)
				return nullptr;
			const Remorph::Result r = Remorph::Decide(orig, shown, fresh, m->tris);
			auto                  copy = PrivateCopy(a_orig);  // complete triangles, lists of our own
			if (!copy)
				return nullptr;
			RE::BSGraphics::VertexDesc desc = copy->partitions[0].buffData->vertexDesc;
			const std::uint32_t        posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			const std::uint32_t        nrmAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_NORMAL);
			const bool                 hasNrm = desc.HasFlag(RE::BSGraphics::Vertex::VF_NORMAL);
			const std::size_t          nv = orig.size();
			std::unordered_map<void*, ID3D11Buffer*> remade;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto*         shape = copy->partitions[j].buffData;
				auto*         src = a_fresh->partitions[j].buffData;
				const auto*   org = a_orig->partitions[j].buffData;
				if (!shape || !src || !src->rawVertexData || !org || !org->rawVertexData || shape->rawVertexData == src->rawVertexData)
					return nullptr;
				std::uint8_t* raw = shape->rawVertexData;
				const auto theirs = Plain(a_fresh, j, sf), ours = Plain(a_shown, j, ss);
				if (theirs.size() != nv * so || ours.size() != nv * so)
					return nullptr;
				std::memcpy(raw, theirs.data(), nv * so);  // the newcomer's vertices (its morph)
				if (r.mode == Remorph::Mode::kFromOurCopy) {
					for (std::size_t v = 0; v < nv; ++v) {
						if (!r.dented[v])
							continue;
						std::uint8_t* vx = raw + v * so;
						Rule::WritePosition(vx + posAt, r.pos[v].x, r.pos[v].y, r.pos[v].z);
						if (hasNrm)
							std::memcpy(vx + nrmAt, org->rawVertexData + v * so + nrmAt, 3);  // the original's normal
					}
					// 0.10.0: where local damage turned the light of a vertex: the original's again
					const bool  hasTan = desc.HasFlag(RE::BSGraphics::Vertex::VF_TANGENT);
					const auto  tanAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_BINORMAL);
					for (std::size_t v = 0; hasNrm && v < nv; ++v) {
						std::uint8_t*       vx = raw + v * so;
						const std::uint8_t *ox = org->rawVertexData + v * so, *sx = &ours[v * so];
						if (std::memcmp(sx + nrmAt, ox + nrmAt, 4) == 0 || (!r.dented[v] && std::memcmp(vx + nrmAt, sx + nrmAt, 4) != 0))
							continue;
						std::memcpy(vx + nrmAt, ox + nrmAt, 4);
						if (hasTan) {
							std::memcpy(vx + tanAt, ox + tanAt, 4);
							std::memcpy(vx + posAt + 12, ox + posAt + 12, 4);
						}
					}
				}
				void* old = shape->vertexBuffer;
				auto  it = remade.find(old);
				ID3D11Buffer* freshBuf = nullptr;
				if (it != remade.end()) {
					freshBuf = it->second;
					freshBuf->AddRef();
				} else {
					D3D11_BUFFER_DESC bd{};
					bd.ByteWidth = static_cast<UINT>(nv * so);
					bd.Usage = D3D11_USAGE_DEFAULT;
					bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
					D3D11_SUBRESOURCE_DATA init{ raw, 0, 0 };
					if (FAILED(device->CreateBuffer(&bd, &init, &freshBuf)) || !freshBuf)
						return nullptr;
					remade.emplace(old, freshBuf);
				}
				if (old)
					reinterpret_cast<ID3D11Buffer*>(old)->Release();
				shape->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(freshBuf);
			}
			if (log)
				logger::info("remorph: '{}' got a new partition from another mod ({}; votes ours {} / clean {} / undecided {}): kept our triangles{}",
					a_geom->name.c_str(),
					r.mode == Remorph::Mode::kFromOurCopy ? "built from our copy" : r.mode == Remorph::Mode::kFromCleanBase ? "built from a clean base" : "no dent",
					r.votesOurs, r.votesClean, r.undecided, r.mode == Remorph::Mode::kFromOurCopy ? ", our dents taken out" : "");
			return copy;
		}

		// a material made by the game itself. Community Shaders' PBR materials are its own objects: made with its own memory
		// (freeing one here would crash), with other meanings in the same fields (the specular scale is the roughness)
		bool IsGameMaterial(const RE::BSShaderMaterial* a_mat)
		{
			static const auto range = []() {
				const auto base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
				const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
				const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
				return std::pair(base, base + nt->OptionalHeader.SizeOfImage);
			}();
			if (!a_mat)
				return false;
			const auto vtable = *reinterpret_cast<const std::uintptr_t*>(a_mat);
			return vtable >= range.first && vtable < range.second;
		}

		// the body inside an armour: never cut (skin shader, or a body's usual name)
		bool IsSkin(RE::BSGeometry* a_geom)
		{
			auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(a_geom->GetGeometryRuntimeData().shaderProperty.get());
			if (lsp && IsGameMaterial(lsp->material)) {
				// its material says it (0.9.2): up to 0.9.1 any name with "body" in it was skin too, and most such shapes are
				// armour (studded, wolf, bodysuits: 52 of 67 in his mods), never cut nor dented
				const auto f = lsp->material->GetFeature();
				return f == RE::BSShaderMaterial::Feature::kFaceGenRGBTint || f == RE::BSShaderMaterial::Feature::kFaceGen;
			}
			std::string lower = a_geom->name.c_str();
			std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			// no material, or one of Community Shaders (a PBR one does not say whether it is skin): the bodies' usual names
			for (auto k : { "cbbe"sv, "3ba"sv, "ube_body"sv, "himbo"sv, "bhunp"sv, "malebody"sv, "baseshape"sv })
				if (lower.find(k) != std::string::npos)
					return true;
			return false;
		}

		// a physics collision shape (never drawn): not cut, not dented, and not "something under" a plate (0.9.1)
		bool IsCollision(RE::BSGeometry* a_geom)
		{
			std::string lower = a_geom->name.c_str();
			std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return Rule::IsCollisionName(lower);
		}

		// 0.9.2: what comes off a worn piece when one zone breaks (Rule::SelectZone, on every 3D part at once), kept as long as
		// its partitions are: a few ms the first time, up to 30 on heavy meshes
		struct Asked
		{
			RE::NiSkinPartition*        parts = nullptr;
			std::shared_ptr<const Mesh> m;
			bool                        skin = false;
			std::string                 name;
			RE::NiSkinInstance*         instance = nullptr;  // valid during the call only
		};
		using Decision = Rule::ZoneResult;
		struct Body;
		struct DecisionKey
		{
			std::vector<RE::NiSkinPartition*> first;
			int                               second = 0;
			const Body*                       body = nullptr;
			auto                              operator<=>(const DecisionKey&) const = default;
		};
		std::map<DecisionKey, std::shared_ptr<const Decision>> g_decisions;

		// 0.9.3: the last answer about a piece's tears, and the pieces too heavy to be asked again at every blow
		struct OpenTears
		{
			std::uint64_t                          hash = 0;
			std::vector<std::vector<std::uint8_t>> open;
		};
		std::map<DecisionKey, OpenTears> g_tears;
		std::unordered_set<RE::FormID>   g_heavyTears;

		DecisionKey KeyOf(const std::vector<Asked>& a_piece, int a_z, bool a_plates, bool a_hands, bool a_feet)
		{
			DecisionKey k{ {}, a_z | (a_plates ? 0x100 : 0) | (a_hands ? 0x200 : 0) | (a_feet ? 0x400 : 0) };
			for (auto& x : a_piece)
				k.first.push_back(x.parts);
			return k;
		}

		// ------------------------------------------------------------------------------------------------ own body (0.9.4)
		// Most armours carry no skin where they cover it, so a sleeve or a greave had to stay on. With bOwnBody, the actor's own
		// naked body (its skin's model for the body slot, at its weight) lends the piece that is missing: Rule::BodyUnder picks
		// its triangles, a clone of the body drawing only those is bound to the actor's bones and hung under the armour's 3D,
		// so it goes with it. Third person, body armour only.
		struct Body
		{
			RE::NiPointer<RE::NiNode>   model;
			RE::BSGeometry*             geom = nullptr;  // in model
			std::string                 path;
			Mesh                        mesh;   // at the actor's weight
			RE::TESObjectARMA*          addon = nullptr;
			RE::SEX                     sex = RE::SEX::kMale;
		};
		std::map<std::tuple<RE::FormID, int, int>, std::shared_ptr<const Body>> g_bodies;  // addon, sex, weight; null: cannot be used

		RE::NiPointer<RE::NiNode> LoadModel(const std::string& a_path)
		{
			RE::NiPointer<RE::NiNode>         node;
			RE::BSModelDB::DBTraits::ArgsType args{};
			for (auto& p : { a_path, "Meshes\\" + a_path })
				if (RE::BSModelDB::Demand(p.c_str(), node, args) == RE::BSResource::ErrorCode::kNone && node)
					return node;
			return nullptr;
		}

		RE::BSGeometry* BodyShape(RE::NiNode* a_model)
		{
			RE::BSGeometry* best = nullptr;
			std::uint32_t   most = 0;
			RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* g) {
				auto skin = g->GetGeometryRuntimeData().skinInstance.get();
				if (skin && skin->skinData && skin->bones && skin->skinPartition && IsSkin(g) && skin->skinPartition->vertexCount > most) {
					most = skin->skinPartition->vertexCount;
					best = g;
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			return best;
		}

		// a_first (0.14.0): the arms of the first-person view
		std::shared_ptr<const Body> BodyOf(RE::Actor* a_actor, bool a_first)
		{
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			auto base = a_actor ? a_actor->GetActorBase() : nullptr;
			auto race = a_actor ? a_actor->GetRace() : nullptr;
			// GetSkin(slot) gives what is WORN in the slot (0.9.4 took the armour for the body); GetSkin() is the skin itself
			auto skin = a_actor ? a_actor->GetSkin() : nullptr;
			if (!base || !race || !skin)
				return nullptr;
			RE::TESObjectARMA* addon = nullptr;
			for (auto arma : skin->armorAddons)
				if (arma && arma->HasPartOf(S::kBody) && arma->IsValidRace(race)) {
					addon = arma;
					break;
				}
			if (!addon) {
				static std::unordered_set<RE::FormID> told;
				if (told.insert(skin->GetFormID()).second)
					logger::warn("own body: {}'s skin {:08X} has no body for the race {}", a_actor->GetDisplayFullName(), skin->GetFormID(), race->GetFormEditorID());
				return nullptr;
			}
			const auto sex = base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
			const int  weight = std::clamp(static_cast<int>(std::lround(base->weight / 10.0f)) * 10, 0, 100);  // by tens: one body read for many
			auto [it, fresh] = g_bodies.try_emplace({ addon->GetFormID(), static_cast<int>(sex) + (a_first ? 2 : 0), weight });
			if (!fresh)
				return it->second;
			const char* model = a_first ? addon->bipedModel1stPersons[sex].GetModel() : addon->bipedModels[sex].GetModel();
			if (!model || !model[0])
				return nullptr;
			auto b = std::make_shared<Body>();
			b->path = model;
			b->addon = addon;
			b->sex = sex;
			b->model = LoadModel(b->path);
			b->geom = b->model ? BodyShape(b->model.get()) : nullptr;
			const char* why = b->geom ? nullptr : "no body shape in it";
			if (b->geom) {
				auto si = b->geom->GetGeometryRuntimeData().skinInstance.get();
				why = ReadMesh(b->geom, si, si->skinPartition.get(), b->mesh);
			}
			// the model ends in _1 (weight 100); its _0 twin is weight 0, with the same vertices
			std::string twin = b->path;
			const auto  at = twin.size() >= 6 ? twin.size() - 6 : std::string::npos;
			if (!why && weight < 100 && at != std::string::npos && (twin.compare(at, 2, "_1") == 0)) {
				twin[at + 1] = '0';
				Mesh thin;
				auto thinModel = LoadModel(twin);
				auto thinGeom = thinModel ? BodyShape(thinModel.get()) : nullptr;
				auto si = thinGeom ? thinGeom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
				if (si && !ReadMesh(thinGeom, si, si->skinPartition.get(), thin) && thin.pos.size() == b->mesh.pos.size())
					for (std::size_t v = 0; v < thin.pos.size(); ++v)
						b->mesh.pos[v] = thin.pos[v] + (b->mesh.pos[v] - thin.pos[v]) * (weight / 100.0f);
			}
			logger::info("own body: '{}' for {} (weight {}): {}", b->path, a_actor->GetDisplayFullName(), weight, why ? why : "ready");
			if (!why)
				it->second = b;
			return it->second;
		}

		// from the body's rest pose to the armour's, by a bone both have (some meshes are built 120 units lower)
		bool BodyToArmour(const Body& a_body, RE::NiSkinInstance* a_armour, RE::NiTransform& o_t)
		{
			auto si = a_body.geom->GetGeometryRuntimeData().skinInstance.get();
			for (std::uint32_t i = 0; i < a_armour->skinData->GetBoneCount(); ++i) {
				if (!a_armour->bones[i] || !std::string_view(a_armour->bones[i]->name.c_str()).starts_with("NPC "))
					continue;
				for (std::uint32_t j = 0; j < si->skinData->GetBoneCount(); ++j)
					if (si->bones[j] && si->bones[j]->name == a_armour->bones[i]->name) {
						o_t = a_armour->skinData->GetBoneData()[i].skinToBone.Invert() * si->skinData->GetBoneData()[j].skinToBone;
						return true;
					}
			}
			return false;
		}

		// what comes off a worn piece when zone a_z breaks, every 3D part looked at (Rule::DecideZone). A body armour is judged
		// with the wearer's naked body (0.9.5); without one (gauntlets, boots, a body that cannot be read), by itself.
		std::shared_ptr<const Decision> Decide(const std::vector<Asked>& a_piece, int a_z, bool a_plates, RE::TESObjectARMO* a_armor, const Body* a_body,
			bool* o_fresh = nullptr)
		{
			using S = RE::BGSBipedObjectForm::BipedObjectSlot;
			const bool hands = a_armor->HasPartOf(S::kHands) || a_armor->HasPartOf(S::kForearms);
			const bool feet = a_armor->HasPartOf(S::kFeet) || a_armor->HasPartOf(S::kCalves);
			const bool lend = Settings::Get().ownBody;
			auto       key = KeyOf(a_piece, a_z, a_plates, hands, feet);
			key.second |= lend ? 0x800 : 0;
			key.body = a_body;
			if (auto it = g_decisions.find(key); it != g_decisions.end())
				return it->second;
			const auto                 t0 = std::chrono::steady_clock::now();
			const int                  chain = a_z / 2;
			std::vector<Rule::Shape3D> in;
			for (auto& x : a_piece) {
				std::string lower = x.name;
				std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				const bool named = Rule::IsOwnName(lower, chain);
				in.push_back({ x.m.get(), x.skin, (chain == 1 && hands) || (chain == 3 && feet) || named, chain % 2 == 0 && named });
			}
			// the body in the armour's rest pose
			Mesh            body;
			RE::NiTransform t;
			if (a_body) {
				bool fits = false;
				for (std::size_t i = 0; i < a_piece.size() && !fits; ++i)
					fits = !a_piece[i].skin && a_piece[i].instance && BodyToArmour(*a_body, a_piece[i].instance, t);
				if (fits) {
					body.tris = a_body->mesh.tris;
					body.pos.reserve(a_body->mesh.pos.size());
					for (auto& p : a_body->mesh.pos)
						body.pos.push_back(t * p);
				}
			}
			auto d = std::make_shared<Decision>(Rule::DecideZone(in, a_z, a_plates, RuleParams(), body.tris.empty() ? nullptr : &body, lend));
			g_decisions.emplace(std::move(key), d);
			if (o_fresh)
				*o_fresh = true;
			if (Settings::Get().debugLog)
				logger::info("rule: {} {}: {} ({:.1f} ms)", a_armor->GetName(), ZoneName(Bit(a_z)), d->how,
					std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			return d;
		}

		std::shared_ptr<const Body> BodyFor(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_first = false)
		{
			return a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody) ? BodyOf(a_actor, a_first) : nullptr;
		}

		// gives a private copy other vertex positions, and vertex buffers that hold them
		bool WritePositions(RE::NiSkinPartition* a_copy, const std::vector<RE::NiPoint3>& a_pos)
		{
			auto device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device || a_copy->vertexCount != a_pos.size())
				return false;
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				auto* shape = a_copy->partitions[j].buffData;
				if (!shape || !shape->rawVertexData)
					return false;
				RE::BSGraphics::VertexDesc desc = shape->vertexDesc;
				const std::uint32_t        stride = desc.GetSize(), posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
				for (std::size_t v = 0; v < a_pos.size(); ++v)
					Rule::WritePosition(shape->rawVertexData + v * stride + posAt, a_pos[v].x, a_pos[v].y, a_pos[v].z);
				D3D11_BUFFER_DESC bd{};
				bd.ByteWidth = static_cast<UINT>(a_pos.size() * stride);
				bd.Usage = D3D11_USAGE_DEFAULT;
				bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
				D3D11_SUBRESOURCE_DATA init{ shape->rawVertexData, 0, 0 };
				ID3D11Buffer*          fresh = nullptr;
				if (FAILED(device->CreateBuffer(&bd, &init, &fresh)) || !fresh)
					return false;
				if (shape->vertexBuffer)
					reinterpret_cast<ID3D11Buffer*>(shape->vertexBuffer)->Release();
				shape->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(fresh);
			}
			return true;
		}

		struct Patch
		{
			RE::NiPointer<RE::BSGeometry> geom;
			std::uint64_t                 hash = 0;
		};
		std::map<std::tuple<RE::FormID, RE::FormID, bool>, Patch> g_patches;  // actor, armour, first person
		// taken off, kept a few seconds: a frame under way may still draw it
		std::deque<std::pair<std::chrono::steady_clock::time_point, RE::NiPointer<RE::BSGeometry>>> g_oldPatches;

		void TakeBody(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_first)
		{
			auto it = g_patches.find({ a_actor->GetFormID(), a_armor->GetFormID(), a_first });
			if (it == g_patches.end())
				return;
			if (it->second.geom && it->second.geom->parent)
				it->second.geom->parent->DetachChild2(it->second.geom.get());
			if (it->second.geom)
				g_oldPatches.emplace_back(std::chrono::steady_clock::now(), it->second.geom);
			g_patches.erase(it);
		}

		// shows a_show (triangles of the body) on a_actor under a_parent (the armour's 3D). a_worn: the armour's own skin, whose
		// look (texture) it takes, or null. False: nothing shown, the parts must stay on.
		// a_sunk (0.13.0): how far each vertex goes in, in the body's own frame (empty: not at all)
		bool ShowBody(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Body& a_body, const std::vector<std::uint8_t>& a_show, RE::NiNode* a_parent, RE::BSGeometry* a_worn,
			const std::vector<RE::NiPoint3>& a_sunk, bool a_first)
		{
			std::uint64_t hash = 1469598103934665603ull ^ reinterpret_cast<std::uintptr_t>(&a_body);
			for (auto b : a_show)
				hash = (hash ^ (b ? 1u : 0u)) * 1099511628211ull;
			for (auto& d : a_sunk)
				hash = (hash ^ (std::bit_cast<std::uint32_t>(d.x) + 3ull * std::bit_cast<std::uint32_t>(d.y) + 7ull * std::bit_cast<std::uint32_t>(d.z))) * 1099511628211ull;
			auto& mine = g_patches[{ a_actor->GetFormID(), a_armor->GetFormID(), a_first }];
			if (mine.geom && mine.hash == hash && mine.geom->parent == a_parent)
				return true;
			TakeBody(a_actor, a_armor, a_first);
			auto root = a_actor->Get3D(a_first);
			if (!root || !a_parent)
				return false;
			RE::NiPointer<RE::NiObject> made(a_body.model->Clone());
			auto*                       node = made ? netimmerse_cast<RE::NiNode*>(made.get()) : nullptr;
			if (!node || node == a_body.model.get())
				return false;
			RE::NiPointer<RE::BSGeometry> g(BodyShape(node));
			auto*                         src = a_body.geom->GetGeometryRuntimeData().skinInstance.get();
			auto*                         skin = g ? g->GetGeometryRuntimeData().skinInstance.get() : nullptr;
			if (!g || !skin || skin == src || !skin->bones || !skin->boneWorldTransforms || skin->bones == src->bones || !g->parent)
				return false;  // never touch what the loaded model itself uses
			// the bones its triangles need, on this actor
			const auto           nb = skin->skinData->GetBoneCount();
			std::vector<std::uint8_t> need(nb, 0);
			{
				auto*                      list = src->skinPartition->partitions[0].buffData;
				RE::BSGraphics::VertexDesc desc = list->vertexDesc;
				const auto                 stride = desc.GetSize(), skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING);
				for (std::size_t t = 0; t < a_show.size(); ++t)
					if (a_show[t])
						for (auto v : a_body.mesh.tris[t]) {
							const auto*   at = list->rawVertexData + static_cast<std::size_t>(v) * stride + skinAt;
							std::uint16_t w[4];
							std::memcpy(w, at, 8);
							for (int k = 0; k < 4; ++k)
								if (w[k] && at[8 + k] < nb)
									need[at[8 + k]] = 1;
						}
			}
			std::vector<RE::NiAVObject*> bones(nb, nullptr);
			for (std::uint32_t i = 0; i < nb; ++i) {
				auto* real = skin->bones[i] ? root->GetObjectByName(skin->bones[i]->name) : nullptr;
				if (!real && need[i]) {
					logger::warn("own body: {} has no bone '{}' - the part stays on", a_actor->GetDisplayFullName(), skin->bones[i] ? skin->bones[i]->name.c_str() : "?");
					return false;
				}
				bones[i] = real ? real : root;
			}
			auto copy = PrivateCopy(src->skinPartition.get());
			auto places = a_body.mesh.pos;
			for (std::size_t v = 0; v < places.size() && v < a_sunk.size(); ++v)
				places[v] += a_sunk[v];
			if (!copy || !Reduce(copy.get(), a_body.mesh, a_show, true) || !WritePositions(copy.get(), places))
				return false;
			for (std::uint32_t i = 0; i < nb; ++i) {
				skin->bones[i] = bones[i];
				skin->boneWorldTransforms[i] = &bones[i]->world;
			}
			skin->rootParent = root;
			skin->skinPartition = copy;
			g->parent->DetachChild2(g.get());
			g->name = kOwnBodyName;
			g->local = RE::NiTransform();
			g->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);

			// its look: the armour's own skin's (same texture as the rest of the body in view), else the skin's texture set
			auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(g->GetGeometryRuntimeData().shaderProperty.get());
			auto worn = a_worn ? netimmerse_cast<RE::BSLightingShaderProperty*>(a_worn->GetGeometryRuntimeData().shaderProperty.get()) : nullptr;
			if (lsp && IsGameMaterial(lsp->material)) {
				auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
				if (worn && IsGameMaterial(worn->material) && worn->material->GetFeature() == own->GetFeature()) {
					lsp->SetMaterial(worn->material, true);
				} else if (auto* txst = a_body.addon->skinTextures[a_body.sex]) {
					if (auto* fresh = static_cast<RE::BSLightingShaderMaterialBase*>(own->Create())) {
						fresh->CopyMembers(own);
						fresh->ClearTextures();
						fresh->OnLoadTextureSet(0, txst);
						lsp->SetMaterial(fresh, true);
						fresh->~BSLightingShaderMaterialBase();
						RE::free(fresh);
					}
				}
			}
			a_parent->AttachChild(g.get(), true);
			if (auto base = a_actor->GetActorBase(); base && !worn) {
				RE::NiColor tint;
				tint.red = base->bodyTintColor.red / 255.0f;
				tint.green = base->bodyTintColor.green / 255.0f;
				tint.blue = base->bodyTintColor.blue / 255.0f;
				g->UpdateBodyTint(tint);
			}
			RE::NiUpdateData ud{};
			g->Update(ud);
			g_patches[{ a_actor->GetFormID(), a_armor->GetFormID(), a_first }] = { g, hash };
			if (Settings::Get().debugLog)
				logger::info("own body: shown on {} under {} ({} triangles, {})", a_actor->GetDisplayFullName(), a_armor->GetName(),
					std::ranges::count(a_show, std::uint8_t{ 1 }), worn ? "the armour's own skin texture" : "the body's texture");
			return true;
		}

		// ------------------------------------------------------------------------------------------------ local damage (0.10.0)
		// Local.cpp works out, away from the main thread, what a piece looks like after all its blows (Damage.h). Here: what it
		// needs is copied from the worn 3D, and its answer is turned into partitions the game can draw.
		std::map<std::pair<RE::NiSkinPartition*, RE::FormID>, std::shared_ptr<Local::Source>> g_sources;  // null: not for local damage

		struct LocalState
		{
			std::shared_ptr<Local::Memory>    memory = std::make_shared<Local::Memory>();
			std::shared_ptr<Local::Answer>    answer;
			std::vector<RE::NiSkinPartition*> parts;     // what the answer and the memory are about
			const Body*                       body = nullptr;
			std::shared_ptr<const Rule::Mesh> bodyMesh;  // in the armour's rest pose
			std::uint64_t                     ready = 0, shown = 0;  // prints: what the answer is of; the triangles off when last shown
			std::uint32_t                     askedFresh = 0, number = 0;
			bool                              busy = false, noBody = false, taken = true, fell = false;
			std::vector<Dent>                 holes;
		};
		std::map<std::tuple<RE::FormID, RE::FormID, bool>, LocalState> g_local;  // actor, armour, first person
		std::uint32_t                                                  g_localNumber = 0;
		std::function<void(RE::FormID, RE::FormID)>                    g_localReady;

		std::string Lower(const char* a_s)
		{
			std::string s = a_s ? a_s : "";
			std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
			return s;
		}

		std::string TexturePath(const char* a_p)
		{
			const std::string s = Lower(a_p);
			if (s.empty())
				return s;
			const auto at = s.find("textures\\");
			return at != std::string::npos ? s.substr(at) : "textures\\" + s;
		}

		std::string WordsOf(RE::TESObjectARMO* a_armor)
		{
			std::string w = a_armor->IsClothing() ? "clothing" : a_armor->IsHeavyArmor() ? "heavy" : "light";
			a_armor->ForEachKeyword([&](RE::BGSKeyword* a_kw) {
				const auto id = Lower(a_kw ? a_kw->GetFormEditorID() : "");
				if (id.starts_with("armormaterial"))
					w += " " + id.substr(13);
				return RE::BSContainer::ForEachResult::kContinue;
			});
			if (a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kShield))
				w += " shield";
			return w + " " + Lower(a_armor->GetName());
		}

		std::shared_ptr<Local::Source> SourceOf(RE::BSGeometry* a_geom, RE::NiSkinPartition* a_parts, const Mesh& a_m, bool a_skin, RE::TESObjectARMO* a_armor)
		{
			auto [it, fresh] = g_sources.try_emplace({ a_parts, a_armor->GetFormID() });
			if (!fresh)
				return it->second;
			auto*                      list = a_parts->partitions[0].buffData;
			RE::BSGraphics::VertexDesc desc = list->vertexDesc;
			const std::size_t          bytes = static_cast<std::size_t>(a_parts->vertexCount) * desc.GetSize();
			const char*                why = nullptr;
			if (a_parts->vertexCount > 55000)
				why = "too many vertices";
			if (desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0)
				why = "unknown vertex format";
			for (std::uint32_t j = 1; j < a_parts->numPartitions && !why; ++j) {
				auto* o = a_parts->partitions[j].buffData;
				if (o->vertexDesc.GetSize() != desc.GetSize() || (o->rawVertexData != list->rawVertexData && std::memcmp(o->rawVertexData, list->rawVertexData, bytes) != 0))
					why = "its partitions hold different vertices";
			}
			if (why) {
				logger::info("local: '{}' of {} keeps its shape: {}", a_geom->name.c_str(), a_armor->GetName(), why);
				return nullptr;
			}
			auto s = std::make_shared<Local::Source>();
			s->mesh.stride = desc.GetSize();
			static_assert(sizeof(desc) == sizeof(s->mesh.desc));
			std::memcpy(&s->mesh.desc, &desc, sizeof(desc));
			s->mesh.raw.assign(list->rawVertexData, list->rawVertexData + bytes);
			for (auto& t : a_m.tris)
				s->mesh.tris.push_back({ t[0], t[1], t[2] });
			s->pos.reserve(a_m.pos.size());
			for (auto& p : a_m.pos)
				s->pos.emplace_back(p);
			s->skin = a_skin;
			NameSource(a_geom, a_armor, *s);
			it->second = s;
			return s;
		}

		// why the last list could not be made, for the log
		const char*  g_why = "";
		std::nullptr_t No(const char* a_why)
		{
			g_why = a_why;
			return nullptr;
		}

		// a private partition drawing a_tris (a_tags: the triangle of the source each comes from, which says its partition) on
		// the vertices a_raw, however many they are
		RE::NiPointer<RE::NiSkinPartition> NewLists(RE::NiSkinPartition* a_src, const Mesh& a_m, const std::vector<std::uint8_t>& a_raw, std::uint32_t a_stride,
			const std::vector<std::array<std::uint32_t, 3>>& a_tris, const std::vector<std::uint32_t>& a_tags, const std::vector<std::uint8_t>* a_remove, std::uint64_t a_desc)
		{
			auto              device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			const std::size_t count = a_stride ? a_raw.size() / a_stride : 0;
			if (!device || count == 0 || count > 65535 || a_tris.size() != a_tags.size() || a_m.partEnd.size() != a_src->numPartitions)
				return No("counts out of bounds");
			std::vector<std::vector<std::uint16_t>> lists(a_src->numPartitions);
			for (std::size_t t = 0; t < a_tris.size(); ++t) {
				const auto tag = a_tags[t];
				if (tag >= a_m.tris.size())
					return No("a triangle of no source");
				if (a_remove && !a_remove->empty() && (*a_remove)[tag])
					continue;
				auto& l = lists[static_cast<std::size_t>(std::ranges::upper_bound(a_m.partEnd, tag) - a_m.partEnd.begin())];
				for (auto v : a_tris[t]) {
					if (v >= count)
						return No("a vertex out of the list");
					l.push_back(static_cast<std::uint16_t>(v));
				}
			}
			auto copy = PrivateCopy(a_src);
			if (!copy)
				return No("the engine made no private copy");
			std::unordered_set<const void*> seen;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto *mine = copy->partitions[j].buffData, *theirs = a_src->partitions[j].buffData;
				if (lists[j].size() / 3 > 65535 || !mine->rawVertexData || mine->rawVertexData == theirs->rawVertexData || mine->rawIndexData == theirs->rawIndexData ||
					(mine->vertexDesc.GetSize() != a_stride && mine->vertexDesc.GetSize() + 4 != a_stride) || (a_desc & 0xF) * 4 != a_stride || !seen.insert(mine).second || !seen.insert(mine->rawIndexData).second)
					return No("the copy shares its lists, or another vertex size");  // only lists that are ours alone are replaced
			}
			ID3D11Buffer* vertices = nullptr;
			{
				D3D11_BUFFER_DESC bd{};
				bd.ByteWidth = static_cast<UINT>(a_raw.size());
				bd.Usage = D3D11_USAGE_DEFAULT;
				bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
				D3D11_SUBRESOURCE_DATA init{ a_raw.data(), 0, 0 };
				if (FAILED(device->CreateBuffer(&bd, &init, &vertices)) || !vertices)
					return No("no vertex buffer");
			}
			// the vertices first, for every partition, so that the copy is whole whatever fails after
			std::unordered_map<std::uint8_t*, std::uint8_t*> remade;  // two partitions sharing a list go on sharing one
			bool                                             ok = true;
			for (std::uint32_t j = 0; j < copy->numPartitions && ok; ++j) {
				auto [it, first] = remade.try_emplace(copy->partitions[j].buffData->rawVertexData, nullptr);
				if (first) {
					it->second = static_cast<std::uint8_t*>(RE::malloc(a_raw.size()));
					ok = it->second != nullptr;
				}
			}
			if (!ok) {
				for (auto& [was, now] : remade)
					RE::free(now);
				vertices->Release();
				return No("no memory for the vertices");
			}
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto* shape = copy->partitions[j].buffData;
				shape->rawVertexData = remade[shape->rawVertexData];
				if (shape->vertexDesc.GetSize() != a_stride) {  // 0.15.0: with colours added
					std::memcpy(&shape->vertexDesc, &a_desc, sizeof(a_desc));
					std::memcpy(&copy->partitions[j].vertexDesc, &a_desc, sizeof(a_desc));
				}
				if (shape->vertexBuffer)
					reinterpret_cast<ID3D11Buffer*>(shape->vertexBuffer)->Release();
				vertices->AddRef();
				shape->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(vertices);
			}
			for (auto& [was, now] : remade) {
				std::memcpy(now, a_raw.data(), a_raw.size());
				RE::free(was);
			}
			vertices->Release();
			copy->vertexCount = static_cast<std::uint32_t>(count);
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto& part = copy->partitions[j];
				auto* shape = part.buffData;
				auto& l = lists[j];
				if (l.empty())
					l.assign(3, 0);  // an emptied partition keeps one empty triangle
				const std::size_t bytes = l.size() * sizeof(std::uint16_t);
				D3D11_BUFFER_DESC bd{};
				bd.ByteWidth = static_cast<UINT>(bytes);
				bd.Usage = D3D11_USAGE_DEFAULT;
				bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
				D3D11_SUBRESOURCE_DATA init{ l.data(), 0, 0 };
				ID3D11Buffer*          indices = nullptr;
				auto*                  idx = static_cast<std::uint16_t*>(RE::malloc(bytes));
				auto*                  tri = part.triList ? static_cast<std::uint16_t*>(RE::NiMalloc(bytes)) : nullptr;
				if (!idx || (part.triList && !tri) || FAILED(device->CreateBuffer(&bd, &init, &indices)) || !indices) {
					if (idx)
						RE::free(idx);
					if (tri)
						RE::NiFree(tri);
					return No("no memory or buffer for the triangles");  // never shown: the copy goes with its lists
				}
				std::memcpy(idx, l.data(), bytes);
				RE::free(shape->rawIndexData);
				shape->rawIndexData = idx;
				if (tri) {
					std::memcpy(tri, l.data(), bytes);
					RE::NiFree(part.triList);
					part.triList = tri;
				}
				if (shape->indexBuffer)
					reinterpret_cast<ID3D11Buffer*>(shape->indexBuffer)->Release();
				shape->indexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(indices);
				part.triangles = static_cast<std::uint16_t>(l.size() / 3);
			}
			return copy;
		}

		// the naked body in the rest pose of the armour a_skin belongs to
		std::shared_ptr<const Rule::Mesh> BodyIn(const Body& a_body, RE::NiSkinInstance* a_skin)
		{
			RE::NiTransform t;
			if (!BodyToArmour(a_body, a_skin, t))
				return nullptr;
			auto m = std::make_shared<Rule::Mesh>();
			m->tris = a_body.mesh.tris;
			m->pos.reserve(a_body.mesh.pos.size());
			for (auto& p : a_body.mesh.pos)
				m->pos.push_back(t * p);
			return m;
		}

		// a place of a 3D part's rest pose, in the frame of the bone nearest to it
		bool ToBone(RE::NiSkinInstance* a_skin, const RE::NiPoint3& a_p, Dent& o_d)
		{
			float best = (std::numeric_limits<float>::max)();
			for (std::uint32_t i = 0; i < a_skin->skinData->GetBoneCount(); ++i) {
				if (!a_skin->bones[i] || !std::string_view(a_skin->bones[i]->name.c_str()).starts_with("NPC "))
					continue;
				const RE::NiPoint3 l = a_skin->skinData->GetBoneData()[i].skinToBone * a_p;
				if (l.Length() < best) {
					best = l.Length();
					o_d.bone = a_skin->bones[i]->name;
					o_d.local = l;
				}
			}
			return best < 1e30f;
		}

		// the blows of a_look in the rest pose of a piece (a_first: first person, where only the arms are)
		std::vector<Damage::Hit> HitsOf(const Look& a_look, const std::vector<RE::NiSkinInstance*>& a_skins, bool a_first)
		{
			std::vector<Damage::Hit> out;
			for (auto& b : *a_look.blows) {
				const int z = Rule::ZoneIndexOfBone(b.bone.c_str());
				if (a_first && (z < 0 || z > 3))
					continue;
				bool found = false;
				for (auto* skin : a_skins) {
					for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount() && !found; ++i)
						if (skin->bones[i] && skin->bones[i]->name == b.bone) {
							const auto toMesh = skin->skinData->GetBoneData()[i].skinToBone.Invert();
							out.push_back({ Rule::D3(toMesh * b.local), Rule::D3(toMesh.rotate * b.dirLocal), b.strength,
								static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(b.radius)) - 1, 0, 7)) });
							found = true;
						}
					if (found)
						break;
				}
			}
			return out;
		}

		Tracked* Find(RE::BSGeometry* a_geom)
		{
			for (auto& t : g_tracked)
				if (t.geom.get() == a_geom)
					return &t;
			return nullptr;
		}
	}

	int Index(std::uint32_t a_zone)
	{
		for (int i = 0; i < kZoneCount; ++i)
			if (a_zone == Bit(i))
				return i;
		return -1;
	}

	const char* ZoneName(std::uint32_t a_zone)
	{
		static constexpr const char* kNames[kZoneCount]{ "left pauldron", "right pauldron", "left arm plates", "right arm plates",
			"left tasset", "right tasset", "left leg plates", "right leg plates" };
		const int i = Index(a_zone);
		return i < 0 ? "none" : kNames[i];
	}

	std::uint32_t ZoneOfBone(std::string_view a_n)
	{
		const int z = Rule::ZoneIndexOfBone(a_n);
		return z < 0 ? kNone : Bit(z);
	}

	namespace
	{
		bool ApplyOne(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look, std::uint32_t a_newZone, std::vector<FallenPart>* o_pieces,
			bool a_firstPerson);
	}

	// the third-person 3D, and the player's first-person 3D too (its own parts, checked on their own; nothing falls
	// from it: the third-person piece already does)
	namespace
	{
		// the zones that really came off in third person, by (actor, piece): first person follows them (step 5, 0.7.6:
		// 22 of 888 first-person meshes would otherwise lose a plate the third-person piece keeps)
		std::unordered_map<std::uint64_t, std::uint32_t> g_cut3P;
		std::unordered_map<std::uint64_t, std::uint32_t> g_body3P;  // 0.14.0: those of them gone on the actor's own body
		std::unordered_map<std::uint64_t, std::uint32_t> g_hung;
		std::uint64_t Key3P(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			return (static_cast<std::uint64_t>(a_actor->GetFormID()) << 32) | a_armor->GetFormID();
		}
		Look FirstPersonLook(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look)
		{
			Look l = a_look;
			if (Settings::Get().firstPersonFollows)
				if (auto it = g_cut3P.find(Key3P(a_actor, a_armor)); it != g_cut3P.end())
					l.zones &= it->second;
			l.hang = l.hangMore = 0;  // the pauldrons are hardly seen from there
			return l;
		}
	}

	namespace
	{
		std::unordered_set<RE::FormID> g_cutActors;  // enemies showing a cut or a dent now (step 17)
	}

	bool Apply(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look, std::uint32_t a_newZone, std::vector<FallenPart>* o_pieces)
	{
		const bool showing = a_look.zones || (a_look.dents && !a_look.dents->empty()) || (a_look.tears && !a_look.tears->empty()) ||
		                     (a_look.chips && !a_look.chips->empty()) || (a_look.blows && !a_look.blows->empty());
		if (a_actor && !a_actor->IsPlayerRef() && !a_actor->IsPlayerTeammate()) {
			const auto& s = Settings::Get();
			if (!showing) {
				g_cutActors.erase(a_actor->GetFormID());
			} else {
				// step 17: an enemy far away is cut when it comes closer (the check of every second shows it then); at most
				// iMaxCutActors enemies at once
				auto player = RE::PlayerCharacter::GetSingleton();
				if (player && s.cutDistance > 0.0f && a_actor->GetPosition().GetDistance(player->GetPosition()) > s.cutDistance)
					return false;
				if (s.maxCutActors > 0 && !g_cutActors.contains(a_actor->GetFormID()) && static_cast<int>(g_cutActors.size()) >= s.maxCutActors)
					return false;
			}
		}
		if (a_actor && a_armor && !(a_look.blows && !a_look.blows->empty()))
			for (const bool first : { false, true })
				g_local.erase({ a_actor->GetFormID(), a_armor->GetFormID(), first });  // repaired, or local damage switched off
		bool any = ApplyOne(a_actor, a_armor, a_look, a_newZone, o_pieces, false);
		if (any && showing && a_actor && !a_actor->IsPlayerRef() && !a_actor->IsPlayerTeammate())
			g_cutActors.insert(a_actor->GetFormID());
		if (a_actor && a_actor->IsPlayerRef())
			any = ApplyOne(a_actor, a_armor, FirstPersonLook(a_actor, a_armor, a_look), Cut::kNone, nullptr, true) || any;
		return any;
	}

	namespace
	{
	bool ApplyOne(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look, std::uint32_t a_newZone, std::vector<FallenPart>* o_pieces,
		bool a_firstPerson)
	{
		const auto&         s = Settings::Get();
		const Rule::Params  ruleParams = RuleParams();
		const std::uint32_t a_zones = a_look.zones;
		if (s.excludeHairJewellery && IsHairOrJewellery(a_armor) && (a_zones || a_look.dents || a_look.tears || a_look.chips || a_look.blows))
			return false;  // hair, jewellery: never cut (step 16)
		if (IsBodyObject(a_armor) && (a_zones || a_look.hang || a_look.dents || a_look.tears || a_look.chips || a_look.blows))
			return false;  // 0.15.4: a body object (GT Softbody, TNG): never cut
		const bool showing = a_zones || a_look.hang || a_look.dents || a_look.tears || a_look.chips || a_look.blows;
		const std::uint32_t zoneKey = ZoneKey(a_look);
		if (showing && (g_disabled.contains(a_armor->GetFormID()) || Exclusions::IsExcluded(a_actor, a_armor)))
			return false;  // switched off after failures (step 19), or excluded in the INI (step 18)
		// HDT-SMP / FSMP: FSMP copies the vertices and triangles when it builds its physics and keeps no pointer to the
		// partition (read in its sources, 09/12): replacing it is safe; a part gone still collides until FSMP rebuilds.
		if (showing && IsPhysicsArmor(a_actor, a_armor)) {
			static std::unordered_set<RE::FormID> told;
			if (told.insert(a_armor->GetFormID()).second)
				logger::info("physics: {} has HDT-SMP physics - {}", a_armor->GetName(),
					s.cutPhysicsParts ? "cut anyway (bCutPhysicsParts=1)" : "left whole (bCutPhysicsParts=0): wear and destruction only");
			if (!s.cutPhysicsParts)
				return false;
		}
		const std::uint32_t dentKey = DentKey(a_look);
		const auto          started = std::chrono::steady_clock::now();
		const bool  log = s.debugLog;
		using S = RE::BGSBipedObjectForm::BipedObjectSlot;
		const bool handsPiece = a_armor->HasPartOf(S::kHands) || a_armor->HasPartOf(S::kForearms);
		const bool feetPiece = a_armor->HasPartOf(S::kFeet) || a_armor->HasPartOf(S::kCalves);

		// the zones decided by Rule::SelectZone: all in third person but those the actor's own body is shown under
		const auto strict = [&](int a_z) { return !a_firstPerson && !(a_look.uncovered & Bit(a_z)); };

		struct Geo
		{
			RE::BSGeometry*           g = nullptr;
			RE::NiSkinInstance*       skin = nullptr;
			Tracked*                  tr = nullptr;
			bool                      skinBody = false;  // the body inside an armour: read for what is under, never cut
			bool                      read = false;
			std::shared_ptr<const Mesh> m;
			std::vector<std::uint8_t> sel[kZoneCount];
			std::vector<std::vector<std::uint8_t>> extra;  // one per tear or chip
			std::vector<const char*>  extraWhat;
			std::vector<int>          extraChip;  // the chip's index in the look's list, -1 for a tear
			std::vector<std::uint8_t> remove;
			std::vector<std::uint8_t> hang[kZoneCount];  // triangles of a part that hangs
			int                       local = -1;  // its place in the local damage's answer
		};
		std::vector<Geo> geos;
		bool             allUpToDate = true;
		ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
			auto skin = g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsCollision(g))
				return;
			Geo geo;
			geo.g = g;
			geo.skin = skin;
			geo.skinBody = IsSkin(g);
			if (!geo.skinBody) {
				geo.tr = Find(g);
				allUpToDate = allUpToDate && UpToDate(geo.tr, skin, a_look);
			}
			geos.push_back(std::move(geo));
		}, a_firstPerson);
		if (allUpToDate)
			return false;  // already shown so

		// 1. read every part; the parts of each zone asked for
		for (auto& geo : geos) {
			if (!geo.skinBody) {
				if (!geo.tr) {
					g_tracked.push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), geo.skin->skinPartition, nullptr, 0 });
					geo.tr = &g_tracked.back();
				} else if (geo.skin->skinPartition.get() != geo.tr->shown.get() && geo.skin->skinPartition.get() != geo.tr->original.get()) {
					// something else (RaceMenu / OBody body morphs, a weight change, a reload) gave it a new partition. If we
					// showed a copy of ours, the newcomer may have been built from it (holes, dents): keep our complete
					// triangles and only take its vertices, with our dents taken back out (Remorph.h). Else take it whole.
					RE::NiPointer<RE::NiSkinPartition> fresh = geo.skin->skinPartition;
					RE::NiPointer<RE::NiSkinPartition> clean;
					if (geo.tr->shown && s.remorphKeepOriginal)
						clean = Reconcile(geo.g, geo.skin, geo.tr->original.get(), geo.tr->shown.get(), fresh.get());
					geo.tr->original = clean ? clean : fresh;
					Retire(std::move(geo.tr->shown));
				}
			}
			auto* parts = geo.skinBody ? geo.skin->skinPartition.get() : geo.tr->original.get();
			const char* why = nullptr;
			geo.m = MeshOf(geo.g, geo.skin, parts, !geo.skinBody, why);
			if (!geo.m) {
				if (log && !geo.skinBody)
					logger::info("cut: '{}' not cut: {}", geo.g->name.c_str(), why ? why : "?");
				if (!geo.skinBody && why && (std::string_view(why) == "an index out of range" || std::string_view(why) == "unexpected counts" ||
													   std::string_view(why) == "positions out of range"))
					Fail(a_armor, why, true);  // lists not as expected: never touch this piece again this session
				continue;
			}
			geo.read = true;
			geo.remove.assign(geo.m->tris.size(), 0);
			if (geo.skinBody)
				continue;
			// the part's size: no tear on a tiny part (a strap, a buckle: it would just vanish)
			float partSize = 0.0f;
			{
				RE::NiPoint3 lo(1e30f, 1e30f, 1e30f), hi(-1e30f, -1e30f, -1e30f);
				for (auto& p : geo.m->pos) {
					lo = { (std::min)(lo.x, p.x), (std::min)(lo.y, p.y), (std::min)(lo.z, p.z) };
					hi = { (std::max)(hi.x, p.x), (std::max)(hi.y, p.y), (std::max)(hi.z, p.z) };
				}
				partSize = (std::max)({ hi.x - lo.x, hi.y - lo.y, hi.z - lo.z });
			}
			// tears: the triangles whose middle is within the tear's radius, oldest first, until fMaxShare of the part is
			// torn (step 4: without a cap, 15 blows left half of a piece gone and many small parts emptied)
			if (a_look.tears && partSize >= s.minPartSize) {
				std::vector<std::uint8_t> torn(geo.m->tris.size(), 0);
				std::size_t               tornCount = 0;
				for (auto& tear : *a_look.tears) {
					RE::NiPoint3 c;
					if (!ToRest(geo.skin, tear, c))
						continue;
					std::vector<std::uint8_t> sel(geo.m->tris.size(), 0);
					bool                      some = false;
					for (std::size_t t = 0; t < geo.m->tris.size(); ++t) {
						const auto&        tri = geo.m->tris[t];
						const RE::NiPoint3 mid = (geo.m->pos[tri[0]] + geo.m->pos[tri[1]] + geo.m->pos[tri[2]]) / 3.0f;
						if (mid.GetSquaredDistance(c) <= tear.radius * tear.radius) {
							sel[t] = 1;
							some = true;
						}
					}
					if (some) {
						std::size_t added = 0;
						for (std::size_t t = 0; t < sel.size(); ++t)
							added += sel[t] && !torn[t] ? 1 : 0;
						if (tornCount + added > geo.m->tris.size() * s.tearMaxShare)
							continue;  // the part is torn enough: this tear is not shown
						for (std::size_t t = 0; t < sel.size(); ++t)
							torn[t] |= sel[t];
						tornCount += added;
						geo.extra.push_back(std::move(sel));
						geo.extraWhat.push_back("tear");
						geo.extraChip.push_back(-1);
					}
				}
			}
			// chips: the separate piece nearest the point, if small
			if (a_look.chips) {
				int chipIndex = -1;
				for (auto& chip : *a_look.chips) {
					++chipIndex;
					RE::NiPoint3 c;
					if (!ToRest(geo.skin, chip, c))
						continue;
					std::size_t best = 0;
					float       bestD = (std::numeric_limits<float>::max)();
					for (std::size_t v = 0; v < geo.m->pos.size(); ++v) {
						const float d = geo.m->pos[v].GetSquaredDistance(c);
						if (d < bestD) {
							bestD = d;
							best = v;
						}
					}
					if (bestD > 15.0f * 15.0f)
						continue;
					const auto                root = geo.m->piece[best];
					std::vector<std::uint8_t> sel(geo.m->tris.size(), 0);
					std::size_t               n = 0;
					for (std::size_t t = 0; t < geo.m->tris.size(); ++t)
						if (geo.m->piece[geo.m->tris[t][0]] == root) {
							sel[t] = 1;
							++n;
						}
					// small: at most fMaxShare of the part and fMaxSize across (step 4: a chip was 17 % of its part on median)
					RE::NiPoint3 clo(1e30f, 1e30f, 1e30f), chi(-1e30f, -1e30f, -1e30f);
					for (std::size_t v = 0; v < geo.m->pos.size(); ++v)
						if (geo.m->piece[v] == root) {
							const auto& p = geo.m->pos[v];
							clo = { (std::min)(clo.x, p.x), (std::min)(clo.y, p.y), (std::min)(clo.z, p.z) };
							chi = { (std::max)(chi.x, p.x), (std::max)(chi.y, p.y), (std::max)(chi.z, p.z) };
						}
					const float chipSize = (std::max)({ chi.x - clo.x, chi.y - clo.y, chi.z - clo.z });
					if (n && n <= geo.m->tris.size() * s.chipMaxShare && chipSize <= s.chipMaxSize) {
						geo.extra.push_back(std::move(sel));
						geo.extraWhat.push_back("chip");
						geo.extraChip.push_back(chipIndex);
					}
				}
			}
			for (auto& sel : geo.extra)
				for (std::size_t t = 0; t < sel.size(); ++t)
					geo.remove[t] |= sel[t];
			if (a_zones == 0)
				continue;
			std::string lower = geo.g->name.c_str();
			std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			for (int z = 0; z < kZoneCount; ++z) {
				if (!(a_zones & Bit(z)))
					continue;
				if (strict(z))
					continue;  // decided on the whole piece, below
				const int chain = z / 2;
				const bool own = (chain == 1 && handsPiece) || (chain == 3 && feetPiece) || Rule::IsOwnName(lower, chain);
				std::string how;
				// 0.8.8: in first person (only zones gone in third person, FirstPersonLook), a pauldron or arm plate welded
				// to the first-person mesh is cut welded, else it would stay on the arms (step 5: 132 pieces)
				Rule::Params zoneParams = ruleParams;
				if (a_firstPerson && s.firstPersonWelded && s.firstPersonFollows && chain <= 1)
					zoneParams.weldedParts = true;
				geo.sel[z] = Rule::SelectParts(*geo.m, z, own, how, zoneParams);
				if (log)
					logger::info("cut: '{}' {}: {}", geo.g->name.c_str(), ZoneName(Bit(z)), how);
				for (std::size_t t = 0; t < geo.sel[z].size(); ++t)
					geo.remove[t] |= geo.sel[z][t];
			}
		}

		// 0.9.2: the zones of the third-person 3D, on every 3D part at once
		std::shared_ptr<const Body> body;
		std::vector<std::uint8_t>   bodyShow;
		std::uint32_t               bodyZones = 0;
		// 0.10.0: the local damage of this piece, if any
		const bool  useLocal = a_look.blows && !a_look.blows->empty();
		const auto  localKey = std::tuple(a_actor->GetFormID(), a_armor->GetFormID(), a_firstPerson);
		LocalState* ls = useLocal ? &g_local[localKey] : nullptr;
		Geo*            with = nullptr;      // the part whose node the lent body hangs under
		RE::BSGeometry* wornSkin = nullptr;  // the armour's own skin, for the look of the lent body
		for (auto& geo : geos)
			if (geo.read && geo.skinBody && !wornSkin)
				wornSkin = geo.g;
		// the answer is in the armour's rest pose; the body has its own
		const auto SunkOf = [&](const Body& a_body) {
			std::vector<RE::NiPoint3> sunk;
			RE::NiTransform           t;
			if (!ls || !ls->answer || ls->answer->sunk.size() != a_body.mesh.pos.size())
				return sunk;
			for (auto& geo : geos)
				if (geo.read && !geo.skinBody && BodyToArmour(a_body, geo.skin, t)) {
					const auto back = t.Invert();
					sunk.reserve(ls->answer->sunk.size());
					for (auto& d : ls->answer->sunk)
						sunk.push_back(back.rotate * d * back.scale);
					break;
				}
			return sunk;
		};
		if (ls && ls->answer)
			bodyShow = ls->answer->show;  // what its holes show already stays while the zones are looked at
		std::uint32_t hung = 0;
		if (std::uint32_t ask = a_zones | a_look.hang; ask && !a_firstPerson) {
			std::vector<Asked> piece;
			std::vector<Geo*>  of;
			for (auto& geo : geos)
				if (geo.read) {
					piece.push_back({ geo.skinBody ? geo.skin->skinPartition.get() : geo.tr->original.get(), geo.m, geo.skinBody, geo.g->name.c_str(), geo.skin });
					of.push_back(&geo);
				}
			std::shared_ptr<const Decision> decided[kZoneCount];
			for (int z = 0; z < kZoneCount; ++z) {
				if (!(ask & Bit(z)) || !strict(z))
					continue;
				if (!body)
					body = BodyFor(a_actor, a_armor);
				decided[z] = Decide(piece, z, a_look.plates && s.weldedPlates, a_armor, body.get());
				const auto& d = *decided[z];
				if (d.show.empty())
					continue;
				// the actor's own body in its place (0.9.4)
				if (bodyShow.size() < d.show.size())
					bodyShow.resize(d.show.size(), 0);
				for (std::size_t t = 0; t < d.show.size(); ++t)
					bodyShow[t] |= d.show[t];
				bodyZones |= Bit(z);
				for (std::size_t i = 0; i < of.size() && !with; ++i)
					if (!d.sel[i].empty())
						with = of[i];
			}
			if (bodyZones) {  // all its zones at once; if it cannot be shown, none of them comes off
				if (!with || !ShowBody(a_actor, a_armor, *body, bodyShow, with->g->parent, wornSkin, SunkOf(*body), false))
					bodyZones = 0;
			}
			for (int z = 0; z < kZoneCount; ++z) {
				if (!decided[z])
					continue;
				if (!decided[z]->show.empty() && !bodyZones)
					continue;  // the body could not be shown: the part stays on
				const auto& sel = decided[z]->sel;
				if (!(a_zones & Bit(z))) {
					// 0.14.0: it hangs, if it is a part of its own: what is welded to the rest cannot
					bool apart = false, welded = false;
					for (std::size_t i = 0; i < of.size() && !welded; ++i) {
						const auto& m = *of[i]->m;
						if (sel[i].empty() || m.piece.size() != m.pos.size())
							continue;
						std::unordered_set<std::uint32_t> mine;
						for (std::size_t t = 0; t < sel[i].size(); ++t)
							if (sel[i][t])
								mine.insert(static_cast<std::uint32_t>(m.piece[m.tris[t][0]]));
						apart = apart || !mine.empty();
						for (std::size_t t = 0; t < sel[i].size() && !welded; ++t)
							welded = !sel[i][t] && mine.contains(static_cast<std::uint32_t>(m.piece[m.tris[t][0]]));
					}
					if (apart && !welded) {
						hung |= Bit(z);
						for (std::size_t i = 0; i < of.size(); ++i)
							of[i]->hang[z] = sel[i];
					}
					continue;
				}
				for (std::size_t i = 0; i < of.size(); ++i) {
					of[i]->sel[z] = sel[i];
					for (std::size_t t = 0; t < sel[i].size(); ++t)
						of[i]->remove[t] |= sel[i][t];
				}
			}
		}

		// 0.9.3: a tear opens only where a surface is seen behind it; a chip never opens on the inside of the piece
		const auto CloseHoles = [&]() {
			std::vector<Rule::Shape3D> shapes;
			std::vector<Geo*>          of;
			for (auto& geo : geos)
				if (geo.read) {
					shapes.push_back({ geo.m.get(), geo.skinBody, false, false });
					of.push_back(&geo);
				}
			for (std::size_t i = 0; i < of.size(); ++i)
				for (std::size_t e = 0; e < of[i]->extra.size(); ++e) {
					if (of[i]->extraChip[e] < 0 || std::ranges::none_of(of[i]->extra[e], [](auto v) { return v != 0; }))
						continue;
					std::vector<std::vector<std::uint8_t>> one(of.size());
					one[i] = of[i]->extra[e];
					if (Rule::Through(shapes, one) > Rule::kChipThrough)
						std::ranges::fill(of[i]->extra[e], std::uint8_t{ 0 });
				}
			// the tears together with all that is already off: what is behind a tear must stay
			std::vector<std::vector<std::uint8_t>> off(of.size());
			bool                                   torn = false;
			for (std::size_t i = 0; i < of.size(); ++i) {
				off[i] = of[i]->remove;
				for (auto c : of[i]->extraChip)
					torn = torn || c < 0;
			}
			if (torn) {
				// kept while the same triangles are asked about (a dent on the same piece must not cost it again)
				DecisionKey   key{ {}, a_firstPerson ? 1 : 0 };
				std::uint64_t hash = 1469598103934665603ull;
				for (std::size_t i = 0; i < of.size(); ++i) {
					key.first.push_back(of[i]->skinBody ? of[i]->skin->skinPartition.get() : of[i]->tr->original.get());
					for (auto b : off[i])
						hash = (hash ^ (b ? 1u : 0u)) * 1099511628211ull;
				}
				auto& known = g_tears[key];
				if (known.hash != hash || known.open.size() != off.size()) {
					const auto t0 = std::chrono::steady_clock::now();
					Rule::KeepOpenTears(shapes, off);
					const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
					known = { hash, off };
					if (ms > 8.0 && g_heavyTears.insert(a_armor->GetFormID()).second)
						logger::info("tears: {} is a heavy mesh ({:.1f} ms): no further tear on it this session", a_armor->GetName(), ms);
				} else {
					off = known.open;
				}
				for (std::size_t i = 0; i < of.size(); ++i)
					for (std::size_t e = 0; e < of[i]->extra.size(); ++e)
						if (of[i]->extraChip[e] < 0)
							for (std::size_t t = 0; t < off[i].size(); ++t)
								of[i]->extra[e][t] &= off[i][t];
			}
			for (auto* g : of) {
				std::ranges::fill(g->remove, std::uint8_t{ 0 });
				for (int z = 0; z < kZoneCount; ++z)
					for (std::size_t t = 0; t < g->sel[z].size(); ++t)
						g->remove[t] |= g->sel[z][t];
				for (auto& x : g->extra)
					for (std::size_t t = 0; t < x.size(); ++t)
						g->remove[t] |= x[t];
			}
		};

		// 2. a part (or tear, or chip) with nothing under it stays (else the hand, the foot or the arm would vanish with it)
		const bool anyExtra = std::ranges::any_of(geos, [](const Geo& g) { return !g.extra.empty(); });
		// 0.14.0: in first person too, the actor's own arm where a part went with nothing under it
		std::uint32_t lentZones = 0;
		if (a_firstPerson && s.ownBody && a_zones) {
			const auto own3P = g_body3P.find(Key3P(a_actor, a_armor));
			for (int z = 0; z < 4; ++z) {
				if (!(a_zones & Bit(z)) || own3P == g_body3P.end() || !(own3P->second & Bit(z)))
					continue;
				std::vector<Rule::Shape3D>             shapes;
				std::vector<std::vector<std::uint8_t>> sel;
				Geo*                                   first = nullptr;
				for (auto& geo : geos)
					if (geo.read) {
						shapes.push_back({ geo.m.get(), geo.skinBody, false, false });
						sel.push_back(geo.sel[z].empty() ? std::vector<std::uint8_t>(geo.m->tris.size(), 0) : geo.sel[z]);
						if (!first && std::ranges::any_of(geo.sel[z], [](auto v) { return v != 0; }))
							first = &geo;
					}
				if (!first)
					continue;
				if (!body)
					body = BodyFor(a_actor, a_armor, true);
				const auto mesh = body ? BodyIn(*body, first->skin) : nullptr;
				const auto seen = mesh ? Rule::LookBehind(shapes, sel, mesh.get()) : Rule::Behind{};
				if (!seen.open || seen.show.empty())
					continue;
				if (bodyShow.size() < seen.show.size())
					bodyShow.resize(seen.show.size(), 0);
				for (std::size_t t = 0; t < seen.show.size(); ++t)
					bodyShow[t] |= seen.show[t];
				if (!with)
					with = first;
				lentZones |= Bit(z);
			}
			if (lentZones && !ShowBody(a_actor, a_armor, *body, bodyShow, with->g->parent, wornSkin, SunkOf(*body), true))
				lentZones = 0;
			if (log && own3P != g_body3P.end() && own3P->second)
				logger::info("first person: {}: own arm shown for zones 0x{:02x} of 0x{:02x}", a_armor->GetName(), lentZones, own3P->second & a_zones);
		}
		if (a_zones || anyExtra) {
			Rule::Grid grid;
			grid.r = s.coverRadius;
			if (anyExtra)
				CloseHoles();
			for (auto& geo : geos)
				if (geo.read)
					grid.AddKept(*geo.m, geo.remove);
			for (auto& geo : geos) {
				if (!geo.read || geo.skinBody)
					continue;
				auto covered = [&](const std::vector<std::uint8_t>& a_sel) { return Rule::Coverage(*geo.m, grid, a_sel); };
				for (std::size_t e = 0; e < geo.extra.size(); ++e) {
					if (geo.extraChip[e] < 0)
						continue;  // a tear: decided triangle by triangle, above
					const float cover = covered(geo.extra[e]);
					if (cover < s.coverMin) {
						if (log)
							logger::info("cut: '{}' {}: kept, nothing under it ({:.2f})", geo.g->name.c_str(), geo.extraWhat[e], cover);
						std::ranges::fill(geo.extra[e], std::uint8_t{ 0 });
					}
				}
				for (int z = 0; z < kZoneCount; ++z) {
					auto& sel = geo.sel[z];
					if (sel.empty())
						continue;
					if (strict(z))
						continue;  // already looked at, more closely
					if (!a_firstPerson && (a_look.uncovered & Bit(z)))
						continue;  // the body is shown under it (UnderBody)
					if (lentZones & Bit(z))
						continue;  // the arm is shown under it
					if (std::ranges::none_of(sel, [](auto v) { return v != 0; }))
						continue;
					const float cover = covered(sel);
					if (cover < s.coverMin) {
						if (log)
							logger::info("cut: '{}' {}: kept, nothing under it ({:.2f})", geo.g->name.c_str(), ZoneName(Bit(z)), cover);
						std::ranges::fill(sel, std::uint8_t{ 0 });
					}
				}
				std::ranges::fill(geo.remove, std::uint8_t{ 0 });
				for (int z = 0; z < kZoneCount; ++z)
					for (std::size_t t = 0; t < geo.sel[z].size(); ++t)
						geo.remove[t] |= geo.sel[z][t];
				for (auto& sel : geo.extra)
					for (std::size_t t = 0; t < sel.size(); ++t)
						geo.remove[t] |= sel[t];
			}
		}
		if (!a_firstPerson && a_actor) {
			std::uint32_t cut = a_look.uncovered & a_zones;
			for (auto& geo : geos)
				for (int z = 0; z < kZoneCount; ++z)
					if (std::ranges::any_of(geo.sel[z], [](auto v) { return v != 0; }))
						cut |= Bit(z);
			g_cut3P[Key3P(a_actor, a_armor)] = cut;
			g_body3P[Key3P(a_actor, a_armor)] = cut & bodyZones;
			g_hung[Key3P(a_actor, a_armor)] = hung;
		}
		if (!bodyZones && !lentZones && !(ls && ls->answer && !ls->answer->show.empty()))
			TakeBody(a_actor, a_armor, a_firstPerson);

		// 0.10.0: the local damage, on what is left of the piece
		bool waiting = false;  // being worked out: what was shown until now stays meanwhile
		if (ls) {
			std::vector<Geo*>                 of;
			std::vector<RE::NiSkinPartition*> parts;
			std::vector<RE::NiSkinInstance*>  skins;
			Local::Ask                        ask;
			for (auto& geo : geos)
				if (geo.read) {
					auto* p = geo.skinBody ? geo.skin->skinPartition.get() : geo.tr->original.get();
					auto  src = SourceOf(geo.g, p, *geo.m, geo.skinBody, a_armor);
					if (!src)
						continue;
					geo.local = static_cast<int>(of.size());
					of.push_back(&geo);
					parts.push_back(p);
					skins.push_back(geo.skin);
					ask.parts.push_back({ src, geo.remove });
				}
			const bool lend = s.ownBody && !ls->noBody;
			if (!body && lend)
				body = BodyFor(a_actor, a_armor, a_firstPerson);
			const Body* lent = lend ? body.get() : nullptr;
			if (ls->parts != parts || ls->body != lent) {
				// another 3D (a new body shape, a reload): what was found on the old one says nothing of it
				const auto askedFresh = ls->askedFresh;
				const bool noBody = ls->noBody;
				*ls = LocalState{};
				ls->askedFresh = askedFresh;
				ls->noBody = noBody;
				ls->number = ++g_localNumber;
				ls->parts = parts;
				ls->body = lent;
				for (std::size_t i = 0; i < of.size() && lent && !ls->bodyMesh; ++i)
					if (!of[i]->skinBody)
						ls->bodyMesh = BodyIn(*lent, of[i]->skin);
			}
			auto          mix = [](std::uint64_t h, std::uint64_t v) { return (h ^ v) * 1099511628211ull; };
			std::uint64_t off = 1469598103934665603ull;
			for (auto* g : of) {
				off = mix(off, 7);
				for (auto b : g->remove)
					off = mix(off, b ? 1u : 0u);
			}
			std::uint64_t print = mix(off, dentKey);
			off = mix(off, zoneKey >> 8);  // a part that begins to hang is shown at once
			print = mix(print, a_look.scorch ? 3u : 2u);
			for (float f : { s.localDepth, s.localChunk, s.localToughness })
				print = mix(print, std::bit_cast<std::uint32_t>(f));
			print |= 1;
			if (of.empty()) {
				ls->ready = print;
				ls->answer = nullptr;
			}
			if (ls->ready != print) {
				waiting = true;
				if (!ls->busy) {
					ask.hits = HitsOf(a_look, skins, a_firstPerson);
					ask.body = ls->bodyMesh;
					ask.params.dentDepth = s.localDepth;
					ask.params.chunkScale = s.localChunk;
					ask.params.toughness = s.localToughness;
					ask.params.maxNew = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate() ? 16000 : 6000;  // enemies: less detail
					ask.memory = ls->memory;
					ask.scorch = a_look.scorch;
					ask.fresh = !a_firstPerson && a_look.freshKey != 0 && a_look.freshKey != ls->askedFresh;
					ls->askedFresh = a_look.freshKey;
					ls->busy = true;
					const auto number = ls->number;
					const auto blows = ask.hits.size();
					Local::Submit(std::move(ask), [localKey, number, print, blows](std::shared_ptr<Local::Answer> a_answer, double a_ms) {
						auto it = g_local.find(localKey);
						if (it == g_local.end() || it->second.number != number)
							return;  // repaired, reloaded, or another 3D meanwhile
						auto& mine = it->second;
						mine.busy = false;
						mine.ready = print;
						mine.answer = a_answer;
						mine.taken = false;
						mine.fell = a_answer && a_answer->fell;
						if (Settings::Get().debugLog)
							logger::info("local: {:08X} on {:08X}{}: {} blow(s) worked out in {:.1f} ms, {} hole(s), {:.1f} % off{}", std::get<1>(localKey),
								std::get<0>(localKey), std::get<2>(localKey) ? " (first person)" : "", blows, a_ms, a_answer ? a_answer->holes.size() : 0,
								a_answer ? a_answer->gone * 100.0f : 0.0f, !a_answer ? " - FAILED" : a_answer->fell ? ", a piece falls" : "");
						if (g_localReady)
							g_localReady(std::get<0>(localKey), std::get<1>(localKey));
					});
				}
				const bool asShown = std::ranges::none_of(geos, [](const Geo& g) {
					return !g.skinBody && g.tr && g.skin->skinPartition.get() != (g.tr->shown ? g.tr->shown.get() : g.tr->original.get());
				});
				if (ls->shown == off && asShown)
					return false;  // nothing to change until then
			}
			// the wearer's own body in the holes
			if (ls->answer && !ls->answer->show.empty()) {
				if (bodyShow.size() < ls->answer->show.size())
					bodyShow.resize(ls->answer->show.size(), 0);
				for (std::size_t t = 0; t < ls->answer->show.size(); ++t)
					bodyShow[t] |= ls->answer->show[t];
				for (std::size_t i = 0; i < of.size() && !with; ++i)
					if (!of[i]->skinBody)
						with = of[i];
				if (!lent || !with || !ShowBody(a_actor, a_armor, *lent, bodyShow, with->g->parent, wornSkin, SunkOf(*lent), a_firstPerson)) {
					logger::info("local: {}: the body cannot be shown - its holes stay closed there", a_armor->GetName());
					const auto askedFresh = ls->askedFresh;
					*ls = LocalState{};  // asked again without it
					ls->askedFresh = askedFresh;
					ls->noBody = true;
					ls->number = ++g_localNumber;
					ls->parts = parts;
					waiting = true;
				}
			}
			ls->shown = off;
			if (ls->answer && !waiting) {
				// where it is open, for the protection there
				ls->holes.clear();
				for (auto& h : ls->answer->holes) {
					Dent d;
					d.radius = h.radius;
					if (h.part >= 0 && h.part < static_cast<int>(of.size()) &&
						ToBone(of[static_cast<std::size_t>(h.part)]->skin, { static_cast<float>(h.pos.x), static_cast<float>(h.pos.y), static_cast<float>(h.pos.z) }, d))
						ls->holes.push_back(d);
				}
			}
		}

		// 0.14.0: how each loose part hangs: one hinge for all its 3D shapes
		std::optional<Hang::Hinge> hinge[kZoneCount];
		for (int z = 0; z < kZoneCount; ++z) {
			if (!(hung & Bit(z)))
				continue;
			std::vector<Rule::D3> points;
			for (auto& geo : geos) {
				std::vector<std::uint8_t> used(geo.hang[z].empty() ? 0 : geo.m->pos.size(), 0);
				for (std::size_t t = 0; t < geo.hang[z].size(); ++t)
					if (geo.hang[z][t])
						for (auto v : geo.m->tris[t])
							used[v] = 1;
				for (std::size_t v = 0; v < used.size(); ++v)
					if (used[v])
						points.emplace_back(geo.m->pos[v]);
			}
			hinge[z] = Hang::Find(points, a_armor->GetFormID() / 7 + static_cast<std::uint32_t>(z) / 2, (a_look.hangMore & Bit(z)) ? 1.0 : 0.55);
		}

		// 3. show it
		bool any = false;
		for (auto& geo : geos) {
			if (geo.skinBody)
				continue;
			Tracked* tr = geo.tr;
			auto*    skin = geo.skin;
			if (!tr)
				continue;
			if (zoneKey == 0 && dentKey == 0) {
				if (skin->skinPartition.get() != tr->original.get()) {
					Give(*tr, skin, tr->original);
					any = true;
				}
				Retire(std::move(tr->shown));
				tr->zones = 0;
				tr->dentKey = 0;
				continue;
			}
			// whatever happens below, this part is settled for a_zones (no retry every second)
			RE::NiPointer<RE::NiSkinPartition> before = skin->skinPartition;
			auto settleWhole = [&]() {
				Give(*tr, skin, tr->original);
				if (before.get() != tr->original.get())
					Retire(std::move(before));
				Retire(std::move(tr->shown));
				tr->zones = zoneKey;
				tr->dentKey = waiting ? kWaiting : dentKey;
			};
			// 0.10.0: the mesh as the blows left it. It already lacks what had come off; what came off since is left out here
			const Local::Answer::Out* out = nullptr;
			if (ls && ls->answer && geo.read && geo.local >= 0 && geo.local < static_cast<int>(ls->answer->parts.size()))
				out = &ls->answer->parts[static_cast<std::size_t>(geo.local)];
			RE::NiPointer<RE::NiSkinPartition> damaged;
			// 0.14.0: the same lists, with the loose parts turned around their last strap
			const auto Hung = [&](const Damage::Mesh& a_mesh, const std::vector<std::uint32_t>& a_tags) {
				auto raw = a_mesh.raw;
				for (int z = 0; z < kZoneCount; ++z) {
					if (!hinge[z] || geo.hang[z].empty())
						continue;
					std::vector<std::uint8_t> flag(a_mesh.Count(), 0);
					for (std::size_t t = 0; t < a_mesh.tris.size(); ++t)
						if (a_tags[t] < geo.hang[z].size() && geo.hang[z][a_tags[t]])
							for (auto v : a_mesh.tris[t])
								flag[v] = 1;
					Hang::Apply(raw, a_mesh.stride, a_mesh.desc, flag, *hinge[z]);
				}
				return NewLists(tr->original.get(), *geo.m, raw, a_mesh.stride, a_mesh.tris, a_tags, &geo.remove, a_mesh.desc);
			};
			bool hangs = false;
			for (int z = 0; z < kZoneCount; ++z)
				hangs = hangs || (hinge[z] && std::ranges::any_of(geo.hang[z], [](auto v) { return v != 0; }));
			if (hangs && !(out && out->touched)) {
				if (auto src = SourceOf(geo.g, tr->original.get(), *geo.m, false, a_armor)) {
					std::vector<std::uint32_t> tags(src->mesh.tris.size());
					std::iota(tags.begin(), tags.end(), 0u);
					damaged = Hung(src->mesh, tags);
				}
			}
			if (out && out->touched) {
				const auto& mesh = out->r.mesh;
				damaged = hangs ? Hung(mesh, mesh.part) : NewLists(tr->original.get(), *geo.m, mesh.raw, mesh.stride, mesh.tris, mesh.part, &geo.remove, mesh.desc);
				if (!damaged) {
					logger::warn("local: '{}': its lists could not be made: {} ({} vertices, {} triangles)", geo.g->name.c_str(), g_why, mesh.Count(), mesh.tris.size());
					Fail(a_armor, "local damage failed");
				} else if (o_pieces && !ls->taken && !waiting && !out->falls.empty()) {
					auto       tris = out->falls;
					const auto raw = Compact(mesh, tris);
					if (auto bit = NewLists(tr->original.get(), *geo.m, raw, mesh.stride, tris, out->fallsPart, nullptr, mesh.desc))
						o_pieces->push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), bit });
				}
			}
			const std::uint32_t removed = geo.read ? static_cast<std::uint32_t>(std::ranges::count(geo.remove, std::uint8_t{ 1 })) : 0;
			if (!damaged && removed == 0 && (dentKey == 0 || !geo.read || !a_look.dents)) {
				settleWhole();
				continue;
			}
			auto copy = damaged ? damaged : PrivateCopy(tr->original.get());
			if (!copy || (removed && !damaged && !Reduce(copy.get(), *geo.m, geo.remove, false))) {
				logger::warn("cut: '{}': the private copy could not be made - left whole", geo.g->name.c_str());
				Fail(a_armor, "private copy failed");
				settleWhole();
				continue;
			}
			const std::uint32_t dented = damaged ? 1 : dentKey ? PressDents(copy.get(), tr->original.get(), skin, *geo.m, a_look) : 0;
			if (removed == 0 && dented == 0) {
				settleWhole();  // no dent lands on this part
				continue;
			}
			Give(*tr, skin, copy);
			if (before.get() != tr->original.get())
				Retire(std::move(before));
			Retire(std::move(tr->shown));
			tr->shown = copy;
			tr->zones = zoneKey;
			tr->dentKey = waiting ? kWaiting : dentKey;
			any = true;

			// the newest chip: did it take something off? (its part falls, as a plate does)
			if (a_look.chips && !a_look.chips->empty()) {
				const int last = static_cast<int>(a_look.chips->size()) - 1;
				for (std::size_t e = 0; e < geo.extra.size(); ++e) {
					if (geo.extraChip[e] != last || std::ranges::none_of(geo.extra[e], [](auto v) { return v != 0; }))
						continue;
					if (a_look.lastChipOff)
						*a_look.lastChipOff = true;
					if (o_pieces) {
						auto bit = PrivateCopy(tr->original.get());
						if (bit && Reduce(bit.get(), *geo.m, geo.extra[e], true))
							o_pieces->push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), bit });
					}
				}
			}
			const int nz = Index(a_newZone);
			if (o_pieces && nz >= 0 && std::ranges::any_of(geo.sel[nz], [](auto v) { return v != 0; })) {
				auto plates = PrivateCopy(tr->original.get());
				if (plates && Reduce(plates.get(), *geo.m, geo.sel[nz], true))
					o_pieces->push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), plates });
			}
		}
		if (ls && !waiting && !a_firstPerson && o_pieces)
			ls->taken = true;
		if (log && any)
			logger::info("cut: {} shown in {:.2f} ms ({} part(s))", a_armor->GetName(),
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count(), geos.size());
		return any;
	}
	}

	std::vector<FallenPart> WholeParts(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		std::vector<FallenPart> out;
		ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
			auto skin = g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsSkin(g) || IsCollision(g))
				return;
			if (netimmerse_cast<RE::BSDynamicTriShape*>(g))
				return;
			if (auto copy = PrivateCopy(skin->skinPartition.get()))
				out.push_back({ RE::NiPointer<RE::BSGeometry>(g), copy });
		});
		return out;
	}

	bool IsShown(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look)
	{
		bool shown = true;
		for (const bool first : { false, true }) {
			if (first && !(a_actor && a_actor->IsPlayerRef()))
				break;
			ForEachArmorGeometry(
				a_actor, a_armor, [&](RE::BSGeometry* g) {
					auto skin = g->GetGeometryRuntimeData().skinInstance.get();
					if (skin && skin->skinData && skin->bones && skin->skinPartition && !IsSkin(g) && !IsCollision(g))
						shown = shown && UpToDate(Find(g), skin, first ? FirstPersonLook(a_actor, a_armor, a_look) : a_look);
				},
				first);
		}
		return shown;
	}

	namespace
	{
		// the third-person 3D parts of a worn piece, as Decide wants them (same order as ApplyOne)
		std::vector<Asked> AskedOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			std::vector<Asked> out;
			ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
				auto skin = g->GetGeometryRuntimeData().skinInstance.get();
				if (!skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsCollision(g))
					return;
				auto*       tr = Find(g);
				const char* why = nullptr;
				Asked       x;
				x.skin = IsSkin(g);
				x.name = g->name.c_str();
				x.parts = tr ? tr->original.get() : skin->skinPartition.get();
				x.instance = skin;
				x.m = MeshOf(g, skin, x.parts, !x.skin, why);
				if (x.m)
					out.push_back(std::move(x));
			});
			return out;
		}
	}

	std::vector<std::string> Analyze(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_plates)
	{
		std::vector<std::string> out;
		if (!a_actor || !a_armor)
			return out;
		if (IsHairOrJewellery(a_armor) || IsBodyObject(a_armor) || Exclusions::IsExcluded(a_actor, a_armor) || g_disabled.contains(a_armor->GetFormID())) {
			out.push_back("excluded: never breaks apart");
			return out;
		}
		const auto gs = AskedOf(a_actor, a_armor);
		const auto body = BodyFor(a_actor, a_armor);
		for (int z = 0; z < kZoneCount; ++z) {
			const auto d = Decide(gs, z, a_plates && Settings::Get().weldedPlates, a_armor, body.get());
			if (d->off)
				out.push_back(std::format("{}: comes off{}", ZoneName(Bit(z)), !d->show.empty() ? " (your own body shows)" : d->how.starts_with("welded") ? " (cut out)" : ""));
			else if (d->how.find("kept") != std::string::npos)
				out.push_back(std::format("{}: stays (nothing under it)", ZoneName(Bit(z))));
		}
		if (out.empty())
			out.push_back("no separate part: wears down and gets destroyed whole");
		return out;
	}

	namespace
	{
		struct Dulled
		{
			RE::NiPointer<RE::BSGeometry> geom;
			float                         scale = 1.0f, power = 1.0f;  // the material's own values, put back at 0
			float                         amount = 0.0f;
			float                         envMap = 0.0f;  // the reflection of the surroundings: most of a metal's shine
		};
		std::unordered_map<const RE::BSGeometry*, Dulled> g_dulled;
	}

	void Dull(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, float a_amount)
	{
		std::erase_if(g_dulled, [](const auto& kv) { return !kv.second.geom || !kv.second.geom->parent; });
		ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
			if (IsSkin(g))
				return;
			auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(g->GetGeometryRuntimeData().shaderProperty.get());
			if (!lsp || !IsGameMaterial(lsp->material))
				return;  // a PBR material (Community Shaders) is left as it is
			auto it = g_dulled.find(g);
			if (it == g_dulled.end()) {
				if (a_amount <= 0.0f)
					return;
				// a copy of the material for this part alone, made the engine's way (Create + CopyMembers, then SetMaterial
				// keeps its own copy)
				auto* base = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
				auto* fresh = static_cast<RE::BSLightingShaderMaterialBase*>(base->Create());
				if (!fresh)
					return;
				fresh->CopyMembers(base);
				lsp->SetMaterial(fresh, true);
				fresh->~BSLightingShaderMaterialBase();
				RE::free(fresh);
				auto* mine = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
				if (!mine || mine == base)
					return;
				const bool env = mine->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap;
				it = g_dulled.emplace(g, Dulled{ RE::NiPointer<RE::BSGeometry>(g), mine->specularColorScale, mine->specularPower, 0.0f,
														env ? static_cast<RE::BSLightingShaderMaterialEnvmap*>(mine)->envMapScale : 0.0f }).first;
			}
			auto* mat = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
			if (std::fabs(it->second.amount - a_amount) < 0.01f)
				return;
			mat->specularColorScale = it->second.scale * (1.0f - 0.7f * a_amount);
			mat->specularPower = it->second.power * (1.0f - 0.5f * a_amount);
			if (mat->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap)
				static_cast<RE::BSLightingShaderMaterialEnvmap*>(mat)->envMapScale = it->second.envMap * (1.0f - 0.7f * a_amount);
			it->second.amount = a_amount;
		});
	}

	bool IsCollisionShape(RE::BSGeometry* a_geom) { return IsCollision(a_geom); }

	void NameSource(RE::BSGeometry* a_geom, RE::TESObjectARMO* a_armor, Local::Source& o_s)
	{
		o_s.name = Lower(a_geom->name.c_str());
		o_s.words = WordsOf(a_armor);
		auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(a_geom->GetGeometryRuntimeData().shaderProperty.get());
		auto* mat = lsp ? static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material) : nullptr;
		if (!mat || o_s.skin)
			return;
		if (IsGameMaterial(mat) && mat->textureSet) {
			// the engine keeps the order of the .nif file: 5 is the mask of the reflections
			o_s.files[0] = TexturePath(mat->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse));
			o_s.files[1] = TexturePath(mat->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kNormal));
			o_s.files[2] = TexturePath(mat->textureSet->GetTexturePath(static_cast<RE::BSTextureSet::Texture>(5)));
		} else if (mat->diffuseTexture) {
			o_s.files[0] = TexturePath(mat->diffuseTexture->name.c_str());  // Community Shaders' PBR: its other textures mean other things
		}
	}

	// only the vertices io_tris use
	std::vector<std::uint8_t> Compact(const Damage::Mesh& a_m, std::vector<std::array<std::uint32_t, 3>>& io_tris)
	{
		std::vector<std::uint8_t>                        raw;
		std::unordered_map<std::uint32_t, std::uint32_t> at;
		for (auto& t : io_tris)
			for (auto& v : t) {
				auto [it, fresh] = at.try_emplace(v, static_cast<std::uint32_t>(at.size()));
				if (fresh) {
					const auto* p = &a_m.raw[static_cast<std::size_t>(v) * a_m.stride];
					raw.insert(raw.end(), p, p + a_m.stride);
				}
				v = it->second;
			}
		return raw;
	}

	std::uint32_t Hanging(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		auto it = a_actor && a_armor ? g_hung.find(Key3P(a_actor, a_armor)) : g_hung.end();
		return it == g_hung.end() ? 0u : it->second;
	}

	LocalInfo LocalOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_take)
	{
		LocalInfo out;
		auto      it = a_actor && a_armor ? g_local.find({ a_actor->GetFormID(), a_armor->GetFormID(), false }) : g_local.end();
		if (it == g_local.end())
			return out;
		out.freshKey = it->second.busy ? 0 : it->second.askedFresh;
		if (!it->second.answer)
			return out;
		out.gone = it->second.answer->gone;
		out.struck = it->second.answer->struck;
		out.fellOf = it->second.answer->fellOf;
		out.holes = it->second.holes;
		out.fell = it->second.fell;
		if (a_take)
			it->second.fell = false;
		return out;
	}

	void OnLocalReady(std::function<void(RE::FormID, RE::FormID)> a_call) { g_localReady = std::move(a_call); }

	void ClearLocal()
	{
		g_local.clear();
		// 0.15.3: an actor whose 3D outlives the loading must not keep the marks of the game left behind
		for (auto& tr : g_tracked) {
			auto* skin = tr.geom ? tr.geom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
			if (skin && tr.shown && tr.original && skin->skinPartition.get() == tr.shown.get())
				Give(tr, skin, tr.original);
			Retire(std::move(tr.shown));
			tr.zones = tr.dentKey = 0;
		}
		for (auto& [key, patch] : g_patches)
			if (patch.geom) {
				if (patch.geom->parent)
					patch.geom->parent->DetachChild2(patch.geom.get());
				g_oldPatches.emplace_back(std::chrono::steady_clock::now(), patch.geom);
			}
		g_patches.clear();
		g_cut3P.clear();
		g_body3P.clear();
		g_hung.clear();
	}

	bool CanTear(RE::TESObjectARMO* a_armor) { return a_armor && !g_heavyTears.contains(a_armor->GetFormID()); }

	std::string DescribeSafety()
	{
		std::string s;
		for (auto& [id, what] : g_disabled)
			s += (s.empty() ? "" : "; ") + what;
		return s.empty() ? std::string("none") : s;
	}

	int Preload(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_plates)
	{
		int        read = 0;
		const auto t0 = std::chrono::steady_clock::now();
		ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
			auto skin = g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsSkin(g) || IsCollision(g))
				return;
			auto* tr = Find(g);
			auto* parts = tr ? tr->original.get() : skin->skinPartition.get();
			if (g_meshCache.contains(parts))
				return;
			const char* why = nullptr;
			MeshOf(g, skin, parts, true, why);
			++read;
		});
		if (read && Settings::Get().debugLog)
			logger::info("preload: {} on {}: {} part(s) read in {:.2f} ms", a_armor->GetName(), a_actor->GetDisplayFullName(), read,
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		if (read || Exclusions::IsExcluded(a_actor, a_armor))
			return read;
		// everything read: what each zone would lose, one zone a time (0.9.2), so that the blow that breaks it costs nothing
		const auto piece = AskedOf(a_actor, a_armor);
		const auto body = piece.empty() ? nullptr : BodyFor(a_actor, a_armor);
		for (int z = 0; z < kZoneCount && !piece.empty(); ++z) {
			bool fresh = false;
			Decide(piece, z, a_plates && Settings::Get().weldedPlates, a_armor, body.get(), &fresh);
			if (fresh)
				return 1;
		}
		return 0;
	}

	void Housekeeping()
	{
		std::erase_if(g_cutActors, [](RE::FormID a_id) {
			auto a = RE::TESForm::LookupByID<RE::Actor>(a_id);
			return !a || !a->Is3DLoaded() || a->IsDead();
		});
		const auto now = std::chrono::steady_clock::now();
		while (!g_retired.empty() && now - g_retired.front().at > 5s)
			g_retired.pop_front();
		while (!g_oldPatches.empty() && now - g_oldPatches.front().first > 5s)
			g_oldPatches.pop_front();
		std::erase_if(g_tracked, [](const Tracked& t) { return !t.geom || !t.geom->parent; });
		// a partition only the cache still holds: its 3D is gone
		std::erase_if(g_meshCache, [](const auto& e) { return !e.second.keep || e.second.keep->GetRefCount() <= 1; });
		// and the decisions made on it (another partition may get its address)
		const auto gone = [](const auto& e) { return std::ranges::any_of(e.first.first, [](auto* p) { return !g_meshCache.contains(p); }); };
		std::erase_if(g_sources, [](const auto& e) { return !g_meshCache.contains(e.first.first); });
		std::erase_if(g_local, [](const auto& e) {
			auto a = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(e.first));
			return !a || !a->Is3DLoaded() || a->IsDead() || std::ranges::any_of(e.second.parts, [](auto* p) { return !g_meshCache.contains(p); });
		});
		std::erase_if(g_decisions, gone);
		std::erase_if(g_tears, gone);
		std::erase_if(g_patches, [](const auto& e) { return !e.second.geom || !e.second.geom->parent || !e.second.geom->parent->parent; });
	}
}
