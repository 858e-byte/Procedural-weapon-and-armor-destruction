// Procedural Armor Destruction - local damage worked out away from the game's main thread (0.10.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LocalCore.h"

namespace PAD::Local
{
	// works a_ask out on our own thread (one piece after the other), then runs a_done on the main thread; null: it failed.
	// The thread only touches what a_ask holds: copies, nothing of the game's but its file reader (textures).
	void Submit(Ask a_ask, std::function<void(std::shared_ptr<Answer>, double a_ms)> a_done);
	// 0.26.0 (idea 22): pieces waiting for the thread now, and the longest wait since the last call, in ms (for the log)
	std::size_t Waiting();
	double      LongestWait();
}
