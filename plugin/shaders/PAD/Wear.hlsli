// Procedural Armor Destruction - wear marks on worn armour (Lighting.hlsl, colour pass)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The DLL binds PADWear (texture slot t121) only for the draws of a damaged armour piece; for every other draw the slot
// is empty and reads 0, so nothing is done. Positions are the mesh's rest pose (ModelPosition, before skinning): a mark
// stays on the plate when the body moves.
//
// PADWear layout (float4):
//   [0] x: overall wear 0..1 (0 = off)  y: material (0 metal, 1 leather, 2 cloth) + 0.03 x its finer matter (0.29.0, Grade.h)  z: seed
//       w: number of hits (<= 32; 16 up to the 0.23.0)
//   [1] x: noise scale (per model unit)  y: dent depth (model units)  z: scratch strength  w: grime strength
//   [2] x: rust 0..1 (metal)  y: heat 0..1 (0.19.0)  z: frost 0..1  w: burnt black 0..1 (0.21.0, weapons)
//   [3 + 3i] xyz: where the blow met this very mesh (rest pose, on its surface)  w: radius (model units)
//            0.26.0: a weapon lists no blow ([0].w = 0): its [3].x is the blood dried on it, 0..1
//   [4 + 3i] xyz: the way the weapon slid along the surface  w: strength 0..1
//   [5 + 3i] xyz: the surface's normal there  w: weapon (0 unknown, 1 blunt, 2 blade, 3 point) + 4 if the place is soft;
//                  0.23.0: 8 fire, 9 frost, 10 lightning, 11 acid or poison, 12 decay: what a spell left there, for good
//
// 0.18.0: up to the 0.17.7 the lines were drawn in the plane of the blow's way INTO the armour and bounded along two axes
// only: on the surface that gave upright, parallel lines from top to bottom of the piece, the same for every blow.

#ifndef PAD_WEAR_HLSLI
#define PAD_WEAR_HLSLI

Buffer<float4> PADWear : register(t121);
Texture3D<float4> PADNoise : register(t120);

float PAD_Hash(float3 p)
{
	p = frac(p * float3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yzx + 33.33);
	return frac((p.x + p.y) * p.z);
}

// 0.25.0 (his test: frames lost in fights): the noise is read from a small table instead of being worked out: 65 x 65 x 65 random numbers, the last
// layer the same as the first (Render.cpp EnsureNoise). One filtered read for a place, where there were eight hashes
float PAD_Noise(float3 x)
{
	const float3 i = floor(x);
	float3 f = x - i;
	f = f * f * (3.0 - 2.0 * f);
	return PADNoise.SampleLevel(SampColorSampler, (i - 64.0 * floor(i / 64.0) + f + 0.5) / 65.0, 0).x;
}

// four random numbers for a whole place
float4 PAD_Rand(float3 x) { return PADNoise.Load(int4((int3)floor(x) & 63, 0)); }

float PAD_Fbm(float3 p)
{
	static const float3 how[3] = { float3(1.0, 0.0, 0.55), float3(2.03, 11.7, 0.30), float3(4.11, 3.1, 0.15) };
	float sum = 0.0;
	[loop] for (uint o = 0; o < 3u; ++o)
		sum += how[o].z * PAD_Noise(p * how[o].x + how[o].y);
	return sum;
}

// 0.24.0: how far from a crack in a net of them, 0 on it. Turned off the axes and bent, else the noise's own cells showed as a grid
float PAD_Net(float3 p)
{
	const float3 q = float3(dot(p, float3(0.667, 0.333, -0.667)), dot(p, float3(0.133, 0.834, 0.535)), dot(p, float3(0.733, -0.440, 0.518)));
	const float3 b = q + 0.9 * float3(PAD_Noise(q * 0.8 + 5.0), PAD_Noise(q * 0.8 + 25.0), PAD_Noise(q * 0.8 + 45.0));
	return min(abs(PAD_Noise(b) - 0.5), 1.3 * abs(PAD_Noise(b * 1.83 + 9.0) - 0.5));
}

// 0.29.0 (his wish: "the marks on shields are all the same, steel, iron, leather or dragon bone"): how each matter answers. Its finer
// matter rides on the class in PADWear[0].y (Grade.h): 0 steel, 1 iron, 2 ebony, 3 daedric, 4 glass, 5 dwarven, 6 bone, 7 stalhrim,
// 8 wood, 9 elven, 10 silver, 11 orcish, 12 ancient; leather: 1 fur, 2 scaled
struct PAD_Matter
{
	float  cls;     // 0 metal, 1 leather, 2 cloth
	float  grade;
	float3 bare;    // the colour laid bare by a scratch (gamma)
	float  tint;    // how much of it, against the piece's own colour made brighter
	float  give;    // how deep it gives under a blow (1 steel; glass, bone: hardly, they crack)
	float  crack;   // 0..1: it cracks instead
	float  rust;    // how much it rusts (0: never)
	float3 rustCol; // rust, verdigris, tarnish
	float  chars;   // 1: fire chars it (wood, bone) as it does leather
	float  fibre;   // 1: a cut lifts fibres (wood, fur)
};

