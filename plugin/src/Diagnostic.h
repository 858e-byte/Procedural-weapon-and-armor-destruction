// Procedural Armor Destruction - step 25: the diagnostic report (menu button), for bug reports
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Diagnostic
{
	// writes ProceduralArmorDestructionENB_diagnostic.txt next to the log; returns its path ("" if it failed). Main thread.
	std::string Write();
}
