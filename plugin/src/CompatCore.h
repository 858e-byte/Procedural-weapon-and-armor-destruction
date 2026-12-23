// Procedural Armor Destruction - two small rules about other mods, without the game (desk test: tools\compat_test)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string_view>

namespace PAD::Compat
{
	// 0.36.3: a model with HDT-SMP / FSMP physics names its file of physics under this mark (extra data of its root, a name kept in the
	// file as it is). Up to 0.36.2 the mark was looked for on the worn 3D, where the game does not keep it: never found, and
	// bCutPhysicsParts=0 did nothing. The bones FSMP renames prove nothing: it renames those of any armour the skeleton has not
	inline constexpr std::string_view kPhysicsMark = "HDT Skinned Mesh Physics Object";

	inline bool HasPhysicsMark(std::span<const std::uint8_t> a_file)
	{
		return std::ranges::search(a_file, kPhysicsMark, {}, {}, [](char c) { return static_cast<std::uint8_t>(c); }).begin() != a_file.end();
	}

	// whether the loss of a worn piece is counted on the blow. a_ratingFollowed: the game follows our lower armour rating;
	// a_left: the player's numbers are left to Simple Degradation / Equipment Durability System (bLeaveToSimple)
	// 0.36.3: with TrueArmor always: it hardly looks at the rating, and a piece in ruins for us still protected the player as that
	// other mod's own count said (his test: gauntlets destroyed here, 84 there)
	constexpr bool LossOnBlow(bool a_ratingFollowed, bool a_trueArmor, bool a_zonesArmour, bool a_left)
	{
		return a_trueArmor || (!a_left && (a_zonesArmour || !a_ratingFollowed));
	}
}