PAD_Matter PAD_MatterOf(float a_mat)
{
	PAD_Matter m;
	m.cls = a_mat < 0.5 ? 0.0 : a_mat < 1.5 ? 1.0 : 2.0;
	m.grade = round((a_mat - m.cls) / 0.03);
	m.bare = float3(0.62, 0.63, 0.65);
	m.tint = 0.0;
	m.give = 1.0;
	m.crack = 0.0;
	m.rust = 1.0;
	m.rustCol = float3(0.30, 0.13, 0.05);
	m.chars = m.cls > 0.5 ? 1.0 : 0.0;
	m.fibre = 0.0;
	if (m.cls < 0.5) {
		const int g = (int)m.grade;
		if (g == 1) {  // iron: soft, dark, rusts the most
			m.bare = float3(0.46, 0.46, 0.47), m.tint = 0.45, m.give = 1.25, m.rust = 1.35;
		} else if (g == 2) {  // ebony: hard and black; a scratch is a dull grey-green sheen
			m.bare = float3(0.20, 0.23, 0.21), m.tint = 0.70, m.give = 0.55, m.rust = 0.0;
		} else if (g == 3) {  // daedric: hard and black; under the skin, a dark ember red
			m.bare = float3(0.24, 0.09, 0.075), m.tint = 0.50, m.give = 0.50, m.rust = 0.0;
		} else if (g == 4) {  // glass: does not give, it chips and cracks, pale green and milky
			m.bare = float3(0.70, 0.86, 0.62), m.tint = 0.70, m.give = 0.20, m.crack = 1.0, m.rust = 0.0;
		} else if (g == 5) {  // dwarven: bronze, bright gold where rubbed, green verdigris instead of rust
			m.bare = float3(0.78, 0.56, 0.26), m.tint = 0.75, m.give = 0.90, m.rust = 0.85, m.rustCol = float3(0.16, 0.34, 0.26);
		} else if (g == 6) {  // bone: ivory under the surface, cracks, never rusts, chars in fire
			m.bare = float3(0.80, 0.75, 0.62), m.tint = 0.80, m.give = 0.30, m.crack = 0.85, m.rust = 0.0, m.chars = 1.0;
		} else if (g == 7) {  // stalhrim: ice that does not melt: white-blue cracks
			m.bare = float3(0.74, 0.86, 0.95), m.tint = 0.80, m.give = 0.25, m.crack = 1.0, m.rust = 0.0;
		} else if (g == 8) {  // wood: pale fresh wood under the stain, splinters, chars
			m.bare = float3(0.66, 0.52, 0.34), m.tint = 0.85, m.give = 0.55, m.crack = 0.35, m.rust = 0.0, m.chars = 1.0, m.fibre = 1.0;
		} else if (g == 9) {  // elven: gilded, soft; it rubs to bright gold and tarnishes brown
			m.bare = float3(0.85, 0.70, 0.36), m.tint = 0.70, m.give = 1.15, m.rust = 0.45, m.rustCol = float3(0.20, 0.15, 0.08);
		} else if (g == 10) {  // silver: bright, tarnishes black
			m.bare = float3(0.80, 0.81, 0.84), m.tint = 0.55, m.give = 1.10, m.rust = 0.6, m.rustCol = float3(0.07, 0.065, 0.07);
		} else if (g == 11) {  // orcish: dark, heavy, a dull green-grey sheen
			m.bare = float3(0.42, 0.45, 0.40), m.tint = 0.50, m.give = 0.80, m.rust = 1.1;
		} else if (g == 12) {  // ancient Nord: old black iron eaten through
			m.bare = float3(0.38, 0.37, 0.35), m.tint = 0.55, m.give = 1.10, m.rust = 1.5, m.rustCol = float3(0.24, 0.10, 0.04);
		}
	} else if (m.cls < 1.5 && m.grade > 0.5) {
		m.fibre = m.grade < 1.5 ? 1.0 : 0.0;  // fur: tufts torn out; scaled: the scales take the scratches
	}
	return m;
}

// Height (model units, negative = pushed in), scratch masks (x: on hard matter, y: on soft) and soot mask at a rest-pose
// position. a_px: the size of a pixel there, in model units.
struct PAD_Spells
{
	float fire, frost, bolt, halo, acid, rot;  // 0..1 each; halo: the burn around lightning's branches
	float rust;  // 0.24.0: what acid leaves around its place
};

// 0.23.0 (his test of the 0.22.0: "hard to tell fire, frost and lightning apart"): each has its own drawing, and keeps it until mended
void PAD_Spell(float3 mp, float4 P, float4 D, float4 N, float a_px, float a_seed, inout PAD_Spells io_s)
{
	const float  r = max(P.w, 0.5);
	const float3 v = mp - P.xyz;
	const float  d = length(v);
	if (d > r * 1.5)
		return;
	const float3 nrm = dot(N.xyz, N.xyz) > 1e-6 ? normalize(N.xyz) : float3(0, 0, 1);
	const float  layer = 1.0 - smoothstep(3.0, 5.0, abs(dot(v, nrm)));
	const float  near_ = 1.0 - d / r;
	const int    kind = (int)(N.w + 0.5);
	if (kind == 8) {
		io_s.fire = max(io_s.fire, saturate(near_ * 1.5 + 0.9 * (PAD_Fbm(mp * 0.55 + a_seed) - 0.45)) * layer * D.w);
	} else if (kind == 9) {
		io_s.frost = max(io_s.frost, saturate(near_ * 1.15 + 1.5 * (PAD_Fbm(mp * 0.9 + a_seed) - 0.47)) * layer * D.w);
	} else if (kind == 11) {
		io_s.acid = max(io_s.acid, saturate(near_ * 1.4 + 0.8 * (PAD_Fbm(mp * 0.7 + a_seed) - 0.45)) * layer * D.w);
		// 0.24.0: wider than the acid, and run down from it
		const float down = saturate(-v.z / r) * saturate(1.0 - length(v.xy) / r);
		io_s.rust = max(io_s.rust, saturate((1.45 - d / r) * 1.1 + 0.9 * down * PAD_Noise(float3(mp.xy * 1.5, mp.z * 0.18) + a_seed)) * layer * D.w);
	} else if (kind == 12) {
		io_s.rot = max(io_s.rot, saturate(near_ * 1.5 + 0.6 * (PAD_Fbm(mp * 0.5 + a_seed) - 0.45)) * layer * D.w);
	} else {
		// lightning: branches that run from where it struck, finer and finer, crooked
		const float3 a = normalize(cross(nrm, abs(nrm.z) < 0.9 ? float3(0, 0, 1) : float3(1, 0, 0)));
		const float2 q = float2(dot(v, a), dot(v, cross(nrm, a)));
		const float  far_ = length(q);
		float        best = 0.0, glow = 0.0;
		[loop] for (uint i = 0; i < 7u; ++i)
		{
			const float h = PAD_Hash(float3(i + 0.7, a_seed, 2.9)), h2 = PAD_Hash(float3(i + 5.3, a_seed, 7.1));
			const float way = 6.2832 * (i + 0.7 * h) / 7.0;
			const float2 u = float2(cos(way), sin(way));
			const float along = dot(q, u), reach = r * (0.55 + 0.45 * h2);
			if (along <= 0.0 || along > reach)
				continue;
			const float side = dot(q, float2(-u.y, u.x));
			const float bend = (PAD_Noise(float3(along * 0.9, i * 3.1, a_seed)) - 0.5) * 2.2 * saturate(along * 0.5) + (PAD_Noise(float3(along * 2.9, i * 1.7, a_seed + 4.0)) - 0.5) * 0.7;
			const float thin = 1.0 - along / reach;
			const float fork = (along - reach * 0.45) * (h > 0.5 ? 0.55 : -0.55);  // ... and it forks
			const float off = min(abs(side - bend), along > reach * 0.45 ? abs(side - bend - fork) : 99.0);
			const float wide = 0.05 + 0.16 * thin, aa = max(a_px, 0.02);
			best = max(best, saturate((wide - off) / aa + 0.5) * saturate(2.0 * wide / aa));
			glow = max(glow, saturate(1.0 - off / 0.9) * (0.4 + 0.6 * thin));
		}
		const float pit = saturate((0.55 - far_) / 0.15);
		io_s.bolt = max(io_s.bolt, max(best, pit) * layer * D.w);
		io_s.halo = max(io_s.halo, max(glow, saturate(1.0 - far_ / 1.8)) * layer * D.w);
	}
}

