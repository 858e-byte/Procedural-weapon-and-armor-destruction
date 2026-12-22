// Procedural Armor Destruction - desk test: injects the wear code into a Lighting.hlsl and writes the result.
// Usage: inject_test <Lighting.hlsl in> <Lighting.hlsl out>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/InjectCore.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

int main(int argc, char** argv)
{
	if (argc < 3) {
		std::printf("usage: inject_test <in> <out>\n");
		return 2;
	}
	std::ifstream     in(argv[1], std::ios::binary);
	const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	// 0.29.2: as ShaderHook.cpp Prepare: Community Shaders Lite switches Linear Lighting in game
	std::ifstream color(std::filesystem::path(argv[1]).parent_path() / "Common" / "Color.hlsli", std::ios::binary);
	const std::string colorText{ std::istreambuf_iterator<char>(color), std::istreambuf_iterator<char>() };
	auto              r = PAD::Inject::Run(src, PAD::Inject::ColourOf(colorText));
	std::printf("form: %s\n", r.form.c_str());
	if (!r.injected) {
		std::printf("NOT injected: %s\n", r.note.c_str());
		return 1;
	}
	std::ofstream out(argv[2], std::ios::binary);
	out << r.text;
	std::printf("injected, %zu -> %zu bytes\n", src.size(), r.text.size());
	return 0;
}
