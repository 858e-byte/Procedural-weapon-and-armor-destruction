// Procedural Armor Destruction - what the log needs to read a test without asking (0.26.0, idea 22)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Watch.h"

#include "Cut.h"
#include "Local.h"
#include "Settings.h"

namespace PAD::Watch
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using namespace std::chrono_literals;

		// ---- settings: a change is written once it has stayed one second (a slider being dragged writes nothing)
		struct Was
		{
			std::string name;  // "[Section] key"
			double      value = 0.0;
			bool        isFloat = false;
		};
		std::vector<Was>    g_was;   // as last written
		std::vector<double> g_seen;  // as last looked at
		Clock::time_point   g_lastMove;
		Clock::time_point   g_lastLook;

		double Value(const Settings::Entry& e)
		{
			switch (e.type) {
			case Settings::Type::kBool:
				return *static_cast<bool*>(e.ptr) ? 1.0 : 0.0;
			case Settings::Type::kFloat:
				return *static_cast<float*>(e.ptr);
			default:
				return *static_cast<int*>(e.ptr);
			}
		}
		std::string Text(double a_v, bool a_float) { return a_float ? std::format("{:.2f}", a_v) : std::format("{}", static_cast<long long>(std::llround(a_v))); }

		void Settings_(Clock::time_point a_now)
		{
			if (a_now - g_lastLook < 250ms)
				return;
			g_lastLook = a_now;
			const auto table = Settings::Get().Table();
			if (g_was.size() != table.size()) {  // the first time: what the INI gave
				g_was.clear(), g_seen.clear();
				for (auto& e : table) {
					g_was.push_back({ std::format("[{}] {}", e.section, e.key), Value(e), e.type == Settings::Type::kFloat });
					g_seen.push_back(Value(e));
				}
				return;
			}
			bool differs = false;
			for (std::size_t i = 0; i < table.size(); ++i) {
				const double v = Value(table[i]);
				if (v != g_seen[i])
					g_seen[i] = v, g_lastMove = a_now;
				differs = differs || v != g_was[i].value;
			}
			if (!differs || a_now - g_lastMove < 1s)
				return;
			for (std::size_t i = 0; i < table.size(); ++i)
				if (g_seen[i] != g_was[i].value) {
					logger::info("setting: {} {} -> {}", g_was[i].name, Text(g_was[i].value, g_was[i].isFloat), Text(g_seen[i], g_was[i].isFloat));
					g_was[i].value = g_seen[i];
				}
		}

		// ---- frames per second, every 30 s of a fight
		Clock::time_point g_last;          // the last frame
		Clock::time_point g_secondFrom;    // the second being counted
		int               g_secondFrames = 0;
		double            g_seconds = 0.0;  // of fight counted in this window
		long long         g_frames = 0;
		int               g_lowest = 0;     // frames in the worst whole second
		int               g_mostCut = 0;    // enemies cut at once, at the most
		std::size_t       g_mostWaiting = 0;
		bool              g_fighting = false;
		bool              g_strained = false;  // 0.27.9
		constexpr int     kStrainBelow = 45, kStrainEnds = 52;

		void Strain(bool a_on, int a_frames)
		{
			if (a_on == g_strained)
				return;
			g_strained = a_on;
			logger::info("strain: {} frames in the last second - {}", a_frames,
				a_on ? "less detail on the enemies, and at most 3 of them cut at once" : "back to full detail");
		}

		void Write(const char* a_why)
		{
			if (g_seconds < 5.0 || g_frames == 0)
				return;
			const auto& s = Settings::Get();
			static constexpr const char* kWho[]{ "the player only", "followers too", "everyone" };
			logger::info("fps: {} {:.0f} s of fight: {:.0f} on average, {} in the worst second; enemies cut at once {} at most (limit {}), wear: {}; pieces waiting to be worked "
						 "out {} at most, the longest waited {:.0f} ms",
				a_why, g_seconds, static_cast<double>(g_frames) / g_seconds, g_lowest, g_mostCut, s.maxCutActors, kWho[std::clamp(s.who, 0, 2)], g_mostWaiting,
				Local::LongestWait());
		}
		void Reset()
		{
			g_seconds = 0.0, g_frames = 0, g_lowest = 0, g_mostCut = 0, g_mostWaiting = 0;
		}

		// ENB 0.1.2: the same outside a fight, once a minute
		double    g_calmSeconds = 0.0;
		long long g_calmFrames = 0;
		void Calm(double a_dt)
		{
			if (auto* ui = RE::UI::GetSingleton(); a_dt <= 0.0 || a_dt > 0.5 || !ui || ui->GameIsPaused())
				return;
			g_calmSeconds += a_dt;
			if (++g_calmFrames; g_calmSeconds < 60.0)
				return;
			if (Settings::Get().debugLog)
				logger::info("fps: last {:.0f} s outside a fight: {:.0f} on average", g_calmSeconds, static_cast<double>(g_calmFrames) / g_calmSeconds);
			g_calmSeconds = 0.0, g_calmFrames = 0;
		}

		void Frames(Clock::time_point a_now)
		{
			auto player = RE::PlayerCharacter::GetSingleton();
			const bool fighting = player && player->IsInCombat();
			const double dt = std::chrono::duration<double>(a_now - g_last).count();
			g_last = a_now;
			if (fighting != g_fighting) {
				if (!fighting) {
					Write("end of a fight,");
					Strain(false, 0);
				}
				Reset();
				g_fighting = fighting;
				g_secondFrom = a_now;
				g_secondFrames = 0;
				return;
			}
			if (!fighting)
				Calm(dt);
			if (!fighting || dt <= 0.0 || dt > 0.5)  // a menu, a loading screen: not counted
				return;
			g_seconds += dt;
			++g_frames;
			++g_secondFrames;
			if (a_now - g_secondFrom >= 1s) {
				if (g_lowest == 0 || g_secondFrames < g_lowest)
					g_lowest = g_secondFrames;
				if (Settings::Get().easeUnderLoad && g_secondFrames < kStrainBelow)
					Strain(true, g_secondFrames);
				else if (!Settings::Get().easeUnderLoad || g_secondFrames >= kStrainEnds)
					Strain(false, g_secondFrames);
				g_secondFrom = a_now;
				g_secondFrames = 0;
				g_mostCut = (std::max)(g_mostCut, static_cast<int>(Cut::ActorsCut()));
				g_mostWaiting = (std::max)(g_mostWaiting, Local::Waiting());
			}
			if (g_seconds >= 30.0) {
				Write("last");
				Reset();
			}
		}
	}

	bool Strained() { return g_strained; }

	void Tick()
	{
		const auto now = Clock::now();
		Settings_(now);
		Frames(now);
	}
}
