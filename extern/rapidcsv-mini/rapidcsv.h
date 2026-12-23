// Procedural Armor Destruction, VR edition - reads the VR Address Library (version-1-4-15-0.csv) for CommonLibSSE-NG.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// NOT the rapidcsv library: only the four things src/REL/IDDB.cpp asks of it, under the same names (the package is not on this machine
// and nothing is downloaded without asking). Plain "a,b" lines, the first one being the names of the columns, as rapidcsv counts them.
// tools\address_test reads the real file with it.
#pragma once

#include <charconv>
#include <cstddef>
#include <fstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace rapidcsv
{
	class Document
	{
	public:
		explicit Document(const std::string& a_path)
		{
			std::ifstream in(a_path, std::ios::binary);
			std::string   line;
			bool          names = true;
			while (std::getline(in, line)) {
				while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
					line.pop_back();
				if (line.empty())
					continue;
				if (!names)
					_rows.push_back(line);
				names = false;
			}
		}

		std::size_t GetRowCount() const { return _rows.size(); }

		template <class T>
		T GetCell(std::size_t a_column, std::size_t a_row) const
		{
			const std::string& row = _rows.at(a_row);
			std::size_t        from = 0;
			for (; a_column; --a_column) {
				from = row.find(',', from);
				if (from == std::string::npos)
					throw std::out_of_range("no such column: " + row);
				++from;
			}
			const std::string cell = row.substr(from, row.find(',', from) - from);
			if constexpr (std::is_same_v<T, std::string>) {
				return cell;
			} else {
				T          n{};
				const auto r = std::from_chars(cell.data(), cell.data() + cell.size(), n);
				if (r.ec != std::errc{} || r.ptr != cell.data() + cell.size())
					throw std::invalid_argument("not a number: " + row);
				return n;
			}
		}

	private:
		std::vector<std::string> _rows;
	};
}
