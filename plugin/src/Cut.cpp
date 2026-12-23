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
#include "Bow.h"
#include "CompatCore.h"
#include "Exclusions.h"
#include "Hang.h"
#include "Feel.h"
#include "Local.h"
#include "Piece.h"
#include "BodyShape.h"
#include "BounceCore.h"
#include "Remorph.h"
#include "Rule.h"
#include "HairFit.h"
#include "Settings.h"
#include "ShaderHook.h"
#include "UnderLay.h"
#include "Watch.h"

#include <atomic>
#include <bit>
#include <numeric>
#include <set>
#include <thread>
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
			std::vector<Mark>                  marks;         // 0.18.0: where the blows met it, for the shader
			bool                               marked = false;  // ... worked out
			std::uint64_t                      drawn = 0;       // 0.25.0: the print of what shown holds (0: not known)
			int                                tries = 0;       // 0.26.0 (idea 21): the local lists failed this many times in a row
			std::chrono::steady_clock::time_point nextTry{};   // 0.27.7: ... and are not tried again before this
			RE::NiPointer<RE::NiExtraData>     base;          // 0.18.0: RaceMenu's own copy of its vertices, set aside (KeepShapeData)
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

		// 0.22.0, a_head: a head's shape (face, hair) is read too, its vertices from its own list
		const char* ReadMesh(RE::BSGeometry* a_geom, RE::NiSkinInstance* a_skin, RE::NiSkinPartition* a_parts, Mesh& o_mesh, bool a_head = false)
		{
			auto* dynamic = netimmerse_cast<RE::BSDynamicTriShape*>(a_geom);
			if (dynamic && !a_head)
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
			if ((!dynamic && !desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX)) || !desc.HasFlag(RE::BSGraphics::Vertex::VF_SKINNED))
				return "unknown vertex format";
			const std::uint32_t stride = desc.GetSize();
			const std::uint32_t posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			const std::uint32_t skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING);
			if (stride == 0 || stride > 256 || skinAt + 12 > stride || (!dynamic && posAt + Rule::kPositionBytes > stride))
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
			std::vector<float> own;  // a dynamic shape's: four floats each
			if (dynamic) {
				auto&                   rd = dynamic->GetDynamicTrishapeRuntimeData();
				RE::BSSpinLockGuard     l(rd.lock);
				if (!rd.dynamicData || rd.dataSize < total * 16u)
					return "its own vertices do not fit";
				own.resize(total * std::size_t{ 4 });
				std::memcpy(own.data(), rd.dynamicData, total * std::size_t{ 16 });
			}
			for (std::uint32_t v = 0; v < total; ++v) {
				const std::uint8_t* vx = raw + static_cast<std::size_t>(v) * stride;
				o_mesh.pos[v] = dynamic ? RE::NiPoint3(own[v * 4], own[v * 4 + 1], own[v * 4 + 2]) : Rule::ReadPosition(vx + posAt);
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
		// 0.27.7 (his log of the 0.27.6: a bandit chief's Nordic Armor, its four shapes refused at once): which check refused
		// the last copy, for the log
		std::string g_copyWhy;

		// 0.27.8: a partition of the source with no GPU triangle list: the game draws nothing from it (its armour's empty
		// partitions; Reduce leaves them alone too)
		bool Unused(const RE::BSGraphics::TriShape* a_source)
		{
			return a_source && !a_source->indexBuffer;
		}

		bool SharesNothing(const RE::NiSkinPartition* a_copy, const RE::NiSkinPartition* a_src)
		{
			if (a_copy == a_src) {
				g_copyWhy = "the copy is the source itself";
				return false;
			}
			if (a_copy->numPartitions != a_src->numPartitions) {
				g_copyWhy = std::format("{} partition(s) instead of {}", a_copy->numPartitions, a_src->numPartitions);
				return false;
			}
			if (a_copy->vertexCount != a_src->vertexCount) {
				g_copyWhy = std::format("{} vertices instead of {}", a_copy->vertexCount, a_src->vertexCount);
				return false;
			}
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				const auto* mine = a_copy->partitions[j].buffData;
				const auto* source = a_src->partitions[j].buffData;
				const auto  where = std::format("partition {} of {}", j + 1, a_copy->numPartitions);
				if (a_copy->partitions[j].triangles != a_src->partitions[j].triangles)
					g_copyWhy = std::format("{}: {} triangles instead of {}", where, a_copy->partitions[j].triangles, a_src->partitions[j].triangles);
				else if (!mine)
					g_copyWhy = std::format("{}: no lists at all{}", where, source ? "" : " (nor in the source)");
				else if (mine == source)
					g_copyWhy = std::format("{}: the same lists as the source", where);
				else if (Unused(source) && !mine->indexBuffer)
					continue;  // 0.27.8 (his log of the 0.27.7: a Nordic Armor and a kilt): a partition the game draws nothing from, and nor do we
				else if (!mine->rawIndexData)
					g_copyWhy = std::format("{}: no triangle list on the CPU (source: {})", where, source && source->rawIndexData ? "has one" : "none either");
				else if (!mine->indexBuffer)
					g_copyWhy = std::format("{}: no triangle list on the GPU (source: {})", where, source && source->indexBuffer ? "has one" : "none either");
				else if (source && mine->indexBuffer == source->indexBuffer)
					g_copyWhy = std::format("{}: the same GPU triangle list as the source", where);
				else
					continue;
				return false;
			}
			return true;
		}

		RE::NiPointer<RE::NiSkinPartition> PrivateCopy(RE::NiSkinPartition* a_src)
		{
			RE::NiPointer<RE::NiObject> object;
			a_src->CreateDeepCopy(object);
			RE::NiPointer<RE::NiSkinPartition> ours(object ? netimmerse_cast<RE::NiSkinPartition*>(object.get()) : nullptr);
			if (!ours) {
				g_copyWhy = object ? "the engine's copy is not a skin partition" : "the engine gave no copy";
				return nullptr;
			}
			// 0.28.0 (his log of the 0.27.9: the Nordic Armor's empty partitions, "the copy shares its triangle list"): the engine's copy of a
			// partition it draws nothing from keeps the source's own lists. Freed with the copy, they would be freed under the source too: they
			// get lists of their own, the same triangles
			if (ours.get() != a_src && ours->numPartitions == a_src->numPartitions)
				for (std::uint32_t j = 0; j < ours->numPartitions; ++j) {
					auto&       part = ours->partitions[j];
					const auto& theirs = a_src->partitions[j];
					auto*       mine = part.buffData;
					if (!mine || !Unused(theirs.buffData) || mine == theirs.buffData)
						continue;
					const std::size_t count = (std::max)(std::size_t{ 3 }, static_cast<std::size_t>(part.triangles) * 3), have = static_cast<std::size_t>(part.triangles) * 3;
					if (mine->rawIndexData && mine->rawIndexData == theirs.buffData->rawIndexData) {
						auto* own = static_cast<std::uint16_t*>(RE::malloc(count * sizeof(std::uint16_t)));
						if (!own) {
							mine->rawIndexData = nullptr;  // never freed twice; the check below refuses the copy
							continue;
						}
						std::fill_n(own, count, std::uint16_t{ 0 });
						std::copy_n(theirs.buffData->rawIndexData, have, own);
						mine->rawIndexData = own;
					}
					if (part.triList && part.triList == theirs.triList) {
						auto* own = static_cast<std::uint16_t*>(RE::NiMalloc(count * sizeof(std::uint16_t)));
						if (!own) {
							part.triList = nullptr;
							continue;
						}
						std::fill_n(own, count, std::uint16_t{ 0 });
						std::copy_n(theirs.triList, have, own);
						part.triList = own;
					}
				}
			return SharesNothing(ours.get(), a_src) ? ours : nullptr;
		}

		bool HasColours(RE::NiSkinPartition* a_p)
		{
			return a_p && a_p->numPartitions && a_p->partitions[0].buffData && a_p->partitions[0].buffData->vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_COLORS);
		}

		// 0.18.0 (his test of the 0.17.7: "the boots do not follow the OBody body; taking them off and on mends it"). RaceMenu keeps
		// the shape's vertices before any body morph in "SHAPEDATA" and starts each morph from them. Since the 0.16.1 we threw
		// that copy away whenever the vertex count changed: RaceMenu then took a new one from what was drawn, already morphed,
		// and the next morph came on top of the first. Now its copy is set aside, and one that fits our lists takes its place:
		// the same number of vertices as we show (no copy past the end: the crash of the 10/12), its own vertices before the
		// morph, ours after them. Its own copy is put back with the original lists.
		// 0.36.4: how many bytes RaceMenu copies into a_p, and how many it keeps
		std::size_t BytesOf(RE::NiSkinPartition* a_p)
		{
			return a_p && a_p->numPartitions && a_p->partitions[0].buffData ? static_cast<std::size_t>(a_p->vertexCount) * a_p->partitions[0].buffData->vertexDesc.GetSize() : std::size_t{ 0 };
		}
		std::size_t KeptSize(RE::NiExtraData* a_d)
		{
			auto* rtti = a_d ? a_d->GetRTTI() : nullptr;
			return rtti && rtti->GetName() && std::string_view(rtti->GetName()) == "NiBinaryExtraData" && static_cast<RE::NiBinaryExtraData*>(a_d)->data ?
			           static_cast<std::size_t>(static_cast<RE::NiBinaryExtraData*>(a_d)->size) :
			           std::size_t{ 0 };
		}
		const RE::BSFixedString& KeptKey()
		{
			static const RE::BSFixedString kKey{ "SHAPEDATA" };
			return kKey;
		}

		// what RaceMenu keeps, made anew to fit a_now: its own vertices, then ours. Its own copy is set aside
		void RefitKept(Tracked& io_tr, RE::NiSkinPartition* a_now)
		{
			auto*             g = io_tr.geom.get();
			auto*             orig = io_tr.original.get();
			const std::size_t wants = BytesOf(orig);
			auto*             now = g->GetExtraData(KeptKey());
			if (!io_tr.base && now && KeptSize(now) == wants)
				io_tr.base.reset(now);
			if (now)
				g->RemoveExtraData(KeptKey());
			if (!io_tr.base || a_now->vertexCount < orig->vertexCount || !a_now->partitions[0].buffData->rawVertexData)
				return;  // RaceMenu makes one from what is drawn now, as before
			RE::BSGraphics::VertexDesc was = orig->partitions[0].buffData->vertexDesc, is = a_now->partitions[0].buffData->vertexDesc;
			if (was.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0 || is.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0)
				return;
			const std::size_t size = BytesOf(a_now);
			const auto*       raw = a_now->partitions[0].buffData->rawVertexData;
			const auto*       own = static_cast<RE::NiBinaryExtraData*>(io_tr.base.get())->data;
			std::vector<std::uint8_t> made(raw, raw + size);
			for (std::uint32_t v = 0; v < orig->vertexCount; ++v)
				std::memcpy(&made[static_cast<std::size_t>(v) * is.GetSize()], own + static_cast<std::size_t>(v) * was.GetSize(), 12);
			if (auto* data = RE::NiBinaryExtraData::Create("SHAPEDATA", made.data(), static_cast<std::uint32_t>(size)))
				g->InsertExtraData(data);
		}

		void KeepShapeData(Tracked& io_tr, RE::NiSkinPartition* a_before, RE::NiSkinPartition* a_now)
		{
			auto* g = io_tr.geom.get();
			auto* orig = io_tr.original.get();
			if (!g || !a_now || !orig || !BytesOf(orig))
				return;
			const std::size_t wants = BytesOf(orig);
			auto*             now = g->GetExtraData(KeptKey());
			if (io_tr.base && KeptSize(io_tr.base.get()) != wants)
				io_tr.base = nullptr;  // of another shape
			if (a_now == orig) {
				if (io_tr.base) {
					g->RemoveExtraData(KeptKey());
					g->InsertExtraData(io_tr.base.get());
					io_tr.base = nullptr;
				} else if (now && KeptSize(now) != wants) {
					g->RemoveExtraData(KeptKey());  // made from a copy of ours
				}
				return;
			}
			// 0.36.4: the same lists in size are not enough: RaceMenu's work, done later, may have put a copy of ours back on a piece whose
			// own short one had been given back too
			if (Remorph::KeptStays(KeptSize(now), BytesOf(a_before), BytesOf(a_now)))
				return;
			RefitKept(io_tr, a_now);
		}

		// 0.36.4 (his crash of 22/12: an OBody preset tried while the Fur Kilt was in ruins): looked at every frame, for RaceMenu may be asked for
		// a new shape at any moment. What it keeps is never left shorter than what is drawn
		void GuardKept()
		{
			static int told = 0;
			for (auto& t : g_tracked) {
				auto* skin = t.geom && t.geom->parent ? t.geom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
				auto* drawn = skin ? skin->skinPartition.get() : nullptr;
				if (!drawn || !t.original || !BytesOf(t.original.get()))
					continue;
				const std::size_t kept = KeptSize(t.geom->GetExtraData(KeptKey())), bytes = BytesOf(drawn);
				if (!Remorph::KeptTooShort(kept, bytes))
					continue;
				if (t.base && KeptSize(t.base.get()) != BytesOf(t.original.get()))
					t.base = nullptr;
				RefitKept(t, drawn);
				if (told++ < 40)
					logger::warn("remorph: '{}': the shape RaceMenu keeps was too short ({} bytes for {} drawn; ours {}): made to fit ({})", t.geom->name.c_str(), kept, bytes,
						BytesOf(t.original.get()), KeptSize(t.geom->GetExtraData(KeptKey())));
			}
		}

		// 0.15.0: a_geom draws a_p. Its shader must read vertex colours exactly when a_p has some that we added
		void Give(Tracked& io_tr, RE::NiSkinInstance* a_skin, const RE::NiPointer<RE::NiSkinPartition>& a_p)
		{
			KeepShapeData(io_tr, a_skin->skinPartition.get(), a_p.get());  // 0.16.1, 0.18.0: RaceMenu's copy of the vertices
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
				if (Unused(part.buffData) || !part.buffData->rawIndexData)
					continue;  // 0.27.8: the game draws nothing from it: neither do we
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
				if (a_skin->bones[b] && OnBone(a_skin->bones[b], a_mark.bone)) {
					o_point = boneData[b].skinToBone.Invert() * a_mark.local;
					return true;
				}
			}
			return false;
		}

		std::uint32_t ZoneKey(const Look& a_look)
		{
			return (a_look.zones & 0xFF) | ((a_look.hang & 0xFF) << 8) | ((a_look.hangMore & 0xFF) << 16) | (a_look.chest ? (a_look.chest < 0 ? 1u : 2u) << 24 : 0u);  // 0.28.2: a split breastplate
		}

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
					if (a_skin->bones[b] && OnBone(a_skin->bones[b], d.bone)) {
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
			RE::NiSkinPartition* a_shown, RE::NiSkinPartition* a_fresh, bool& o_bad)
		{
			const bool log = Settings::Get().debugLog;
			auto       device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device || !a_orig || !a_shown || !a_fresh || a_shown->vertexCount < a_orig->vertexCount || a_fresh->numPartitions != a_orig->numPartitions)
				return nullptr;
			// 0.31.1 (a player: "the position of the damage sometimes changes while playing", "hanging cloth where there is no hole"): the other
			// mod may have begun from a copy of ours that another blow has replaced since: neither our original's number of vertices nor that of
			// what we show. It was taken whole: its old holes and flaps became the armour itself, and new ones came on top. Never again
			if (a_fresh->vertexCount != a_orig->vertexCount && a_fresh->vertexCount != a_shown->vertexCount) {
				logger::info("remorph: '{}': built from an older copy of ours ({} vertices; ours {}, shown {}): not taken", a_geom->name.c_str(), a_fresh->vertexCount, a_orig->vertexCount, a_shown->vertexCount);
				o_bad = a_fresh->vertexCount > a_orig->vertexCount;
				return nullptr;
			}
			std::vector<Remorph::P3> orig, shown, fresh;
			std::uint32_t            so = 0, ss = 0, sf = 0;
			if (!ReadPositions(a_orig, orig, so) || !ReadPositions(a_shown, shown, ss) || !ReadPositions(a_fresh, fresh, sf) || (so != ss && so + 4 != ss) || (so != sf && so + 4 != sf)) {
				o_bad = sf != 0 && !Remorph::Acceptable({}, fresh);  // 0.36.4
				return nullptr;
			}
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
			// 0.20.1 (his log of the 0.20.0: "positions out of range" on four parts after an OBody change; cutting was then switched
			// off and the armour looked new): vertices no body shape can give. They are not taken: see Remake
			{
				std::size_t bad = 0, first = 0;
				for (std::size_t v = 0; v < orig.size(); ++v) {
					const RE::NiPoint3 p(fresh[v].x, fresh[v].y, fresh[v].z);
					if (Rule::IsSanePosition(p) && Remorph::Len(Remorph::Sub(fresh[v], orig[v])) < 80.0f)
						continue;
					if (!bad++)
						first = v;
				}
				if (bad) {
					auto* kept = a_geom->GetExtraData("SHAPEDATA");
					logger::warn("remorph: '{}': {} of {} vertices came back impossible (the first: {} at {:.4g} {:.4g} {:.4g}, was {:.2f} {:.2f} {:.2f}); vertices ours {} shown {} new {}; bytes each {} {} {}; SHAPEDATA {}",
						a_geom->name.c_str(), bad, orig.size(), first, fresh[first].x, fresh[first].y, fresh[first].z, orig[first].x, orig[first].y, orig[first].z, a_orig->vertexCount,
						a_shown->vertexCount, a_fresh->vertexCount, so, ss, sf, kept ? static_cast<RE::NiBinaryExtraData*>(kept)->size : 0u);
					o_bad = true;
					return nullptr;
				}
			}
			if (Remorph::Unchanged(orig, shown, fresh))
				return RE::NiPointer<RE::NiSkinPartition>(a_orig);  // 0.31.1: the same shape again: our original stays, and with it all that was worked out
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
			std::string lower = a_geom->name.c_str();
			std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			const bool bare = std::ranges::any_of(std::array{ "naked"sv, "femur"sv, "tibia"sv, "fibula"sv, "patella"sv, "ribcage"sv, "skeleton"sv },
				[&](auto k) { return lower.find(k) != std::string::npos; });
			// 0.18.0 (his log: a draugr's 'body_male_naked' and a skeleton's 'femurright' were judged metal and leather): the bare
			// body or the bones of a creature, drawn with the same shader as its armour
			if (bare)
				return true;
			if (lsp && IsGameMaterial(lsp->material)) {
				// its material says it (0.9.2): up to 0.9.1 any name with "body" in it was skin too, and most such shapes are
				// armour (studded, wolf, bodysuits: 52 of 67 in his mods), never cut nor dented
				const auto f = lsp->material->GetFeature();
				if (f == RE::BSShaderMaterial::Feature::kFaceGenRGBTint || f == RE::BSShaderMaterial::Feature::kFaceGen)
					return true;
				// 0.30.0 (a player: dents on the skin of TAWOBA): a body's own skin texture under a plain shader is skin too
				// (tools\skin_scan.py on TAWOBA Remastered 6.1 and TIWOBA Dawnguard: 2 of 1 349 skin shapes are drawn so)
				if (auto* m = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material); m && m->textureSet)
					if (const char* d = m->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse); d && *d) {
						std::string tex = d;
						std::ranges::transform(tex, tex.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
						const auto at = tex.find("actors\\character\\");
						const auto file = tex.substr(tex.find_last_of('\\') + 1);
						if (at != std::string::npos && tex.find("\\eyes\\") == std::string::npos && tex.find("hair") == std::string::npos &&
							std::ranges::any_of(std::array{ "body"sv, "hands"sv, "feet"sv, "torso"sv }, [&](auto k) { return file.find(k) != std::string::npos; }))
							return true;
					}
				return false;
			}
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
			std::string                 tri;    // 0.21.0: the model's file of sliders (BODYTRI)
			std::uint64_t               shape = 0;  // 0.21.0: the sliders put into mesh (0: none)
			std::shared_ptr<const Body> plain;      // ... and the same body without them: the rule's answers (30 ms each) are kept for that one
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
		std::shared_ptr<const Body> PlainBodyOf(RE::Actor* a_actor, bool a_first)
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
			// by tens: one body read for many. 0.36.4 (his captures: a thin line at the neck, a man of weight 75 given a body of 80): the head follows
			// the exact weight; to the unit for the player and the followers, looked at from near
			const int  step = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate() ? 1 : 10;
			const int  weight = std::clamp(static_cast<int>(std::lround(base->weight / static_cast<float>(step))) * step, 0, 100);
			auto [it, fresh] = g_bodies.try_emplace({ addon->GetFormID(), static_cast<int>(sex) + (a_first ? 2 : 0), weight });
			if (!fresh)
				return it->second;
			const char* model = a_first ? addon->bipedModel1stPersons[sex].GetModel() : addon->bipedModels[sex].GetModel();
			if (!model || !model[0])
				return nullptr;
			auto b = std::make_shared<Body>();
			b->path = model;
			// 0.32.0 (KSAB's "MixedBody" note): a body of the player's choice in third person, in place of the game's own human body only (beast
			// races, UBE and other race bodies keep theirs). It must be there (Data\meshes); else the skin's body, as before
			if (const auto& mine = sex == RE::SEX::kFemale ? Settings::Get().ownBodyFemaleModel : Settings::Get().ownBodyMaleModel; !a_first && !mine.empty()) {
				std::string lower = model;
				std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				const bool human = lower.find("character assets\\femalebody_1.nif") != std::string::npos || lower.find("character assets\\malebody_1.nif") != std::string::npos;
				static std::set<std::string> told;
				if (!human) {
					if (told.insert("race " + lower).second)
						logger::info("own body: '{}' is not the game's human body - kept (sOwnBody{}Model is for that one)", model, sex == RE::SEX::kFemale ? "Female" : "Male");
				} else if (auto there = LoadModel(mine); there && BodyShape(there.get())) {
					b->path = mine;
					if (told.insert(mine).second)
						logger::info("own body: '{}' in place of '{}' (sOwnBody{}Model)", mine, model, sex == RE::SEX::kFemale ? "Female" : "Male");
				} else if (told.insert("missing " + mine).second)
					logger::warn("own body: sOwnBody{}Model '{}' cannot be read (not under Data\\meshes, or no body in it) - the skin's body is used", sex == RE::SEX::kFemale ? "Female" : "Male", mine);
			}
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
			if (b->model) {
				const RE::BSFixedString key("BODYTRI");
				std::function<void(RE::NiAVObject*)> look = [&](RE::NiAVObject* o) {
					if (!o || !b->tri.empty())
						return;
					if (auto* d = o->GetExtraData(key))
						if (auto* rtti = d->GetRTTI(); rtti && rtti->GetName() && std::string_view(rtti->GetName()) == "NiStringExtraData")
							if (auto* s = static_cast<RE::NiStringExtraData*>(d)->value)
								b->tri = s;
					if (auto* n = o->AsNode())
						for (auto& child : n->GetChildren())
							look(child.get());
				};
				look(b->model.get());
			}
			if (!why)
				it->second = b;
			return it->second;
		}

		// 0.21.0: the same body with the wearer's own shape (BodyShape.h). One kept per person; the decisions and the picture of a piece
		// follow when it changes, for they know a body by its address
		std::map<std::pair<RE::FormID, bool>, std::shared_ptr<const Body>> g_shaped;
		std::deque<std::shared_ptr<const Body>>                           g_shapedBefore;  // their address may still be a key

		std::shared_ptr<const Body> BodyOf(RE::Actor* a_actor, bool a_first)
		{
			auto plain = PlainBodyOf(a_actor, a_first);
			if (!plain || !Settings::Get().ownBodyMorphs || plain->tri.empty() || !BodyShape::Ready())
				return plain;
			// 0.23.0: asked every second (BodyChanged): nothing is worked out again while the sliders stay where they are
			const auto now = BodyShape::Print(a_actor, plain->tri, plain->geom->name.c_str());
			if (!now)
				return plain;
			const auto again = now ^ (reinterpret_cast<std::uintptr_t>(plain.get()) * 31);
			if (auto it = g_shaped.find({ a_actor->GetFormID(), a_first }); it != g_shaped.end() && it->second && it->second->plain == plain && it->second->shape == again)
				return it->second;
			// 0.32.0 (his 0.31.1 log: the Fur Kilt's body shape "changed" 22 times in an hour, OBody / RaceMenu going back and forth between
			// two shapes, and the lent body made anew each time): a shape seen a moment ago is taken back as it was, with what was decided on
			// it (g_decisions know a body by its address). Two people with the same sliders share it: their bodies are the same
			if (auto old = std::ranges::find_if(g_shapedBefore, [&](const auto& b) { return b && b->plain == plain && b->shape == again; }); old != g_shapedBefore.end()) {
				auto  back = *old;
				auto& mine = g_shaped[{ a_actor->GetFormID(), a_first }];
				g_shapedBefore.erase(old);
				if (mine)
					g_shapedBefore.push_back(mine);
				mine = back;
				if (Settings::Get().debugLog)
					logger::info("body shape: {}{}: back to a shape seen before, its body taken back", a_actor->GetDisplayFullName(), a_first ? " (first person)" : "");
				return back;
			}
			std::uint64_t print = 0;
			const auto    add = BodyShape::Offsets(a_actor, plain->tri, plain->geom->name.c_str(), plain->mesh.pos.size(), print);
			if (!print || add.size() != plain->mesh.pos.size())
				return plain;
			print ^= reinterpret_cast<std::uintptr_t>(plain.get()) * 31;
			auto& mine = g_shaped[{ a_actor->GetFormID(), a_first }];
			if (mine && mine->shape == print)
				return mine;
			auto b = std::make_shared<Body>(*plain);
			for (std::size_t v = 0; v < add.size(); ++v)
				b->mesh.pos[v] += add[v];
			b->shape = print;
			b->plain = plain;
			if (mine)
				g_shapedBefore.push_back(mine);
			while (g_shapedBefore.size() > 24) {
				const Body* gone = g_shapedBefore.front().get();
				std::erase_if(g_decisions, [&](auto& d) { return d.first.body == gone; });
				g_shapedBefore.pop_front();
			}
			mine = b;
			if (Settings::Get().debugLog)
				logger::info("body shape: {}{}: its sliders put on the body shown in the holes", a_actor->GetDisplayFullName(), a_first ? " (first person)" : "");
			return b;
		}

		// from the body's rest pose to the armour's, by a bone both have (some meshes are built 120 units lower)
		bool BodyToArmour(RE::NiSkinInstance* si, RE::NiSkinInstance* a_armour, RE::NiTransform& o_t)
		{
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

		bool BodyToArmour(const Body& a_body, RE::NiSkinInstance* a_armour, RE::NiTransform& o_t)
		{
			return BodyToArmour(a_body.geom->GetGeometryRuntimeData().skinInstance.get(), a_armour, o_t);
		}

		// what comes off a worn piece when zone a_z breaks, every 3D part looked at (Rule::DecideZone). A body armour is judged
		// with the wearer's naked body (0.9.5); without one (gauntlets, boots, a body that cannot be read), by itself.
		std::shared_ptr<const Decision> Decide(const std::vector<Asked>& a_piece, int a_z, bool a_plates, RE::TESObjectARMO* a_armor, const Body* a_body,
			bool* o_fresh = nullptr)
		{
			if (a_body && a_body->plain)
				a_body = a_body->plain.get();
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
			if (d->off && !d->show.empty())
			{
				Rule::FillBody(in, d->sel, body, d->show);  // 0.20.1: whole around the part, no gap seen from the side
				// 0.30.2: not where the armour has a skin of its own (LocalCore.h, OverOwnSkin)
				HairFit::Surface own;
				for (std::size_t i = 0; i < a_piece.size(); ++i)
					if (a_piece[i].skin && a_piece[i].m) {
						std::vector<HairFit::V>   at;
						std::vector<HairFit::Tri> tris;
						for (auto& q : a_piece[i].m->pos)
							at.push_back({ q.x, q.y, q.z });
						for (auto& q : a_piece[i].m->tris)
							tris.push_back({ q[0], q[1], q[2] });
						own.Add(at, tris);
					}
				own.Build();
				if (!own.Empty()) {
					Rule::Mesh lent;
					lent.tris.assign(body.tris.begin(), body.tris.end());
					for (auto& q : body.pos)
						lent.pos.push_back({ q.x, q.y, q.z });
					Local::TakeOff(Local::OverOwnSkin(own, lent), d->show);
				}
			}
			g_decisions.emplace(std::move(key), d);
			if (o_fresh)
				*o_fresh = true;
			if (Settings::Get().debugLog)
				logger::info("rule: {} {}: {} ({:.1f} ms)", a_armor->GetName(), ZoneName(Bit(a_z)), d->how,
					std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
			return d;
		}

		// 0.23.0: RaceMenu shapes an armour only if it came with a file of sliders. One without keeps its author's shape: the body lent under it too,
		// or it came out of the sleeves
		bool Shaped(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_first)
		{
			const RE::BSFixedString key("BODYTRI");
			bool                    follows = false;
			const std::function<void(RE::NiAVObject*)> look = [&](RE::NiAVObject* o) {
				if (!o || follows || o->name == kOwnBodyName)
					return;
				follows = o->GetExtraData(key) != nullptr;
				if (auto* n = o->AsNode())
					for (auto& c : n->GetChildren())
						look(c.get());
			};
			for (auto arma : a_armor->armorAddons)
				if (arma)
					a_actor->VisitArmorAddon(a_armor, arma, [&](bool a_isFirst, RE::NiAVObject& a_obj) {
						if (a_isFirst == a_first)
							look(&a_obj);
					});
			return follows;
		}

		std::shared_ptr<const Body> BodyFor(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_first = false)
		{
			if (!a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody))
				return nullptr;
			return Shaped(a_actor, a_armor, a_first) ? BodyOf(a_actor, a_first) : PlainBodyOf(a_actor, a_first);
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

		// 0.36.1 (iBodyBounce=3): what a lent body keeps of its own physics under what is left of its armour (BounceCore.h), worked out beside the game
		struct BounceJob
		{
			Bounce::Skin                body;
			std::vector<Bounce::Plates> plates;
			std::vector<float>          keep;
			std::atomic<bool>           done = false;
		};

		struct Patch
		{
			RE::NiPointer<RE::BSGeometry>              geom;
			std::uint64_t                              hash = 0;
			bool                                       mine = false;  // 0.30.10: its parts' switches are its own, not the loaded model's
			std::vector<RE::NiPointer<RE::NiAVObject>> bones;  // 0.30.7: the physics' own ones it is bound to: kept as long as it is
			std::vector<RE::NiPointer<RE::NiNode>>     helpers;  // 0.32.1: nodes of ours hung on the armour's bones (taken away with it)
			std::vector<RE::NiPointer<RE::BSGeometry>> hidden;   // 0.32.3: the armour's own skin we hid (iOwnBodyWay=3), shown again with it
			bool                                       flag = false;   // 0.32.7: its skin's own switch (unk98) as it was made
			bool                                       stale = false;  // 0.32.7: to be made again at the next look (the wearer changed equipment)
			std::vector<int>                           firm;            // 0.36.1: for each soft bone of the body, the firm one it hangs on; -1: none
			RE::NiPointer<RE::NiSkinPartition>         plain;           // ... its lists with their own weights: each new sharing starts from them
			std::uint64_t                              held = 0;        // ... what was left of the armour at the last look
			std::shared_ptr<BounceJob>                 job;             // ... being worked out
			std::chrono::steady_clock::time_point      heldAt{};
		};
		std::map<std::tuple<RE::FormID, RE::FormID, bool>, Patch> g_patches;  // actor, armour, first person
		std::set<std::pair<RE::FormID, RE::FormID>>                g_lostBodies;  // 0.32.5: actor, armour: a lent body dropped with its armour's 3D
		std::unordered_map<RE::FormID, int> g_redrawIn;  // 0.32.7: actor: how many frames until the bodies lent to it are made again
		// taken off, kept a few seconds: a frame under way may still draw it
		std::deque<std::pair<std::chrono::steady_clock::time_point, Patch>> g_oldPatches;

		void TakeBody(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, bool a_first)
		{
			auto it = g_patches.find({ a_actor->GetFormID(), a_armor->GetFormID(), a_first });
			if (it == g_patches.end())
				return;
			if (it->second.geom && it->second.geom->parent)
				it->second.geom->parent->DetachChild2(it->second.geom.get());
			for (auto& h : it->second.helpers)
				if (h && h->parent)
					h->parent->DetachChild2(h.get());
			for (auto& g : it->second.hidden)
				if (g && g->GetAppCulled())
					g->SetAppCulled(false);
			if (it->second.geom)
				g_oldPatches.emplace_back(std::chrono::steady_clock::now(), it->second);
			g_patches.erase(it);
		}

		// 0.32.7: the skin a_armor's own 3D carries, the feet of shoes left out (high heels). Third person. 0.32.4: only the armour's own 3D is looked
		// through: its parent can be the skeleton itself, with the head in it
		std::vector<RE::BSGeometry*> OwnSkinOf(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			std::vector<RE::BSGeometry*> out;
			for (auto* arma : a_armor->armorAddons)
				if (arma)
					a_actor->VisitArmorAddon(a_armor, arma, [&](bool a_isFirst, RE::NiAVObject& a_obj) {
						if (a_isFirst)
							return;
						RE::BSVisit::TraverseScenegraphGeometries(&a_obj, [&](RE::BSGeometry* sg) {
							if (sg->name == kOwnBodyName || !IsSkin(sg))
								return RE::BSVisit::BSVisitControl::kContinue;
							bool feet = false;
							if (auto* dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(sg->GetGeometryRuntimeData().skinInstance.get())) {
								auto& rd = dism->GetRuntimeData();
								for (std::int32_t k = 0; k < rd.numPartitions && rd.partitions; ++k)
									feet = feet || rd.partitions[k].slot == 37;
							}
							if (!feet)
								out.push_back(sg);
							return RE::BSVisit::BSVisitControl::kContinue;
						});
					});
			return out;
		}

		// shows a_show (triangles of the body) on a_actor under a_parent (the armour's 3D). a_worn: the armour's own skin, whose
		// look (texture) it takes, or null. False: nothing shown, the parts must stay on.
		// a_sunk (0.13.0): how far each vertex goes in, in the body's own frame (empty: not at all)
		bool ShowBody(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Body& a_body, const std::vector<std::uint8_t>& a_asked, RE::NiNode* a_parent, RE::BSGeometry* a_worn,
			const std::vector<RE::NiPoint3>& a_sunk, bool a_first)
		{
			// 0.32.3 (his wish: compare three ways, "even without the second body"): iOwnBodyWay=3: the whole body, not only what a part left open, and the
			// skin the armour carries hidden while it is shown (HideArmourSkin): one body, ours, bound as BindOf says. Third person only
			// 0.32.7 (his test: way 1 "does not hide the body when it shows the body under the armour", two chests one over the other): under an armour that
			// carries skin of its own, way 1 shows the whole body too, that skin hidden; the holes only where the armour has none. And only under a
			// piece worn on the body: a gauntlet or a boot lent the whole body as well
			auto&                     mine = g_patches[{ a_actor->GetFormID(), a_armor->GetFormID(), a_first }];
			std::vector<RE::BSGeometry*> ownSkin;
			if (!a_first && a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody))
				for (auto* sg : OwnSkinOf(a_actor, a_armor))
					if (!sg->GetAppCulled() || std::ranges::any_of(mine.hidden, [&](const auto& h) { return h.get() == sg; }))
						ownSkin.push_back(sg);
			const bool whole = !a_first && a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kBody) && (Settings::Get().bodyUnder == 2 || !ownSkin.empty());
			std::vector<std::uint8_t> all;
			if (whole)
				all.assign(a_body.mesh.tris.size(), 1);
			else if (a_asked.size() < a_body.mesh.tris.size()) {
				all = a_asked;  // 0.33.1: as long as the body's list: Reduce reads it whole
				all.resize(a_body.mesh.tris.size(), 0);
			}
			const std::vector<std::uint8_t>& a_show = all.empty() ? a_asked : all;
			if (a_show.size() > a_body.mesh.tris.size() || (!a_sunk.empty() && a_sunk.size() != a_body.mesh.pos.size())) {
				// 0.33.1: never read past its lists, whoever asks
				logger::warn("own body: {} under {}: asked for {} triangles of a body that has {} - not shown", a_actor->GetDisplayFullName(), a_armor->GetName(),
					a_show.size(), a_body.mesh.tris.size());
				return false;
			}
			std::uint64_t hash = 1469598103934665603ull ^ reinterpret_cast<std::uintptr_t>(&a_body) ^ (whole ? 0x5A5A5A5Aull : 0ull);
			// 0.32.5 (his test of the 0.32.4: the whole body "drawn slowly", made again 49 times under one Dragonplate): the whole body depends on neither the
			// holes nor how far they push it in: it is made once for a body shape, and kept while the holes change
			if (!whole) {
				for (auto b : a_asked)
					hash = (hash ^ (b ? 1u : 0u)) * 1099511628211ull;
				for (auto& d : a_sunk)
					hash = (hash ^ (std::bit_cast<std::uint32_t>(d.x) + 3ull * std::bit_cast<std::uint32_t>(d.y) + 7ull * std::bit_cast<std::uint32_t>(d.z))) * 1099511628211ull;
			}
			if (mine.geom && !mine.stale && mine.hash == hash && mine.geom->parent == a_parent) {
				if (const int off = StayDrawn(mine.geom->GetGeometryRuntimeData().skinInstance.get(), a_body.geom->GetGeometryRuntimeData().skinInstance.get()); off)
					logger::info("own body: {} under {}: {} part(s) had been switched off, drawn again", a_actor->GetDisplayFullName(), a_armor->GetName(), off);
				return true;
			}
			TakeBody(a_actor, a_armor, a_first);
			// 0.32.0: the equipped body (UnderLay) is under this piece: nothing to lend, the parts may go
			if (!a_first && UnderLay::Covers(a_actor, a_armor))
				return true;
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
			const Bones                  mineOf(a_actor, root, a_first);
			// 0.30.0 (a player: FSMP 4.1 + 3BA, ELLE SK Shinobi: "a bit of clipping on my HDT character's butt once my gear gets damaged,
			// not anywhere else"): physics may move bones of its own that carry the skeleton's names (the butt's, the breasts'), the
			// ones the armour's skin is bound to. The body shown in its holes takes the armour's bones first, so it moves with it;
			// the skeleton's otherwise (as before)
			// 0.30.7 (a player's video: two chests, one swinging with the cloth, one not): FSMP renames the bones that it adds, so they were
			// not found. They are looked for by the name they had, and taken only if they rest where the body's own do
			std::unordered_map<std::string_view, RE::NiAVObject*> armourBones, renamed;
			const auto*                                           restOf = skin->skinData->GetBoneData();
			int                                                   elsewhere = 0;
			// 0.32.1: where each armour bone rests, in the body's own frame, and whether the armour moves with body physics at all
			struct Rest
			{
				RE::NiAVObject* node = nullptr;
				RE::NiTransform at;
			};
			std::unordered_map<std::string, Rest> armourRest;
			bool                                  armourMoves = false;
			RE::BSVisit::TraverseScenegraphGeometries(a_parent, [&](RE::BSGeometry* ag) {
				auto* as = ag->GetGeometryRuntimeData().skinInstance.get();
				if (as && as != skin && as->bones && as->skinData) {
					RE::NiTransform toArmour;
					const bool      fits = BodyToArmour(a_body, as, toArmour);
					for (std::uint32_t k = 0; k < as->skinData->GetBoneCount(); ++k)
						if (auto* b = as->bones[k]; b && !b->name.empty()) {
							armourBones.try_emplace(std::string_view(b->name.c_str()), b);
							const auto was = Rule::NameBeforePhysics(b->name.c_str());
							{
								std::string plain(was.empty() ? std::string_view(b->name.c_str()) : was);
								armourMoves = armourMoves || Rule::IsSoftBone(plain);
								if (fits)
									armourRest.try_emplace(std::move(plain), Rest{ b, toArmour.Invert() * as->skinData->GetBoneData()[k].skinToBone.Invert() });
							}
							if (was.empty() || !fits)
								continue;
							for (std::uint32_t i = 0; i < nb; ++i)
								if (need[i] && skin->bones[i] && was == skin->bones[i]->name.c_str()) {
									const auto at = as->skinData->GetBoneData()[k].skinToBone.Invert().translate;
									if (at.GetDistance(toArmour * restOf[i].skinToBone.Invert().translate) < 4.0f)
										renamed.try_emplace(std::string_view(skin->bones[i]->name.c_str()), b);
									else
										++elsewhere;
								}
						}
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			int                                        moved = 0, byOldName = 0, still = 0, sameElsewhere = 0;
			std::vector<RE::NiPointer<RE::NiAVObject>> held;
			std::vector<RE::NiPointer<RE::NiNode>>     helpers;
			// 0.32.1 (his Fur Kilt: an old CBBE outfit on his 3BA body; Codex's study): a body physics bone the armour is not bound to, under an
			// armour that has physics bones of its own, would swing the lent body apart from the cloth. It follows the armour instead: a node of
			// ours, hung on the armour's nearest bone (its breast on the same side, its pelvis, its chest), resting where that body bone rests.
			// Before (0.31.3 to 0.32.0) the body was refused there, and the parts stayed on
			const auto substitute = [&](std::string_view a_name) -> const Rest* {
				std::string lower(a_name);
				std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				const char side = lower.find("l ") != std::string::npos ? 'l' : lower.find("r ") != std::string::npos ? 'r' : 0;
				const auto  find = [&](std::initializer_list<const char*> a_words, bool a_sided) -> const Rest* {
					for (auto& [n, r] : armourRest) {
						std::string l = n;
						std::ranges::transform(l, l.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						if (a_sided && side && l.find(std::string(1, side) + " ") == std::string::npos)
							continue;
						for (const char* w : a_words)
							if (l.find(w) != std::string::npos)
								return &r;
					}
					return nullptr;
				};
				// 0.32.2 (his test of the 0.32.1, UBE: "6 bones the armour does not follow" under a Fur Kilt that has all six): the same bone first,
				// FSMP's renamed copy included (armourRest is by the name before FSMP), even when it rests elsewhere than the body's (the node of
				// ours makes up for it). Before, the first breast bone of the side came, any of the three: the body swung apart from the cloth
				if (auto same = armourRest.find(std::string(a_name)); same != armourRest.end())
					return &same->second;
				const Rest* r = nullptr;
				if (lower.find("breast") != std::string::npos)
					r = find({ "breast" }, true);
				else if (lower.find("butt") != std::string::npos)
					r = find({ "butt" }, true);
				if (!r && lower.find("breast") == std::string::npos && lower.find("belly") == std::string::npos)
					r = find({ "pelvis" }, false);
				return r ? r : find({ "spine2" }, false);
			};
			for (std::uint32_t i = 0; i < nb; ++i) {
				auto* real = skin->bones[i] ? mineOf[skin->bones[i]->name] : nullptr;
				if (skin->bones[i] && need[i]) {
					const std::string_view name = skin->bones[i]->name.c_str();
					const auto             r = renamed.find(name);
					const auto             it = armourBones.find(name);
					const std::string      plain(name);
					// 0.32.2: the choice is Rule::BindOf, checked out of the game on his cases (UBE, his 3BA Fur Kilt, rigid plates, FSMP)
					switch (Rule::BindOf(Rule::IsSoftBone(name), r != renamed.end(), it != armourBones.end(), it != armourBones.end() && it->second == real,
						armourRest.contains(plain), armourMoves)) {
					case Rule::Bind::kArmourRenamed:
						real = r->second;
						++moved, ++byOldName;
						held.emplace_back(real);
						break;
					case Rule::Bind::kArmour:
						real = it->second;
						++moved;
						held.emplace_back(real);
						break;
					case Rule::Bind::kFollowNearest:
						// 0.32.5 (his wish: the parts under base game armours were stiff): the skeleton's own bone, its physics. 0.36.1: iBodyBounce, 2: everywhere;
						// 3: held afterwards where a plate still covers it (HoldBodies)
						if (Settings::Get().bodyBounce >= 2)
							break;
						[[fallthrough]];
					case Rule::Bind::kFollowSame:
						if (const Rest* sub = substitute(name); sub && sub->node && sub->node->AsNode()) {
							RE::NiPointer<RE::NiNode> helper(RE::NiNode::Create(0));
							if (helper) {
								helper->name = std::format("PAD follows {}", name);
								helper->local = sub->at.Invert() * restOf[i].skinToBone.Invert();
								sub->node->AsNode()->AttachChild(helper.get(), true);
								RE::NiUpdateData ud{};
								helper->Update(ud);
								real = helper.get();
								helpers.push_back(helper);
								++(armourRest.contains(plain) ? sameElsewhere : still);
							}
						}
						break;
					case Rule::Bind::kSkeleton:
						break;
					}
				}
				if (auto* named = real && need[i] ? root->GetObjectByName(skin->bones[i]->name) : nullptr; named && named != real) {
					static int told = 0;
					if (told++ < 12)
						logger::info("own body: {}: another '{}' was found first in the 3D (under '{}'), {:.1f} units from the real one", a_actor->GetDisplayFullName(), named->name.c_str(),
							named->parent ? named->parent->name.c_str() : "?", named->world.translate.GetDistance(real->world.translate));
				}
				if (!real && need[i])
					real = RestBone(mineOf, skin, i);  // 0.25.0
				if (!real && need[i]) {
					logger::warn("own body: {} has no bone '{}' - the part stays on", a_actor->GetDisplayFullName(), skin->bones[i] ? skin->bones[i]->name.c_str() : "?");
					for (auto& h : helpers)
						if (h->parent)
							h->parent->DetachChild2(h.get());
					return false;
				}
				bones[i] = real ? real : root;
			}
			auto copy = PrivateCopy(src->skinPartition.get());
			auto places = a_body.mesh.pos;
			// 0.32.4 (his Iron Reinforced Armor: "the neck is left out, floating head"); 0.32.5: the whole body is never pushed in: it keeps its place,
			// joined to the head and hands, and does not change with the holes (made once)
			if (!whole)
				for (std::size_t v = 0; v < places.size() && v < a_sunk.size(); ++v)
					places[v] += a_sunk[v];
			if (!copy || !Reduce(copy.get(), a_body.mesh, a_show, true) || !WritePositions(copy.get(), places)) {
				for (auto& h : helpers)
					if (h->parent)
						h->parent->DetachChild2(h.get());
				return false;
			}
			// 0.36.1: the firm bone each soft one hangs on: up the skeleton, else by its name
			std::vector<int> firm(nb, -1);
			if (!a_first && Settings::Get().bodyBounce == 3) {
				const auto indexOf = [&](const char* a_name) {
					for (std::uint32_t j = 0; a_name && *a_name && j < nb; ++j)
						if (skin->bones[j] && bones[j] != root && std::string_view(skin->bones[j]->name.c_str()) == a_name && !Rule::IsSoftBone(a_name))
							return static_cast<int>(j);
					return -1;
				};
				for (std::uint32_t i = 0; i < nb; ++i) {
					if (!skin->bones[i] || !need[i] || !Rule::IsSoftBone(skin->bones[i]->name.c_str()))
						continue;
					auto* at = mineOf[skin->bones[i]->name];
					for (auto* p = at ? at->parent : nullptr; p && p != root && firm[i] < 0; p = p->parent)
						firm[i] = indexOf(p->name.c_str());
					if (firm[i] < 0)
						firm[i] = indexOf(Bounce::FirmName(skin->bones[i]->name.c_str()).c_str());
				}
			}
			for (std::uint32_t i = 0; i < nb; ++i) {
				skin->bones[i] = bones[i];
				skin->boneWorldTransforms[i] = &bones[i]->world;
			}
			if (still || sameElsewhere) {
				static std::unordered_set<RE::FormID> told;
				if (told.insert(a_armor->GetFormID()).second)
					logger::info("own body: {} under {}: {} physics bone(s) followed on the armour's own (resting elsewhere), {} the armour does not have - those move with its nearest",
						a_actor->GetDisplayFullName(), a_armor->GetName(), sameElsewhere, still);
			}
			if (moved || elsewhere) {
				static int told = 0;
				if (told++ < 8)
					logger::info("own body: {} under {}: {} bone(s) taken from the armour's own (physics moves them), {} of them renamed by FSMP; {} left, made at another place",
						a_actor->GetDisplayFullName(), a_armor->GetName(), moved, byOldName, elsewhere);
			}
			skin->rootParent = root;
			skin->skinPartition = copy;
			StayDrawn(skin, src);
			const bool ownSwitches = [&]() {
				auto* x = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
				auto* y = netimmerse_cast<RE::BSDismemberSkinInstance*>(src);
				return x && (!y || x->GetRuntimeData().partitions != y->GetRuntimeData().partitions);
			}();
			// 0.16.1: our lent body has fewer vertices than the body it was copied from; RaceMenu must not morph it with the
			// source's cached data (the crash of 10/12 copied past the end of a list)
			g->RemoveExtraData("SHAPEDATA");
			// 0.21.0: its shape is already in its vertices (BodyOf); RaceMenu never reaches it: it reads the armour's .tri only
			g->RemoveExtraData("BODYTRI");
			g->parent->DetachChild2(g.get());
			g->name = kOwnBodyName;
			g->local = RE::NiTransform();
			g->GetFlags().set(RE::NiAVObject::Flag::kAlwaysDraw);

			// its look: the armour's own skin's (same texture as the rest of the body in view), else the skin's texture set
			auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(g->GetGeometryRuntimeData().shaderProperty.get());
			auto worn = a_worn ? netimmerse_cast<RE::BSLightingShaderProperty*>(a_worn->GetGeometryRuntimeData().shaderProperty.get()) : nullptr;
			if (lsp && IsGameMaterial(lsp->material)) {
				auto* own = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
				// 0.27.3 (his capture: Psyna's belly, seen through a hole, not her colour; her hand, given her skin's own textures in the 0.27.2, was right):
				// the skin's own texture set first, as the game draws her body; the armour's skin only when the skin has none
				auto* txst = a_body.addon->skinTextures[a_body.sex];
				if (!txst && worn && IsGameMaterial(worn->material) && worn->material->GetFeature() == own->GetFeature()) {
					lsp->SetMaterial(worn->material, true);
				} else if (txst) {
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
			if (auto base = a_actor->GetActorBase(); base && (a_body.addon->skinTextures[a_body.sex] || !worn)) {
				RE::NiColor tint;
				tint.red = base->bodyTintColor.red / 255.0f;
				tint.green = base->bodyTintColor.green / 255.0f;
				tint.blue = base->bodyTintColor.blue / 255.0f;
				g->UpdateBodyTint(tint);
			}
			RE::NiUpdateData ud{};
			g->Update(ud);
			std::vector<RE::NiPointer<RE::BSGeometry>> hidden;
			// 0.32.3: the armour's own skin, never two bodies (OwnSkinOf: the feet of shoes kept)
			if (whole)
				for (auto* sg : ownSkin)
					if (!sg->GetAppCulled()) {
						sg->SetAppCulled(true);
						hidden.emplace_back(sg);
					}
			auto*      dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
			const bool flag = dism && dism->GetRuntimeData().unk98;
			g_patches[{ a_actor->GetFormID(), a_armor->GetFormID(), a_first }] = { g, hash, ownSwitches, std::move(held), std::move(helpers), std::move(hidden), flag, false };
			g_patches[{ a_actor->GetFormID(), a_armor->GetFormID(), a_first }].firm = std::move(firm);
			if (Settings::Get().debugLog)
				logger::info("own body: shown on {} under {} ({} triangles, {})", a_actor->GetDisplayFullName(), a_armor->GetName(),
					std::ranges::count(a_show, std::uint8_t{ 1 }), a_body.addon->skinTextures[a_body.sex] ? "the skin's own textures" : worn ? "the armour's own skin texture" : "the race's body texture");
			return true;
		}

		// 0.24.0 (his tests of the 0.22.0 and 0.23.0: no wrist on some armours once a gauntlet is gone): a gauntlet that covers the forearms makes
		// the game switch off the forearm of the sleeve, or of the body, under it (the partitions of their skins); our hand is shown at its end, and nothing in
		// between. The wearer's own forearm (or calf, for a boot) is shown there, where nothing that is drawn covers it. a_zones: the sides gone
		bool ShowLimb(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, std::uint32_t a_zones, RE::NiNode* a_parent)
		{
			auto* root = a_actor->Get3D(false);
			auto  body = root && a_parent ? BodyOf(a_actor, false) : nullptr;
			if (!body || body->mesh.zoneW.size() != body->mesh.pos.size())
				return false;
			const auto& bm = body->mesh;
			// 0.25.0: what is drawn of everything else there: first which it is, then, only if it changed since the last time, its triangles (40 ms)
			std::unordered_set<const RE::BSGeometry*> mine;
			ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) { mine.insert(g); });
			std::vector<RE::BSGeometry*> around;
			std::uint64_t                print = (1469598103934665603ull ^ reinterpret_cast<std::uintptr_t>(body.get())) * 1099511628211ull ^ a_zones;
			RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) {
				auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
				// 0.25.0 (his test: no calf on some armours): RaceMenu's overlays (paints, scars: "Body [Ovl0]") are a whole second skin, mostly
				// see-through: they hid the calf that was missing under them
				if (std::string_view(g->name.c_str() ? g->name.c_str() : "").find("Ovl") != std::string_view::npos)
					return RE::BSVisit::BSVisitControl::kContinue;
				if (mine.contains(g) || g->name == kOwnBodyName || !skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsCollision(g) || g->GetFlags().any(RE::NiAVObject::Flag::kHidden))
					return RE::BSVisit::BSVisitControl::kContinue;
				// 0.27.5 (his crash of the 0.27.4, bGameDecals on): the game's blood decals ("SkinnedDecal" under "Skinned Decal Node") share the
				// body's skin but not a whole list of bones: reading their names read garbage. A decal covers nothing: it is skipped
				if (std::string_view(g->name.c_str() ? g->name.c_str() : "").find("Decal") != std::string_view::npos)
					return RE::BSVisit::BSVisitControl::kContinue;
				for (RE::NiNode* p = g->parent; p && p != root; p = p->parent)
					if (p->name == "PAD under body" || p->GetFlags().any(RE::NiAVObject::Flag::kHidden) ||
						std::string_view(p->name.c_str() ? p->name.c_str() : "").find("Decal") != std::string_view::npos)
						return RE::BSVisit::BSVisitControl::kContinue;
				bool near_ = false;
				for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount() && !near_; ++i)
					near_ = skin->bones[i] && (ZoneOfBone(skin->bones[i]->name.c_str()) & a_zones);
				if (!near_)
					return RE::BSVisit::BSVisitControl::kContinue;
				around.push_back(g);
				print = (print ^ reinterpret_cast<std::uintptr_t>(skin->skinPartition.get())) * 1099511628211ull;
				if (auto* parts = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin))
					if (auto& rd = parts->GetRuntimeData(); rd.partitions)
						for (std::int32_t j = 0; j < rd.numPartitions && j < 64; ++j)
							print = (print ^ (rd.partitions[j].visible ? 3u : 5u)) * 1099511628211ull;
				return RE::BSVisit::BSVisitControl::kContinue;
			});
			struct Known
			{
				std::uint64_t             print = 0;
				std::vector<std::uint8_t> show;  // empty: nothing is missing there
			};
			static std::map<std::pair<RE::FormID, RE::FormID>, Known> g_limbs;  // main thread
			if (g_limbs.size() > 64)
				g_limbs.clear();
			auto& known = g_limbs[{ a_actor->GetFormID(), a_armor->GetFormID() }];
			if (known.print == print)
				return !known.show.empty() && ShowBody(a_actor, a_armor, *body, known.show, a_parent, nullptr, {}, false);
			known = { print, {} };
			std::vector<std::uint8_t> show(bm.tris.size(), 0), used(bm.pos.size(), 0), hidden(bm.pos.size(), 0);
			bool                      any = false;
			for (std::size_t t = 0; t < bm.tris.size(); ++t)
				for (int z = 0; z < kZoneCount; ++z)
					if ((a_zones & Bit(z)) && std::ranges::all_of(bm.tris[t], [&](auto v) { return bm.zoneW[v][z] >= 0.45f; })) {
						show[t] = 1, any = true;
						for (auto v : bm.tris[t])
							used[v] = 1;
					}
			if (!any)
				return false;
			HairFit::Surface              others;
			std::vector<HairFit::V>       at;
			std::vector<HairFit::Tri>     tris;
			for (auto* g : around) {
				auto*           skin = g->GetGeometryRuntimeData().skinInstance.get();
				RE::NiTransform t;
				Mesh            m;
				if (!BodyToArmour(*body, skin, t) || ReadMesh(g, skin, skin->skinPartition.get(), m))
					continue;
				const auto back = t.Invert();
				auto*      parts = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
				at.clear(), tris.clear();
				for (auto& p : m.pos) {
					const auto q = back * p;
					at.push_back({ q.x, q.y, q.z });
				}
				std::uint32_t from = 0;
				for (std::size_t j = 0; j < m.partEnd.size(); from = m.partEnd[j], ++j) {
					if (parts)
						if (auto& rd = parts->GetRuntimeData(); rd.partitions && rd.numPartitions == static_cast<std::int32_t>(m.partEnd.size()) && !rd.partitions[j].visible)
							continue;  // switched off: not drawn
					for (std::uint32_t k = from; k < m.partEnd[j]; ++k)
						tris.push_back(m.tris[k]);
				}
				others.Add(at, tris);
			}
			if (!others.Empty()) {
				others.Build();
				std::vector<HairFit::V> way(bm.pos.size());
				const auto              P = [&](std::uint32_t v) { return HairFit::V{ bm.pos[v].x, bm.pos[v].y, bm.pos[v].z }; };
				for (std::size_t t = 0; t < bm.tris.size(); ++t)
					if (show[t]) {
						const auto& q = bm.tris[t];
						const auto  c = (P(q[1]) - P(q[0])).Cross(P(q[2]) - P(q[0]));
						for (auto v : q)
							way[v] = way[v] + c;
					}
				for (std::uint32_t v = 0; v < used.size(); ++v)
					if (const float l = way[v].Len(); used[v] && l > 1e-9f) {
						const auto u = way[v] * (1.0f / l);
						hidden[v] = others.Nearest(P(v) - u * 0.8f, u, 0.0f, 6.0f) < 6.0f ? 1 : 0;
					}
				any = false;
				for (std::size_t t = 0; t < show.size(); ++t)
					if (show[t]) {
						if (std::ranges::all_of(bm.tris[t], [&](auto v) { return hidden[v] != 0; }))
							show[t] = 0;
						else
							any = true;
					}
			}
			if (any)
				known.show = show;
			// 0.26.0: "0 triangles shown" was read as a limb missing (his log of the 0.25.0); it means what is around covers it all
			if (Settings::Get().debugLog) {
				const char* limb = (a_zones & (kLeftArm | kRightArm)) ? "forearm" : "calf";
				if (any)
					logger::info("limb: {} without {}: {} triangles of the {} shown, {} thing(s) around it", a_actor->GetDisplayFullName(), a_armor->GetName(),
						std::ranges::count(show, std::uint8_t{ 1 }), limb, around.size());
				else
					logger::info("limb: {} without {}: the {} is covered already by the {} thing(s) around it, nothing shown", a_actor->GetDisplayFullName(), a_armor->GetName(), limb,
						around.size());
			}
			return any && ShowBody(a_actor, a_armor, *body, show, a_parent, nullptr, {}, false);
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
			std::shared_ptr<const Body>       body;  // 0.33.1: held, not only its address: another body could be given the same one
			std::shared_ptr<const Rule::Mesh> bodyMesh;  // in the armour's rest pose
			std::uint64_t                     ready = 0, shown = 0;  // prints: what the answer is of; the triangles off when last shown
			std::uint32_t                     askedFresh = 0, number = 0;
			bool                              busy = false, noBody = false, taken = true, fell = false;
			std::vector<Dent>                 holes;
			std::vector<std::array<std::size_t, 3>> shapes;        // 0.31.1: vertices and triangles of each part, the lent body last; 0.32.0: and a print of its triangles
			std::uint32_t                     answerOf = 0;  // ... the number (above) the answer was made for
			std::shared_ptr<const std::vector<Rule::Mesh>> under;          // 0.37.1: what is worn under the piece (UnderIn)
			std::uint64_t                     underPrint = 0;
		};
		std::map<std::tuple<RE::FormID, RE::FormID, bool>, LocalState> g_local;  // actor, armour, first person

		// a mesh as an answer knows it: vertices, triangles, and a print of the triangles' corners
		std::array<std::size_t, 3> ShapeOf(const Mesh& a_m)
		{
			std::size_t h = 1469598103934665603ull;
			for (const auto& t : a_m.tris)
				for (const auto i : t)
					h = (h ^ static_cast<std::size_t>(i)) * 1099511628211ull;
			return { a_m.pos.size(), a_m.tris.size(), h };
		}

		// 0.33.1 (his crash of the 0.33.0: his race changed under a damaged Callisto Armor, from a UBE body of 56752 triangles to a 3BA one of
		// 35904): are the triangles this answer shows those of a_body?
		bool AnswerIsOf(const LocalState& a_ls, const Body* a_body)
		{
			if (!a_body || !a_ls.answer || a_ls.shapes.empty() || a_ls.answer->show.size() > a_body->mesh.tris.size())
				return false;
			return a_ls.body.get() == a_body || a_ls.shapes.back() == ShapeOf(a_body->mesh);
		}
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
				// 0.21.0 (his log: a steel bascinet and its brigandine "bone 100%"): authors give a steel armour the keyword of dragon plate for
				// its tempering. Bone is told by the name, the shape or the texture, never by the keyword alone
				if (id.starts_with("armormaterial") && std::ranges::none_of(std::array{ "dragon"sv, "bone"sv, "chitin"sv, "falmer"sv, "scale"sv }, [&](auto k) { return id.find(k) != std::string::npos; }))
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
			// 0.25.0: a model made at another size, which its bones bring back (one in five hundred of his: 22 times too small): a dent of four units was
			// wider than the whole cuirass
			if (auto* skin = a_geom->GetGeometryRuntimeData().skinInstance.get(); skin && skin->skinData && skin->skinData->GetBoneCount())
				if (const float scale = skin->skinData->GetBoneData()[0].skinToBone.scale; scale > 1.25f || scale < 0.8f)
					why = "made at another size";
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
			if (!copy) {
				static std::string text;  // 0.27.7: which check refused it
				text = "the engine made no private copy: " + g_copyWhy;
				return No(text.c_str());
			}
			std::unordered_set<const void*> seen;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto *mine = copy->partitions[j].buffData, *theirs = a_src->partitions[j].buffData;
				// only lists that are ours alone are replaced (0.27.7: each refusal says which check, and a source with no lists is no crash)
				const char* why = nullptr;
				if (lists[j].size() / 3 > 65535)
					why = "the copy: too many triangles in one partition";
				else if (!mine->rawVertexData)
					why = "the copy: no vertex list on the CPU";
				else if (theirs && mine->rawVertexData == theirs->rawVertexData)
					why = "the copy shares its vertex list";
				else if (theirs && mine->rawIndexData && mine->rawIndexData == theirs->rawIndexData)
					why = "the copy shares its triangle list";
				else if (Unused(theirs) && !lists[j].empty())
					why = "the copy: triangles in a partition the game does not draw";
				else if ((mine->vertexDesc.GetSize() != a_stride && mine->vertexDesc.GetSize() + 4 != a_stride) || (a_desc & 0xF) * 4 != a_stride)
					why = "the copy: another vertex size";
				else if (!seen.insert(mine).second || (mine->rawIndexData && !seen.insert(mine->rawIndexData).second))
					why = "the copy: two partitions share their lists";
				if (why)
					return No(why);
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
				if (Unused(a_src->partitions[j].buffData))
					continue;  // 0.27.8: left as the game has it, drawing nothing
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

		// 0.37.1 (his test: 95 blows and 240 spells on a belt piece of TIWOBA, in ruins, not one hole; the same on stockings, skirt, sleeves): only a
		// piece worn on the body slot was given a body to open on. An outfit in many pieces has its skin in one of them: the others open on what the
		// game draws under them. Its 3D parts are listed here; nothing is added to the picture. What we cut of another piece counts as whole: where it
		// is open, a layer or a body is seen (that is our rule), and its next blow must not close the holes over it
		struct Worn
		{
			RE::BSGeometry*                    geom = nullptr;  // valid during the call only
			RE::NiSkinInstance*                skin = nullptr;
			RE::NiPointer<RE::NiSkinPartition> parts;
			std::uint64_t                      off = 0;  // its switched off partitions
		};
		std::vector<Worn> WornAround(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, std::uint64_t& o_print)
		{
			std::vector<Worn> out;
			o_print = 0;
			auto* root = a_actor ? a_actor->Get3D(false) : nullptr;
			if (!root)
				return out;
			std::unordered_set<const RE::BSGeometry*> mine, ours;
			ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) { mine.insert(g); });
			for (auto& [key, p] : g_patches)  // an armour's own skin we hid: our body is shown whole in its place
				if (std::get<0>(key) == a_actor->GetFormID() && !std::get<2>(key))
					for (auto& g : p.hidden)
						ours.insert(g.get());
			std::unordered_map<const RE::BSGeometry*, const Tracked*> tracked;
			for (auto& t : g_tracked)
				tracked.emplace(t.geom.get(), &t);
			std::uint64_t h = 1469598103934665603ull;
			RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) {
				constexpr auto kNext = RE::BSVisit::BSVisitControl::kContinue;
				const std::string_view name = g->name.c_str() ? g->name.c_str() : "";
				auto*                  skin = g->GetGeometryRuntimeData().skinInstance.get();
				if (mine.contains(g) || g->name == kOwnBodyName || !skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsCollision(g) ||
					name.find("Ovl") != std::string_view::npos || name.find("Decal") != std::string_view::npos ||
					(g->GetFlags().any(RE::NiAVObject::Flag::kHidden) && !ours.contains(g)))
					return kNext;
				for (RE::NiNode* p = g->parent; p && p != root; p = p->parent)
					if (p->GetFlags().any(RE::NiAVObject::Flag::kHidden) || std::string_view(p->name.c_str() ? p->name.c_str() : "").find("Decal") != std::string_view::npos)
						return kNext;
				// cloth that swings on bones of its own is not always there
				std::uint32_t swing = 0;
				const auto    n = skin->skinData->GetBoneCount();
				for (std::uint32_t i = 0; i < n; ++i)
					swing += skin->bones[i] && std::string_view(skin->bones[i]->name.c_str() ? skin->bones[i]->name.c_str() : "").starts_with("hdtSSEPhysics") ? 1 : 0;
				if (swing * 2 > n)
					return kNext;
				Worn w{ g, skin, skin->skinPartition };
				if (auto it = tracked.find(g); it != tracked.end() && it->second->shown && it->second->shown == skin->skinPartition && it->second->original)
					w.parts = it->second->original;
				if (auto* dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin))
					if (auto& rd = dism->GetRuntimeData(); rd.partitions && rd.numPartitions == static_cast<std::int32_t>(w.parts->numPartitions))
						for (std::int32_t j = 0; j < rd.numPartitions && j < 64; ++j)
							if (!rd.partitions[j].visible)
								w.off |= 1ull << j;
				h = (h ^ reinterpret_cast<std::uintptr_t>(w.parts.get())) * 1099511628211ull;
				h = (h ^ w.off) * 1099511628211ull;
				out.push_back(std::move(w));
				return kNext;
			});
			o_print = out.empty() ? 0 : h | 1;
			return out;
		}

		// ... their triangles, in the rest pose of the piece a_ref belongs to
		std::shared_ptr<const std::vector<Rule::Mesh>> UnderIn(const std::vector<Worn>& a_worn, RE::NiSkinInstance* a_ref)
		{
			auto out = std::make_shared<std::vector<Rule::Mesh>>();
			for (auto& w : a_worn) {
				RE::NiTransform t;
				if (!BodyToArmour(w.skin, a_ref, t))
					continue;
				std::shared_ptr<const Mesh> m;
				const char*                 why = nullptr;
				if (netimmerse_cast<RE::BSDynamicTriShape*>(w.geom)) {  // a face: under a mask, a hood
					auto face = std::make_shared<Mesh>();
					if (!ReadMesh(w.geom, w.skin, w.parts.get(), *face, true))
						m = face;
				} else
					m = MeshOf(w.geom, w.skin, w.parts.get(), true, why);
				if (!m)
					continue;
				Rule::Mesh o;
				o.pos.reserve(m->pos.size());
				for (auto& p : m->pos)
					o.pos.push_back(t * p);
				std::uint32_t from = 0;
				for (std::size_t j = 0; j < m->partEnd.size(); from = m->partEnd[j], ++j)
					if (j >= 64 || !(w.off >> j & 1))
						o.tris.insert(o.tris.end(), m->tris.begin() + from, m->tris.begin() + m->partEnd[j]);
				if (!o.tris.empty())
					out->push_back(std::move(o));
			}
			return out;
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
		// 0.28.1 (ETUDE_ARMURES_0280, case 1): where a part's own rest pose sits in a_ref's, by a bone both are bound to. Only a move is
		// taken (the parts seen were 57 to 120 units apart, never turned); a turned or scaled one is left as it was (false)
		bool ShiftTo(RE::NiSkinInstance* a_ref, RE::NiSkinInstance* a_part, Rule::D3& o_by)
		{
			o_by = {};
			if (!a_ref || !a_part || a_ref == a_part || !a_ref->skinData || !a_part->skinData || !a_ref->bones || !a_part->bones)
				return true;
			for (std::uint32_t i = 0; i < a_part->skinData->GetBoneCount(); ++i)
				for (std::uint32_t j = 0; j < a_ref->skinData->GetBoneCount(); ++j)
					if (a_part->bones[i] && a_part->bones[i] == a_ref->bones[j]) {
						const RE::NiTransform t = a_ref->skinData->GetBoneData()[j].skinToBone.Invert() * a_part->skinData->GetBoneData()[i].skinToBone;
						bool                  plain = std::fabs(t.scale - 1.0f) < 1e-3f;
						for (int r = 0; r < 3; ++r)
							for (int c = 0; c < 3; ++c)
								plain = plain && std::fabs(t.rotate.entry[r][c] - (r == c ? 1.0f : 0.0f)) < 1e-3f;
						if (!plain)
							return false;
						if (t.translate.Length() > 0.05f)
							o_by = Rule::D3(t.translate);
						return true;
					}
			return true;  // no bone in common: nothing known
		}

		std::vector<Damage::Hit> HitsOf(const Look& a_look, const std::vector<RE::NiSkinInstance*>& a_skins, bool a_first, const std::vector<Rule::D3>* a_shifts = nullptr)
		{
			std::vector<Damage::Hit> out;
			for (auto& b : *a_look.blows) {
				const int z = Rule::ZoneIndexOfBone(b.bone.c_str());
				if (a_first && (z < 0 || z > 3))
					continue;
				bool found = false;
				for (std::size_t k = 0; k < a_skins.size(); ++k) {
					auto* skin = a_skins[k];
					for (std::uint32_t i = 0; i < skin->skinData->GetBoneCount() && !found; ++i)
						if (skin->bones[i] && OnBone(skin->bones[i], b.bone)) {
							const auto toMesh = skin->skinData->GetBoneData()[i].skinToBone.Invert();
							const auto by = a_shifts && k < a_shifts->size() ? (*a_shifts)[k] : Rule::D3();  // 0.28.1: into the common rest pose
							out.push_back({ Rule::D3(toMesh * b.local) + by, Rule::D3(toMesh.rotate * b.dirLocal), b.strength,
								static_cast<std::uint8_t>(std::clamp(static_cast<int>(std::lround(b.radius)) - 1, 0, 8)), EdgeOf(b.radius) });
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

	namespace
	{
		bool InFirstPerson()
		{
			auto* camera = RE::PlayerCamera::GetSingleton();
			return !camera || camera->IsInFirstPerson();
		}
	}

	namespace
	{
		// 0.36.3: the mark of the physics, read in the model's own file (Data or an archive), once per model
		bool ModelHasPhysics(const char* a_model)
		{
			static std::unordered_map<std::string, bool> known;
			if (!a_model || !a_model[0])
				return false;
			std::string path = a_model;
			std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
			if (!path.starts_with("meshes\\"))
				path = "meshes\\" + path;
			auto [it, fresh] = known.try_emplace(path, false);
			if (!fresh)
				return it->second;
			RE::BSResourceNiBinaryStream in(path);
			const std::uint32_t          size = in.good() && in.stream ? in.stream->totalSize : 0;
			if (size < 128 || size > 256u * 1024 * 1024)
				return false;
			// the names are at the head of the file, before its blocks: the first 512 KB hold them
			std::vector<std::uint8_t> head((std::min)(size, 512u * 1024));
			if (in.read(head.data(), static_cast<std::uint32_t>(head.size())))
				it->second = Compat::HasPhysicsMark(head);
			return it->second;
		}

		bool HasPhysics(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
		{
			auto base = a_actor && a_armor ? a_actor->GetActorBase() : nullptr;
			auto race = a_actor ? a_actor->GetRace() : nullptr;
			if (!base)
				return false;
			const auto sex = base->GetSex() == RE::SEX::kFemale ? RE::SEX::kFemale : RE::SEX::kMale;
			bool       found = false;
			for (auto arma : a_armor->armorAddons)
				if (arma && !found && (!race || arma->IsValidRace(race))) {
					const char* model = arma->bipedModels[sex].GetModel();
					found = ModelHasPhysics(model && model[0] ? model : arma->bipedModels[RE::SEX::kMale].GetModel());
				}
			static std::unordered_set<RE::FormID> told;
			if (found && told.insert(a_armor->GetFormID()).second)
				logger::info("physics: {} has HDT-SMP physics - {}", a_armor->GetName(),
					Settings::Get().cutPhysicsParts ? "cut anyway (bCutPhysicsParts=1)" : "left whole (bCutPhysicsParts=0): wear and destruction only");
			return found;
		}
	}

	bool LeftWhole(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		return HasPhysics(a_actor, a_armor) && !Settings::Get().cutPhysicsParts;
	}

	bool Apply(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look, std::uint32_t a_newZone, std::vector<FallenPart>* o_pieces)
	{
		const bool showing = a_look.zones || (a_look.dents && !a_look.dents->empty()) || (a_look.tears && !a_look.tears->empty()) ||
		                     (a_look.chips && !a_look.chips->empty()) || (a_look.blows && !a_look.blows->empty());
		if ((showing || a_look.hang) && LeftWhole(a_actor, a_armor)) {
			if (!IsShown(a_actor, a_armor, Look{}))
				Apply(a_actor, a_armor, Look{}, kNone, nullptr);  // switched off while it was cut: whole again
			return false;
		}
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
				// 0.27.9: under strain (Watch::Strained), 3 at most: those already cut stay, a new one waits
				const int most = Watch::Strained() ? (s.maxCutActors > 0 ? (std::min)(s.maxCutActors, 3) : 3) : s.maxCutActors;
				if (most > 0 && !g_cutActors.contains(a_actor->GetFormID()) && static_cast<int>(g_cutActors.size()) >= most)
					return false;
			}
		}
		if (a_actor && a_armor && !(a_look.blows && !a_look.blows->empty()))
			for (const bool first : { false, true })
				g_local.erase({ a_actor->GetFormID(), a_armor->GetFormID(), first });  // repaired, or local damage switched off
		bool any = ApplyOne(a_actor, a_armor, a_look, a_newZone, o_pieces, false);
		if (any && showing && a_actor && !a_actor->IsPlayerRef() && !a_actor->IsPlayerTeammate())
			g_cutActors.insert(a_actor->GetFormID());
		// 0.23.0 (his test: frames dropped in fights): the arms of the first person only while they are looked at; made when the view changes
		if (a_actor && a_actor->IsPlayerRef() && (!showing || InFirstPerson()))
			any = ApplyOne(a_actor, a_armor, FirstPersonLook(a_actor, a_armor, a_look), Cut::kNone, nullptr, true) || any;
		return any;
	}

	namespace
	{
	// 0.20.1: the body shape another mod gave a piece is broken (Reconcile). The piece gets its own whole lists back, with RaceMenu's own
	// copy of its vertices; RaceMenu is asked to shape it again from them (NiOverride.UpdateModelWeight); the damage is shown on the
	// result a moment later. Three times at most per piece: after that its own vertices are kept as they are
	std::map<std::pair<RE::FormID, RE::FormID>, std::pair<int, std::chrono::steady_clock::time_point>> g_remade;

	bool Remake(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		auto& [tries, until] = g_remade[{ a_actor->GetFormID(), a_armor->GetFormID() }];
		if (tries && std::chrono::steady_clock::now() - until > std::chrono::minutes(5))
			tries = 0;  // 0.36.4: another change of shape, later in the game
		if (tries >= 3)
			return false;
		++tries;
		until = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
		for (const bool first : { false, true }) {
			if (first && !a_actor->IsPlayerRef())
				break;
			ForEachArmorGeometry(
				a_actor, a_armor, [&](RE::BSGeometry* g) {
					auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
					auto* tr = skin ? Find(g) : nullptr;
					if (!tr || !tr->original)
						return;
					if (skin->skinPartition.get() != tr->original.get()) {
						Retire(skin->skinPartition);
						Give(*tr, skin, tr->original);
					}
					Retire(std::move(tr->shown));
					tr->shown = nullptr;
					tr->zones = 0;
					tr->dentKey = 0;
					tr->marks.clear();
					tr->marked = false;
				},
				first);
			g_local.erase({ a_actor->GetFormID(), a_armor->GetFormID(), first });
			TakeBody(a_actor, a_armor, first);
		}
		bool asked = false;
		if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			auto* args = RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(a_actor));
			asked = vm->DispatchStaticCall("NiOverride", "UpdateModelWeight", args, none);
		}
		logger::info("remorph: {} on {}: whole again for a moment, its body shape asked again ({}), try {}", a_armor->GetName(), a_actor->GetDisplayFullName(),
			asked ? "RaceMenu called" : "RaceMenu not reached", tries);
		return true;
	}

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
		if (auto it = g_remade.find({ a_actor ? a_actor->GetFormID() : 0, a_armor->GetFormID() }); showing && it != g_remade.end() && std::chrono::steady_clock::now() < it->second.second)
			return false;  // 0.20.1: RaceMenu is shaping it again
		if (showing && (g_disabled.contains(a_armor->GetFormID()) || Exclusions::IsExcluded(a_actor, a_armor)))
			return false;  // switched off after failures (step 19), or excluded in the INI (step 18)
		// HDT-SMP / FSMP: FSMP copies the vertices and triangles when it builds its physics and keeps no pointer to the
		// partition (read in its sources, 09/12): replacing it is safe; a part gone still collides until FSMP rebuilds.
		if (showing && LeftWhole(a_actor, a_armor))
			return false;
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
			std::vector<std::uint8_t> chest;  // 0.28.2: the half of the breastplate that goes, once the body can be shown under it
			std::vector<std::uint8_t> hang[kZoneCount];  // triangles of a part that hangs
			int                       local = -1;  // its place in the local damage's answer
		};
		std::vector<Geo> geos;
		bool             allUpToDate = true;
		// 0.28.2: where the breastplate splits, in the rest pose of the part it was found on (the body under it is put there too)
		struct ChestCut
		{
			RE::NiSkinInstance* skin = nullptr;  // the part whose rest pose this is; null: no split
			RE::NiPoint3        mid;
			float               top = 0.0f, bottom = 0.0f, wide = 0.0f, seed = 0.0f, side = 0.0f;
			bool                shortTop = false;  // a short top (a bikini, a bra): a smaller piece of it, not its half
			// a_more: a little wider (the body under it, so that no gap shows at the ragged edge)
			bool Takes(const RE::NiPoint3& m, float a_more = 0.0f) const
			{
				const float wave = 1.6f * std::sin(m.z * 0.55f + seed) + 0.8f * std::sin(m.z * 1.9f + 2.0f * seed) - a_more;
				const float rim = 1.2f * std::sin(m.x * 0.8f + seed);
				const float s = (m.x - mid.x) * side;
				if (shortTop) {
					const float h = top - bottom;
					return m.y > mid.y + 2.0f - a_more && m.z < top - 0.15f * h + rim + a_more && m.z > bottom + 0.35f * h + rim - a_more && s > wave &&
					       s < 0.55f * wide + 0.6f * wave + 2.0f * a_more;
				}
				return m.y > mid.y + 2.0f - a_more && m.z < top + rim + a_more && m.z > bottom + rim - a_more && s > wave && s < wide + 0.6f * wave + 2.0f * a_more;
			}
		} chestCut;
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
					bool bad = false;
					if (geo.tr->shown && s.remorphKeepOriginal)
						clean = Reconcile(geo.g, geo.skin, geo.tr->original.get(), geo.tr->shown.get(), fresh.get(), bad);
					// 0.36.4 (a player's report: "positions out of range" on three pieces, never cut again): one taken whole becomes the piece's own
					// for good. One that cannot be right is refused, whether we showed a copy of ours or not
					if (!bad && !clean) {
						std::vector<Remorph::P3> had, came;
						std::uint32_t            a = 0, b = 0;
						const bool               read = ReadPositions(fresh.get(), came, b);
						if (!ReadPositions(geo.tr->original.get(), had, a) || !Remorph::Acceptable({}, had))
							had.clear();  // what we had was no better: nothing to compare with
						if (read && !Remorph::Acceptable(had, came)) {
							bad = true;
							logger::warn("remorph: '{}': the shape another mod gave is refused ({} vertices of {} bytes; ours {} of {})", geo.g->name.c_str(), came.size(), b,
								geo.tr->original ? geo.tr->original->vertexCount : 0u, a);
						}
					}
					if (bad) {
						if (a_actor && Remake(a_actor, a_armor))
							return false;
						clean = geo.tr->original;  // asked three times already: its vertices as they were, and its damage
					}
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
				// 0.36.4: worn so from the first look: RaceMenu is asked for it again before we give up on the piece
				if (!geo.skinBody && why && std::string_view(why) == "positions out of range" && a_actor && Remake(a_actor, a_armor))
					return false;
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
			// 0.17.0 (plan 2, point 46): a helmet split in two. The plane goes through the head's bone, square to the struck side,
			// with a ragged edge; the struck half goes (third person: the helmet is not drawn in the first). Same rule as the
			// pictures of tools\helmet_split.py
			if (a_look.split && !a_firstPerson && !geo.skinBody) {
				RE::NiPoint3 head;
				// 0.30.9 (study of his 3 436 helmets: 140 with parts that hang on physics bones, not on the head's: they stayed whole while the rest
				// split): the head's place from another part of the helmet; none has it: the middle, where a helmet is made
				bool         found = ToRest(geo.skin, Dent{ "NPC Head [Head]", {}, {}, 0.0f, 0.0f }, head);
				for (auto& other : geos)
					if (!found && &other != &geo && !other.skinBody)
						found = ToRest(other.skin, Dent{ "NPC Head [Head]", {}, {}, 0.0f, 0.0f }, head);
				if (!found && !geo.m->pos.empty()) {
					float lo = 1e9f, hi = -1e9f;
					for (auto& other : geos)
						if (other.read && !other.skinBody)
							for (auto& p : other.m->pos)
								lo = (std::min)(lo, p.x), hi = (std::max)(hi, p.x);
					head = {};
					found = std::fabs(lo + hi) < 0.35f * (hi - lo);  // about as much on each side: worn on the middle, not an ear or a brooch
				}
				if (found) {
					std::vector<std::uint8_t> sel(geo.m->tris.size(), 0);
					const float               seed = static_cast<float>(a_armor->GetFormID() % 97) * 0.37f;
					for (std::size_t t = 0; t < geo.m->tris.size(); ++t) {
						const auto&        tri = geo.m->tris[t];
						const RE::NiPoint3 m = (geo.m->pos[tri[0]] + geo.m->pos[tri[1]] + geo.m->pos[tri[2]]) / 3.0f;
						const float        wave = 0.9f * std::sin(m.z * 0.9f + seed) + 0.5f * std::sin(m.y * 1.7f + 2.0f * seed);
						sel[t] = (m.x - head.x) * static_cast<float>(a_look.split) > wave ? 1 : 0;
					}
					if (std::ranges::any_of(sel, [](auto v) { return v != 0; })) {
						geo.extra.push_back(std::move(sel));
						geo.extraWhat.push_back("split half");
						geo.extraChip.push_back(-2);
					}
				}
			}
			// 0.28.2 (his test of the 0.28.1): a cuirass in ruins, its breastplate split down the front. In the rest pose: before the
			// spine (+y), from the bottom of the ribs (Spine) to below the neck, on one side of a ragged line down the middle. Its back,
			// the skirt under it, the collar and the arms stay
			if (a_look.chest && !a_firstPerson && !geo.skinBody) {
				// the spine's points in this part's rest pose; a part not bound to them (a breastplate on Spine1 only) takes those of
				// another part of the piece (their rest poses are the same but in the rare case 1 of ETUDE_ARMURES_0280)
				// (most cuirasses have no neck bone: the collarbones then; no Spine either: Spine1 or the pelvis, a little moved)
				auto at = [&](const char* a_bone, RE::NiPoint3& o_p) {
					if (ToRest(geo.skin, Dent{ a_bone, {}, {}, 0.0f, 0.0f }, o_p))
						return true;
					for (auto& other : geos)
						if (&other != &geo && !other.skinBody && ToRest(other.skin, Dent{ a_bone, {}, {}, 0.0f, 0.0f }, o_p))
							return true;
					return false;
				};
				// 0.28.2 (all of his 450): any bone of the torso says where Spine2 is (the skeleton's rest pose: Spine 18.5 under it,
				// Spine1 9.8, the pelvis 22.3, the neck 21.9 over it, the collarbones 18.5 over it and 8.4 before it)
				static constexpr struct
				{
					const char* bone;
					float       dy, dz;
				} kToSpine2[]{ { "NPC Spine2 [Spn2]", 0.0f, 0.0f }, { "NPC Spine1 [Spn1]", -1.0f, 9.8f }, { "NPC Spine [Spn0]", -0.7f, 18.5f },
					{ "NPC Neck [Neck]", -2.9f, -21.9f }, { "NPC Pelvis [Pelv]", -5.9f, 22.3f } };
				RE::NiPoint3 mid, low, high, l, r;
				bool         known = false;
				for (const auto& k : kToSpine2)
					if (!known && at(k.bone, mid)) {
						mid.y += k.dy, mid.z += k.dz;
						known = true;
					}
				const bool collar = at("NPC L Clavicle [LClv]", l) && at("NPC R Clavicle [RClv]", r);
				if (!known && collar) {
					mid = (l + r) * 0.5f;
					mid.y -= 8.4f, mid.z -= 18.5f;
					known = true;
				}
				if (!at("NPC Spine [Spn0]", low))
					low = { mid.x, mid.y, mid.z - 18.5f };
				if (at("NPC Neck [Neck]", high)) {
				} else if (collar) {
					high = (l + r) * 0.5f;
					high.z += 3.0f;
				} else {
					high = { mid.x, mid.y, mid.z + 21.9f };
				}
				// the arms stay: no further out than the chest, a little past the upper arm's bone
				float wide = 15.0f;
				if (RE::NiPoint3 arm; at(a_look.chest < 0 ? "NPC L UpperArm [LUar]" : "NPC R UpperArm [RUar]", arm))
					wide = 1.15f * std::fabs(arm.x - mid.x);  // the bone sits 13 units out, the chest is 15 wide (arms hang beside it)
				if (known && high.z - low.z > 8.0f) {
					ChestCut c;
					c.skin = geo.skin;
					c.mid = mid;
					c.top = high.z - 0.12f * (high.z - low.z);
					c.bottom = low.z - 0.05f * (high.z - low.z);
					c.wide = wide;
					c.seed = static_cast<float>(a_armor->GetFormID() % 89) * 0.41f;
					c.side = static_cast<float>(a_look.chest);
					std::vector<std::uint8_t> sel(geo.m->tris.size(), 0);
					for (std::size_t t = 0; t < geo.m->tris.size(); ++t) {
						const auto& tri = geo.m->tris[t];
						sel[t] = c.Takes((geo.m->pos[tri[0]] + geo.m->pos[tri[1]] + geo.m->pos[tri[2]]) / 3.0f) ? 1 : 0;
					}
					if (std::ranges::any_of(sel, [](auto v) { return v != 0; })) {
						geo.chest = std::move(sel);  // taken off below, once the body under it is shown
						if (!chestCut.skin)
							chestCut = c;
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
		if (ls && ls->answer && !ls->answer->show.empty()) {
			// what its holes show already stays while the zones are looked at. 0.33.1: if it is of the body worn now: another one's triangles
			// were asked of it, past the end of its list (a crash)
			if (!body)
				body = BodyFor(a_actor, a_armor, a_firstPerson);
			if (AnswerIsOf(*ls, body.get()))
				bodyShow = ls->answer->show;
			else if (log)
				logger::info("own body: {} under {}: another body than the one its holes were made for - they are worked out again", a_actor->GetDisplayFullName(),
					a_armor->GetName());
		}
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

		// 0.28.2: the split breastplate: the wearer's own body under it (an armour with its own skin inside needs none). If it cannot
		// be shown, the breastplate stays whole (no hole on nothing)
		if (chestCut.skin) {
			// a short top (bikinis, bras: a third or more of the piece would go): a smaller piece of it falls
			double all = 0.0, taken = 0.0;
			auto   area = [](const Mesh& a_m, std::size_t a_t) { return static_cast<double>((a_m.pos[a_m.tris[a_t][1]] - a_m.pos[a_m.tris[a_t][0]]).Cross(a_m.pos[a_m.tris[a_t][2]] - a_m.pos[a_m.tris[a_t][0]]).Length()); };
			for (auto& geo : geos)
				if (geo.read && !geo.skinBody)
					for (std::size_t t = 0; t < geo.m->tris.size(); ++t) {
						const double a = area(*geo.m, t);
						all += a;
						if (t < geo.chest.size() && geo.chest[t])
							taken += a;
					}
			if (all > 0.0 && taken > 0.22 * all) {
				chestCut.shortTop = true;
				for (auto& geo : geos)
					for (std::size_t t = 0; t < geo.chest.size(); ++t)
						if (geo.chest[t] && !chestCut.Takes((geo.m->pos[geo.m->tris[t][0]] + geo.m->pos[geo.m->tris[t][1]] + geo.m->pos[geo.m->tris[t][2]]) / 3.0f))
							geo.chest[t] = 0;
			}
			// 0.30.3 (his capture: black patches on the chest, iron armour with a HIMBO body): the armour's own skin often has nothing where the
			// breastplate hid it. The wearer's body is added too, but where that skin is
			const bool ownSkin = std::ranges::any_of(geos, [](const Geo& g) { return g.read && g.skinBody; });
			bool       shown = false;
			if (s.ownBody) {
				if (!body)
					body = BodyFor(a_actor, a_armor);
				RE::NiTransform t;
				if (body && BodyToArmour(*body, chestCut.skin, t)) {
					const auto& bm = body->mesh;
					if (bodyShow.size() < bm.tris.size())
						bodyShow.resize(bm.tris.size(), 0);
					std::size_t n = 0;
					std::vector<std::uint8_t> over;
					if (ownSkin) {
						HairFit::Surface own;
						for (auto& geo : geos)
							if (geo.read && geo.skinBody && geo.m) {
								std::vector<HairFit::V>   at;
								std::vector<HairFit::Tri> tris;
								for (auto& q : geo.m->pos)
									at.push_back({ q.x, q.y, q.z });
								for (auto& q : geo.m->tris)
									tris.push_back({ q[0], q[1], q[2] });
								own.Add(at, tris);
							}
						own.Build();
						Rule::Mesh lent;
						lent.tris.assign(bm.tris.begin(), bm.tris.end());
						for (auto& q : bm.pos) {
							const auto p = t * q;
							lent.pos.push_back({ p.x, p.y, p.z });
						}
						over = Local::OverOwnSkin(own, lent);
						Local::Overlap(over, lent, 4);
					}
					for (std::size_t k = 0; k < bm.tris.size(); ++k)
						if ((k >= over.size() || !over[k]) && chestCut.Takes(t * ((bm.pos[bm.tris[k][0]] + bm.pos[bm.tris[k][1]] + bm.pos[bm.tris[k][2]]) / 3.0f), 1.5f))
							bodyShow[k] = 1, ++n;
					if (!with)
						for (auto& geo : geos)
							if (!with && geo.read && !geo.skinBody && !geo.chest.empty())
								with = &geo;
					shown = n && with && ShowBody(a_actor, a_armor, *body, bodyShow, with->g->parent, wornSkin, SunkOf(*body), false);
				}
			}
			shown = shown || ownSkin;  // nothing to add, or it could not be: the armour's own skin, as before
			for (auto& geo : geos) {
				if (geo.chest.empty())
					continue;
				if (shown) {
					for (std::size_t t = 0; t < geo.chest.size(); ++t)
						geo.remove[t] |= geo.chest[t];
					geo.extra.push_back(std::move(geo.chest));
					geo.extraWhat.push_back("breastplate half");
					geo.extraChip.push_back(-3);
				}
				geo.chest.clear();
			}
			if (!shown && log)
				logger::info("cut: {}: the body cannot be shown under the split breastplate - it stays whole", a_armor->GetName());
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
					torn = torn || c == -1;  // -2: a split helmet's half (0.17.0), not a tear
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
						if (of[i]->extraChip[e] == -1)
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
				auto seen = mesh ? Rule::LookBehind(shapes, sel, mesh.get()) : Rule::Behind{};
				if (!seen.open || seen.show.empty())
					continue;
				Rule::FillBody(shapes, sel, *mesh, seen.show);  // 0.20.1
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
		bool limb = false;
		if (!a_firstPerson && a_actor && (handsPiece || feetPiece) && !a_armor->HasPartOf(S::kBody) && !geos.empty()) {
			std::uint32_t gone = 0;
			for (auto& geo : geos)
				for (int z = 0; z < kZoneCount; ++z)
					if ((a_look.uncovered & a_zones & Bit(z)) && std::ranges::any_of(geo.sel[z], [](auto v) { return v != 0; }))
						gone |= Bit(z);
			limb = gone && ShowLimb(a_actor, a_armor, gone, geos.front().g->parent);
		}
		if (!limb && !bodyZones && !lentZones && !(ls && ls->answer && !ls->answer->show.empty()))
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
			// 0.28.1 (ETUDE_ARMURES_0280, case 1): the common rest pose is that of the first part that is not the wearer's own skin (the body
			// is put in it, BodyIn below); each part says how far its own is from it
			std::vector<Rule::D3> shifts(of.size());
			{
				RE::NiSkinInstance* ref = nullptr;
				for (auto* g : of)
					if (!g->skinBody && !ref)
						ref = g->skin;
				static std::unordered_set<RE::FormID> told;
				for (std::size_t i = 0; i < of.size(); ++i) {
					if (!ShiftTo(ref, of[i]->skin, shifts[i]) && told.insert(a_armor->GetFormID()).second)
						logger::info("local: {} / '{}': its rest pose is turned from the others' - left in its own", a_armor->GetName(), of[i]->g->name.c_str());
					ask.parts[i].shift = shifts[i];
					if (shifts[i].Len() > 0.05 && Settings::Get().debugLog && told.insert(a_armor->GetFormID() ^ 0x80000000u).second)
						logger::info("local: {} / '{}': made {:.1f} units from the first part - moved into its rest pose for the work", a_armor->GetName(), of[i]->g->name.c_str(), shifts[i].Len());
				}
			}
			// 0.37.1: a piece worn beside the body slot opens on what is drawn under it. Not a helmet: hair and head have rules of their own (Hair.cpp)
			std::uint64_t underPrint = 0;
			if (s.openOverWorn && a_actor && !a_firstPerson && !of.empty() && !a_armor->HasPartOf(S::kBody) && !a_armor->HasPartOf(S::kHead) && !a_armor->HasPartOf(S::kHair)) {
				const auto worn = WornAround(a_actor, a_armor, underPrint);
				if (underPrint != ls->underPrint || (underPrint && !ls->under)) {
					RE::NiSkinInstance* ref = nullptr;
					for (auto* g : of)
						if (!g->skinBody && !ref)
							ref = g->skin;
					ls->underPrint = underPrint;
					ls->under = ref && underPrint ? UnderIn(worn, ref) : nullptr;
					if (s.debugLog && ls->under)
						logger::info("under: {} / {}: may open on {} thing(s) drawn under or beside it", a_actor->GetDisplayFullName(), a_armor->GetName(), ls->under->size());
				}
			} else
				ls->underPrint = 0, ls->under = nullptr;
			const bool lend = s.ownBody && !ls->noBody;
			if (!body && lend)
				body = BodyFor(a_actor, a_armor, a_firstPerson);
			const Body* lent = lend ? body.get() : nullptr;
			if (ls->parts != parts || ls->body.get() != lent) {
				// another 3D (a new body shape, a reload): what was found on the old one says nothing of it
				const auto askedFresh = ls->askedFresh;
				const bool noBody = ls->noBody;
				// 0.32.0 (Codex's review): two meshes of the same size may hold other triangles (another mesh of the piece, a body built otherwise):
				// the answer is kept only if their corners are the same too. Vertices that merely moved (sliders, physics) keep it
				std::vector<std::array<std::size_t, 3>> shapes;
				for (auto* g : of)
					shapes.push_back(ShapeOf(*g->m));
				shapes.push_back(lent ? ShapeOf(lent->mesh) : std::array<std::size_t, 3>{});
				LocalState was = std::move(*ls);
				*ls = LocalState{};
				ls->under = std::move(was.under), ls->underPrint = was.underPrint;
				// 0.31.1: the same meshes in another shape (the piece put on again, RaceMenu's sliders): the damage as it was stays on it until it
				// has been worked out again. It was shown without any meanwhile: the armour blinked whole at each change of the body
				if (was.answer && was.shapes == shapes) {
					ls->answer = std::move(was.answer);
					ls->answerOf = was.answerOf;
					ls->holes = std::move(was.holes);
				}
				ls->shapes = std::move(shapes);
				ls->askedFresh = askedFresh;
				ls->noBody = noBody;
				ls->number = ++g_localNumber;
				ls->parts = parts;
				ls->body = lend ? body : nullptr;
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
			std::uint64_t print = mix(mix(off, dentKey), underPrint);
			off = mix(off, zoneKey >> 8);  // a part that begins to hang is shown at once
			// 0.25.0 (his tests: armour that no longer fits the body, places empty; his log: "vertices came back impossible", at 44 bytes a vertex for 40):
			// colours added to a piece make its vertices longer, and RaceMenu, which shapes it again, went on writing the ordinary length. None is added
			// any more where Community Shaders draws the marks (Wear.hlsli has them all), nor to a piece RaceMenu shapes
			const bool colours = !ShaderHook::Installed() && !Shaped(a_actor, a_armor, a_firstPerson);
			const bool scorch = colours && a_look.scorch, grime = colours && a_look.grime;
			print = mix(print, (scorch ? 3u : 2u) + (grime ? 4u : 0u));
			for (float f : { s.localDepth, s.localChunk, s.localToughness, s.localBulge })
				print = mix(print, std::bit_cast<std::uint32_t>(f));
			print |= 1;
			if (of.empty()) {
				ls->ready = print;
				ls->answer = nullptr;
			}
			if (ls->ready != print) {
				waiting = true;
				if (!ls->busy) {
					ask.hits = HitsOf(a_look, skins, a_firstPerson, &shifts);
					ask.body = ls->bodyMesh;
					ask.under = ls->under, ask.underPrint = ls->underPrint;
					ask.params.dentDepth = s.localDepth; ask.params.bulge = s.localBulge;
					// 0.27.3 (his test: "the head really flattened" under a much struck helmet): a helmet is small; dents as deep as a cuirass's crushed it
					if (a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kHead) || a_armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kHair))
						ask.params.dentDepth *= 0.5f, ask.params.bulge *= 0.5f;
					ask.params.chunkScale = s.localChunk;
					ask.params.toughness = s.localToughness;
					ask.params.maxNew = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate() ? 16000 : Watch::Strained() ? 3000 : 6000;  // enemies: less detail (0.27.9: less still under strain)
					ask.memory = ls->memory;
					ask.scorch = scorch;
					ask.grime = grime;
					ask.params.flaps = s.localFlaps;  // 0.17.4
					ask.rank = a_actor->IsPlayerRef() ? 0 : a_actor->IsPlayerTeammate() ? 1 : 2;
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
						mine.answerOf = number;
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
				tr->marks.clear();
				tr->marked = false;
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
			if (ls && !waiting && !a_firstPerson) {  // 0.18.0: the fine marks, where each blow met this very part
				tr->marks.clear();
				tr->marked = true;
				std::vector<const Damage::Site*> order;
				if (out)
					for (auto& site : out->r.sites)
						if (!site.marks.empty())
							order.push_back(&site);
				std::ranges::sort(order, [](auto* a, auto* b) { return a->lastHit > b->lastHit; });
				// each place's last blow first, then the ones before it
				const std::size_t spells = ls->answer && geo.local >= 0 && geo.local < static_cast<int>(ls->answer->spells.size()) ? ls->answer->spells[static_cast<std::size_t>(geo.local)].size() : 0;
				const std::size_t room = 32 - (std::min)(spells, std::size_t{ 12 });  // 8 up to the 0.22.0, 16 up to the 0.23.0
				for (std::size_t back = 0; back < 12 && tr->marks.size() < room; ++back)
					for (auto* site : order) {
						if (site->marks.size() <= back || tr->marks.size() >= room)
							continue;
						const auto& k = site->marks[site->marks.size() - 1 - back];
						const auto  P = [](const Rule::D3& d) { return RE::NiPoint3(static_cast<float>(d.x), static_cast<float>(d.y), static_cast<float>(d.z)); };
						tr->marks.push_back({ P(k.pos), P(k.along), P(site->normal), k.energy, k.weapon <= Damage::kPierce ? static_cast<int>(k.weapon) : 0,
							site->material != Material::kMetal && site->material != Material::kMail && site->material != Material::kWood && site->material != Material::kBone });
					}
				// 0.23.0: then what spells left, each with its own drawing (Wear.hlsli)
				for (std::size_t k = 0; k < spells && tr->marks.size() < 32; ++k) {
					const auto& t = ls->answer->spells[static_cast<std::size_t>(geo.local)][k];
					const auto  P = [](const Rule::D3& d) { return RE::NiPoint3(static_cast<float>(d.x), static_cast<float>(d.y), static_cast<float>(d.z)); };
					tr->marks.push_back({ P(t.pos), RE::NiPoint3(1, 0, 0), P(t.normal), t.energy, 4 + static_cast<int>(t.element), false });
				}
			}
			// 0.25.0 (his test: frames lost in fights): a blow changes one or two of the 3D parts of a piece; the others are not made again
			const bool    turned = [&]() {
                for (int z = 0; z < kZoneCount; ++z)
                    if (hinge[z] && std::ranges::any_of(geo.hang[z], [](auto v) { return v != 0; }))
                        return true;
                return false;
			}();
			std::uint64_t drawn = 0;
			if (out && out->touched && !turned) {
				drawn = (out->print ^ ls->answerOf) * 1099511628211ull;  // 0.31.1: the same blows on another shape are another picture
				for (auto b : geo.remove)
					drawn = (drawn ^ (b ? 3u : 5u)) * 1099511628211ull;
				drawn |= 1;
			}
			if (drawn && tr->drawn == drawn && tr->shown && skin->skinPartition.get() == tr->shown.get() && !(o_pieces && !out->falls.empty())) {
				tr->zones = zoneKey;
				tr->dentKey = waiting ? kWaiting : dentKey;
				continue;
			}
			RE::NiPointer<RE::NiSkinPartition> damaged;
			bool                               retry = false;  // 0.26.0: the lists failed, to be tried again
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
			// 0.27.7 (his log of the 0.27.6: three tries in one second, all refused): the next try waits its turn; meanwhile what
			// is shown stays, and Apply comes back to it
			constexpr auto kTryGap = std::chrono::seconds(2);
			if (out && out->touched && tr->tries > 0 && std::chrono::steady_clock::now() < tr->nextTry) {
				tr->dentKey = kWaiting;
				continue;
			}
			if (out && out->touched) {
				const auto& mesh = out->r.mesh;
				damaged = hangs ? Hung(mesh, mesh.part) : NewLists(tr->original.get(), *geo.m, mesh.raw, mesh.stride, mesh.tris, mesh.part, &geo.remove, mesh.desc);
				if (!damaged) {
					// 0.26.0 (idea 21; his log of the 0.25.0: a bandit's kilt, once, then left as it was): tried again at the next rounds
					// (0.27.7: two seconds apart) before it counts as a failure. Meanwhile the shader's marks, which need no copy, stay on it
					constexpr int kTries = 3;
					++tr->tries;
					retry = tr->tries < kTries;
					tr->nextTry = std::chrono::steady_clock::now() + kTryGap;
					logger::warn("local: '{}': its lists could not be made: {} ({} vertices, {} triangles){}", geo.g->name.c_str(), g_why, mesh.Count(), mesh.tris.size(),
						retry ? std::format(" - tried again in {} s ({} of {})", kTryGap.count(), tr->tries, kTries - 1) :
						ShaderHook::Installed() ? std::string(" - given up; the marks of Community Shaders stay on it") : std::string(" - given up"));
					if (!retry) {
						tr->tries = 0;
						Fail(a_armor, "local damage failed");
					}
				} else if (o_pieces && !ls->taken && !waiting && !out->falls.empty()) {
					auto       tris = out->falls;
					const auto raw = Compact(mesh, tris);
					if (auto bit = NewLists(tr->original.get(), *geo.m, raw, mesh.stride, tris, out->fallsPart, nullptr, mesh.desc))
						o_pieces->push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), bit });
				}
			}
			if (damaged)
				tr->tries = 0;
			const std::uint32_t removed = geo.read ? static_cast<std::uint32_t>(std::ranges::count(geo.remove, std::uint8_t{ 1 })) : 0;
			if (!damaged && removed == 0 && (dentKey == 0 || !geo.read || !a_look.dents)) {
				settleWhole();
				if (retry)
					tr->dentKey = kWaiting;  // never up to date: Apply comes back to it
				continue;
			}
			auto copy = damaged ? damaged : PrivateCopy(tr->original.get());
			if (!copy || (removed && !damaged && !Reduce(copy.get(), *geo.m, geo.remove, false))) {
				logger::warn("cut: '{}': the private copy could not be made ({}) - left whole", geo.g->name.c_str(), copy ? "its parts could not be taken off" : g_copyWhy);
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
			tr->drawn = damaged ? drawn : 0;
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
			// 0.17.0: the helmet's half that just went, falls
			if (o_pieces && (a_look.splitFresh || a_look.chestFresh))
				for (std::size_t e = 0; e < geo.extra.size(); ++e)
					if (geo.extraChip[e] == (a_look.chestFresh ? -3 : -2) && std::ranges::any_of(geo.extra[e], [](auto v) { return v != 0; }))
						if (auto half = PrivateCopy(tr->original.get()); half && Reduce(half.get(), *geo.m, geo.extra[e], true))
							o_pieces->push_back({ RE::NiPointer<RE::BSGeometry>(geo.g), half });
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

	bool LocalRefused(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		int refused = 0, fine = 0;
		ForEachArmorGeometry(
			a_actor, a_armor, [&](RE::BSGeometry* g) {
				auto skin = g->GetGeometryRuntimeData().skinInstance.get();
				if (!skin || !skin->skinPartition || IsSkin(g) || IsCollision(g))
					return;
				const Tracked* tr = Find(g);
				if (!tr) {
					++fine;  // never cut yet: nothing known against it
					return;
				}
				const auto it = g_sources.find({ tr->original.get(), a_armor->GetFormID() });
				if ((it != g_sources.end() && !it->second) || tr->tries >= 3)
					++refused;
				else
					++fine;
			},
			false);
		return refused > 0 && fine == 0;
	}

	void WithOriginals(RE::Actor* a_actor, const std::function<void()>& a_do)
	{
		auto*                                                                                       root = a_actor ? a_actor->Get3D(false) : nullptr;
		std::vector<std::pair<RE::NiPointer<RE::NiSkinInstance>, RE::NiPointer<RE::NiSkinPartition>>> was;
		for (auto& t : g_tracked) {
			auto skin = t.geom ? t.geom->GetGeometryRuntimeData().skinInstance : nullptr;
			if (!root || !skin || !t.shown || !t.original || skin->skinPartition != t.shown)
				continue;
			const RE::NiAVObject* up = t.geom.get();
			while (up && up != root)
				up = up->parent;
			if (!up)
				continue;
			was.emplace_back(skin, t.shown);
			skin->skinPartition = t.original;
		}
		a_do();
		for (auto& [skin, shown] : was)
			skin->skinPartition = shown;
	}

	bool IsShown(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, const Look& a_look)
	{
		bool shown = true;
		for (const bool first : { false, true }) {
			if (first && !(a_actor && a_actor->IsPlayerRef() && InFirstPerson()))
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
		// 0.21.0 (his pictures of the 0.20.1: after a save was loaded, the steel plates drawn flat white until the piece was put on again):
		// our copy of the material was made while the armour was still being loaded, without what reflects. With Community Shaders the
		// shader does it (Wear.hlsli) and no material is copied any more; without it, only a material that is whole, worn a while
		if (ShaderHook::Installed())
			a_amount = 0.0f;
		static std::map<RE::BSGeometry*, std::pair<RE::NiPointer<RE::BSGeometry>, std::chrono::steady_clock::time_point>> since;
		std::erase_if(since, [](const auto& e) { return !e.second.first || !e.second.first->parent; });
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
				const auto now = std::chrono::steady_clock::now();
				if (now - since.try_emplace(g, RE::NiPointer<RE::BSGeometry>(g), now).first->second.second < std::chrono::seconds(5))
					return;
				{
					auto* m = static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material);
					if (!m->diffuseTexture || !m->normalTexture ||
						(m->GetFeature() == RE::BSShaderMaterial::Feature::kEnvironmentMap && !static_cast<RE::BSLightingShaderMaterialEnvmap*>(m)->envTexture))
						return;
				}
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
	bool IsSkinShape(RE::BSGeometry* a_geom) { return IsSkin(a_geom); }

	std::string DiffuseOf(RE::BSGeometry* a_geom)
	{
		auto  lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(a_geom->GetGeometryRuntimeData().shaderProperty.get());
		auto* mat = lsp ? static_cast<RE::BSLightingShaderMaterialBase*>(lsp->material) : nullptr;
		if (!mat)
			return {};
		const char* path = nullptr;
		if (IsGameMaterial(mat) && mat->textureSet)
			path = mat->textureSet->GetTexturePath(RE::BSTextureSet::Texture::kDiffuse);
		else if (mat->diffuseTexture)
			path = mat->diffuseTexture->name.c_str();
		std::string out = Lower(path ? path : "");
		std::ranges::replace(out, '/', '\\');
		return out;
	}

	void NameSource(RE::BSGeometry* a_geom, RE::TESObjectARMO* a_armor, Local::Source& o_s)
	{
		o_s.name = Lower(a_geom->name.c_str());
		o_s.words = WordsOf(a_armor);
		auto lsp = netimmerse_cast<RE::BSLightingShaderProperty*>(a_geom->GetGeometryRuntimeData().shaderProperty.get());
		o_s.twoSided = lsp && lsp->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kTwoSided);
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

	bool BodyChanged(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		bool changed = false;
		if (!a_actor || !a_armor)
			return false;
		// 0.32.5: its lent body was dropped with its armour's 3D (Housekeeping): drawn again
		if (g_lostBodies.erase({ a_actor->GetFormID(), a_armor->GetFormID() })) {
			ForEachArmorGeometry(
				a_actor, a_armor, [&](RE::BSGeometry* g) {
					if (auto* t = Find(g))
						t->dentKey = kWaiting;
				},
				false);
			logger::info("own body: {}: its body under {} was lost with the armour's 3D - drawn again", a_actor->GetDisplayFullName(), a_armor->GetName());
			return true;
		}
		if (!Settings::Get().ownBodyMorphs)
			return false;
		for (const bool first : { false, true }) {
			auto it = g_local.find({ a_actor->GetFormID(), a_armor->GetFormID(), first });
			if (it == g_local.end() || !it->second.body || it->second.busy || it->second.body == BodyFor(a_actor, a_armor, first))
				continue;
			ForEachArmorGeometry(
				a_actor, a_armor, [&](RE::BSGeometry* g) {
					if (auto* t = Find(g))
						t->dentKey = kWaiting;  // never up to date: shown again, with the body as it is now
				},
				first);
			changed = true;
		}
		if (changed && Settings::Get().debugLog)
			logger::info("body shape: {}: changed while {} was damaged - the body under it is made again", a_actor->GetDisplayFullName(), a_armor->GetName());
		return changed;
	}

	const std::vector<Mark>* MarksOf(const RE::BSGeometry* a_geom)
	{
		for (auto& t : g_tracked)
			if (t.geom.get() == a_geom)
				return t.marked ? &t.marks : nullptr;
		return nullptr;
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
			tr.marks.clear();
			tr.marked = false;
		}
		for (auto& [key, patch] : g_patches) {
			for (auto& h : patch.hidden)  // 0.32.5: the armour's own skin it hid
				if (h && h->GetAppCulled())
					h->SetAppCulled(false);
			if (patch.geom) {
				if (patch.geom->parent)
					patch.geom->parent->DetachChild2(patch.geom.get());
				g_oldPatches.emplace_back(std::chrono::steady_clock::now(), patch);
			}
		}
		g_patches.clear();
		g_lostBodies.clear();  // 0.32.5
		g_redrawIn.clear();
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
		// 0.28.1 (ETUDE_ARMURES_0280, case 2): out of a fight, the matter of each part is judged on the thread of the local damage, a few
		// parts each second, so that the first blow does not wait for it (Bladedancer's Edge, 51 parts: 4.2 s, nearly all of it this)
		if (Settings::Get().localDamage && !a_actor->IsInCombat()) {
			Local::Ask warm;
			warm.warmOnly = true;
			warm.rank = 3;  // after any real blow
			ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
				auto skin = g->GetGeometryRuntimeData().skinInstance.get();
				if (warm.parts.size() >= 6 || !skin || !skin->skinData || !skin->bones || !skin->skinPartition || IsSkin(g) || IsCollision(g))
					return;
				auto*       tr = Find(g);
				auto*       parts = tr ? tr->original.get() : skin->skinPartition.get();
				const char* why = nullptr;
				const auto  m = MeshOf(g, skin, parts, true, why);
				if (!m)
					return;
				if (auto src = SourceOf(g, parts, *m, false, a_armor); src && !src->warmAsked.exchange(true))
					warm.parts.push_back({ src, {} });
			});
			if (!warm.parts.empty()) {
				if (Settings::Get().debugLog)
					logger::info("preload: {} on {}: the matter of {} part(s) judged ahead", a_armor->GetName(), a_actor->GetDisplayFullName(), warm.parts.size());
				Local::Submit(std::move(warm), [](std::shared_ptr<Local::Answer>, double) {});
				return 1;
			}
		}
		return 0;
	}

	std::size_t ActorsCut() { return g_cutActors.size(); }

	void TakenOff(RE::Actor* a_actor, RE::TESObjectARMO* a_armor)
	{
		if (!a_actor || !a_armor)
			return;
		for (const bool first : { false, true })
			TakeBody(a_actor, a_armor, first);
	}

	void EquipmentChanged(RE::FormID a_actor)
	{
		if (std::ranges::any_of(g_patches, [&](const auto& e) { return std::get<0>(e.first) == a_actor && !std::get<2>(e.first) && e.second.geom; }))
			g_redrawIn[a_actor] = 30;  // once the game has put the new 3D on
	}

	// 0.32.7 (his test of the 0.32.6: "disappears each time I equip another piece, I must equip the armour again"): his log: the game switched off both parts of
	// the whole body, they were put on again, and it stayed gone. The skin has a switch of its own beside its parts' (unk98), put back too; and, as
	// equipping the armour again did, the body is made again after each change of equipment
	namespace
	{
		bool PutVertexBuffers(RE::NiSkinPartition* a_copy, std::size_t a_bytes);  // below

		// 0.36.1 (a player: "it will clearly go through the armor"; his choice iBodyBounce=3): under a plate that is left, the lent body moves as the
		// plate does; away from it, its own physics. Looked at again when what is left of the armour changes; worked out on a thread of its own (50 ms
		// for a heavy one), put on here
		std::unordered_set<RE::FormID> g_noHold;  // armours that could not be read: left with the body's own physics

		std::array<float, 4> WeightsAt(const std::uint8_t* a_at, std::array<std::uint8_t, 4>& o_bones)
		{
			std::uint16_t        h[4];
			std::array<float, 4> w{};
			std::memcpy(h, a_at, 8);
			std::memcpy(o_bones.data(), a_at + 8, 4);
			for (int k = 0; k < 4; ++k)
				w[k] = (std::max)(0.0f, Rule::HalfToFloat(h[k]));
			return w;
		}

		const char* AskHold(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, Patch& a_patch)
		{
			auto* skin = a_patch.geom->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinPartition || !skin->skinData)
				return "the body has no lists";
			if (!a_patch.plain)
				a_patch.plain = skin->skinPartition;
			auto job = std::make_shared<BounceJob>();
			Mesh m;
			if (const char* why = ReadMesh(a_patch.geom.get(), skin, a_patch.plain.get(), m))
				return why;
			const auto  vec = [](const RE::NiPoint3& q) { return Bounce::V{ q.x, q.y, q.z }; };
			const auto  nb = skin->skinData->GetBoneCount();
			auto*       list = a_patch.plain->partitions[0].buffData;
			const auto  skinAt = [](RE::BSGraphics::TriShape* a_s) { RE::BSGraphics::VertexDesc d = a_s->vertexDesc; return d.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING); };
			const auto  stride = [](RE::BSGraphics::TriShape* a_s) { RE::BSGraphics::VertexDesc d = a_s->vertexDesc; return static_cast<std::size_t>(d.GetSize()); };
			job->body.tris.assign(m.tris.begin(), m.tris.end());
			for (std::size_t v = 0; v < m.pos.size(); ++v) {
				job->body.pos.push_back(vec(m.pos[v]));
				std::array<std::uint8_t, 4> b{};
				const auto                  w = WeightsAt(list->rawVertexData + v * stride(list) + skinAt(list), b);
				float                       soft = 0.0f;
				for (int k = 0; k < 4; ++k)
					if (b[k] < a_patch.firm.size() && a_patch.firm[b[k]] >= 0)
						soft += w[k];
				job->body.soft.push_back(soft);
			}
			std::unordered_set<std::string> bodyBones;
			for (std::uint32_t i = 0; i < nb; ++i)
				if (skin->bones[i])
					bodyBones.emplace(skin->bones[i]->name.c_str());
			ForEachArmorGeometry(a_actor, a_armor, [&](RE::BSGeometry* g) {
				auto* as = g->GetGeometryRuntimeData().skinInstance.get();
				if (g->name == kOwnBodyName || g->GetAppCulled() || !as || !as->bones || !as->skinData || !as->skinPartition || IsCollision(g) || IsSkin(g))
					return;
				RE::NiTransform t;
				Mesh            am;
				if (!BodyToArmour(skin, as, t) || ReadMesh(g, as, as->skinPartition.get(), am))
					return;
				t = t.Invert();
				const auto        an = as->skinData->GetBoneCount();
				std::vector<char> kind(an, 0);  // 1: soft, 2: no part of a body
				for (std::uint32_t i = 0; i < an; ++i)
					if (as->bones[i] && as->bones[i]->name.c_str()) {
						const std::string_view n = as->bones[i]->name.c_str(), was = Rule::NameBeforePhysics(n);
						const std::string      plain(was.empty() ? n : was);
						kind[i] = Rule::IsSoftBone(plain) ? 1 : plain.starts_with("NPC ") || plain.starts_with("CME ") || bodyBones.contains(plain) ? 0 : 2;
					}
				Bounce::Plates p;
				p.tris.assign(am.tris.begin(), am.tris.end());
				auto* al = as->skinPartition->partitions[0].buffData;
				for (std::size_t v = 0; v < am.pos.size(); ++v) {
					p.pos.push_back(vec(t * am.pos[v]));
					std::array<std::uint8_t, 4> b{};
					const auto                  w = WeightsAt(al->rawVertexData + v * stride(al) + skinAt(al), b);
					float                       soft = 0.0f, loose = 0.0f;
					for (int k = 0; k < 4; ++k)
						if (b[k] < an)
							(kind[b[k]] == 1 ? soft : loose) += kind[b[k]] ? w[k] : 0.0f;
					p.soft.push_back(soft), p.loose.push_back(loose);
				}
				job->plates.push_back(std::move(p));
			});
			a_patch.job = job;
			std::thread([job]() {
				try {
					job->keep = Bounce::Keep(job->body, job->plates);
				} catch (...) {
					job->keep.clear();
				}
				job->done.store(true, std::memory_order_release);
			}).detach();
			return nullptr;
		}

		const char* PutHold(RE::Actor* a_actor, RE::TESObjectARMO* a_armor, Patch& a_patch, const BounceJob& a_job)
		{
			auto* skin = a_patch.geom->GetGeometryRuntimeData().skinInstance.get();
			auto* from = a_patch.plain.get();
			if (!skin || !from || a_job.keep.size() != from->vertexCount)
				return "nothing worked out";
			auto copy = PrivateCopy(from);
			if (!copy)
				return g_copyWhy.c_str();
			RE::BSGraphics::VertexDesc desc = from->partitions[0].buffData->vertexDesc;
			const std::size_t          stride = desc.GetSize(), at = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING), bytes = stride * from->vertexCount;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				auto *mine = copy->partitions[j].buffData, *theirs = from->partitions[j].buffData;
				if (!mine || !theirs || !mine->rawVertexData || !mine->vertexBuffer || mine->vertexDesc.GetSize() != stride || theirs->vertexDesc.GetSize() != stride ||
					mine->rawVertexData == theirs->rawVertexData || std::memcmp(mine->rawVertexData, theirs->rawVertexData, bytes) != 0)
					return "its copy is not the same";
			}
			std::unordered_set<std::uint8_t*> seen;
			int                               less = 0;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				std::uint8_t* raw = copy->partitions[j].buffData->rawVertexData;
				if (!seen.insert(raw).second)
					continue;
				for (std::size_t v = 0; v < a_job.keep.size(); ++v) {
					if (a_job.keep[v] >= 0.999f)
						continue;
					std::uint8_t*               vx = raw + v * stride + at;
					std::array<std::uint8_t, 4> b{};
					auto                        w = WeightsAt(vx, b);
					Bounce::Hold(w, b, a_patch.firm, a_job.keep[v]);
					std::uint16_t h[4];
					for (int k = 0; k < 4; ++k)
						h[k] = Rule::FloatToHalf(w[k]);
					std::memcpy(vx, h, 8);
					std::memcpy(vx + 8, b.data(), 4);
					less += j == 0;
				}
			}
			if (!PutVertexBuffers(copy.get(), bytes))
				return "no new vertices";
			if (skin->skinPartition.get() != from)
				Retire(skin->skinPartition);
			skin->skinPartition = copy;
			static int told = 0;
			if (told++ < 40 || Settings::Get().debugLog)
				logger::info("own body: {} under {}: its physics held under what is left of the armour ({} of {} points moved by physics)", a_actor->GetDisplayFullName(), a_armor->GetName(),
					less, std::ranges::count_if(a_job.body.soft, [](float s) { return s >= Bounce::kLoose; }));
			return nullptr;
		}

		void HoldBodies()
		{
			if (Settings::Get().bodyBounce != 3)
				return;
			static std::uint32_t turn = 0;
			const bool           look = ++turn % 10 == 0;
			const auto           now = std::chrono::steady_clock::now();
			for (auto& [key, patch] : g_patches) {
				if (std::get<2>(key) || patch.stale || !patch.geom || !patch.geom->parent || g_noHold.contains(std::get<1>(key)) || std::ranges::none_of(patch.firm, [](int f) { return f >= 0; }))
					continue;
				if (patch.job ? !patch.job->done.load(std::memory_order_acquire) : patch.held && !look)
					continue;
				auto* actor = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key));
				auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(std::get<1>(key));
				if (!actor || !armor || !actor->Is3DLoaded())
					continue;
				const char* why = nullptr;
				if (patch.job) {
					const auto job = std::exchange(patch.job, nullptr);
					why = PutHold(actor, armor, patch, *job);
				} else {
					if (patch.held && now - patch.heldAt < 500ms)
						continue;
					std::uint64_t print = 1469598103934665603ull;
					ForEachArmorGeometry(actor, armor, [&](RE::BSGeometry* g) {
						auto* as = g->GetGeometryRuntimeData().skinInstance.get();
						if (g->name != kOwnBodyName)
							print = ((print ^ reinterpret_cast<std::uintptr_t>(g)) * 1099511628211ull ^ reinterpret_cast<std::uintptr_t>(as ? as->skinPartition.get() : nullptr) ^ (g->GetAppCulled() ? 1u : 0u)) * 1099511628211ull;
					});
					print |= 1;
					if (print == patch.held)
						continue;
					patch.held = print, patch.heldAt = now;
					why = AskHold(actor, armor, patch);
				}
				if (why) {
					g_noHold.insert(armor->GetFormID());
					logger::warn("own body: under {}: its physics could not be held plate by plate ({}): left whole", armor->GetName(), why);
				}
			}
		}
	}

	void KeepDrawn(int a_frames)
	{
		using clock = std::chrono::steady_clock;
		static std::unordered_map<RE::FormID, clock::time_point> last;  // no more than once in 10 s when it is not a change of equipment
		static int                                               told = 0;
		const auto                                               now = clock::now();
		GuardKept();  // 0.36.4
		for (auto& [key, patch] : g_patches) {
			if (!patch.geom || !patch.geom->parent)
				continue;
			auto*      skin = patch.geom->GetGeometryRuntimeData().skinInstance.get();
			const int  off = patch.mine ? StayDrawn(skin, nullptr) : 0;
			auto*      dism = netimmerse_cast<RE::BSDismemberSkinInstance*>(skin);
			const bool flag = dism && dism->GetRuntimeData().unk98 != patch.flag;
			if (flag)
				dism->GetRuntimeData().unk98 = patch.flag;
			const bool culled = patch.geom->GetAppCulled();
			if (culled)
				patch.geom->SetAppCulled(false);
			if (!off && !flag && !culled)
				continue;
			if (told++ < 40)
				logger::info("own body: {:08X} under {:08X}: switched off by the game, drawn again at once ({} part(s){}{})", std::get<0>(key), std::get<1>(key), off,
					flag ? ", the skin's own switch" : "", culled ? ", the shape hidden" : "");
			if (!std::get<2>(key) && now - last[std::get<0>(key)] > 10s) {
				last[std::get<0>(key)] = now;
				g_redrawIn[std::get<0>(key)] = 5;
			}
		}
		// the menu's choice changed: seen at once
		static int  way = Settings::Get().bodyUnder;
		static int  bounce = Settings::Get().bodyBounce;
		if (way != Settings::Get().bodyUnder || bounce != Settings::Get().bodyBounce) {
			way = Settings::Get().bodyUnder;
			bounce = Settings::Get().bodyBounce;
			for (auto& [key, patch] : g_patches)
				if (!std::get<2>(key))
					g_redrawIn[std::get<0>(key)] = 1;
		}
		HoldBodies();  // 0.36.1
		if (g_redrawIn.empty())
			return;
		std::vector<std::pair<RE::FormID, RE::FormID>> again;
		for (auto it = g_redrawIn.begin(); it != g_redrawIn.end();) {
			if ((it->second -= a_frames) > 0) {
				++it;
				continue;
			}
			for (auto& [key, patch] : g_patches)
				if (std::get<0>(key) == it->first && !std::get<2>(key) && patch.geom) {
					patch.stale = true;
					again.emplace_back(std::get<0>(key), std::get<1>(key));
				}
			it = g_redrawIn.erase(it);
		}
		for (auto& [who, what] : again) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(who);
			auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(what);
			if (!actor || !armor || !actor->Is3DLoaded())
				continue;
			ForEachArmorGeometry(
				actor, armor, [&](RE::BSGeometry* g) {
					if (auto* t = Find(g))
						t->dentKey = kWaiting;
				},
				false);
			if (g_localReady)
				g_localReady(who, what);
			if (Settings::Get().debugLog)
				logger::info("own body: {} under {}: made again after a change of equipment or of setting", actor->GetDisplayFullName(), armor->GetName());
		}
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
		// 0.30.10 (his captures: a second body on the naked one, long after the armour was taken off): the game hangs an armour made of one 3D shape
		// right on the body, with no node of its own (OVR Rogue Asgard Main), and the body lent under it hung there too: it stayed when the armour went
		std::vector<std::tuple<RE::Actor*, RE::TESObjectARMO*, bool>> orphans;
		std::unordered_set<RE::Actor*>                                wearers;
		if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Is3DLoaded())
			wearers.insert(player);
		for (auto& [key, patch] : g_patches) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key));
			auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(std::get<1>(key));
			if (!actor || !armor || !actor->Is3DLoaded())
				continue;
			wearers.insert(actor);
			bool there = false;
			ForEachArmorGeometry(actor, armor, [&](RE::BSGeometry*) { there = true; }, std::get<2>(key));
			if (!there)
				orphans.emplace_back(actor, armor, std::get<2>(key));
		}
		for (auto& [actor, armor, first] : orphans) {
			logger::info("own body: {} no longer wears {}: the body lent under it is taken off", actor->GetDisplayFullName(), armor->GetName());
			TakeBody(actor, armor, first);
		}
		// 0.32.5 (his test: the body gone, "unequip and equip again to have it back"): a lent body whose armour 3D was made again is dropped here.
		// What it hid of the armour's own skin is shown again, and the piece is drawn again at the next look (BodyChanged)
		std::erase_if(g_patches, [](const auto& e) {
			if (e.second.geom && e.second.geom->parent && e.second.geom->parent->parent)
				return false;
			for (auto& h : e.second.hidden)
				if (h && h->GetAppCulled())
					h->SetAppCulled(false);
			g_lostBodies.insert({ std::get<0>(e.first), std::get<1>(e.first) });
			return true;
		});
		// ... and any of ours that nobody remembers
		std::unordered_set<const RE::BSGeometry*> known;
		for (auto& [key, patch] : g_patches)
			known.insert(patch.geom.get());
		for (auto* actor : wearers)
			for (const bool first : { false, true }) {
				auto* root = first && !actor->IsPlayerRef() ? nullptr : actor->Get3D(first);
				if (!root)
					continue;
				std::vector<RE::NiPointer<RE::BSGeometry>> lost;
				RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) {
					if (g->name == kOwnBodyName && !known.contains(g))
						lost.emplace_back(g);
					return RE::BSVisit::BSVisitControl::kContinue;
				});
				for (auto& g : lost) {
					if (g->parent)
						g->parent->DetachChild2(g.get());
					g_oldPatches.emplace_back(now, Patch{ g });
				}
				if (!lost.empty())
					logger::info("own body: {}: {} forgotten piece(s) of lent body taken off", actor->GetDisplayFullName(), lost.size());
			}

		// 0.27.8 (his F10 of the 0.27.7: the card's memory went from 4.9 to 6.5 GB of 6.8 in a fight): what our own copies
		// hold on the card, every 30 s, for the log (each GPU list counted once)
		static auto told = now;
		if (Settings::Get().debugLog && now - told > 30s) {
			told = now;
			std::unordered_set<const void*> seen;
			std::size_t                     bytes = 0;
			const auto count = [&](const RE::NiSkinPartition* a_p) {
				if (!a_p)
					return;
				for (std::uint32_t j = 0; j < a_p->numPartitions; ++j) {
					auto* b = a_p->partitions[j].buffData;  // (GetSize is not const)
					if (!b)
						continue;
					if (b->vertexBuffer && seen.insert(b->vertexBuffer).second)
						bytes += static_cast<std::size_t>(a_p->vertexCount) * b->vertexDesc.GetSize();
					if (b->indexBuffer && seen.insert(b->indexBuffer).second)
						bytes += static_cast<std::size_t>(a_p->partitions[j].triangles) * 3 * sizeof(std::uint16_t);
				}
			};
			std::size_t shown = 0;
			for (const auto& t : g_tracked)
				if (t.shown) {
					++shown;
					count(t.shown.get());
				}
			for (const auto& r : g_retired)
				count(r.partition.get());
			logger::info("gpu: our copies: {} shown, {} put aside, {:.1f} MB on the card", shown, g_retired.size(), bytes / (1024.0 * 1024.0));
		}
	}

	// ------------------------------------------------------------------------------------------------ 0.16.3: a bow's string
	namespace
	{
		struct BowCut
		{
			RE::NiPointer<RE::BSGeometry>      geom;
			RE::NiPointer<RE::NiSkinPartition> original, shown;
		};
		std::vector<BowCut> g_bows;  // main thread

		void PutBack(BowCut& a_c)
		{
			auto* skin = a_c.geom ? a_c.geom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
			if (skin && skin->skinPartition.get() == a_c.shown.get())
				skin->skinPartition = a_c.original;
			Retire(std::move(a_c.shown));
		}

		// the string of one skinned shape hidden: our private copy of its partition draws the rest (as a pauldron taken off)
		bool HideString(RE::BSGeometry* a_g, const char* a_bow, bool a_crossbow)
		{
			auto* skin = a_g->GetGeometryRuntimeData().skinInstance.get();
			if (!skin || !skin->skinData || !skin->skinPartition)
				return false;
			for (auto& c : g_bows)
				if (c.geom.get() == a_g)
					return true;  // already hidden
			const std::uint32_t nBones = skin->skinData->GetBoneCount();
			std::vector<std::uint8_t> isString(nBones, 0);
			bool                      any = false;
			for (std::uint32_t b = 0; b < nBones; ++b) {
				std::string n = skin->bones[b] ? skin->bones[b]->name.c_str() : "";
				std::ranges::transform(n, n.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				isString[b] = n.find("bow_stringbone") != std::string::npos || (a_crossbow && (n.starts_with("stringl") || n.starts_with("stringr"))) ? 1 : 0;  // 0.18.0: a crossbow's prod hangs on the same bones as its string (work\arcs\ext.py): both go
				any = any || isString[b];
			}
			if (!any)
				return false;
			auto*       parts = skin->skinPartition.get();
			Mesh        m;
			const char* why = ReadMesh(a_g, skin, parts, m);
			if (why) {
				logger::info("bow: '{}' of {} keeps its string: {}", a_g->name.c_str(), a_bow, why);
				return false;
			}
			RE::BSGraphics::VertexDesc desc = parts->partitions[0].buffData->vertexDesc;
			const std::uint32_t        stride = desc.GetSize(), skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING);
			const std::uint8_t*        raw = parts->partitions[0].buffData->rawVertexData;
			std::vector<float>         w(m.pos.size(), 0.0f);
			for (std::size_t v = 0; v < w.size(); ++v) {
				std::uint16_t h[4];
				std::memcpy(h, raw + v * stride + skinAt, 8);
				const std::uint8_t* bi = raw + v * stride + skinAt + 8;
				for (int k = 0; k < 4; ++k)
					if (bi[k] < nBones && isString[bi[k]])
						w[v] += (std::max)(0.0f, HalfToFloat(h[k]));
			}
			const auto remove = Bow::StringTris(m.pos, m.tris, w);
			const auto n = std::ranges::count(remove, std::uint8_t{ 1 });
			if (n == 0 || (a_crossbow && static_cast<std::size_t>(n) * 10 > m.tris.size() * 8)) {  // nearly all of it: not its prod
				logger::info("bow: '{}' of {}: {} of {} triangles on the string's bones - left as it is", a_g->name.c_str(), a_bow, n, m.tris.size());
				return false;
			}
			auto copy = PrivateCopy(parts);
			if (!copy || !Reduce(copy.get(), m, remove, false)) {
				logger::info("bow: '{}' of {} keeps its string: no private copy", a_g->name.c_str(), a_bow);
				return false;
			}
			g_bows.push_back({ RE::NiPointer<RE::BSGeometry>(a_g), RE::NiPointer<RE::NiSkinPartition>(parts), copy });
			skin->skinPartition = copy;
			logger::info("bow: the string of {} hidden ('{}', {} of {} triangles)", a_bow, a_g->name.c_str(), n, m.tris.size());
			return true;
		}
	}

	bool BowString(RE::Actor* a_actor, RE::TESObjectWEAP* a_bow, bool a_hide)
	{
		// forgotten: shapes no longer in a scene (the bow put away, an actor unloaded)
		std::erase_if(g_bows, [](BowCut& c) {
			if (c.geom && c.geom->parent)
				return false;
			Retire(std::move(c.shown));
			return true;
		});
		bool found = false;
		for (const bool first : { false, true }) {
			const auto& biped = a_actor->GetBiped(first);
			if (!biped)
				continue;
			RE::NiAVObject* root = nullptr;
			for (auto& o : biped->objects)
				if (o.item == a_bow && o.partClone) {
					root = o.partClone.get();
					break;
				}
			if (!root)
				continue;
			found = true;
			RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* g) {
				if (a_hide)
					HideString(g, a_bow->GetName(), a_bow->GetWeaponType() == RE::WEAPON_TYPE::kCrossbow);
				else
					std::erase_if(g_bows, [&](BowCut& c) {
						if (c.geom.get() != g)
							return false;
						PutBack(c);
						return true;
					});
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		}
		return found;
	}

	namespace
	{
		std::vector<BowCut> g_styled;  // 0.22.0 (0.17.6: cut along the head): the hair and the skin under a split helmet

		constexpr const char* kHeadBone = "NPC Head [Head]";

		// a vertex buffer of each changed list, as PressDents makes them; a list two partitions share gets one
		bool PutVertexBuffers(RE::NiSkinPartition* a_copy, std::size_t a_bytes)
		{
			auto* device = reinterpret_cast<ID3D11Device*>(RE::BSGraphics::Renderer::GetDevice());
			if (!device)
				return false;
			std::unordered_map<void*, ID3D11Buffer*> remade;
			for (std::uint32_t j = 0; j < a_copy->numPartitions; ++j) {
				auto*         shape = a_copy->partitions[j].buffData;
				void*         old = shape->vertexBuffer;
				ID3D11Buffer* fresh = nullptr;
				if (auto it = remade.find(shape->rawVertexData); it != remade.end()) {
					fresh = it->second;
					fresh->AddRef();
				} else {
					D3D11_BUFFER_DESC bd{};
					bd.ByteWidth = static_cast<UINT>(a_bytes);
					bd.Usage = D3D11_USAGE_DEFAULT;
					bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
					const D3D11_SUBRESOURCE_DATA init{ shape->rawVertexData, 0, 0 };
					if (FAILED(device->CreateBuffer(&bd, &init, &fresh)) || !fresh)
						return false;
					remade.emplace(shape->rawVertexData, fresh);
				}
				if (old)
					reinterpret_cast<ID3D11Buffer*>(old)->Release();
				shape->vertexBuffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(fresh);
			}
			return true;
		}
	}

	const char* ReadOnHead(RE::BSGeometry* a_geom, HeadMesh& o_mesh)
	{
		auto* skin = a_geom ? a_geom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
		if (!skin || !skin->skinData || !skin->skinPartition || !skin->bones)
			return "not skinned";
		const auto nb = skin->skinData->GetBoneCount();
		bool       found = false;
		for (std::uint32_t b = 0; b < nb; ++b) {
			const std::string_view n = skin->bones[b] ? skin->bones[b]->name.c_str() : "";
			if (n == kHeadBone) {
				o_mesh.head = b;
				o_mesh.toHead = skin->skinData->GetBoneData()[b].skinToBone;
				found = true;
			} else if (!n.empty() && ((!n.starts_with("NPC ") && !n.starts_with("CME ")) || n.find("hdt") != std::string_view::npos || n.find("HDT") != std::string_view::npos)) {
				o_mesh.physics = true;
			}
		}
		if (!found)
			return "not held by the head's bone";
		Mesh m;
		if (const char* why = ReadMesh(a_geom, skin, skin->skinPartition.get(), m, true))
			return why;
		o_mesh.dynamic = netimmerse_cast<RE::BSDynamicTriShape*>(a_geom) != nullptr;
		o_mesh.pos.resize(m.pos.size());
		for (std::size_t v = 0; v < m.pos.size(); ++v)
			o_mesh.pos[v] = o_mesh.toHead * m.pos[v];
		o_mesh.tris = std::move(m.tris);
		return nullptr;
	}

	const char* Restyle(RE::BSGeometry* a_geom, const std::vector<std::uint8_t>& a_hide, const std::vector<float>& a_keep, std::uint32_t a_head, const std::vector<RE::NiPoint3>& a_pos)
	{
		Unstyle(a_geom);
		auto* skin = a_geom ? a_geom->GetGeometryRuntimeData().skinInstance.get() : nullptr;
		if (!skin || !skin->skinData || !skin->skinPartition)
			return "not skinned";
		auto* parts = skin->skinPartition.get();
		Mesh  m;
		if (const char* why = ReadMesh(a_geom, skin, parts, m, true))
			return why;
		if (a_hide.size() != m.tris.size() || (!a_keep.empty() && (a_keep.size() != m.pos.size() || a_head > 255)) || (!a_pos.empty() && a_pos.size() != m.pos.size()))
			return "it changed meanwhile";
		auto copy = PrivateCopy(parts);
		if (!copy)
			return "no private copy";
		// the engine's copy must be the same in every list before anything is drawn from it (first use on a head's shapes)
		const std::size_t stride = parts->partitions[0].buffData->vertexDesc.GetSize(), bytes = m.pos.size() * stride;
		for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
			auto *mine = copy->partitions[j].buffData, *theirs = parts->partitions[j].buffData;
			if (!mine->rawVertexData || !mine->vertexBuffer || mine->vertexDesc.GetSize() != stride || theirs->vertexDesc.GetSize() != stride || mine->rawVertexData == theirs->rawVertexData ||
				std::memcmp(mine->rawVertexData, theirs->rawVertexData, bytes) != 0 ||
				std::memcmp(mine->rawIndexData, theirs->rawIndexData, copy->partitions[j].triangles * std::size_t{ 6 }) != 0)
				return "its copy is not the same";
			D3D11_BUFFER_DESC bd{};
			reinterpret_cast<ID3D11Buffer*>(mine->vertexBuffer)->GetDesc(&bd);
			if (bd.ByteWidth < bytes)
				return "its copy is too short";
		}
		if (!Reduce(copy.get(), m, a_hide, false))
			return "no new lists";
		const bool move = !a_pos.empty() && !netimmerse_cast<RE::BSDynamicTriShape*>(a_geom);
		if (!a_keep.empty() || move) {
			RE::BSGraphics::VertexDesc desc = parts->partitions[0].buffData->vertexDesc;
			const std::size_t          skinAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_SKINNING), posAt = desc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
			std::unordered_set<std::uint8_t*> done;
			for (std::uint32_t j = 0; j < copy->numPartitions; ++j) {
				std::uint8_t* raw = copy->partitions[j].buffData->rawVertexData;
				if (!done.insert(raw).second)
					continue;
				for (std::size_t v = 0; v < m.pos.size(); ++v) {
					std::uint8_t* vx = raw + v * stride;
					if (move)
						Rule::WritePosition(vx + posAt, a_pos[v].x, a_pos[v].y, a_pos[v].z);
					if (a_keep.empty() || a_keep[v] >= 0.999f)
						continue;
					std::uint16_t               h[4];
					std::array<float, 4>        w{};
					std::array<std::uint8_t, 4> b{};
					std::memcpy(h, vx + skinAt, 8);
					std::memcpy(b.data(), vx + skinAt + 8, 4);
					for (int k = 0; k < 4; ++k)
						w[k] = (std::max)(0.0f, Rule::HalfToFloat(h[k]));
					HairFit::Lock(w, b, static_cast<std::uint8_t>(a_head), a_keep[v]);
					for (int k = 0; k < 4; ++k)
						h[k] = Rule::FloatToHalf(w[k]);
					std::memcpy(vx + skinAt, h, 8);
					std::memcpy(vx + skinAt + 8, b.data(), 4);
				}
			}
			if (!PutVertexBuffers(copy.get(), bytes))
				return "no new vertices";
		}
		g_styled.push_back({ RE::NiPointer<RE::BSGeometry>(a_geom), RE::NiPointer<RE::NiSkinPartition>(parts), copy });
		skin->skinPartition = copy;
		return nullptr;
	}

	void Unstyle(RE::BSGeometry* a_geom)
	{
		std::erase_if(g_styled, [&](BowCut& c) {
			const bool gone = c.geom && c.geom.get() != a_geom && !c.geom->parent;  // its head was rebuilt or unloaded
			if (c.geom.get() != a_geom && !gone)
				return false;
			PutBack(c);
			return true;
		});
	}

	// ---------------------------------------------------------------- 0.30.4: weapons hung on bones (BonedCore.h)
	namespace
	{
		struct BonedPart
		{
			BowCut                         cut;  // its 3D part, the game's lists, ours
			std::shared_ptr<Mesh>          m;
			std::shared_ptr<Local::Source> src;
		};
		struct BonedWeapon
		{
			std::uint32_t          number = 0, askedFresh = 0;
			std::vector<BonedPart> parts;
			Boned::Ask             ask;
			Rule::D3               grip;
			RE::NiPointer<RE::NiAVObject> end;  // the bone at the far end
			std::uint64_t          ready = 0, done = 0;
			bool                   busy = false;
		};
		std::map<std::tuple<RE::FormID, RE::FormID, int>, BonedWeapon> g_boned;
		std::uint32_t                                                  g_bonedNumber = 0;

		std::string BoneName(const RE::NiAVObject* a_bone) { return a_bone ? Lower(a_bone->name.c_str()) : std::string(); }

		void PutBackBoned(BonedWeapon& a_w)
		{
			for (auto& p : a_w.parts)
				if (p.cut.shown)
					PutBack(p.cut);
		}

		// its parts read, its bones ranked, where the hand holds it at rest
		bool ReadBoned(BonedWeapon& o_w, const std::vector<RE::BSGeometry*>& a_shapes, RE::NiAVObject* a_root, const char* a_name)
		{
			o_w.ask.kind = BonedKind(a_root);
			std::unordered_set<const RE::NiAVObject*> mine;
			for (auto* g : a_shapes) {
				auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
				for (std::uint32_t b = 0; b < skin->skinData->GetBoneCount(); ++b)
					if (skin->bones[b])
						mine.insert(skin->bones[b]);
			}
			std::unordered_map<const RE::NiAVObject*, int> rank;
			int                                            least = 255;
			for (auto* b : mine) {
				int k = 0;
				for (auto* up = b->parent; up; up = up->parent) {
					k += mine.contains(up) ? 1 : 0;
					if (up == a_root)
						break;
				}
				rank[b] = k;
				o_w.ask.most = (std::max)(o_w.ask.most, k);
				least = (std::min)(least, k);
			}
			if (o_w.ask.most > 200)
				return false;
			bool held = false, neck = false;
			for (auto* g : a_shapes) {
				auto*       skin = g->GetGeometryRuntimeData().skinInstance.get();
				auto*       parts = skin->skinPartition.get();
				BonedPart   p;
				p.m = std::make_shared<Mesh>();
				const char* why = ReadMesh(g, skin, parts, *p.m);
				auto*       list = why ? nullptr : parts->partitions[0].buffData;
				if (!why && list->vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION) != 0)
					why = "unknown vertex format";
				const std::size_t bytes = why ? 0 : static_cast<std::size_t>(parts->vertexCount) * list->vertexDesc.GetSize();
				for (std::uint32_t j = 1; !why && j < parts->numPartitions; ++j)
					if (auto* o = parts->partitions[j].buffData; o->vertexDesc.GetSize() != list->vertexDesc.GetSize() || (o->rawVertexData != list->rawVertexData && std::memcmp(o->rawVertexData, list->rawVertexData, bytes) != 0))
						why = "its partitions hold different vertices";
				if (why) {
					logger::info("boned: '{}' of {} keeps its shape: {}", g->name.c_str(), a_name, why);
					continue;
				}
				p.src = std::make_shared<Local::Source>();
				auto& m = p.src->mesh;
				m.stride = list->vertexDesc.GetSize();
				std::memcpy(&m.desc, &list->vertexDesc, sizeof(m.desc));
				m.raw.assign(list->rawVertexData, list->rawVertexData + bytes);
				for (auto& t : p.m->tris)
					m.part.push_back(static_cast<std::uint32_t>(m.tris.size())), m.tris.push_back({ t[0], t[1], t[2] });
				for (auto& q : p.m->pos)
					p.src->pos.emplace_back(q);
				p.src->name = Lower(g->name.c_str());
				const std::string tex = DiffuseOf(g);  // as Rigid.cpp Read: the blood laid over it takes no nick
				p.src->skin = tex.empty() ? p.src->name.find("blood") != std::string::npos :
				                            tex.find("\\blood\\") != std::string::npos || tex.find("bloodedge") != std::string::npos || tex.find("bloodhitdecals") != std::string::npos;
				std::vector<std::uint8_t> ranks(skin->skinData->GetBoneCount(), 0);
				for (std::uint32_t b = 0; b < ranks.size(); ++b) {
					auto* bone = skin->bones[b];
					if (!bone)
						continue;
					ranks[b] = static_cast<std::uint8_t>(rank[bone]);
					const auto rest = skin->skinData->GetBoneData()[b].skinToBone.Invert();
					if (!held && rank[bone] == least) {
						o_w.grip = Rule::D3(rest * (bone->world.Invert() * a_root->world.translate));
						held = true;
					}
					if (!neck && rank[bone] == (std::max)(0, o_w.ask.most - 1)) {
						o_w.ask.neck = Rule::D3(rest.translate);
						neck = true;
					}
					if (!o_w.end && rank[bone] == o_w.ask.most)
						o_w.end.reset(bone);
				}
				o_w.ask.rank.push_back(std::move(ranks));
				p.cut = { RE::NiPointer<RE::BSGeometry>(g), RE::NiPointer<RE::NiSkinPartition>(parts), nullptr };
				o_w.parts.push_back(std::move(p));
			}
			return !o_w.parts.empty();
		}
	}

	std::vector<RE::BSGeometry*> BonedShapes(RE::NiAVObject* a_root)
	{
		std::vector<RE::BSGeometry*> out;
		if (a_root)
			RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* g) {
				auto& rd = g->GetGeometryRuntimeData();
				auto* skin = rd.skinInstance.get();
				if (skin && skin->skinData && skin->bones && skin->skinPartition && !netimmerse_cast<RE::BSDynamicTriShape*>(g) && !g->GetAppCulled() && g->name != kOwnBodyName &&
					netimmerse_cast<RE::BSLightingShaderProperty*>(rd.shaderProperty.get()) && !IsCollisionShape(g))
					out.push_back(g);
				return RE::BSVisit::BSVisitControl::kContinue;
			});
		return out;
	}

	int BonedKind(RE::NiAVObject* a_root)
	{
		const auto shapes = BonedShapes(a_root);
		for (auto* g : shapes) {
			auto* skin = g->GetGeometryRuntimeData().skinInstance.get();
			for (std::uint32_t b = 0; b < skin->skinData->GetBoneCount(); ++b) {
				const auto n = BoneName(skin->bones[b]);
				if (n.starts_with("whip"))
					return Boned::kWhip;
				if (n.starts_with("flail"))
					return Boned::kFlail;
			}
		}
		return shapes.empty() ? -1 : static_cast<int>(Boned::kStraight);
	}

	void TakeBoned(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, int a_view)
	{
		if (g_boned.empty())
			return;
		if (auto it = g_boned.find({ a_actor->GetFormID(), a_weapon->GetFormID(), a_view }); it != g_boned.end()) {
			PutBackBoned(it->second);
			g_boned.erase(it);
		}
	}

	bool ShowBoned(RE::Actor* a_actor, RE::TESObjectWEAP* a_weapon, RE::NiAVObject* a_root, int a_view, const Weapon::Ask& a_ask, std::uint32_t a_freshKey)
	{
		// forgotten: those no longer in a scene
		std::erase_if(g_boned, [](auto& e) {
			const bool gone = std::ranges::all_of(e.second.parts, [](auto& p) { return !p.cut.geom || !p.cut.geom->parent; });
			if (gone)
				for (auto& p : e.second.parts)
					Retire(std::move(p.cut.shown));
			return gone;
		});
		const auto key = std::tuple(a_actor->GetFormID(), a_weapon->GetFormID(), a_view);
		const auto shapes = BonedShapes(a_root);
		auto       it = g_boned.find(key);
		if (it != g_boned.end() && !std::ranges::all_of(it->second.parts, [&](auto& p) { return std::ranges::find(shapes, p.cut.geom.get()) != shapes.end(); })) {
			PutBackBoned(it->second);  // another 3D (equipped again, a reload)
			g_boned.erase(it);
			it = g_boned.end();
		}
		if (it == g_boned.end()) {
			static std::unordered_set<RE::FormID> refused;
			if (refused.contains(a_weapon->GetFormID()))
				return true;
			BonedWeapon w;
			if (!ReadBoned(w, shapes, a_root, a_weapon->GetName())) {
				refused.insert(a_weapon->GetFormID());
				logger::info("boned: {} cannot be marked - it still wears down", a_weapon->GetName());
				return true;
			}
			w.number = ++g_bonedNumber;
			static std::unordered_set<RE::FormID> told;
			if (told.insert(a_weapon->GetFormID()).second)
				logger::info("boned: {}: {}, {} part(s), {} rank(s) of bones", a_weapon->GetName(), w.ask.kind == Boned::kWhip ? "a whip" : w.ask.kind == Boned::kFlail ? "a flail" : "a claw or the like", w.parts.size(), w.ask.most + 1);
			it = g_boned.emplace(key, std::move(w)).first;
		}
		auto&         st = it->second;
		const bool    ours = a_actor->IsPlayerRef() || a_actor->IsPlayerTeammate();
		const float   wearStep = ours ? 4.0f : 10.0f, spellStep = ours ? 2.0f : 5.0f;  // as Rigid.cpp
		std::uint64_t print = (static_cast<std::uint64_t>(a_ask.wear / wearStep) * 2 + (a_ask.broken ? 1 : 0) + 1) * 977 +
		                      (static_cast<std::uint64_t>(a_ask.heat / spellStep) + static_cast<std::uint64_t>(a_ask.eaten / spellStep) * 64 + static_cast<std::uint64_t>(a_ask.arc / spellStep) * 4096) * 1000003;
		if (st.done == print)
			return true;
		if (st.busy || (!ours && !a_ask.broken && st.done && Watch::Strained()))
			return false;
		Local::Ask ask;
		for (auto& p : st.parts)
			ask.parts.push_back({ p.src, {} });
		ask.weapon = a_ask;
		ask.weapon->grip = st.grip;
		ask.boned = st.ask;
		ask.memory = std::make_shared<Local::Memory>();
		ask.rank = a_actor->IsPlayerRef() ? 0 : ours ? 1 : 2;
		ask.fresh = !(a_view & 1) && a_freshKey && a_freshKey != st.askedFresh;
		st.askedFresh = a_freshKey;
		st.busy = true;
		Local::Submit(std::move(ask), [key, print, number = st.number](std::shared_ptr<Local::Answer> a_answer, double a_ms) {
			auto found = g_boned.find(key);
			if (found == g_boned.end() || found->second.number != number)
				return;
			auto& mine = found->second;
			mine.busy = false;
			auto actor = RE::TESForm::LookupByID<RE::Actor>(std::get<0>(key));
			auto item = RE::TESForm::LookupByID(std::get<1>(key));
			if (!actor || !item || !actor->Is3DLoaded() || std::ranges::any_of(mine.parts, [](auto& p) { return !p.cut.geom->parent; }))
				return;  // asked again when it is there
			mine.done = print;
			int                     made = 0;
			std::vector<FallenPart> fallen;
			for (std::size_t i = 0; a_answer && i < mine.parts.size() && i < a_answer->parts.size(); ++i) {
				auto&       p = mine.parts[i];
				const auto& out = a_answer->parts[i];
				auto*       skin = p.cut.geom->GetGeometryRuntimeData().skinInstance.get();
				if (!skin || (skin->skinPartition.get() != p.cut.original.get() && skin->skinPartition.get() != p.cut.shown.get()))
					continue;  // another mod gave it other lists: theirs stay
				RE::NiPointer<RE::NiSkinPartition> now;
				if (out.touched) {
					const auto& mesh = out.r.mesh;
					now = NewLists(p.cut.original.get(), *p.m, mesh.raw, mesh.stride, mesh.tris, mesh.part, nullptr, mesh.desc);
					if (!now) {
						logger::warn("boned: '{}': its lists could not be made: {} - left as it is", p.cut.geom->name.c_str(), g_why);
						continue;
					}
					++made;
					if (!out.falls.empty()) {
						auto       tris = out.falls;
						const auto raw = Compact(mesh, tris);
						if (auto bit = NewLists(p.cut.original.get(), *p.m, raw, mesh.stride, tris, out.fallsPart, nullptr, mesh.desc))
							fallen.push_back({ p.cut.geom, bit });
					}
				}
				skin->skinPartition = now ? now : p.cut.original;
				Retire(std::move(p.cut.shown));
				p.cut.shown = now;
			}
			if (!fallen.empty()) {
				const auto at = mine.end ? mine.end->world.translate : actor->GetPosition();
				Piece::Drop(actor, fallen, at, RE::NiPoint3(0.0f, 0.0f, 0.15f), Material::kMetal, std::get<1>(key));
				Feel::Bits(actor, Material::kMetal, at);
			}
			if (Settings::Get().debugLog)
				logger::info("boned: {} of {}{}: worked out in {:.1f} ms, {} part(s) changed{}", item->GetName(), actor->GetDisplayFullName(), (std::get<2>(key) & 1) ? " (first person)" : (std::get<2>(key) & 2) ? " (left hand)" : "",
					a_ms, made, !a_answer ? " - FAILED" : !fallen.empty() ? ", its far end falls" : "");
		});
		return true;
	}

	void ClearBows()
	{
		for (auto& [key, w] : g_boned)
			PutBackBoned(w);
		g_boned.clear();
		for (auto& c : g_styled)
			PutBack(c);
		g_styled.clear();
		for (auto& c : g_bows)
			PutBack(c);
		g_bows.clear();
	}
}