void PAD_Field(float3 mp, float a_px, out float o_height, out float4 o_scratch, out float o_soot, out PAD_Spells o_spells)
{
	o_spells = (PAD_Spells)0;
	const float4 h0 = PADWear[0];
	const float4 h1 = PADWear[1];
	o_height = 0.0;
	o_scratch = 0.0;
	o_soot = 0.0;
	const uint n = min((uint)h0.w, 32u);
	[loop] for (uint i = 0; i < n; ++i)
	{
		const float4 P = PADWear[3 + 3 * i];
		if (dot(mp - P.xyz, mp - P.xyz) > P.w * P.w * 2.40 + 1.0)
			continue;  // far from it: nothing more is read
		const float4 D = PADWear[4 + 3 * i];
		const float4 N = PADWear[5 + 3 * i];
		if (N.w > 7.5) {
			PAD_Spell(mp, P, D, N, a_px, frac(dot(P.xyz, float3(0.37, 0.71, 0.53))) * 40.0, o_spells);
			continue;
		}
		const float  r = max(P.w, 0.5);
		const float3 v = mp - P.xyz;
		const float  d = length(v);
		const float  fi = (float)i * 7.31 + h0.z;
		const bool   soft = N.w > 3.5;
		const float  kind = soft ? N.w - 4.0 : N.w;
		const PAD_Matter mt = PAD_MatterOf(PADWear[0].y);  // 0.29.0
		const bool   blade = kind > 1.5 && kind < 2.5;
		const bool   tip = kind > 2.5;

		const float3 nrm = dot(N.xyz, N.xyz) > 1e-6 ? normalize(N.xyz) : float3(0, 0, 1);
		const float  z = dot(v, nrm);
		const float  layer = 1.0 - smoothstep(2.2, 3.6, abs(z));  // not the layer under it, nor the other side of the limb
		if (layer <= 0.0)
			continue;

		// dent: a bowl with a ragged rim, its floor slightly uneven; a blade hardly makes one, a point a small one
		const float big = r * (tip ? 0.30 : blade ? 0.45 : 0.85);
		const float jag = PAD_Noise(mp * (h1.x * 3.0) + fi);
		const float k = saturate(1.0 - d / (big * (0.75 + 0.5 * jag)));
		o_height -= (soft ? 0.35 : mt.give) * (blade ? 0.5 : 1.0) * layer * D.w * h1.y * k * k * (0.7 + 0.3 * PAD_Noise(mp * h1.x + fi));

		// scratches: a few short lines the way the weapon slid
		float3 a = D.xyz - nrm * dot(D.xyz, nrm);
		a = dot(a, a) > 1e-6 ? normalize(a) : normalize(cross(nrm, abs(nrm.z) < 0.9 ? float3(0, 0, 1) : float3(1, 0, 0)));
		const float3 b = cross(nrm, a);
		const float  u = dot(v, a);
		const float  w = dot(v, b);
		float        lines = 0.0, groove = 0.0, fray = 0.0;
		const uint   many = tip ? 2u : blade ? 6u : 8u;  // 1, 3, 4 up to the 0.20.1; 2, 5, 7 up to the 0.23.0
		[loop] for (uint q = 0; q < many; ++q)
		{
			const float4 rnd = PAD_Rand(float3(q, floor(frac(fi * 0.731) * 61.0), i + 7));
			const float  h2 = rnd.y, h3 = rnd.z, h4 = rnd.w;
			const bool   main_ = blade && q == 0;
			const float  len = r * (tip ? 0.18 : main_ ? 1.25 : blade ? 0.35 + 0.40 * h2 : 0.22 + 0.32 * h2);
			const float  x = u - (main_ ? 0.0 : (h3 - 0.5) * r * (blade ? 0.8 : 1.0));
			const float  off = main_ || tip ? 0.0 : (h4 - 0.5) * r * (blade ? 0.45 : 1.1);
			const float  lean = (h2 - 0.5) * (main_ ? 0.0 : blade ? 0.14 : 0.45);
			const float  bow = (h3 - 0.5) * 0.05 * x * x / max(r * 0.5, 1.0);
			const float  y = w - off - lean * x - bow;
			const float  along = saturate(1.0 - (x * x) / (len * len));
			const float  wide = (main_ ? 0.46 : 0.17) * sqrt(along);  // half its width, fine at both ends (0.26 and 0.12 up to the 0.23.0)
			const float  aa = max(a_px, 0.015);
			const float  edge = saturate((wide - abs(y)) / aa + 0.5) * saturate(2.0 * wide / aa);
			const float  skip = main_ || edge <= 0.0 ? 1.0 : smoothstep(0.18, 0.42, PAD_Noise(float3(x * 1.3, fi, q)));  // it jumps here and there
			lines = max(lines, edge * step(0.001, along) * skip * (main_ ? 1.0 : 0.8));
			if (main_)  // 0.24.0: a slash is a furrow: dark at the bottom, bright on both lips
				groove = saturate((wide * 0.50 - abs(y)) / aa + 0.5) * saturate(wide / aa) * step(0.001, along);
		}
		if (tip) {  // 0.24.0: an arrow: a small dark hole, its lip turned up and bright
			const float at = length(float2(u, w)) * (0.9 + 0.2 * PAD_Noise(mp * 3.1 + fi)), aa = max(a_px, 0.015);
			groove = saturate((0.62 - at) / aa + 0.5);
			lines = max(lines, saturate((1.05 - at) / aa + 0.5));
		}
		// 0.24.0 (his wish: "a lot of variation"): the same weapon does not leave the same print twice. pick: this blow's own number
		float pick = PAD_Hash(float3(dot(P.xyz, float3(1.31, 2.17, 0.73)), h0.z, 6.1));
		// 0.29.0: glass, bone, stalhrim crack under a mace (the cracks that run out of it) rather than take a hammer's print
		if (!soft && !blade && !tip && mt.crack > 0.5)
			pick = 0.25 + 0.2499 * frac(pick * 3.7);
		const float way = atan2(w, u), far_ = length(float2(u, w)), px_ = max(a_px, 0.015);
		if (!soft && !blade && !tip) {
			if (pick < 0.25) {  // a flanged mace: the prints of three or four flanges side by side
				const float lane = w / 1.30 + 0.5, nb = floor(lane), h5 = PAD_Hash(float3(nb, fi, 7.7));
			const float at = abs(frac(lane) - 0.5) * 1.30, x5 = u - (h5 - 0.5) * 1.1, l5 = r * (0.14 + 0.16 * h5);
			const float bar = saturate((0.17 * sqrt(saturate(1.0 - x5 * x5 / (l5 * l5))) * (0.7 + 0.6 * PAD_Noise(mp * 3.3 + fi)) - at) / px_ + 0.5) * step(abs(nb), 1.5) * step(abs(x5), l5);
			groove = max(groove, 0.70 * bar);
			lines = max(lines, 0.6 * saturate((0.10 - abs(at - 0.26)) / px_ + 0.5) * step(abs(nb), 1.5) * step(abs(x5), l5 * 0.8));
		} else if (pick < 0.50) {  // hairline cracks that run out from it
				const float n_ = 5.0 + floor(pick * 16.0) % 3.0, turn = way / 6.2832 * n_ + 0.55 * PAD_Noise(float3(far_ * 1.1, fi, 2.0));
				const float off_ = abs(frac(turn) - 0.5) / n_ * 6.2832 * far_, reach = r * (0.35 + 0.50 * PAD_Hash(float3(floor(turn), fi, 4.4)));
				groove = max(groove, saturate((0.11 * (1.0 - far_ / reach) - off_) / px_ + 0.5) * step(0.5, far_) * step(far_, reach));
			} else if (pick < 0.75) {  // the edge of a hammer's face: a crescent bitten in
				const float rim_ = abs(far_ - r * 0.36);
				groove = max(groove, saturate((0.20 - rim_) / px_ + 0.5) * smoothstep(0.1, 0.7, cos(way - 6.2832 * pick)));
			} else {  // a glancing blow: rubbed over a wide patch, all the same way
				const float pat = saturate(1.2 - length(float2(u / (r * 0.62), w / (r * 0.26))));
				lines = max(lines, 0.85 * saturate(pat * 2.0) * smoothstep(0.40, 0.66, PAD_Noise(float3(u * 0.30, w * 4.5, fi))));
			}
		} else if (!soft && blade) {
			if (pick < 0.25) {  // it skipped: the furrow is broken into bites
				const float bite = smoothstep(0.30, 0.48, PAD_Noise(float3(u * 1.15, fi, 8.0)));
				groove *= bite, lines *= lerp(0.25, 1.0, bite);
			} else if (pick < 0.50) {  // a second cut beside it, shorter
				const float y2 = w - 1.15 - 0.10 * u, l2 = r * 0.75, a2 = saturate(1.0 - u * u / (l2 * l2)), w2 = 0.34 * sqrt(a2);
				lines = max(lines, saturate((w2 - abs(y2)) / px_ + 0.5) * step(0.001, a2));
				groove = max(groove, saturate((w2 * 0.5 - abs(y2)) / px_ + 0.5) * step(0.001, a2));
			} else if (pick < 0.72) {  // it slid: a shaving of bright metal along one side
				const float side_ = saturate(w / 0.25) * saturate((1.9 - w) / 0.7) * saturate(1.1 - abs(u) / (r * 0.85));
				lines = max(lines, 0.80 * side_ * smoothstep(0.32, 0.60, PAD_Noise(float3(u * 0.28, w * 5.0, fi))));
			}
		} else if (!soft && tip && pick < 0.5) {  // a point that slipped before it bit: a tail
			const float tail = saturate(1.0 - u / (r * 0.75)) * step(0.0, u);
			lines = max(lines, saturate((0.30 * tail - abs(w)) / px_ + 0.5) * step(0.001, tail));
		} else if (soft && pick < 0.55 && !tip) {  // leather, cloth: rubbed raw around the cut, threads or fibres lifted
			const float pat = saturate(1.15 - far_ / (r * 0.62));
			fray = saturate(pat * 1.6) * smoothstep(0.46, 0.70, PAD_Noise(float3(u * 0.7, w * 3.6, fi)));
		}
		if (mt.fibre > 0.5 && !tip && pick > 0.30) {  // 0.29.0: wood splinters, fur torn out in tufts, along the cut
			const float pat = saturate(1.10 - far_ / (r * (blade ? 0.75 : 0.55)));
			fray = max(fray, saturate(pat * 1.8) * smoothstep(0.42, 0.66, PAD_Noise(float3(u * 0.55, w * 4.2, fi + 3.0))));
		}
		lines *= layer * D.w;
		groove *= layer * saturate(D.w * 1.3);
		// soft: only the bottom of a cut is dark, its torn lips are paler than the leather (seen on whole armours: black strokes of a marker)
		o_scratch = max(o_scratch, soft ? float4(0.0, max(groove, blade ? 0.30 * lines : tip ? 0.0 : 0.45 * lines), 0.0, max(0.75 * fray * layer * D.w, blade || tip ? lines * (1.0 - groove) : 0.0)) : float4(lines, 0.0, groove, 0.75 * fray * layer * D.w));

		// soot / bruising around the blow
		o_soot = max(o_soot, saturate(1.0 - d / (r * 1.5)) * layer * D.w);
	}
}

