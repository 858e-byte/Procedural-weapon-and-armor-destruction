// Procedural Armor Destruction - the material map of whole pieces (src\Material.h), for the pictures of preview.py
// Usage: material <in.padm> <out.padv>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Lab.h"

int main(int argc, char** argv)
{
	if (argc < 3)
		return 2;
	std::ofstream out(argv[2], std::ios::binary);
	auto          put = [&](const auto& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
	for (auto& p : Lab::Read(argv[1])) {
		std::printf("%s [%s]\n", p.path.substr(p.path.size() > 48 ? p.path.size() - 48 : 0).c_str(), p.kind.c_str());
		put(static_cast<std::uint32_t>(p.shapes.size()));
		for (auto& s : p.shapes) {
			std::vector<PAD::Material::Feature> f;
			const auto                          t0 = std::chrono::steady_clock::now();
			const auto                          m = s.skin ? std::vector<std::uint8_t>(s.tris.size(), 255) : Lab::Materials(p, s, &f);
			const double                        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
			put(static_cast<std::uint32_t>(s.Count()));
			for (auto& v : s.Positions())
				put(v);
			put(static_cast<std::uint32_t>(s.tris.size()));
			out.write(reinterpret_cast<const char*>(s.tris.data()), static_cast<std::streamsize>(s.tris.size()) * 6);
			out.write(reinterpret_cast<const char*>(m.data()), static_cast<std::streamsize>(m.size()));
			if (s.skin)
				continue;
			std::printf("  %-20.20s %5zu tris %5.1f ms %s%s%s:", s.name.c_str(), s.tris.size(), ms, Lab::Texture(s.files[0]) ? "c" : "-", Lab::Texture(s.files[1]) ? "n" : "-",
				Lab::Texture(s.files[2]) ? "m" : "-");
			for (int k = 0; k < PAD::Material::kKinds; ++k)
				if (const auto n = std::ranges::count(m, static_cast<std::uint8_t>(k)))
					std::printf(" %s %.0f%%", PAD::Material::kNames[k], 100.0 * static_cast<double>(n) / static_cast<double>(m.size()));
			std::printf("\n");
		}
	}
}
