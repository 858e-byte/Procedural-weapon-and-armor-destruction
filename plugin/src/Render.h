// Procedural Armor Destruction - per-draw wear data for the Lighting shader (texture slot t121)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Render
{
	inline constexpr std::uint32_t kSlot = 121;
	inline constexpr std::uint32_t kMaxHits = 8;
	inline constexpr std::uint32_t kFloat4s = 2 + 2 * kMaxHits;

	using WearData = std::array<float, 4 * kFloat4s>;

	// what the render thread reads: geometry -> its data. Built on the main thread, swapped whole.
	struct Snapshot
	{
		std::unordered_map<const RE::BSGeometry*, WearData> map;
		std::vector<RE::NiPointer<RE::BSGeometry>>          keep;  // a listed geometry is never freed and its address reused
	};

	void Publish(std::shared_ptr<const Snapshot> a_snapshot);
	void InstallHooks();
	void LogStats();

	// about once a second the render thread queues this on the main thread (snapshot rebuilt: 3D reloads, unloads)
	void SetRefreshTask(void (*a_task)());
}
