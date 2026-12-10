// Procedural Armor Destruction - desk test of src\Dds.h: decodes the files of a list and writes the pixels, for check.py to
// compare with a trusted decoder. Usage: dds_test <list.txt> <out.bin> <size>
// SPDX-License-Identifier: GPL-3.0-or-later
#include <cmath>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "../../src/Dds.h"

int main(int argc, char** argv)
{
	if (argc < 4)
		return 2;
	std::ifstream list(argv[1]);
	std::ofstream out(argv[2], std::ios::binary);
	std::string   path;
	double        worst = 0.0, total = 0.0;
	int           n = 0;
	while (std::getline(list, path)) {
		std::ifstream             f(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
		std::vector<std::uint8_t> b{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
		PAD::Dds::Image           im;
		const auto                t0 = std::chrono::steady_clock::now();
		const char*               why = PAD::Dds::Decode(b, std::atoi(argv[3]), im);
		const double              ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
		worst = (std::max)(worst, ms);
		total += ms;
		++n;
		const std::int32_t head[2]{ why ? 0 : im.w, why ? 0 : im.h };
		out.write(reinterpret_cast<const char*>(head), 8);
		if (!why)
			out.write(reinterpret_cast<const char*>(im.rgba.data()), static_cast<std::streamsize>(im.rgba.size()));
	}
	std::printf("%d files, mean %.2f ms, worst %.2f ms\n", n, total / (n ? n : 1), worst);
}
