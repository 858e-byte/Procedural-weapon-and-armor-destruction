// Procedural Armor Destruction - wear marks on worn armour (Lighting.hlsl, colour pass)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The DLL binds PADWear (texture slot t121) only for the draws of a damaged armour piece; for every other draw the slot
// is empty and reads 0, so nothing is done. Positions are the mesh's rest pose (ModelPosition, before skinning): a mark
// stays on the plate when the body moves.
//
// PADWear layout (float4):
//   [0] x: overall wear 0..1 (0 = off)  y: material (0 metal, 1 leather, 2 cloth)  z: seed  w: number of hits (<= 8)
//   [1] x: noise scale (per model unit)  y: dent depth (model units)  z: scratch strength  w: grime strength
//   [2 + 2i] xyz: hit point (rest pose)  w: radius (model units)
//   [3 + 2i] xyz: hit direction (rest pose)  w: strength 0..1

#ifndef PAD_WEAR_HLSLI
#define PAD_WEAR_HLSLI

Buffer<float4> PADWear : register(t121);

float PAD_Hash(float3 p)
{
	p = frac(p * float3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yzx + 33.33);
	return frac((p.x + p.y) * p.z);
}

float PAD_Noise(float3 x)
{
	float3 i = floor(x);
	float3 f = frac(x);
	f = f * f * (3.0 - 2.0 * f);
	float a = lerp(PAD_Hash(i), PAD_Hash(i + float3(1, 0, 0)), f.x);
	float b = lerp(PAD_Hash(i + float3(0, 1, 0)), PAD_Hash(i + float3(1, 1, 0)), f.x);
	float c = lerp(PAD_Hash(i + float3(0, 0, 1)), PAD_Hash(i + float3(1, 0, 1)), f.x);
	float d = lerp(PAD_Hash(i + float3(0, 1, 1)), PAD_Hash(i + float3(1, 1, 1)), f.x);
	return lerp(lerp(a, b, f.y), lerp(c, d, f.y), f.z);
}

float PAD_Fbm(float3 p)
{
	return 0.55 * PAD_Noise(p) + 0.30 * PAD_Noise(p * 2.03 + 11.7) + 0.15 * PAD_Noise(p * 4.11 + 3.1);
}

// Height (model units, negative = pushed in), scratch mask and soot mask at a rest-pose position.
void PAD_Field(float3 mp, out float o_height, out float o_scratch, out float o_soot)
{
	const float4 h0 = PADWear[0];
	const float4 h1 = PADWear[1];
	o_height = 0.0;
	o_scratch = 0.0;
	o_soot = 0.0;
	const uint n = min((uint)h0.w, 8u);
	[loop] for (uint i = 0; i < n; ++i)
	{
		const float4 P = PADWear[2 + 2 * i];
		const float4 D = PADWear[3 + 2 * i];
		const float  r = max(P.w, 0.5);
		const float3 v = mp - P.xyz;
		const float  d = length(v);
		const float  fi = (float)i * 7.31 + h0.z;

		// dent: a bowl with a ragged rim, its floor slightly uneven
		const float jag = PAD_Noise(mp * (h1.x * 3.0) + fi);
		const float k = saturate(1.0 - d / (r * (0.75 + 0.5 * jag)));
		o_height -= D.w * h1.y * k * k * (0.7 + 0.3 * PAD_Noise(mp * h1.x + fi));

		// scratches: thin lines along the blow, spread across a band a little wider than the dent
		float3 dir = D.xyz;
		dir = dot(dir, dir) > 1e-6 ? normalize(dir) : float3(0, 0, 1);
		const float3 up = abs(dir.z) < 0.9 ? float3(0, 0, 1) : float3(1, 0, 0);
		const float3 side = normalize(cross(dir, up));
		const float  along = dot(v, dir);
		const float  across = dot(v, side);
		const float  reach = r * 2.6;
		const float  band = saturate(1.0 - abs(along) / reach) * saturate(1.0 - abs(across) / (r * 0.9));
		const float  wobble = (PAD_Noise(float3(along * h1.x * 0.6, fi, 1.7)) - 0.5) * 0.9;
		const float  lineCoord = across * h1.x * 5.0 + wobble;
		const float  cell = floor(lineCoord);
		const float  keep = step(0.5, PAD_Hash(float3(cell, fi, 3.3)));
		const float  thin = 1.0 - smoothstep(0.03, 0.16, abs(frac(lineCoord) - 0.5));
		const float  fade = smoothstep(0.0, 0.35, PAD_Hash(float3(cell, fi, 5.1)) * band);
		o_scratch = max(o_scratch, keep * thin * fade * D.w);

		// soot / bruising around the blow
		o_soot = max(o_soot, saturate(1.0 - d / (r * 2.2)) * D.w);
	}
}

// Called in Lighting.hlsl right after the albedo and the normal map were read (baseColor, normalColor, uv).
void PAD_Apply(float3 mp, float2 uv, inout float4 baseColor, inout float4 normalColor)
{
	const float4 h0 = PADWear[0];
	const float4 h1 = PADWear[1];
	const float  mat = h0.y;

	float height, scratch, soot;
	PAD_Field(mp, height, scratch, soot);
	const float grime = h0.x * h1.w * PAD_Fbm(mp * h1.x * 0.5 + h0.z);

#	if !defined(MODELSPACENORMALS)
	// relief from the height field: screen-space slope turned into a slope along the texture (tangent space)
	{
		const float hh = height - scratch * h1.z * 0.08;
		const float2 dh = float2(ddx(hh), ddy(hh));
		const float2 du = float2(ddx(uv.x), ddy(uv.x));
		const float2 dv = float2(ddx(uv.y), ddy(uv.y));
		const float det = du.x * dv.y - dv.x * du.y;
		if (abs(det) > 1e-12) {
			float2 g = float2(dv.y * dh.x - dv.x * dh.y, -du.y * dh.x + du.x * dh.y) / det;  // height per uv
			const float uvPerUnit = (length(float2(du.x, dv.x)) + length(float2(du.y, dv.y))) /
			                        max(length(ddx(mp)) + length(ddy(mp)), 1e-6);
			g *= uvPerUnit;  // height per model unit
			g = clamp(g, -1.5, 1.5);
			float3 n = normalColor.xyz * 2.0 - 1.0;
			n.xy -= g;
			normalColor.xyz = normalize(n) * 0.5 + 0.5;
		}
	}
#	endif

	float3 c = baseColor.rgb;
	if (mat < 0.5) {
		// metal: bright bare steel in the scratches, darker bruised floor in the dents, soot
		const float dentShade = saturate(-height / max(h1.y, 0.01));
		c *= 1.0 - 0.18 * dentShade;
		c *= 1.0 - 0.30 * soot * PAD_Noise(mp * h1.x * 2.0 + 9.1);
		c = lerp(c, float3(0.62, 0.62, 0.66), saturate(scratch * h1.z));
		normalColor.a = lerp(normalColor.a, 1.0, saturate(scratch * h1.z) * 0.6);
	} else if (mat < 1.5) {
		// leather: dark cut lines, scuffed lighter edges around them
		c = lerp(c, c * 0.30, saturate(scratch * h1.z));
		c = lerp(c, c * 1.15 + 0.03, 0.25 * soot * (1.0 - scratch));
		normalColor.a *= 1.0 - 0.4 * saturate(scratch * h1.z);
	} else {
		// cloth: scuffed and darkened
		c = lerp(c, c * 0.45, saturate(scratch * h1.z) * 0.7);
	}
	c *= 1.0 - 0.35 * grime;
	baseColor.rgb = c;
}

#endif  // PAD_WEAR_HLSLI
