// Procedural Armor Destruction - reads the pieces written by mesh_export.py (raw vertices as the engine holds them)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#define PAD_RULE_STANDALONE
#include "../../src/Rule.h"
#include "../../src/Material.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>

namespace Lab
{
	struct Shape
	{
		std::string                                name, texture, files[3];
		bool                                       skin = false;
		int                                        shader = 0;
		std::uint32_t                              stride = 0;
		std::uint64_t                              desc = 0;
		std::vector<std::uint8_t>                  raw;
		std::vector<std::array<std::uint16_t, 3>>  tris;
		std::uint32_t                              Count() const { return static_cast<std::uint32_t>(raw.size() / stride); }
		std::uint32_t                              At(int a_attribute) const { return static_cast<std::uint32_t>((desc >> (4 * a_attribute + 2)) & 0x3C); }
		PAD::Rule::Vec3                            Pos(std::size_t v) const { return PAD::Rule::ReadPosition(&raw[v * stride]); }
		std::vector<std::array<float, 2>>          Uv() const
		{
			std::vector<std::array<float, 2>> o(Count());
			for (std::size_t v = 0; v < o.size(); ++v) {
				std::uint16_t h[2];
				std::memcpy(h, &raw[v * stride + At(1)], 4);
				o[v] = { PAD::Rule::HalfToFloat(h[0]), PAD::Rule::HalfToFloat(h[1]) };
			}
			return o;
		}
		std::vector<PAD::Rule::Vec3> Positions() const
		{
			std::vector<PAD::Rule::Vec3> o(Count());
			for (std::size_t v = 0; v < o.size(); ++v)
				o[v] = Pos(v);
			return o;
		}
	};
	struct Piece
	{
		std::string        kind, path;
		std::vector<Shape> shapes;
	};

	inline std::vector<Piece> Read(const char* a_path)
	{
		std::ifstream in(a_path, std::ios::binary);
		char          m[4]{};
		in.read(m, 4);
		std::vector<Piece> out;
		if (std::string_view(m, 4) != "PADM")
			return out;
		auto get = [&](auto& v) { in.read(reinterpret_cast<char*>(&v), sizeof(v)); };
		auto str = [&]() {
			std::uint32_t n = 0;
			get(n);
			std::string s(n, '\0');
			in.read(s.data(), n);
			return s;
		};
		while (in.peek() != EOF) {
			Piece p;
			p.kind = str();
			p.path = str();
			std::uint32_t n = 0;
			get(n);
			for (std::uint32_t i = 0; i < n; ++i) {
				Shape s;
				s.name = str();
				s.texture = str();
				std::uint8_t b[2];
				get(b);
				s.skin = b[0] != 0;
				s.shader = b[1];
				for (auto& f : s.files)
					f = str();
				std::uint32_t nv = 0, nt = 0;
				get(s.stride);
				get(s.desc);
				get(nv);
				s.raw.resize(static_cast<std::size_t>(nv) * s.stride);
				in.read(reinterpret_cast<char*>(s.raw.data()), static_cast<std::streamsize>(s.raw.size()));
				get(nt);
				s.tris.resize(nt);
				in.read(reinterpret_cast<char*>(s.tris.data()), static_cast<std::streamsize>(nt) * 6);
				p.shapes.push_back(std::move(s));
			}
			out.push_back(std::move(p));
		}
		return out;
	}

	inline const PAD::Dds::Image* Texture(const std::string& a_path)
	{
		static std::map<std::string, std::unique_ptr<PAD::Dds::Image>> known;
		if (a_path.empty())
			return nullptr;
		auto [it, fresh] = known.try_emplace(a_path);
		if (fresh) {
			std::ifstream             f(std::filesystem::path(std::u8string(a_path.begin(), a_path.end())), std::ios::binary);
			std::vector<std::uint8_t> b{ std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>() };
			auto                      im = std::make_unique<PAD::Dds::Image>();
			if (!PAD::Dds::Decode(b, 256, *im))
				it->second = std::move(im);
		}
		return it->second.get();
	}

	// 0.28.0 (the study of 400 armours): where the naked body goes, in the armour's rest pose. By default the old rule (the game's own are built 120
	// units lower than its body); PAD_BODY_SHIFT="x,y,z" gives it as the game finds it (Cut.cpp BodyIn: by a bone, in the frame of the first part)
	inline PAD::Rule::Vec3 BodyShift(double a_top)
	{
		char*       env = nullptr;
		std::size_t len = 0;
		PAD::Rule::Vec3 out{ 0.0f, 0.0f, a_top < 60.0 ? -120.3436f : 0.0f };
		if (_dupenv_s(&env, &len, "PAD_BODY_SHIFT") == 0 && env) {
			float x = 0, y = 0, z = 0;
			if (sscanf_s(env, "%f,%f,%f", &x, &y, &z) == 3)
				out = { x, y, z };
			std::free(env);
		}
		return out;
	}

	inline std::string Lower(std::string s)
	{
		std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	inline std::vector<std::uint8_t> Materials(const Piece& a_piece, const Shape& a_s, std::vector<PAD::Material::Feature>* o_f = nullptr)
	{
		const PAD::Material::Textures t{ Texture(a_s.files[0]), Texture(a_s.files[1]), Texture(a_s.files[2]) };
		return PAD::Material::Judge(a_s.Uv(), a_s.tris, PAD::Rule::Weld(a_s.Positions()), t, PAD::Material::Prior(a_piece.kind, Lower(a_s.name), Lower(a_s.texture)),
			PAD::Material::IsHard(a_piece.kind, Lower(a_s.name)), o_f);
	}
}