// 0.23.0 (his test: "not one scratch seen"): light scuffs all over a worn metal, more and more of them, whatever was struck. One short
// line at most per cell of a grid laid on the side the surface looks at
float PAD_Scuffs(float3 mp, float3 n, float a_px, float a_wear, float a_seed)
{
	const float2 p = n.x > n.y && n.x > n.z ? mp.yz : n.y > n.z ? mp.xz : mp.xy;
	float        out_ = 0.0;
	[loop] for (uint k = 0; k < 2u; ++k)
	{
		const float  size = k ? 2.1 : 4.3;
		const float2 c = floor(p / size);
		[loop] for (int i = -1; i <= 1; ++i)
			[loop] for (int j = -1; j <= 1; ++j)
			{
				const float2 q = c + float2(i, j);
				const float4 rnd = PAD_Rand(float3(q, a_seed + k * 17.0));
				const float  h = rnd.x, h2 = rnd.y, h3 = rnd.z;
				if (h > 0.05 + 0.40 * a_wear)  // 0.28.1: fewer (0.10 + 0.65 up to the 0.28.0: thin white lines all over)
					continue;
				const float  way = 3.1416 * h2;
				const float2 v = p - (q + 0.2 + 0.6 * float2(h3, frac(h * 7.3 + h2))) * size, u = float2(cos(way), sin(way));
				const float  x = dot(v, u), len = size * (0.25 + 0.45 * h3), along = saturate(1.0 - x * x / (len * len));
				const float  wide = (k ? 0.065 : 0.11) * sqrt(along), aa = max(a_px, 0.012);
				out_ = max(out_, saturate((wide - abs(dot(v, float2(-u.y, u.x)) - 0.03 * x * x)) / aa + 0.5) * saturate(2.0 * wide / aa) * step(0.001, along) * (0.55 + 0.4 * h2));
			}
	}
	return out_;
}

