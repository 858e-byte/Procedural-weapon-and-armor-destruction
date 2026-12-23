// Procedural Armor Destruction - ProceduralArmorDestructionENB.dll
// Copyright (C) 2026 nozarashi001
// Licensed under the GNU General Public License, version 3 or (at your option) any later version.
// This program comes WITHOUT ANY WARRANTY. See LICENSE.txt or <https://www.gnu.org/licenses/>.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#pragma warning(push)
#include <RE/Skyrim.h>
#include <REL/Relocation.h>
#include <SKSE/SKSE.h>
#pragma warning(pop)

#include <Windows.h>
#include <d3d11.h>
#include <d3dcommon.h>

#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

using namespace std::literals;
namespace logger = SKSE::log;
