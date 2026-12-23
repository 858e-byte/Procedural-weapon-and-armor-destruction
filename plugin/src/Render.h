// Procedural Armor Destruction - per-draw wear data for the Lighting shader (texture slot t121)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace PAD::Render
{
	inline constexpr std::uint32_t kSlot = 121, kNoiseSlot = 120;  // Procedural another mod has 122 to 124
	inline constexpr std::uint32_t kMaxHits = 32;  // 8 up to the 0.20.1, 16 up to the 0.23.0
	inline constexpr std::uint32_t kFloat4s = 3 + 3 * kMaxHits;  // layout: shaders\PAD\Wear.hlsli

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
	void TickUnhooked();  // VR edition: main thread, every frame: the refresh task when the game's drawing is not hooked

	// about once a second the render thread queues this on the main thread (snapshot rebuilt: 3D reloads, unloads)
	void SetRefreshTask(void (*a_task)());
	void RequestRefresh();  // 0.27.8: any thread: the refresh task runs again soon (within a quarter of a second)
}