// 0.28.0 (his video of the 0.27.9, Community Shaders 2 with Linear Lighting: chalk-white scratches, flat orange rust, neon frost,
// bright red weapons): with Linear Lighting the albedo is already linear (and maybe ACEScg) where the marks are drawn, and every
// colour below was made for the game's gamma. It is turned to gamma for the marks, then back: the same look with either lighting
float3 PAD_ToGamma(float3 c)
{
#	if defined(PAD_OPEN_LL)
	// 0.29.5: Open Shaders: Linear Lighting is its in-game switch; the texture went through CalibrateDiffuse (power, then a curve
	// y = w k x / (1 - x + k x)) and maybe to ACEScg before our place. Undone here (its saturation step is left: near 1)
	if (SharedData::linearLightingSettings.enableLinearLighting) {
		if (SharedData::linearLightingSettings.enableACEScg)
			c = AP1TosRGB(c);
#		if defined(TRUE_PBR)
		c = pow(max(c, 0.0), 1.0 / 2.2);
#		else
		const float k = SharedData::linearLightingSettings.diffuseCurve, w = max(SharedData::linearLightingSettings.diffuseWhiteReflectance, 1e-4);
		const float3 x = saturate(c / max(w * k - c * (k - 1.0), 1e-4));
		c = pow(x, 1.0 / max(SharedData::linearLightingSettings.diffuseGamma, 0.1));
#		endif
	}
	return c;
#	elif defined(PAD_LL_RUNTIME)
	// 0.29.2: Community Shaders Lite: Linear Lighting is its in-game switch; its own Color::Diffuse undone
	if (SharedData::linearLightingSettings.enableLinearLighting) {
#		if defined(TRUE_PBR)
		c = pow(max(c, 0.0), 1.0 / 2.2);
#		else
		c = pow(max(c / max(SharedData::linearLightingSettings.vanillaDiffuseColorMult, 1e-4), 0.0), 1.0 / max(SharedData::linearLightingSettings.colorGamma, 0.1));
#		endif
	}
	return c;
#	elif defined(ENABLE_LL)
#		if defined(ENABLE_ACESCG)
	c = AP1TosRGB(c);
#		endif
	return pow(max(c, 0.0), 1.0 / 2.2);
#	else
	return c;
#	endif
}
float3 PAD_FromGamma(float3 c)
{
#	if defined(PAD_OPEN_LL)
	if (SharedData::linearLightingSettings.enableLinearLighting) {
#		if defined(TRUE_PBR)
		c = pow(max(c, 0.0), 2.2);
#		else
		const float k = SharedData::linearLightingSettings.diffuseCurve, w = SharedData::linearLightingSettings.diffuseWhiteReflectance;
		const float3 x = pow(saturate(c), SharedData::linearLightingSettings.diffuseGamma);
		c = w * (k * x / max(1.0 - x + k * x, 1e-4));
#		endif
		if (SharedData::linearLightingSettings.enableACEScg)
			c = sRGBToAP1(c);
	}
	return c;
#	elif defined(PAD_LL_RUNTIME)
	if (SharedData::linearLightingSettings.enableLinearLighting) {
#		if defined(TRUE_PBR)
		c = pow(max(c, 0.0), 2.2);
#		else
		c = pow(max(c, 0.0), SharedData::linearLightingSettings.colorGamma) * SharedData::linearLightingSettings.vanillaDiffuseColorMult;
#		endif
	}
	return c;
#	elif defined(ENABLE_LL)
	c = pow(max(c, 0.0), 2.2);
#		if defined(ENABLE_ACESCG)
	c = sRGBToAP1(c);
#		endif
	return c;
#	else
	return c;
#	endif
}

