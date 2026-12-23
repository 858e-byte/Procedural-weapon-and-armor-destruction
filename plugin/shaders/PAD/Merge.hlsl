// Procedural Armor Destruction, ENB edition - the wear marks put into a copy of a piece's own textures (colour, normal, mask of the
// reflections). The game, ENB or any shader then draws that copy as it draws any armour: no code of ours runs when the game draws.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Compiled once by tools\bake_shader.ps1, never by the game. The mesh is drawn unfolded (its uv as the place); Wear.hlsli does the rest
// unchanged, as in Community Shaders' Lighting.hlsl, its gradients along the texture instead of along the screen.
//   copy: the whole textures first, as they are (what no triangle covers stays the piece's)
//   wear: every triangle, with the wear that is all over the piece (its blows are not given: PADWear[0].w = 0)
//   near: only the triangles near a blow, with the blows, and only within their reach. Where two parts of the piece share one place of
//         the texture (a left and a right side made as a mirror), the struck one is drawn last, whatever the order of the triangles
//   near with EXACT: for those shared places: only the texels that a mark really touches, so that a blow on each side both show

SamplerState      SampColorSampler : register(s0);
Texture2D<float4> TexColour : register(t0);
Texture2D<float4> TexNormal : register(t1);
Texture2D<float4> TexMask : register(t2);
#include "PAD/Wear.hlsli"

cbuffer C : register(b0)
{
	float4 gStep;  // xy: the size of a texel of the copy (uv)
	float4 gLod;   // xyz: the mip read of each texture (the copy may be smaller)
};

struct V { float3 p : P; float2 uv : T; float2 aside : O; };  // aside: texels past the edge of the unfolded piece
struct O { float4 sv : SV_Position; float3 p : P; float2 uv : T; };
struct F { float4 sv : SV_Position; float2 uv : T; };
struct R { float4 colour : SV_Target0; float4 normal : SV_Target1; float4 mask : SV_Target2; };

O vs(V i)
{
	O o;
	o.p = i.p;
	o.uv = i.uv + i.aside * gStep.xy;
	o.sv = float4(o.uv.x * 2.0 - 1.0, 1.0 - o.uv.y * 2.0, 0.5, 1.0);
	return o;
}

F full(uint id : SV_VertexID)
{
	F o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.sv = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
	return o;
}

R Read(float2 uv)
{
	R r;
	r.colour = TexColour.SampleLevel(SampColorSampler, uv, gLod.x);
	r.normal = TexNormal.SampleLevel(SampColorSampler, uv, gLod.y);
	r.mask = TexMask.SampleLevel(SampColorSampler, uv, gLod.z);
	return r;
}

R copy(F i) { return Read(i.uv); }

R Worn(O i)
{
	R r = Read(i.uv);
	const float gloss = r.normal.a;
	PAD_Apply(i.p, i.uv, r.colour, r.normal);
	r.colour.rgb = saturate(r.colour.rgb);
	r.mask.x *= saturate(r.normal.a / max(gloss, 0.02));  // rust, soot and grooves reflect less; never more than the piece did
	return r;
}

R wear(O i) { return Worn(i); }

R near(O i)
{
	const float px = length(fwidth(i.p));  // before any discard
	bool in_ = false;
	const uint n = min((uint)PADWear[0].w, 32u);
	[loop] for (uint k = 0; k < n; ++k) {
		const float4 P = PADWear[3 + 3 * k];
		in_ = in_ || dot(i.p - P.xyz, i.p - P.xyz) <= P.w * P.w * 2.40 + 1.0;  // PAD_Field's own reach
	}
#ifdef EXACT
	float height, soot;
	float4 lines;
	PAD_Spells s;
	PAD_Field(i.p, px, height, lines, soot, s);
	in_ = in_ && (-height > 0.02 || max(max(lines.x, lines.y), max(lines.z, lines.w)) > 0.004 || soot > 0.30 ||
		max(max(max(s.fire, s.frost), max(s.bolt, s.halo)), max(max(s.acid, s.rot), s.rust)) > 0.01);
#endif
	R r = Worn(i);
	if (!in_)
		discard;
	return r;
}
