// Procedural Armor Destruction - reads one section of a language file (0.29.4), without the game, so the tools can test it
// Replaces GetPrivateProfileSectionA, which missed a section written on the first line of a UTF-8 file with a byte order mark,
// and turned a UTF-16 file into the system's code page (Chinese, Cyrillic... lost). Here:
//   - UTF-8 with or without its mark, UTF-16 (little or big endian, with its mark) turned into UTF-8;
//   - "[Section]" found whatever its case; lines "key=value", spaces around the key and at the line's ends dropped;
//   - lines starting with ; or # are comments; a value in quotes keeps its spaces (the quotes go).
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PAD::TextFile
{
	namespace detail
	{
		inline std::string FromUtf16(const std::string& a_bytes, bool a_bigEndian)
		{
			std::wstring w;
			w.reserve(a_bytes.size() / 2);
			for (std::size_t i = 0; i + 1 < a_bytes.size(); i += 2) {
				const auto lo = static_cast<unsigned char>(a_bytes[a_bigEndian ? i + 1 : i]);
				const auto hi = static_cast<unsigned char>(a_bytes[a_bigEndian ? i : i + 1]);
				w.push_back(static_cast<wchar_t>(lo | (hi << 8)));
			}
			if (w.empty())
				return {};
			const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
			std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
			if (n > 0)
				WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
			return out;
		}

		inline std::string_view Trim(std::string_view a_s)
		{
			while (!a_s.empty() && (a_s.front() == ' ' || a_s.front() == '\t' || a_s.front() == '\r'))
				a_s.remove_prefix(1);
			while (!a_s.empty() && (a_s.back() == ' ' || a_s.back() == '\t' || a_s.back() == '\r'))
				a_s.remove_suffix(1);
			return a_s;
		}

		inline bool SameNoCase(std::string_view a, std::string_view b)
		{
			return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
				return (x >= 'a' && x <= 'z' ? x - 32 : x) == (y >= 'a' && y <= 'z' ? y - 32 : y);
			});
		}
	}

	// the whole file as UTF-8 (empty if it cannot be read)
	inline std::string ReadUtf8(const std::string& a_path)
	{
		std::ifstream f(a_path, std::ios::binary);
		if (!f)
			return {};
		std::string b((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
		if (b.size() >= 2 && static_cast<unsigned char>(b[0]) == 0xFF && static_cast<unsigned char>(b[1]) == 0xFE)
			return detail::FromUtf16(b.substr(2), false);
		if (b.size() >= 2 && static_cast<unsigned char>(b[0]) == 0xFE && static_cast<unsigned char>(b[1]) == 0xFF)
			return detail::FromUtf16(b.substr(2), true);
		if (b.size() >= 3 && static_cast<unsigned char>(b[0]) == 0xEF && static_cast<unsigned char>(b[1]) == 0xBB && static_cast<unsigned char>(b[2]) == 0xBF)
			b.erase(0, 3);
		return b;
	}

	// the "key=value" lines of [a_section], in the file's order; o_found: whether the section is there at all
	inline std::vector<std::pair<std::string, std::string>> Section(const std::string& a_path, std::string_view a_section, bool* o_found = nullptr)
	{
		std::vector<std::pair<std::string, std::string>> out;
		const std::string                                 text = ReadUtf8(a_path);
		bool                                              in = false, found = false;
		std::size_t                                       pos = 0;
		while (pos < text.size()) {
			std::size_t end = text.find('\n', pos);
			if (end == std::string::npos)
				end = text.size();
			const std::string_view line = detail::Trim(std::string_view(text).substr(pos, end - pos));
			pos = end + 1;
			if (line.empty() || line.front() == ';' || line.front() == '#')
				continue;
			if (line.front() == '[') {
				const auto close = line.find(']');
				in = close != std::string_view::npos && detail::SameNoCase(detail::Trim(line.substr(1, close - 1)), a_section);
				found = found || in;
				continue;
			}
			if (!in)
				continue;
			const auto eq = line.find('=');
			if (eq == std::string_view::npos)
				continue;
			std::string key(detail::Trim(line.substr(0, eq)));
			std::string value(line.substr(eq + 1));
			if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
				value = value.substr(1, value.size() - 2);  // quoted: keeps its spaces
			if (!key.empty())
				out.emplace_back(std::move(key), std::move(value));
		}
		if (o_found)
			*o_found = found;
		return out;
	}
}