// Called in Lighting.hlsl right after the albedo and the normal map were read (baseColor, normalColor, uv).
void PAD_Apply(float3 mp, float2 uv, inout float4 baseColor, inout float4 normalColor)
{
	const float3 base_ = PAD_ToGamma(baseColor.rgb);  // 0.28.0
	const float4 h0 = PADWear[0];
	const float4 h1 = PADWear[1];
	const float  mat = h0.y;
	const PAD_Matter mt = PAD_MatterOf(mat);  // 0.29.0

	float  height, soot;
	float4 lines;
	PAD_Spells spell;
	const float px = length(fwidth(mp));
	const float3 facing = abs(cross(ddx(mp), ddy(mp)));
	PAD_Field(mp, px, height, lines, soot, spell);
	if (mat < 0.5 && h0.x > 0.01)
	{	// on what is grey and shines only: a steel armour has leather and fur in the same texture
		const float hi_ = max(base_.r, max(base_.g, base_.b)), lo_ = min(base_.r, min(base_.g, base_.b));
		const float bare = (1.0 - smoothstep(0.16, 0.34, (hi_ - lo_) / max(hi_, 0.04))) * smoothstep(0.03, 0.14, normalColor.a);
		const float close_ = saturate((0.42 - px) / 0.14);  // finer than a pixel farther away
		[branch] if (bare * close_ > 0.01)
			lines.x = max(lines.x, 0.50 * bare * close_ * PAD_Scuffs(mp, facing, px, saturate(h0.x), h0.z));  // 0.28.1: fainter (0.85)
	}
	const float scratch = saturate(lines.x * h1.z);  // on metal, wood: the matter laid bare
	const float cut = saturate(lines.y * 1.15);      // on leather, cloth, fur: a dark line
	const float fray = saturate(lines.w);            // ... and its torn lips, its lifted fibres
	const float groove = saturate(lines.z * h1.z);   // 0.24.0: the bottom of a slash, an arrow's hole
	const float grime = h0.x * h1.w * PAD_Fbm(mp * h1.x * 0.5 + h0.z);

#	if !defined(MODELSPACENORMALS)
	// relief from the height field: screen-space slope turned into a slope along the texture (tangent space)
	{
		const float hh = height - (scratch + cut) * 0.08 - 0.22 * groove - 0.10 * spell.bolt - 0.12 * spell.acid * PAD_Noise(mp * 2.6);
		const float2 dh = float2(ddx(hh), ddy(hh));
		const float2 du = float2(ddx(uv.x), ddy(uv.x));
		const float2 dv = float2(ddx(uv.y), ddy(uv.y));
		const float det = du.x * dv.y - dv.x * du.y;
		if (abs(det) > 1e-12) {
			float2 g = float2(dv.y * dh.x - dv.x * dh.y, -du.y * dh.x + du.x * dh.y) / det;  // height per uv
			const float uvPerUnit = (length(float2(du.x, dv.x)) + length(float2(du.y, dv.y))) /
			                        max(length(ddx(mp)) + length(ddy(mp)), 1e-6);
			g *= uvPerUnit;  // height per model unit
			g = clamp(g, -2.2, 2.2);
			float3 n = normalColor.xyz * 2.0 - 1.0;
			n.xy -= g;
			normalColor.xyz = normalize(n) * 0.5 + 0.5;
		}
	}
#	endif

	float3 c = base_;
	// the soot and the hollow's shade, by the piece's own matter
	if (mat < 0.5) {
		const float dentShade = saturate(-height / max(h1.y, 0.01));
		c *= 1.0 - 0.45 * smoothstep(0.10, 0.75, dentShade);  // 0.18 up to the 0.23.0
		c = lerp(c, min(c * 1.45 + 0.03, max(c, 0.50)), 0.55 * smoothstep(0.01, 0.06, dentShade) * (1.0 - smoothstep(0.08, 0.20, dentShade)));  // its rim, rubbed bright
		c *= 1.0 - 0.32 * soot * PAD_Noise(mp * h1.x * 2.0 + 9.1);
	} else if (mat < 1.5) {
		c = lerp(c, c * 1.12 + 0.02, 0.25 * soot * (1.0 - cut));
	}
	// rust: patches that spread from the hollows and the scratches, on the greys only (the metal of a piece that also has
	// leather and cloth in the same texture)
	const float rust = PADWear[2].x * (mat < 0.5 ? mt.rust : 1.0);  // 0.29.0: glass, bone, ebony never rust; iron more
	if (rust > 0.01) {
		const float hi = max(c.r, max(c.g, c.b));
		const float lo = min(c.r, min(c.g, c.b));
		const float grey = 1.0 - smoothstep(0.22, 0.50, (hi - lo) / max(hi, 0.02));
		const float patch_ = PAD_Fbm(mp * h1.x * 0.9 + h0.z) + 0.22 * soot;
		const float m = grey * smoothstep(0.84 - 0.36 * rust, 1.00 - 0.36 * rust, patch_) * (0.40 + 0.40 * rust);  // 0.28.1 (renders: acid turned a whole armour orange): 0.78 - 0.50, 0.98 - 0.50, 0.45 + 0.45 up to the 0.28.0
		float3 brown = lerp(float3(0.16, 0.065, 0.03), float3(0.34, 0.15, 0.06), PAD_Noise(mp * h1.x * 6.0 + 3.7));
		if (mat < 0.5)
			brown = lerp(brown, mt.rustCol * (0.75 + 0.5 * PAD_Noise(mp * h1.x * 6.0 + 3.7)), saturate(mt.grade - 4.5) > 0.0 ? 1.0 : 0.0);  // verdigris, tarnish
		c = lerp(c, brown * (0.55 + 0.9 * hi), saturate(m));
		normalColor.a *= 1.0 - 0.8 * m;
	}
	// 0.24.0 (his wish: more kinds of effects): what wear itself does, by matter, from a third of it on. h1.w (fGrime): how strongly
	const float tired = smoothstep(0.30, 1.0, h0.x) * saturate(h1.w * 1.5);
	if (tired > 0.01) {
		const float big_ = PAD_Fbm(mp * 0.42 + h0.z + 71.0);
		if (mat < 0.5 && mt.crack > 0.5) {
			// 0.29.0: glass, bone, stalhrim: a net of fine cracks that spreads, pale where each one runs
			const float net = 1.0 - smoothstep(0.008, 0.030, PAD_Net(mp * 1.8 + 11.0));
			const float spread = smoothstep(0.70 - 0.35 * tired, 0.86 - 0.35 * tired, big_ + 0.08);
			c = lerp(c, lerp(c * 0.45, mt.bare, 0.55), 0.70 * net * spread);
			normalColor.a *= 1.0 - 0.35 * tired;
		} else if (mat < 0.5 && mt.fibre > 0.5) {
			// 0.29.0: wood: it greys and splits along its grain
			const float grain = 1.0 - smoothstep(0.02, 0.09, abs(PAD_Noise(float3(mp.x * 0.35, mp.y * 0.35, mp.z * 4.0) + 5.0) - 0.5));
			c = lerp(c, dot(c, float3(0.3, 0.59, 0.11)).xxx * 1.1, 0.40 * tired * smoothstep(0.45, 0.65, big_));
			c = lerp(c, c * 0.30, 0.60 * grain * smoothstep(0.55, 0.75, big_) * tired);
			normalColor.a *= 1.0 - 0.5 * tired;
		} else if (mat < 0.5) {
			// metal: its finish flakes off in plates with sharp edges, a bright line where each one broke; here and there a dark stain
			const float f_ = big_ + 0.16 * PAD_Noise(mp * 2.4 + 3.0), from = 0.86 - 0.24 * tired;
			const float flake = smoothstep(from, from + 0.015, f_), lip = flake * (1.0 - smoothstep(from + 0.02, from + 0.05, f_));
			c = lerp(c, c * 0.62, 0.75 * flake);
			c = lerp(c, lerp(min(c * 2.0 + 0.10, max(c, 0.55)), mt.bare, mt.tint * 0.8), 0.65 * lip);
			normalColor.a *= 1.0 - 0.55 * flake;
			c *= 1.0 - 0.30 * tired * smoothstep(0.56, 0.74, PAD_Fbm(float3(mp.xy * 0.7, mp.z * 0.16) + 29.0));  // streaks, downwards
		} else if (mat < 1.5) {
			// leather: dry cracks that join up, and the dye gone pale between them
			const float crack = (1.0 - smoothstep(0.010, 0.045, PAD_Net(mp * 1.5))) * smoothstep(0.62 - 0.30 * tired, 0.80 - 0.30 * tired, big_ + 0.1);
			c = lerp(c, c * 1.30 + 0.025, 0.50 * tired * smoothstep(0.45, 0.65, big_));
			c = lerp(c, c * 0.38, 0.65 * crack);
			normalColor.a *= 1.0 - 0.5 * tired;
		} else {
			// cloth: faded and threadbare in places, stained in others
			const float l_ = dot(c, float3(0.3, 0.59, 0.11));
			const float weave = PAD_Noise(float3(mp.xy * 0.8, mp.z * 7.0)) * 0.5 + PAD_Noise(float3(mp.xy * 7.0, mp.z * 0.8)) * 0.5;
			c = lerp(c, lerp(c, l_.xxx * 1.25 + 0.03, 0.55) * (0.72 + 0.6 * weave), 0.70 * tired * smoothstep(0.46, 0.62, big_));
			const float stain = PAD_Fbm(mp * 0.55 + 97.0), in_ = smoothstep(0.58, 0.63, stain), ring_ = in_ * (1.0 - smoothstep(0.63, 0.68, stain));
			c *= lerp(1.0.xxx, float3(0.66, 0.58, 0.48), tired * saturate(0.65 * in_ + 0.5 * ring_));
		}
	}
	// 0.26.0 (idea 25): a weapon (it lists no blow) keeps the blood of what it struck, dried dark brown red, in stains that join up as it
	// grows; it shines a little, less than bare metal. The grindstone or the forge cleans it
	[branch] if (h0.w < 0.5) {
		const float blood = PADWear[3].x;
		if (blood > 0.01) {
			const float  n_ = PAD_Fbm(mp * h1.x * 1.6 + 113.0) + 0.12 * PAD_Noise(mp * 4.0 + 7.0);
			const float  m = smoothstep(0.80 - 0.42 * blood, 0.86 - 0.42 * blood, n_) * saturate(0.4 + blood);
			const float3 dried = lerp(float3(0.10, 0.012, 0.008), float3(0.22, 0.03, 0.018), PAD_Noise(mp * 2.7 + 51.0));
			c = lerp(c, dried * (0.6 + 0.8 * dot(c, float3(0.3, 0.59, 0.11))), 0.85 * m);
			normalColor.a = lerp(normalColor.a, 0.35, 0.6 * m);
		}
	}
	// 0.21.0: a weapon that stopped flames: blackened in patches
	const float burnt = PADWear[2].w;
	if (burnt > 0.01) {
		const float m = smoothstep(0.75 - 0.55 * burnt, 1.0 - 0.55 * burnt, PAD_Fbm(mp * h1.x * 1.1 + 31.0) + 0.1 * PAD_Noise(mp * 2.3)) * saturate(0.35 + burnt);
		c = lerp(c, c * 0.22 + float3(0.012, 0.010, 0.012), m);
		normalColor.a *= 1.0 - 0.6 * m;
	}
	// 0.18.0: no more near-white lines with a full shine (a helmet covered with them turned pale)
	// 0.29.0: what is laid bare, by matter: steel grey, iron darker, gold on elven, bronze on dwarven, ivory on bone, milky green glass...
	const float3 lit_ = min(c * 1.75 + 0.07, max(c, 0.50));
	c = lerp(c, lerp(lit_, mt.bare * (0.75 + 0.5 * dot(base_, float3(0.3, 0.59, 0.11))), mat < 0.5 ? mt.tint : 0.0), 0.80 * scratch);  // 0.28.1 (his video: chalk lines): 2.2, 0.14, 0.62, 0.88 up to the 0.28.0
	normalColor.a = lerp(normalColor.a, max(normalColor.a, 0.55), 0.35 * scratch);
	c = lerp(c, c * 0.10 + 0.004, 0.90 * groove);
	normalColor.a *= 1.0 - 0.8 * groove;
	c = lerp(c, mat < 0.5 ? mt.bare * (0.80 + 0.4 * PAD_Noise(mp * 5.0)) : c * 1.30 + float3(0.040, 0.032, 0.024), 0.55 * fray);
	c = lerp(c, c * 0.28 + float3(0.008, 0.005, 0.003), 0.85 * cut);
	normalColor.a *= 1.0 - 0.4 * cut;
	// 0.23.0: what each spell left, until it is mended
	if (spell.fire > 0.01) {
		// fire: black soot in the middle; on metal the colours of heat around it (straw, purple, blue), on the rest a brown burnt edge
		const float f = spell.fire * (mat < 0.5 && mt.grade > 6.5 && mt.grade < 7.5 ? 0.25 : 1.0), black = smoothstep(0.42, 0.75, f);  // 0.29.1: stalhrim hardly takes it
		const float l = dot(c, float3(0.3, 0.59, 0.11));
		// 0.28.1 (his video: rims of violet and blue like a neon): the colours of heat tint the steel itself, half as strong, by wide soft bands
		const float3 heat0 = f < 0.18 ? float3(0.62, 0.44, 0.16) : lerp(lerp(float3(0.62, 0.44, 0.16), float3(0.42, 0.14, 0.34), smoothstep(0.12, 0.34, f)), float3(0.10, 0.16, 0.42), smoothstep(0.30, 0.52, f));
		const float3 heat = lerp(dot(heat0, float3(0.3, 0.59, 0.11)).xxx, heat0, 0.55);
		const bool   steel_ = mat < 0.5 && mt.chars < 0.5;  // 0.29.0: wood and bone char as leather does
		const float3 edge = steel_ ? c * 0.55 + heat * (0.30 + 0.9 * l) : c * float3(0.42, 0.27, 0.16);
		c = lerp(c, edge, 0.55 * smoothstep(0.04, 0.20, f));
		// 0.24.0 (seen on whole armours: a black shape with nothing in it; his wish: fire chars the outfit)
		const float ash = smoothstep(0.54, 0.72, PAD_Fbm(mp * 1.3 + 61.0));
		if (steel_) {
			// past blue, steel goes grey: a dull scale, the soot on it in patches only
			const float  l = dot(c, float3(0.3, 0.59, 0.11)), soot_ = smoothstep(0.36, 0.60, PAD_Fbm(mp * 0.8 + 83.0) + 0.25 * (f - 0.6));
			const float3 scaled = float3(0.205, 0.198, 0.200) * (0.60 + 1.6 * l + 0.50 * ash);
			// 0.28.1 (renders: round black blots): the soot brown-black and broken, the steel seen through it
			const float3 sooty = c * 0.22 + float3(0.022, 0.016, 0.011) * (0.6 + 0.8 * PAD_Noise(mp * 3.3 + 12.0));
			c = lerp(c, lerp(scaled, sooty, 0.62 * soot_), 0.80 * black * (0.75 + 0.25 * PAD_Noise(mp * 1.9 + 4.0)));
		} else {
			// leather, fur, cloth: burnt to charcoal that split into scales as it shrank, grey on their backs, black between; white ash in the middle
			const float scale = smoothstep(0.012, 0.085, PAD_Net(mp * 1.05 + 19.0)), l = dot(c, float3(0.3, 0.59, 0.11));
			const float3 coal = lerp(float3(0.006, 0.005, 0.005), float3(0.125, 0.112, 0.103) * (0.55 + 0.9 * PAD_Noise(mp * 5.0)) + 0.20 * l, scale);
			c = lerp(c, lerp(coal, float3(0.40, 0.385, 0.365) * (0.6 + 0.6 * PAD_Noise(mp * 3.4 + 8.0)), 0.80 * ash * smoothstep(0.50, 0.85, f) * scale), 0.95 * black);
		}
		normalColor.a *= 1.0 - 0.8 * black;
	}
	if (spell.frost > 0.01) {
		// frost: a pale blue bloom, and needles of ice across it
		const float  f = spell.frost;
		const float3 q = mp * 1.5;
		const float  needles = max(max(1.0 - abs(2.0 * PAD_Noise(q * float3(0.5, 2.6, 2.6)) - 1.0) * 5.0, 1.0 - abs(2.0 * PAD_Noise(q * float3(2.6, 0.5, 2.6) + 7.0) - 1.0) * 5.0),
			1.0 - abs(2.0 * PAD_Noise(q * float3(2.6, 2.6, 0.5) + 13.0) - 1.0) * 5.0);
		// 0.28.1 (renders: the whole armour painted pale blue, its leather too): a faint bloom, the steel's own colour turned cold; needles sparser,
		// white rather than blue; leather, fur and cloth hold less of it
		const float on_ = mat < 0.5 ? 1.0 : 0.55, l_ = dot(c, float3(0.3, 0.59, 0.11));
		c = lerp(c, lerp(l_.xxx, float3(0.40, 0.53, 0.68), 0.45) * 1.25 + 0.03, 0.22 * on_ * smoothstep(0.10, 0.75, f));
		c = lerp(c, float3(0.78, 0.84, 0.90), 0.50 * on_ * saturate(needles * 1.4 - 0.4) * smoothstep(0.20, 0.70, f));
		normalColor.a = lerp(normalColor.a, 0.75, 0.35 * f);
		if (mt.crack > 0.5)  // 0.29.0: glass, bone, stalhrim craze in the cold: fine white cracks
			c = lerp(c, float3(0.86, 0.90, 0.94), 0.55 * (1.0 - smoothstep(0.006, 0.022, PAD_Net(mp * 2.4 + 37.0))) * smoothstep(0.25, 0.75, f));
	}
	if (spell.halo > 0.01) {
		// lightning: crooked black branches, the metal turned violet along them
		c = lerp(c, c * float3(0.50, 0.40, 0.66) + float3(0.02, 0.0, 0.05), 0.65 * spell.halo);
		// 0.24.0: leather and cloth are singed brown along it; metal has run where it struck, small bright beads in a dark ring
		if (mat > 0.5)
			c = lerp(c, c * float3(0.46, 0.33, 0.24), 0.75 * smoothstep(0.15, 0.7, spell.halo));
		c = lerp(c, float3(0.010, 0.010, 0.018), 0.95 * spell.bolt);
		if (mat < 0.5)
			c = lerp(c, float3(0.62, 0.64, 0.70), 0.75 * smoothstep(0.72, 0.82, PAD_Noise(mp * 4.2 + 63.0)) * smoothstep(0.55, 0.95, spell.halo));
		normalColor.a *= 1.0 - 0.8 * spell.bolt;
	}
	if (spell.acid > 0.01) {
		// acid, poison: the surface eaten in patches, green and pale, each with a dark lip
		const float e = saturate(spell.acid * 1.2) * smoothstep(0.42, 0.70, PAD_Fbm(mp * 1.35 + 41.0) + 0.22 * spell.acid);
		const float l = dot(c, float3(0.3, 0.59, 0.11));
		if (mat > 0.5) {
			// 0.24.0 (his wish: poison rots the outfit): leather, fur, cloth go brown and slimy, then mould takes them: pale furry rounds, black specks
			const float a_ = spell.acid, wet = PAD_Fbm(mp * 0.9 + 13.0), dots = PAD_Noise(mp * 2.1 + 77.0), fine = PAD_Noise(mp * 6.5 + 5.0);
			c = lerp(c, lerp(float3(0.185, 0.085, 0.042), float3(0.075, 0.052, 0.026), smoothstep(0.38, 0.60, wet)) * (0.50 + 2.3 * l) * (0.75 + 0.5 * fine), 0.90 * smoothstep(0.05, 0.45, a_));
			const float mould = smoothstep(0.70, 0.84, dots + 0.14 * a_) * smoothstep(0.15, 0.50, a_);
			c = lerp(c, lerp(float3(0.215, 0.235, 0.165), float3(0.43, 0.44, 0.385), smoothstep(0.30, 0.75, fine)), 0.78 * mould * (0.55 + 0.45 * fine));
			c = lerp(c, float3(0.010, 0.012, 0.006), 0.88 * smoothstep(0.66, 0.76, PAD_Noise(mp * 3.6 + 31.0)) * smoothstep(0.20, 0.55, a_) * (1.0 - mould));
			normalColor.a = lerp(normalColor.a, 0.22 * (1.0 - mould), 0.7 * smoothstep(0.1, 0.5, a_));
		} else {
		// 0.28.1 (renders: green moss on steel): eaten steel is a dull etched grey, a hint of olive only
		c = lerp(c, float3(0.29, 0.29, 0.28) * (0.35 + 1.0 * l), 0.60 * smoothstep(0.25, 0.60, e));
		c *= 1.0 - 0.65 * smoothstep(0.06, 0.22, e) * (1.0 - smoothstep(0.24, 0.42, e));
		c = lerp(c, c * 0.14, 0.85 * smoothstep(0.64, 0.74, PAD_Noise(mp * 3.1 + 23.0)) * smoothstep(0.25, 0.55, spell.acid));  // pits
		normalColor.a *= 1.0 - 0.85 * e;
		}
	}
	// 0.24.0 (his wish: acid should leave rust on the armour too): orange brown around its patches and in streaks under them
	if (spell.rust > 0.01 && mat < 0.5 && mt.rust > 0.01) {
		const float  l = dot(c, float3(0.3, 0.59, 0.11));
		// 0.28.1 (renders: a whole armour gone orange): in patches and runs only
		const float  m = smoothstep(0.50, 0.72, 0.55 * spell.rust + 0.55 * PAD_Fbm(mp * 0.95 + 17.0)) * saturate(spell.rust * 1.6) * 0.80;
		const float3 brown = lerp(float3(0.15, 0.055, 0.022), float3(0.40, 0.165, 0.05), PAD_Noise(mp * 2.3 + 3.7));
		c = lerp(c, brown * (0.55 + 1.1 * l), 0.85 * m * (1.0 - 0.85 * smoothstep(0.35, 0.85, spell.acid)));
		normalColor.a *= 1.0 - 0.8 * m;
	}
	if (spell.rot > 0.01) {
		// decay, shadow: grey and violet, the colour gone out of it
		const float l = dot(c, float3(0.3, 0.59, 0.11));
		// 0.24.0 (his test: not seen): darker, more violet, with black veins through it
		const float vein = 1.0 - smoothstep(0.02, 0.13, abs(PAD_Fbm(mp * 0.8 + 53.0) - 0.5));
		c = lerp(c, float3(0.20, 0.125, 0.27) * (0.40 + 1.5 * l), 0.82 * smoothstep(0.02, 0.55, spell.rot));
		c = lerp(c, float3(0.012, 0.006, 0.020), 0.75 * vein * smoothstep(0.15, 0.55, spell.rot));
		normalColor.a *= 1.0 - 0.6 * spell.rot;
	}
	// 0.19.0: what a spell has just done, gone in ten seconds. Frost: white rime in patches; fire: the metal glows dull red
	const float hot = PADWear[2].y, cold = PADWear[2].z;
	if (cold > 0.01) {
		// 0.21.0 (his videos: the whole armour painted white): a thin rime in small specks, the metal seen through it
		const float rime = smoothstep(0.84 - 0.26 * cold, 1.06 - 0.26 * cold, 0.75 * PAD_Fbm(mp * h1.x * 3.0 + 5.0) + 0.40 * PAD_Noise(mp * 3.7));
		c = lerp(c, float3(0.52, 0.60, 0.68), 0.42 * rime);
		normalColor.a *= 1.0 - 0.5 * rime;
	}
	if (hot > 0.01 && mat < 0.5) {
		// 0.21.0 (his pictures: an orange camouflage over the whole mail): a dull red, faint, in small spots, gone sooner
		const float glow = smoothstep(0.74, 1.05, PAD_Fbm(mp * h1.x * 2.6 + 21.0) + 0.16 * hot) * hot * hot;
		c = lerp(c, float3(0.42, 0.09, 0.03), 0.38 * glow);
	}
	// 0.21.0: past half its wear, metal shines less (it was done on a copy of the material: see Cut.cpp Dull)
	if (mat < 0.5)
		normalColor.a *= 1.0 - 0.35 * saturate(h0.x * 2.0 - 1.0);
	c *= 1.0 - 0.35 * grime;
	baseColor.rgb = PAD_FromGamma(c);
}

#endif  // PAD_WEAR_HLSLI
