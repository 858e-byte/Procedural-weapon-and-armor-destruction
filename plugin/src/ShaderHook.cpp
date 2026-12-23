// Procedural Armor Destruction, ENB edition - no code of ours goes into any shader: Render.cpp draws the marks into the textures
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The other files ask this whether the marks are drawn (then no vertex colours and no copied materials: Cut.cpp). Kept under the same name
// so that they stay the same files in both editions.
#include "ShaderHook.h"

#include "Render.h"
#include "Settings.h"

namespace PAD::ShaderHook
{
	bool Install(bool) { return true; }
	bool Installed() { return Settings::Get().shaderInject && !Render::Failed(); }
	bool CacheKept() { return false; }
	void LogSummary() { logger::info("marks: {}", Installed() ? "drawn into copies of the pieces' textures" : "off (vertex colours instead, where the mesh takes them)"); }
}
