// Procedural Armor Destruction - desk test of src\SaveFormat.h (the co-save reader the plugin uses): saves of every
// version written byte for byte as the plugin writes them, then read back, plus damaged ones.
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <set>

#include "../../src/SaveFormat.h"

using namespace PAD::SaveFormat;

namespace
{
	struct Bytes
	{
		std::vector<std::uint8_t> b;
		template <class T>
		void Put(const T& v)
		{
			auto p = reinterpret_cast<const std::uint8_t*>(&v);
			b.insert(b.end(), p, p + sizeof(T));
		}
		void PutMark(const char* bone, float s, float r)
		{
			const auto len = static_cast<std::uint16_t>(std::strlen(bone));
			Put(len);
			b.insert(b.end(), bone, bone + len);
			const float f[8]{ 1, 2, 3, 0, 0, -1, s, r };
			Put(f);
		}
	};

	struct Reader
	{
		const std::vector<std::uint8_t>& b;
		std::size_t                      at = 0;
		std::set<std::uint32_t>          gone;  // forms whose plugin was removed
		std::uint32_t                    Read(void* a_out, std::uint32_t a_len)
		{
			const std::size_t n = (std::min)(static_cast<std::size_t>(a_len), b.size() - at);
			std::memcpy(a_out, b.data() + at, n);
			at += n;
			return static_cast<std::uint32_t>(n);
		}
		bool Resolve(std::uint32_t a_in, std::uint32_t& a_out)
		{
			if (gone.contains(a_in))
				return false;
			a_out = a_in ^ 0x01000000u;  // a load order change
			return true;
		}
	};

	// a v4 save of a_n pieces, each with 2 dents, 1 tear, 1 chip
	Bytes V4(std::uint32_t a_n, bool a_badValues = false)
	{
		Bytes w;
		w.Put(a_n);
		for (std::uint32_t k = 0; k < a_n; ++k) {
			SavedV3 e{ 0x14u + k, 0x1000u + k, 0.5f, 0.0f, 3.0f, { 10, 20, 0, 0, 0, 0, 0, 0 }, 0b11u, 0u, 40.0f, 0u };
			if (a_badValues) {
				e.damage = std::numeric_limits<float>::quiet_NaN();
				e.wear = 7.0f;
				e.broken = 0xFFFF;
				e.zoneDamage[3] = -5.0f;
			}
			w.Put(e);
			w.Put(std::uint32_t{ 2 });
			w.PutMark("NPC L UpperArm [LUar]", 1.0f, 5.0f);
			w.PutMark("NPC Spine2 [Spn2]", a_badValues ? 99.0f : 0.5f, 5.0f);
			w.Put(std::uint32_t{ 1 });
			w.PutMark("NPC Pelvis [Pelv]", 1.0f, 3.5f);
			w.Put(std::uint32_t{ 1 });
			w.PutMark("NPC Head [Head]", 1.0f, 6.0f);
		}
		return w;
	}

	int fails = 0;
	void Check(const char* a_name, bool a_ok, const std::string& a_detail = "")
	{
		std::printf("%-58s %s %s\n", a_name, a_ok ? "OK  " : "FAIL", a_detail.c_str());
		fails += a_ok ? 0 : 1;
	}
}

