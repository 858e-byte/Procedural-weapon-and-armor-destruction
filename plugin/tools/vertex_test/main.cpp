// Procedural Armor Destruction - desk test of how the plugin reads and writes skinned vertices (src\Rule.h, the very code
// Cut.cpp compiles), on the raw bytes of real .nif files (export.py). Two checks per part:
//   1. every position read = the one an independent reader (pynifly) gives;
//   2. pushed in by 1 unit and written back, every vertex is 1 unit away and no other byte of it has changed.
// Up to 0.9.0 positions were taken for half floats: both checks fail on every part (--old shows it).
// SPDX-License-Identifier: GPL-3.0-or-later
#define PAD_RULE_STANDALONE
#include "../../src/Rule.h"

#include <cstdio>
#include <fstream>

using namespace PAD::Rule;

int main(int argc, char** argv)
{
	if (argc < 2)
		return 2;
	const bool    old = argc > 2 && std::string_view(argv[2]) == "--old";
	std::ifstream in(argv[1], std::ios::binary);
	char          magic[4]{};
	in.read(magic, 4);
	if (std::string_view(magic, 4) != "PADV")
		return 2;
	auto read = [&](const std::uint8_t* p) {
		if (!old)
			return ReadPosition(p);
		std::uint16_t h[3];
		std::memcpy(h, p, 6);
		return Vec3{ HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2]) };
	};
	auto write = [&](std::uint8_t* p, const Vec3& v) {
		if (!old)
			return WritePosition(p, v.x, v.y, v.z);
		const std::uint16_t h[3]{ FloatToHalf(v.x), FloatToHalf(v.y), FloatToHalf(v.z) };
		std::memcpy(p, h, 6);
	};
	std::size_t parts = 0, verts = 0, badRead = 0, badWrite = 0;
	while (in.peek() != EOF) {
		std::uint32_t stride = 0, n = 0;
		std::uint64_t desc = 0;
		in.read(reinterpret_cast<char*>(&stride), 4);
		in.read(reinterpret_cast<char*>(&desc), 8);
		in.read(reinterpret_cast<char*>(&n), 4);
		std::vector<std::uint8_t> raw(static_cast<std::size_t>(stride) * n);
		std::vector<Vec3>         ref(n);
		in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
		in.read(reinterpret_cast<char*>(ref.data()), static_cast<std::streamsize>(n * sizeof(Vec3)));
		if (!in) {
			std::printf("read error\n");
			return 1;
		}
		const std::uint32_t posAt = (desc >> 2) & 0x3C;  // as VertexDesc::GetAttributeOffset(VA_POSITION)
		const auto          before = raw;
		bool                r = true, w = true;
		for (std::uint32_t v = 0; v < n; ++v) {
			std::uint8_t* vx = raw.data() + static_cast<std::size_t>(v) * stride;
			Vec3          p = read(vx + posAt);
			r = r && IsSanePosition(p) && p.GetSquaredDistance(ref[v]) < 1e-4f;
			p.z -= 1.0f;
			write(vx + posAt, p);
			const Vec3  now = ReadPosition(vx + posAt);  // what the graphics card will draw
			const float d = std::sqrt(now.GetSquaredDistance(ref[v]));
			w = w && std::fabs(d - 1.0f) < 0.01f;
			const std::uint8_t* was = before.data() + static_cast<std::size_t>(v) * stride;
			w = w && std::memcmp(vx, was, posAt) == 0 && std::memcmp(vx + posAt + 12, was + posAt + 12, stride - posAt - 12) == 0;
		}
		++parts;
		verts += n;
		badRead += !r;
		badWrite += !w;
	}
	// half floats: there and back, every one of them, and values just under a power of two (the lost carry of 10/12)
	std::size_t halves = 0;
	for (std::uint32_t h = 0; h < 0x7C00; ++h)
		halves += FloatToHalf(HalfToFloat(static_cast<std::uint16_t>(h))) != h;
	for (float f : { 0.49999f, 0.99999f, 0.249995f, 1.9999f, 0.12499f })
		halves += std::fabs(HalfToFloat(FloatToHalf(f)) - f) > 0.001f;
	std::printf("half floats wrong: %zu\n", halves);
	const bool names = IsCollisionName("collision") && IsCollisionName("belt col") && IsCollisionName("_fuse00_kitsune_col_jacket") &&
	                   IsCollisionName("bagcol") && IsCollisionName("proxy") && IsCollisionName("virtualground") && !IsCollisionName("collar") && !IsCollisionName("color_01") && !IsCollisionName("cuirass") && !IsCollisionName("");
	std::printf("%zu parts, %zu vertices: wrongly read %zu, wrongly written %zu; collision names %s\n", parts, verts, badRead, badWrite, names ? "ok" : "WRONG");
	const bool ok = halves == 0 && parts > 0 && badRead == 0 && badWrite == 0 && names;
	std::printf(ok ? "ALL OK\n" : "FAILED\n");
	return ok ? 0 : 1;
}
