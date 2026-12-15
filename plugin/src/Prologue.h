// Procedural Armor Destruction - how many bytes at the start of a function can be moved elsewhere (0.20.0). No game code: the plugin
// (Copies.cpp) and tools\copy_test compile this file.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Only a short list of instructions is known, all of which do the same thing wherever they stand (no jump, no call, nothing
// addressed from where the code is). Anything else: 0, and the function is left alone.
#pragma once

#include <cstddef>
#include <cstdint>

namespace PAD::Prologue
{
	// the length of one known instruction, or 0
	inline std::size_t One(const std::uint8_t* p)
	{
		if (p[0] >= 0x50 && p[0] <= 0x57)
			return 1;  // push
		const bool        rex = (p[0] & 0xF0) == 0x40;
		const std::size_t r = rex ? 1 : 0;
		const auto*       q = p + r;
		if (rex && q[0] >= 0x50 && q[0] <= 0x57)
			return 2;
		// a "mod r/m" byte and what follows it, for plain register and [register + small] forms; 0: anything else
		auto operand = [](const std::uint8_t* m) -> std::size_t {
			const int mod = m[0] >> 6, rm = m[0] & 7;
			if (mod == 3)
				return 1;
			if (mod == 0 && rm == 5)
				return 0;  // from where the code is
			const bool sib = rm == 4;
			if (sib && mod == 0 && (m[1] & 7) == 5)
				return 0;
			return 1 + (sib ? 1 : 0) + (mod == 1 ? 1 : mod == 2 ? 4 : 0);
		};
		std::size_t o = 0;
		switch (q[0]) {
		case 0x89:  // mov r/m, r
		case 0x8B:  // mov r, r/m
		case 0x85:  // test
		case 0x33:  // xor
		case 0x3B:  // cmp
		case 0x8D:  // lea (never from where the code is: operand says 0)
			o = operand(q + 1);
			return o ? r + 1 + o : 0;
		case 0x83:  // add, sub... small number
			if (q[1] >> 6 != 3)
				return 0;
			return r + 3;
		case 0x81:  // ... big number
			if (q[1] >> 6 != 3)
				return 0;
			return r + 6;
		case 0x0F:
			if (q[1] == 0x57 || q[1] == 0x29 || q[1] == 0x28 || q[1] == 0xB6 || q[1] == 0xB7) {  // xorps, movaps, movzx
				o = operand(q + 2);
				return o ? r + 2 + o : 0;
			}
			return 0;
		default:
			return 0;
		}
	}

	// whole instructions covering at least a_need bytes, or 0
	inline std::size_t Movable(const std::uint8_t* p, std::size_t a_need)
	{
		std::size_t n = 0;
		while (n < a_need) {
			const auto k = One(p + n);
			if (!k)
				return 0;
			n += k;
		}
		return n;
	}
}