int main()
{
	{  // v4, intact
		auto   w = V4(3);
		Reader r{ w.b };
		auto   res = ReadRecord(r, 4);
		bool   ok = res.entries.size() == 3 && !res.truncated && r.at == w.b.size();
		for (auto& e : res.entries)
			ok = ok && e.lists[0].size() == 2 && e.lists[1].size() == 1 && e.lists[2].size() == 1 && e.lists[0][0].bone == "NPC L UpperArm [LUar]" &&
			     e.fields.damage == 40.0f && e.fields.actor == ((0x14u + (&e - &res.entries[0])) ^ 0x01000000u);
		Check("v4: 3 pieces read back, forms moved, all bytes used", ok);
	}
	{  // v4, the 1st piece's plugin was removed: the 2nd and 3rd must still be right (the 0.7.7 bug)
		auto   w = V4(3);
		Reader r{ w.b };
		r.gone.insert(0x14u);
		auto res = ReadRecord(r, 4);
		bool ok = res.entries.size() == 2 && res.lost == 1 && !res.truncated && r.at == w.b.size() && res.entries[0].lists[0].size() == 2 &&
		          res.entries[1].fields.armor == (0x1002u ^ 0x01000000u);
		Check("v4: first piece's mod removed -> the others intact", ok, "lost " + std::to_string(res.lost));
	}
	{  // v4 cut in the middle of a mark list
		auto w = V4(3);
		w.b.resize(w.b.size() - 30);
		Reader r{ w.b };
		auto   res = ReadRecord(r, 4);
		Check("v4 cut short: stops cleanly, the whole pieces kept", res.truncated && res.entries.size() == 2, res.reason);
	}
	{  // absurd values
		auto   w = V4(1, true);
		Reader r{ w.b };
		auto   res = ReadRecord(r, 4);
		bool   ok = res.entries.size() == 1 && res.clamped >= 5;
		if (ok) {
			auto& f = res.entries[0].fields;
			ok = f.damage == 0.0f && f.wear == 1.0f && f.broken == 0x3FFu /* 0.17.0: bits 8-9 = a split helmet */ && f.zoneDamage[3] == 0.0f && res.entries[0].lists[0][1].f[6] == 4.0f;
		}
		Check("v4 with NaN / out-of-range values: brought within bounds", ok, "clamped " + std::to_string(res.clamped));
	}
	{  // v1 and v2 (0.3, 0.4 saves)
		Bytes w1;
		w1.Put(std::uint32_t{ 1 });
		w1.Put(SavedV1{ 0x14, 0x2000, 0.3f, 0.0f, 1.0f, { 60, 0 }, 1u });
		Reader r1{ w1.b };
		auto   a = ReadRecord(r1, 1);
		Bytes  w2;
		w2.Put(std::uint32_t{ 1 });
		w2.Put(SavedV2{ 0x14, 0x2000, 0.3f, 0.0f, 1.0f, { 60, 100 }, 3u, 100.0f, 1u });
		Reader r2{ w2.b };
		auto   b = ReadRecord(r2, 2);
		Check("v1 (0.3) and v2 (0.4) saves read", a.entries.size() == 1 && a.entries[0].fields.zoneDamage[0] == 60.0f && b.entries.size() == 1 &&
		                                               b.entries[0].fields.destroyed == 1 && b.entries[0].fields.damage == 100.0f);
	}
	{  // 0.17.0: a piece in ruins is saved as destroyed = 2 (still worn); anything else not 0 stays "destroyed"
		Bytes w;
		w.Put(std::uint32_t{ 2 });
		for (std::uint32_t k = 0; k < 2; ++k) {
			w.Put(SavedV3{ 0x14u + k, 0x5000, 0.2f, 0.0f, 2.0f, {}, 0xFFu, 0u, 100.0f, k == 0 ? 2u : 7u });
			for (int l = 0; l < 4; ++l)
				w.Put(std::uint32_t{ 0 });
		}
		Reader r{ w.b };
		auto   res = ReadRecord(r, 5);
		Check("0.17.0 in ruins (destroyed = 2) read back; another value = destroyed", res.entries.size() == 2 && res.entries[0].fields.destroyed == 2u &&
		                                                                          res.entries[1].fields.destroyed == 1u && r.at == w.b.size());
	}
	{  // v3 (0.6: dents only)
		Bytes w;
		w.Put(std::uint32_t{ 1 });
		w.Put(SavedV3{ 0x14, 0x3000, 0.2f, 1.0f, 2.0f, {}, 0u, 0u, 55.0f, 0u });
		w.Put(std::uint32_t{ 1 });
		w.PutMark("NPC R Thigh [RThg]", 1.0f, 5.0f);
		Reader r{ w.b };
		auto   res = ReadRecord(r, 3);
		Check("v3 (0.6) save: dents read, no tears/chips expected", res.entries.size() == 1 && res.entries[0].lists[0].size() == 1 && r.at == w.b.size());
	}
	{  // v5 (0.10.0): + every blow, whose energy may be high
		Bytes w;
		w.Put(std::uint32_t{ 2 });
		for (std::uint32_t k = 0; k < 2; ++k) {
			w.Put(SavedV3{ 0x14u + k, 0x4000, 0.2f, 0.0f, 2.0f, {}, 0u, 0u, 30.0f, 0u });
			for (int l = 0; l < 3; ++l)
				w.Put(std::uint32_t{ 0 });
			w.Put(std::uint32_t{ 2 });
			w.PutMark("NPC Spine2 [Spn2]", 12.5f, 3.0f);
			w.PutMark("NPC Spine1 [Spn1]", 1e9f, 2.0f);
		}
		Reader r{ w.b };
		auto   res = ReadRecord(r, 5);
		bool   ok = res.entries.size() == 2 && r.at == w.b.size() && res.clamped == 2;
		for (auto& e : res.entries)
			ok = ok && e.lists[3].size() == 2 && e.lists[0].empty() && e.lists[3][0].f[6] == 12.5f && e.lists[3][0].f[7] == 3.0f && e.lists[3][1].f[6] == 100.0f;
		Check("v5 (0.10) save: the blows read back, their force bounded", ok);
	}
	{  // v6 (0.18.0): + the rust, after the lists
		Bytes w;
		w.Put(std::uint32_t{ 3 });
		for (std::uint32_t k = 0; k < 3; ++k) {
			w.Put(SavedV3{ 0x14u + k, 0x6000, 0.2f, 0.0f, 2.0f, {}, 0u, 0u, 30.0f, 0u });
			for (int l = 0; l < 3; ++l)
				w.Put(std::uint32_t{ 0 });
			w.Put(std::uint32_t{ 1 });
			w.PutMark("NPC Spine2 [Spn2]", 2.0f, 3.0f);
			w.Put(k == 1 ? 9.0f : 0.25f);
		}
		Reader r{ w.b };
		r.gone.insert(0x14u);  // the first one's owner is gone: the others still read from the right place
		auto res = ReadRecord(r, 6);
		Check("v6 (0.18) save: rust read back, bounded, the others intact", res.entries.size() == 2 && r.at == w.b.size() && res.entries[0].rust == 1.0f &&
		                                                                     res.entries[1].rust == 0.25f && res.entries[1].lists[3].size() == 1 && res.clamped == 1);
		w.b.resize(w.b.size() - 2);
		Reader r2{ w.b };
		auto   cut = ReadRecord(r2, 6);
		Check("v6 cut in the last rust: the whole pieces kept", cut.truncated && cut.entries.size() == 2);
	}
	{  // v7 (0.20.0): + the copy's number, whose owner may have moved in the load order
		Bytes w;
		w.Put(std::uint32_t{ 3 });
		for (std::uint32_t k = 0; k < 3; ++k) {
			w.Put(SavedV3{ 0x14u, 0x7000 + k, 0.2f, 0.0f, 2.0f, {}, 0u, 0u, 30.0f, 0u });
			for (int l = 0; l < 4; ++l)
				w.Put(std::uint32_t{ 0 });
			w.Put(0.5f);
			w.Put(std::uint32_t{ 0x99u + k });
			w.Put(k == 2 ? std::uint32_t{ 70000 } : std::uint32_t{ 12 + k });
		}
		Reader r{ w.b };
		r.gone.insert(0x9Au);  // the second copy's number came from someone who is gone: the state stays, without a number
		auto res = ReadRecord(r, 7);
		Check("v7 (0.20) save: the copies' numbers", res.entries.size() == 3 && r.at == w.b.size() && res.entries[0].copyBase == (0x99u ^ 0x01000000u) && res.entries[0].copyNumber == 12 &&
		                                                 res.entries[1].copyNumber == 0 && res.entries[2].copyNumber == 0 && res.entries[2].rust == 0.5f);
	}
	{  // unknown version, empty, absurd count
		Bytes  w;
		w.Put(std::uint32_t{ 4000000000u });
		Reader r{ w.b };
		auto   res = ReadRecord(r, 4);
		Bytes  e;
		Reader re{ e.b };
		auto   res2 = ReadRecord(re, 4);
		Reader rv{ e.b };
		auto   res3 = ReadRecord(rv, 9);
		Check("absurd count / empty record / unknown version: refused, no crash", res.truncated && res2.truncated && res3.entries.empty(),
			std::string(res.reason) + " / " + res2.reason + " / " + res3.reason);
	}
	std::printf(fails ? "%d FAILED\n" : "ALL OK\n", fails);
	return fails;
}
