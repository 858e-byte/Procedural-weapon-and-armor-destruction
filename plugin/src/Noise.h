// Procedural Armor Destruction - the table of random numbers the wear shader reads (0.25.0). No game code: the plugin and the desk tools compile it
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

namespace PAD::Noise
{
	inline constexpr std::uint32_t kSize = 65;  // 64 numbers each way, then the first again: what is read across the end is filtered as elsewhere

	inline std::vector<std::uint16_t> Table()
	{
		std::vector<std::uint16_t> out(static_cast<std::size_t>(kSize) * kSize * kSize * 4);  // four numbers for each place
		for (std::uint32_t z = 0, at = 0; z < kSize; ++z)
			for (std::uint32_t y = 0; y < kSize; ++y)
				for (std::uint32_t x = 0; x < kSize; ++x, ++at) {
					std::uint32_t h = (x & 63) | (y & 63) << 6 | (z & 63) << 12;
					h = (h ^ 0x9E3779B9u) * 0x85EBCA6Bu;
					h = (h ^ h >> 15) * 0xC2B2AE35u;
					h = (h ^ h >> 13) * 0x27D4EB2Fu;
					for (int k = 0; k < 4; ++k, h = (h ^ h >> 16) * 0x9E3779B1u + 0x7F4A7C15u)
						out[at * std::size_t{ 4 } + static_cast<std::size_t>(k)] = static_cast<std::uint16_t>(h >> 16);
				}
		return out;
	}
}
