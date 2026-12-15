// Procedural Armor Destruction - local damage worked out away from the game's main thread (0.10.0)
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Local.h"

#include <condition_variable>
#include <fstream>
#include <thread>

namespace PAD::Local
{
	namespace
	{
		struct Job
		{
			Ask                                                  ask;
			std::function<void(std::shared_ptr<Answer>, double)> done;
			std::chrono::steady_clock::time_point                 asked;  // 0.26.0: how long it waited, for the log
		};
		std::mutex              g_lock;
		std::condition_variable g_wake;
		std::deque<Job>         g_jobs;
		double                  g_longest = 0.0;  // 0.26.0: the longest wait since LongestWait() was last asked, in ms

		// a file of Data or of an archive, through the game's own reader
		std::vector<std::uint8_t> ReadGameFile(const std::string& a_path)
		{
			std::vector<std::uint8_t>    out;
			RE::BSResourceNiBinaryStream file(a_path);
			if (!file.good() || !file.stream)
				return out;
			const std::uint32_t size = file.stream->totalSize;
			if (size < 128 || size > 256u * 1024 * 1024)
				return out;
			out.resize(size);
			if (!file.read(out.data(), size))
				out.clear();
			return out;
		}

		const std::vector<Material::Fix>& Fixes()
		{
			static const auto fixes = []() {
				std::ifstream     f("Data\\SKSE\\Plugins\\ProceduralArmorDestruction_Materials.ini", std::ios::binary);
				const std::string text{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
				auto              out = Material::ReadFixes(text);
				logger::info("materials: {} correction(s) by hand", out.size());
				return out;
			}();
			return fixes;
		}

		// 0.27.1 (his log of the 0.27.0: the fights with a second under 30 frames had 6.7 s of this work in their 30 s, the others 4.0): the lowest
		// priority, the game's threads first; a mark comes a little later
		void Quiet() { ::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_LOWEST); }

		void Run()
		{
			Quiet();
			for (;;) {
				Job job;
				{
					std::unique_lock l(g_lock);
					g_wake.wait(l, []() { return !g_jobs.empty(); });
					job = std::move(g_jobs.front());
					g_jobs.pop_front();
					g_longest = (std::max)(g_longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - job.asked).count());
				}
				const auto              t0 = std::chrono::steady_clock::now();
				std::shared_ptr<Answer> answer;
				job.ask.quiet = &Quiet;
				try {
					answer = std::make_shared<Answer>(Work(job.ask, ReadGameFile, Fixes()));
				} catch (const std::exception& e) {
					logger::error("local: {}", e.what());
				}
				for (auto& p : job.ask.parts)
					if (auto& s = *p.src; answer && !s.skin && !s.told && !s.madeOf.empty()) {
						s.told = true;
						logger::info("materials: '{}' ({}): {}", s.name, s.files[0], s.madeOf);
					}
				const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
				SKSE::GetTaskInterface()->AddTask([done = std::move(job.done), answer, ms]() { done(answer, ms); });
			}
		}
	}

	void Submit(Ask a_ask, std::function<void(std::shared_ptr<Answer>, double)> a_done)
	{
		static std::once_flag started;
		std::call_once(started, []() { std::thread(Run).detach(); });  // lives as long as the game
		{
			// 0.26.0 (idea 19; his log: a piece of his waited behind others): the player's pieces first, then followers', then the rest;
			// in the order asked within each
			std::scoped_lock l(g_lock);
			const int        rank = a_ask.rank;
			const auto       at = std::ranges::find_if(g_jobs, [&](const Job& j) { return j.ask.rank > rank; });
			g_jobs.insert(at, { std::move(a_ask), std::move(a_done), std::chrono::steady_clock::now() });
		}
		g_wake.notify_one();
	}

	std::size_t Waiting()
	{
		std::scoped_lock l(g_lock);
		return g_jobs.size();
	}

	double LongestWait()
	{
		std::scoped_lock l(g_lock);
		const double     o = g_longest;
		g_longest = 0.0;
		return o;
	}
}
