// Procedural Armor Destruction - puts the wear code into Lighting.hlsl while Community Shaders compiles it.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::ShaderHook
{
	// At plugin load and again at kPostLoad (Community Shaders may load after us). True once hooked or given up.
	bool Install(bool a_lastTry);
	void LogSummary();
	// 0.17.7: Community Shaders is hooked but compiled nothing with our code (it used its shader cache): no marks show
	bool Installed();  // 0.21.0: Community Shaders is there and draws with our code
	bool CacheKept();
}
