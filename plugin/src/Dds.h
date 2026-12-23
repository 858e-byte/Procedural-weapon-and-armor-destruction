// Procedural Armor Destruction - reads a .dds texture at a small size, on the processor (no game code, no graphics card)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// To know what an armour is made of, spot by spot, its textures are read (Material.h). Formats: BC1, BC2, BC3, BC4, BC5, BC7
// and plain 24 / 32 bits, 8 bits: all those the author's armours use. Written from the published format; the BC7 tables were read off a
// trusted decoder (tools\dds_test\tables.py) and the whole is compared with it, pixel by pixel, on the author's textures (dds_test).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace PAD::Dds
{
	struct Image
	{
		int                       w = 0, h = 0;
		std::vector<std::uint8_t> rgba;
		bool                      Empty() const { return rgba.empty(); }
		// the pixel at a texture coordinate (wraps, as the game's armours do)
		std::array<std::uint8_t, 4> At(float u, float v) const
		{
			auto wrap = [](float f, int n) {
				f -= std::floor(f);
				return std::clamp(static_cast<int>(f * n), 0, n - 1);
			};
			const auto* p = &rgba[(static_cast<std::size_t>(wrap(v, h)) * w + wrap(u, w)) * 4];
			return { p[0], p[1], p[2], p[3] };
		}
	};

	namespace Detail
	{
		inline constexpr std::uint16_t kTwo[64]{
			0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80, 0xE800,
			0xFFE8, 0xFF00, 0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310, 0x3100, 0x8CCE,
			0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA, 0xF0F0, 0x5A5A, 0x33CC,
			0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC, 0x6996, 0xC33C, 0x9966, 0x0660,
			0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6, 0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718,
			0xCCF0, 0x0FCC, 0x7744, 0xEE22
		};
		inline constexpr std::uint32_t kThree[64]{
			0xAA685050, 0x6A5A5040, 0x5A5A4200, 0x5450A0A8, 0xA5A50000, 0xA0A05050, 0x5555A0A0, 0x5A5A5050,
			0xAA550000, 0xAA555500, 0xAAAA5500, 0x90909090, 0x94949494, 0xA4A4A4A4, 0xA9A59450, 0x2A0A4250,
			0xA5945040, 0x0A425054, 0xA5A5A500, 0x55A0A0A0, 0xA8A85454, 0x6A6A4040, 0xA4A45000, 0x1A1A0500,
			0x0050A4A4, 0xAAA59090, 0x14696914, 0x69691400, 0xA08585A0, 0xAA821414, 0x50A4A450, 0x6A5A0200,
			0xA9A58000, 0x5090A0A8, 0xA8A09050, 0x24242424, 0x00AA5500, 0x24924924, 0x24499224, 0x50A50A50,
			0x500AA550, 0xAAAA4444, 0x66660000, 0xA5A0A5A0, 0x50A050A0, 0x69286928, 0x44AAAA44, 0x66666600,
			0xAA444444, 0x54A854A8, 0x95809580, 0x96969600, 0xA85454A8, 0x80959580, 0xAA141414, 0x96960000,
			0xAAAA1414, 0xA05050A0, 0xA0A5A5A0, 0x96000000, 0x40804080, 0xA9A8A9A8, 0xAAAAAA44, 0x2A4A5254
		};
		inline constexpr std::uint8_t kAnchor2[64]{
			15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2, 8, 2, 2, 8, 8, 15,
			2, 8, 2, 2, 8, 8, 2, 2, 15, 15, 6, 8, 2, 8, 15, 15, 2, 8, 2, 2, 2, 15, 15, 6,
			6, 2, 6, 8, 15, 15, 2, 2, 15, 15, 15, 15, 15, 2, 2, 15
		};
		inline constexpr std::uint8_t kAnchor3[64][2]{
			{ 3, 15 }, { 3, 8 }, { 15, 8 }, { 15, 3 }, { 8, 15 }, { 3, 15 }, { 15, 3 }, { 15, 8 }, { 8, 15 }, { 8, 15 }, { 6, 15 }, { 6, 15 },
			{ 6, 15 }, { 5, 15 }, { 3, 15 }, { 3, 8 }, { 3, 15 }, { 3, 8 }, { 8, 15 }, { 15, 3 }, { 3, 15 }, { 3, 8 }, { 6, 15 }, { 10, 8 },
			{ 5, 3 }, { 8, 15 }, { 8, 6 }, { 6, 10 }, { 8, 15 }, { 5, 15 }, { 15, 10 }, { 15, 8 }, { 8, 15 }, { 15, 3 }, { 3, 15 }, { 5, 10 },
			{ 6, 10 }, { 10, 8 }, { 8, 9 }, { 15, 10 }, { 15, 6 }, { 3, 15 }, { 15, 8 }, { 5, 15 }, { 15, 3 }, { 15, 6 }, { 15, 6 }, { 15, 8 },
			{ 3, 15 }, { 15, 3 }, { 5, 15 }, { 5, 15 }, { 5, 15 }, { 8, 15 }, { 5, 15 }, { 10, 15 }, { 5, 15 }, { 10, 15 }, { 8, 15 }, { 13, 15 },
			{ 15, 3 }, { 12, 15 }, { 3, 15 }, { 3, 8 }
		};

		inline void Colours(const std::uint8_t* a_b, bool a_four, std::uint8_t o_px[16][4])
		{
			std::uint16_t c[2];
			std::uint32_t bits;
			std::memcpy(c, a_b, 4);
			std::memcpy(&bits, a_b + 4, 4);
			int p[4][4];
			for (int i = 0; i < 2; ++i) {
				const int r = c[i] >> 11, g = (c[i] >> 5) & 63, b = c[i] & 31;
				p[i][0] = (r << 3) | (r >> 2);
				p[i][1] = (g << 2) | (g >> 4);
				p[i][2] = (b << 3) | (b >> 2);
				p[i][3] = 255;
			}
			const bool four = a_four || c[0] > c[1];
			for (int k = 0; k < 3; ++k) {
				p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
				p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0;
			}
			p[2][3] = 255;
			p[3][3] = four ? 255 : 0;
			for (int i = 0; i < 16; ++i)
				for (int k = 0; k < 4; ++k)
					o_px[i][k] = static_cast<std::uint8_t>(p[(bits >> (2 * i)) & 3][k]);
		}

		inline void Single(const std::uint8_t* a_b, int a_channel, std::uint8_t o_px[16][4])  // BC3's alpha, BC4, BC5
		{
			std::uint64_t v;
			std::memcpy(&v, a_b, 8);
			int p[8]{ a_b[0], a_b[1] };
			for (int i = 2; i < 8; ++i)
				p[i] = p[0] > p[1] ? ((8 - i) * p[0] + (i - 1) * p[1]) / 7 : i < 6 ? ((6 - i) * p[0] + (i - 1) * p[1]) / 5 : i == 6 ? 0 : 255;
			for (int i = 0; i < 16; ++i)
				o_px[i][a_channel] = static_cast<std::uint8_t>(p[(v >> (16 + 3 * i)) & 7]);
		}

		inline void Bc7(const std::uint8_t* a_b, std::uint8_t o_px[16][4])
		{
			struct Mode
			{
				int subsets, partition, rotation, selection, colour, alpha, pEach, pShared, index, index2;
			};
			static constexpr Mode kModes[8]{ { 3, 4, 0, 0, 4, 0, 1, 0, 3, 0 }, { 2, 6, 0, 0, 6, 0, 0, 1, 3, 0 }, { 3, 6, 0, 0, 5, 0, 0, 0, 2, 0 },
				{ 2, 6, 0, 0, 7, 0, 1, 0, 2, 0 }, { 1, 0, 2, 1, 5, 6, 0, 0, 2, 3 }, { 1, 0, 2, 0, 7, 8, 0, 0, 2, 2 }, { 1, 0, 0, 0, 7, 7, 1, 0, 4, 0 },
				{ 2, 6, 0, 0, 5, 5, 1, 0, 2, 0 } };
			static constexpr int kW2[4]{ 0, 21, 43, 64 }, kW3[8]{ 0, 9, 18, 27, 37, 46, 55, 64 },
				kW4[16]{ 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
			int  at = 0;
			auto get = [&](int a_n) {
				int v = 0;
				for (int i = 0; i < a_n; ++i, ++at)
					v |= ((a_b[at >> 3] >> (at & 7)) & 1) << i;
				return v;
			};
			int mode = 0;
			while (mode < 8 && !get(1))
				++mode;
			if (mode == 8) {
				std::memset(o_px, 0, 64);
				return;
			}
			const Mode& m = kModes[mode];
			const int   part = get(m.partition), rot = get(m.rotation), sel = get(m.selection);
			int         e[6][4]{};
			for (int k = 0; k < 3; ++k)
				for (int i = 0; i < 2 * m.subsets; ++i)
					e[i][k] = get(m.colour);
			for (int i = 0; i < 2 * m.subsets; ++i)
				e[i][3] = m.alpha ? get(m.alpha) : 255;
			int cb = m.colour, ab = m.alpha;
			if (m.pEach || m.pShared) {
				int p[6]{};
				if (m.pEach)
					for (int i = 0; i < 2 * m.subsets; ++i)
						p[i] = get(1);
				else
					for (int s = 0; s < m.subsets; ++s)
						p[2 * s] = p[2 * s + 1] = get(1);
				for (int i = 0; i < 2 * m.subsets; ++i) {
					for (int k = 0; k < 3; ++k)
						e[i][k] = (e[i][k] << 1) | p[i];
					if (ab)
						e[i][3] = (e[i][3] << 1) | p[i];
				}
				++cb;
				if (ab)
					++ab;
			}
			auto full = [](int v, int n) {
				v <<= 8 - n;
				return v | (v >> n);
			};
			for (int i = 0; i < 2 * m.subsets; ++i) {
				for (int k = 0; k < 3; ++k)
					e[i][k] = full(e[i][k], cb);
				if (ab)
					e[i][3] = full(e[i][3], ab);
			}
			int  subset[16], first[16], second[16]{};
			auto isAnchor = [&](int i) {
				return i == 0 || (m.subsets == 2 && i == kAnchor2[part]) || (m.subsets == 3 && (i == kAnchor3[part][0] || i == kAnchor3[part][1]));
			};
			for (int i = 0; i < 16; ++i) {
				subset[i] = m.subsets == 1 ? 0 : m.subsets == 2 ? (kTwo[part] >> i) & 1 : static_cast<int>((kThree[part] >> (2 * i)) & 3);
				first[i] = get(m.index - (isAnchor(i) ? 1 : 0));
			}
			if (m.index2)
				for (int i = 0; i < 16; ++i)
					second[i] = get(m.index2 - (i == 0 ? 1 : 0));
			auto weight = [&](int v, int bits) { return bits == 2 ? kW2[v] : bits == 3 ? kW3[v] : kW4[v]; };
			for (int i = 0; i < 16; ++i) {
				int wc = weight(first[i], m.index), wa = m.index2 ? weight(second[i], m.index2) : wc;
				if (sel)
					std::swap(wc, wa);
				const int *a = e[2 * subset[i]], *b = e[2 * subset[i] + 1];
				int        px[4];
				for (int k = 0; k < 4; ++k) {
					const int w = k < 3 ? wc : wa;
					px[k] = ((64 - w) * a[k] + w * b[k] + 32) >> 6;
				}
				if (rot)
					std::swap(px[3], px[rot - 1]);
				for (int k = 0; k < 4; ++k)
					o_px[i][k] = static_cast<std::uint8_t>(px[k]);
			}
		}
	}

	// the file's smallest stored size that is at least a_size wide (or its largest); null when read, else why not
	inline const char* Decode(std::span<const std::uint8_t> a_file, int a_size, Image& o_image)
	{
		auto u32 = [&](std::size_t a_at) {
			std::uint32_t v = 0;
			if (a_at + 4 <= a_file.size())
				std::memcpy(&v, a_file.data() + a_at, 4);
			return v;
		};
		if (a_file.size() < 128 || std::memcmp(a_file.data(), "DDS ", 4) != 0)
			return "not a .dds";
		std::uint32_t h = u32(12), w = u32(16);
		const auto    mips = (std::max)(1u, u32(28));
		const auto    flags = u32(80), code = u32(84), bits = u32(88);
		std::size_t   at = 128;
		enum class F
		{
			kNone, kBc1, kBc2, kBc3, kBc4, kBc5, kBc7, kRaw
		} f = F::kNone;
		std::uint32_t mask[4]{ u32(92), u32(96), u32(100), u32(104) };
		std::uint32_t bytes = bits / 8;
		auto          is = [&](const char* a_c) { return std::memcmp(&code, a_c, 4) == 0; };
		if ((flags & 4) && is("DX10")) {
			at = 148;
			switch (u32(128)) {
			case 70: case 71: case 72: f = F::kBc1; break;
			case 73: case 74: case 75: f = F::kBc2; break;
			case 76: case 77: case 78: f = F::kBc3; break;
			case 79: case 80: f = F::kBc4; break;
			case 82: case 83: f = F::kBc5; break;
			case 97: case 98: case 99: f = F::kBc7; break;
			case 27: case 28: case 29:
				f = F::kRaw, bytes = 4, mask[0] = 0xFF, mask[1] = 0xFF00, mask[2] = 0xFF0000, mask[3] = 0xFF000000;
				break;
			case 87: case 90: case 91:
				f = F::kRaw, bytes = 4, mask[0] = 0xFF0000, mask[1] = 0xFF00, mask[2] = 0xFF, mask[3] = 0xFF000000;
				break;
			case 88: case 92: case 93:
				f = F::kRaw, bytes = 4, mask[0] = 0xFF0000, mask[1] = 0xFF00, mask[2] = 0xFF, mask[3] = 0;
				break;
			case 61:
				f = F::kRaw, bytes = 1, mask[0] = 0xFF, mask[1] = mask[2] = mask[3] = 0;
				break;
			default:
				return "a format not read";  // BC6H (cube maps), floats
			}
		} else if (flags & 4) {
			f = is("DXT1") ? F::kBc1 : is("DXT2") || is("DXT3") ? F::kBc2 : is("DXT4") || is("DXT5") ? F::kBc3 : is("BC4U") || is("ATI1") ? F::kBc4 :
			    is("BC5U") || is("ATI2") ? F::kBc5 : F::kNone;
			if (f == F::kNone)
				return "a format not read";
		} else if (bytes >= 1 && bytes <= 4) {
			f = F::kRaw;
			if (flags & 0x20000)
				mask[1] = mask[2] = mask[0];  // luminance
		} else {
			return "a format not read";
		}
		if (!w || !h || w > 16384 || h > 16384)
			return "odd sizes";
		const std::size_t blockBytes = f == F::kBc1 || f == F::kBc4 ? 8 : 16;
		auto              size = [&](std::uint32_t a_w, std::uint32_t a_h) {
            return f == F::kRaw ? static_cast<std::size_t>(a_w) * a_h * bytes : static_cast<std::size_t>((a_w + 3) / 4) * ((a_h + 3) / 4) * blockBytes;
		};
		for (std::uint32_t m = 1; m < mips && static_cast<int>(w / 2) >= a_size && h > 1; ++m) {
			at += size(w, h);
			w = (std::max)(1u, w / 2);
			h = (std::max)(1u, h / 2);
		}
		if (at + size(w, h) > a_file.size())
			return "cut short";
		// no smaller size stored: every a_step-th block or pixel is enough for what we ask
		const std::uint32_t step = (std::max)(1u, w / (std::max)(1u, static_cast<std::uint32_t>(a_size) * 2u));
		const auto*         d = a_file.data() + at;
		if (f == F::kRaw) {
			o_image.w = static_cast<int>(w / step), o_image.h = static_cast<int>((std::max)(1u, h / step));
			o_image.rgba.resize(static_cast<std::size_t>(o_image.w) * o_image.h * 4);
			for (int y = 0; y < o_image.h; ++y)
				for (int x = 0; x < o_image.w; ++x) {
					std::uint32_t v = 0;
					std::memcpy(&v, d + (static_cast<std::size_t>(y) * step * w + static_cast<std::size_t>(x) * step) * bytes, bytes);
					for (int k = 0; k < 4; ++k) {
						const auto mk = mask[k];
						const auto low = mk ? mk & (~mk + 1) : 1;
						o_image.rgba[(static_cast<std::size_t>(y) * o_image.w + x) * 4 + k] =
							static_cast<std::uint8_t>(mk ? static_cast<std::uint64_t>((v & mk) / low) * 255 / (mk / low) : k == 3 ? 255 : 0);
					}
				}
			return nullptr;
		}
		const std::uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, nw = (std::max)(1u, bw / step), nh = (std::max)(1u, bh / step);
		o_image.w = static_cast<int>(nw * 4), o_image.h = static_cast<int>(nh * 4);
		if (step == 1)
			o_image.w = static_cast<int>(w), o_image.h = static_cast<int>(h);
		o_image.rgba.assign(static_cast<std::size_t>(o_image.w) * o_image.h * 4, 0);
		for (std::uint32_t by = 0; by < nh; ++by)
			for (std::uint32_t bx = 0; bx < nw; ++bx) {
				const auto*  b = d + (static_cast<std::size_t>(by) * step * bw + static_cast<std::size_t>(bx) * step) * blockBytes;
				std::uint8_t px[16][4];
				switch (f) {
				case F::kBc1: Detail::Colours(b, false, px); break;
				case F::kBc2:
					Detail::Colours(b + 8, true, px);
					for (int i = 0; i < 16; ++i)
						px[i][3] = static_cast<std::uint8_t>(((b[i / 2] >> (4 * (i & 1))) & 15) * 17);
					break;
				case F::kBc3:
					Detail::Colours(b + 8, true, px);
					Detail::Single(b, 3, px);
					break;
				case F::kBc4:
					Detail::Single(b, 0, px);
					for (auto& p : px)
						p[1] = p[2] = p[0], p[3] = 255;
					break;
				case F::kBc5:
					Detail::Single(b, 0, px);
					Detail::Single(b + 8, 1, px);
					for (auto& p : px)
						p[2] = 0, p[3] = 255;
					break;
				default: Detail::Bc7(b, px); break;
				}
				for (int y = 0; y < 4; ++y)
					for (int x = 0; x < 4; ++x) {
						const int X = static_cast<int>(bx) * 4 + x, Y = static_cast<int>(by) * 4 + y;
						if (X < o_image.w && Y < o_image.h)
							std::memcpy(&o_image.rgba[(static_cast<std::size_t>(Y) * o_image.w + X) * 4], px[y * 4 + x], 4);
					}
			}
		return nullptr;
	}
}
