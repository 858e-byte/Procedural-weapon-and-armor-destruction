// Procedural Armor Destruction - a worn piece's enchantment gives less (0.18.0, trial: [Enchanted] bFades)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::EnchantFade
{
	// main thread, about once a second: the player's and followers' worn enchantments follow the wear of their piece. With the
	// option off: what had faded is given back, then nothing is done
	void Tick();
}
