// Procedural Armor Destruction, VR edition - reads a VR Address Library and looks for the ids we need. No game in it: tools\address_test
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "VrIds.h"

namespace PAD::Vr
{
	struct Library
	{
		std::string version = "?";
		std::size_t read = 0;
		std::string missing, moved;  // " id id", ready for the log
	};

	inline Library CheckLibrary(std::istream& a_in)
	{
		Library     out;
		std::string line;
		std::getline(a_in, line);  // the names of the columns
		if (std::getline(a_in, line)) {
			out.version = line.substr(line.find(',') + 1);
			while (!out.version.empty() && out.version.back() == '\r')
				out.version.pop_back();
		}
		std::unordered_map<std::uint64_t, std::uint32_t> seen;  // a few ids are longer than 32 bits
		while (std::getline(a_in, line)) {
			char*      end = nullptr;
			const auto id = std::strtoull(line.c_str(), &end, 10);
			if (end != line.c_str() && *end == ',')
				seen.emplace(id, static_cast<std::uint32_t>(std::strtoul(end + 1, nullptr, 16)));
		}
		out.read = seen.size();
		for (auto& [id, offset] : kIds) {
			const auto it = seen.find(id);
			if (it == seen.end())
				out.missing += std::format(" {}", id);
			else if (it->second != offset)
				out.moved += std::format(" {} ({:#x}, was {:#x})", id, it->second, offset);
		}
		return out;
	}
}
