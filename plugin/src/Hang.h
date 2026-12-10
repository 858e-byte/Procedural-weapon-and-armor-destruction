// Procedural Armor Destruction - a pauldron or a tasset with one strap gone: it hangs askew from the other (0.14.0). No game code:
// the plugin and tools\damage_lab\hang.cpp compile this file
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// In the rest pose, so it then follows the arm as the part always did: no physics. The part turns in its own plane around one of
// its upper corners, the way its weight pulls it: turning it out of its plane would push it into the arm.
#pragma once

#include "Damage.h"

#include <optional>

namespace PAD::Hang
{
	using Rule::D3;

	struct Hinge
	{
		D3     at, axis, shift;
		double turn = 0.0;

		D3 Turn(const D3& v) const
		{
			const double c = std::cos(turn), s = std::sin(turn);
			return v * c + axis.Cross(v) * s + axis * (axis.Dot(v) * (1.0 - c));
		}
		D3 Place(const D3& p) const { return at + Turn(p - at) + shift; }
	};

	// a_points: every vertex of the part (all its 3D shapes); a_amount: 0..1, how loose it is
	inline std::optional<Hinge> Find(const std::vector<D3>& a_points, std::uint32_t a_seed, double a_amount)
	{
		if (a_points.size() < 12 || a_amount <= 0)
			return std::nullopt;
		D3 c;
		for (auto& p : a_points)
			c = c + p;
		c = c * (1.0 / static_cast<double>(a_points.size()));
		double m[3][3]{};
		for (auto& p : a_points) {
			const double d[3]{ p.x - c.x, p.y - c.y, p.z - c.z };
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					m[i][j] += d[i] * d[j];
		}
		// the way the part is thinnest: the plane it turns in faces that way
		const double all = m[0][0] + m[1][1] + m[2][2];
		D3           n{ 0.31, 0.52, 0.79 };
		for (int k = 0; k < 200; ++k)
			n = Damage::Detail::Unit({ all * n.x - (m[0][0] * n.x + m[0][1] * n.y + m[0][2] * n.z), all * n.y - (m[1][0] * n.x + m[1][1] * n.y + m[1][2] * n.z),
				all * n.z - (m[2][0] * n.x + m[2][1] * n.y + m[2][2] * n.z) });
		const D3 out = Damage::Detail::Unit({ c.x, c.y * 0.5, 0.0 }, { 1, 0, 0 });
		if (std::fabs(n.z) > 0.6)
			n = out;  // a cap laid on the shoulder: it slips around the arm
		n = Damage::Detail::Unit({ n.x, n.y, n.z * 0.3 }, out);
		const D3 up = Damage::Detail::Unit(D3(0, 0, 1) - n * n.z), side = n.Cross(up);
		double   top = 0, wide = 0, deep = 0, across = 0;
		for (auto& p : a_points) {
			top = (std::max)(top, (p - c).Dot(up));
			wide = (std::max)(wide, std::fabs((p - c).Dot(side)));
			deep += (p - c).Dot(n) * (p - c).Dot(n);
			across += (p - c).Dot(side) * (p - c).Dot(side);
		}
		Hinge h;
		h.axis = n;
		h.at = c + up * (0.8 * top) + side * ((a_seed & 1 ? 0.55 : -0.55) * wide);
		// a flat plate leans a lot; what goes around the arm hardly can: it slides down it
		const double round = std::clamp((std::sqrt(deep / (std::max)(across, 1e-9)) - 0.25) / 0.5, 0.0, 1.0);
		const double most = 0.46 - 0.28 * round;
		// its weight wants to be under the strap that holds
		const D3     d = c - h.at;
		const double away = std::atan2(d.Dot(side), -d.Dot(up));
		h.turn = (std::clamp)(away, -most, most) * a_amount;
		if (std::fabs(h.Turn(d).Dot(side)) > std::fabs(d.Dot(side)))
			h.turn = -h.turn;
		h.shift = out * ((0.6 + 0.5 * round) * a_amount) - D3(0, 0, (0.5 + 1.3 * round) * a_amount);
		return h;
	}

	// moves the flagged vertices of a list (positions, normals, tangents)
	inline void Apply(std::vector<std::uint8_t>& io_raw, std::uint32_t a_stride, std::uint64_t a_desc, const std::vector<std::uint8_t>& a_flag, const Hinge& a_h)
	{
		using namespace Damage::Detail;
		Damage::Mesh m;
		m.desc = a_desc;
		for (std::size_t v = 0; v < a_flag.size() && (v + 1) * a_stride <= io_raw.size(); ++v) {
			if (!a_flag[v])
				continue;
			auto*    raw = &io_raw[v * a_stride];
			const D3 p = a_h.Place(D3(Rule::ReadPosition(raw)));
			Rule::WritePosition(raw, static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z));
			if (!m.Has(3))
				continue;
			auto*    nb = raw + m.At(3);
			const D3 n = Unit(a_h.Turn(Bytes(nb)));
			if (m.Has(4)) {
				auto* tb = raw + m.At(4);
				float bx = 0;
				std::memcpy(&bx, raw + 12, 4);
				const D3 t = a_h.Turn(Bytes(tb)), b = a_h.Turn({ bx, nb[3] / 127.5 - 1.0, tb[3] / 127.5 - 1.0 });
				tb[0] = Byte(t.x), tb[1] = Byte(t.y), tb[2] = Byte(t.z), tb[3] = Byte(b.z);
				nb[3] = Byte(b.y);
				bx = static_cast<float>(std::clamp(b.x, -1.0, 1.0));
				std::memcpy(raw + 12, &bx, 4);
			}
			nb[0] = Byte(n.x), nb[1] = Byte(n.y), nb[2] = Byte(n.z);
		}
	}
}
