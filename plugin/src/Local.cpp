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
		};
		std::mutex              g_lock;
		std::condition_variable g_wake;
		std::deque<Job>         g_jobs;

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

		void Run()
		{
			::SetThreadPriority(::GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
			for (;;) {
				Job job;
				{
					std::unique_lock l(g_lock);
					g_wake.wait(l, []() { return !g_jobs.empty(); });
					job = std::move(g_jobs.front());
					g_jobs.pop_front();
				}
				const auto              t0 = std::chrono::steady_clock::now();
				std::shared_ptr<Answer> answer;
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
			std::scoped_lock l(g_lock);
			g_jobs.push_back({ std::move(a_ask), std::move(a_done) });
		}
		g_wake.notify_one();
	}
}
