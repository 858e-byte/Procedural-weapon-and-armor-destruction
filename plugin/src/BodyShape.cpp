// Procedural Armor Destruction - the wearer's body shape for the body shown in a hole (0.21.0). See BodyShape.h
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#include "BodyShape.h"

#include "Settings.h"

namespace PAD::BodyShape
{
	namespace
	{
		// the order of the functions of RaceMenu's interfaces (its IPluginInterface.h): only those before the one used
		class Plugin
		{
		public:
			virtual ~Plugin() = default;
			virtual std::uint32_t GetVersion() = 0;
			virtual void          Revert() = 0;
		};
		class Map
		{
		public:
			virtual Plugin* QueryInterface(const char* a_name) = 0;
		};
		class Morphs : public Plugin
		{
		public:
			virtual void  SetMorph(RE::TESObjectREFR*, const char*, const char*, float) = 0;
			virtual float GetMorph(RE::TESObjectREFR*, const char*, const char*) = 0;
			virtual void  ClearMorph(RE::TESObjectREFR*, const char*, const char*) = 0;
			virtual float GetBodyMorphs(RE::TESObjectREFR* a_actor, const char* a_name) = 0;
		};
		struct Exchange
		{
			Map* map = nullptr;
		};
		constexpr std::uint32_t kExchange = 0x9E3779B9;

		Morphs* g_morphs = nullptr;

		std::map<std::string, std::shared_ptr<const File>> g_files;  // null: not readable

		// 0.31.1: the sliders' values, as they were last given while none has moved by more than kStill: a body that breathes, or grows by a hair
		// each second, had the damage of the armour worked out again each time
		constexpr float kStill = 0.03f;
		template <class S>
		std::vector<float> Values(RE::Actor* a_actor, const S& a_sliders)
		{
			static std::map<std::pair<RE::FormID, const void*>, std::vector<float>> held;  // a file's sliders stay where they are (g_files)
			std::vector<float>                                                     now;
			for (auto& s : a_sliders) {
				const float by = g_morphs->GetBodyMorphs(a_actor, s.name.c_str());
				now.push_back(std::isfinite(by) ? by : 0.0f);
			}
			if (held.size() > 512)
				held.clear();
			auto& was = held[{ a_actor->GetFormID(), &a_sliders }];
			if (was.size() != now.size() || !std::ranges::equal(was, now, [](float a, float b) { return std::fabs(a - b) <= kStill; }))
				was = std::move(now);
			return was;
		}

		std::shared_ptr<const File> Read(const std::string& a_tri)
		{
			auto [it, fresh] = g_files.try_emplace(a_tri);
			if (!fresh)
				return it->second;
			std::string path = a_tri;
			std::ranges::transform(path, path.begin(), [](unsigned char c) { return static_cast<char>(c == '/' ? '\\' : std::tolower(c)); });
			if (!path.starts_with("meshes\\"))
				path = "meshes\\" + path;
			std::vector<std::uint8_t>   raw;
			RE::BSResourceNiBinaryStream in(path);
			if (in.good() && in.stream)
				raw.resize(in.stream->totalSize);
			if (raw.empty() || !in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::uint32_t>(raw.size()))) {
				logger::info("body shape: '{}' could not be read", path);
				return nullptr;
			}
			auto f = std::make_shared<File>();
			if (!Parse(raw, *f)) {
				logger::info("body shape: '{}' is not a file of sliders", path);
				return nullptr;
			}
			logger::info("body shape: '{}': {} shape(s)", path, f->size());
			return it->second = f;
		}
	}

	void Connect()
	{
		if (REL::Module::IsVR()) {
			// VR edition: RaceMenu is another DLL there, and the order of its functions was not checked. Asking it blindly could crash
			logger::info("body shape: Skyrim VR: RaceMenu is not asked for its sliders (not proven there): the body shown under the armour has its basic shape");
			return;
		}
		Exchange msg;
		SKSE::GetMessagingInterface()->Dispatch(kExchange, &msg, sizeof(void*), "skee");
		auto* found = msg.map ? msg.map->QueryInterface("BodyMorph") : nullptr;
		const auto version = found ? found->GetVersion() : 0u;
		if (version >= 4)
			g_morphs = static_cast<Morphs*>(found);
		logger::info("body shape: RaceMenu {}", g_morphs ? std::format("gives its sliders (version {})", version) : found ? std::format("too old (version {})", version) : std::string("not found"));
	}

	bool Ready() { return g_morphs != nullptr; }

	std::uint64_t Print(RE::Actor* a_actor, const std::string& a_tri, const std::string& a_shape)
	{
		const auto file = g_morphs && a_actor && !a_tri.empty() ? Read(a_tri) : nullptr;
		if (!file || file->empty())
			return 0;
		auto it = file->find(a_shape);
		if (it == file->end() && file->size() == 1)
			it = file->begin();
		if (it == file->end())
			return 0;
		std::uint64_t print = 1469598103934665603ull;
		bool          used = false;
		const auto    values = Values(a_actor, it->second);
		for (auto& s : it->second)
			if (const float by = values[static_cast<std::size_t>(&s - it->second.data())]; std::fabs(by) >= 1e-4f) {
				print = (print ^ std::bit_cast<std::uint32_t>(by)) * 1099511628211ull;
				print = (print ^ static_cast<std::uint64_t>(&s - it->second.data())) * 1099511628211ull;
				used = true;
			}
		return used ? print | 1 : 0;
	}

	std::vector<RE::NiPoint3> Offsets(RE::Actor* a_actor, const std::string& a_tri, const std::string& a_shape, std::size_t a_count, std::uint64_t& o_print)
	{
		o_print = 0;
		std::vector<RE::NiPoint3> out;
		if (!g_morphs || !a_actor || a_tri.empty() || a_count == 0)
			return out;
		const auto file = Read(a_tri);
		if (!file || file->empty())
			return out;
		auto it = file->find(a_shape);
		if (it == file->end() && file->size() == 1)
			it = file->begin();
		if (it == file->end())
			return out;
		std::uint64_t print = 1469598103934665603ull;
		int           used = 0;
		const auto    values = Values(a_actor, it->second);
		for (auto& s : it->second) {
			const float by = values[static_cast<std::size_t>(&s - it->second.data())];
			if (std::fabs(by) < 1e-4f)
				continue;
			if (std::ranges::any_of(s.deltas, [&](auto& d) { return d.v >= a_count; }))
				return {};  // of another body
			if (out.empty())
				out.resize(a_count);
			for (auto& d : s.deltas)
				out[d.v] += RE::NiPoint3(d.x, d.y, d.z) * (s.scale * by);
			print = (print ^ std::bit_cast<std::uint32_t>(by)) * 1099511628211ull;
			print = (print ^ static_cast<std::uint64_t>(&s - it->second.data())) * 1099511628211ull;
			++used;
		}
		for (auto& p : out)
			if (!std::isfinite(p.x + p.y + p.z) || p.Length() > 60.0f)
				return {};
		if (used)
			o_print = print | 1;
		return out;
	}
}
