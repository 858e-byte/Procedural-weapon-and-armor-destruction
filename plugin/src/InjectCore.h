// Procedural Armor Destruction - puts the wear code into Community Shaders' Lighting.hlsl (text only, no game code:
// tools\inject_test.cpp builds it alone to check it against the installed file).
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PAD::Inject
{
	inline constexpr std::string_view kMark = "PAD/Wear.hlsli";

	struct Result
	{
		bool        injected = false;
		bool        already = false;  // the source has our code already
		std::string text;
		std::string note;  // why not
		std::string form;  // 0.27.6: which shader pack's form was found
	};

	inline bool IsLighting(std::string_view a_path)
	{
		const auto slash = a_path.find_last_of("\\/");
		auto       name = slash == std::string_view::npos ? a_path : a_path.substr(slash + 1);
		constexpr std::string_view want = "lighting.hlsl";
		if (name.size() != want.size())
			return false;
		for (std::size_t i = 0; i < want.size(); ++i) {
			char c = name[i];
			if (c >= 'A' && c <= 'Z')
				c = static_cast<char>(c - 'A' + 'a');
			if (c != want[i])
				return false;
		}
		return true;
	}

	namespace detail
	{
		inline std::string Unix(std::string_view a_src)
		{
			std::string out;
			out.reserve(a_src.size());
			for (std::size_t i = 0; i < a_src.size(); ++i) {
				if (a_src[i] == '\r') {
					out.push_back('\n');
					if (i + 1 < a_src.size() && a_src[i + 1] == '\n')
						++i;
				} else {
					out.push_back(a_src[i]);
				}
			}
			return out;
		}

		// whitespace-blind search: every run of blanks in the anchor matches any run of blanks in the text
		inline bool Blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

		inline std::vector<std::size_t> FindEnds(const std::string& t, std::string_view a)
		{
			std::vector<std::size_t> ends;
			while (!a.empty() && Blank(a.front()))
				a.remove_prefix(1);
			while (!a.empty() && Blank(a.back()))
				a.remove_suffix(1);
			if (a.empty())
				return ends;
			for (std::size_t start = t.find(a[0]); start != std::string::npos; start = t.find(a[0], start + 1)) {
				std::size_t p = start, i = 0;
				bool        ok = true;
				while (i < a.size()) {
					if (Blank(a[i])) {
						while (i < a.size() && Blank(a[i]))
							++i;
						if (p >= t.size() || !Blank(t[p])) {
							ok = false;
							break;
						}
						while (p < t.size() && Blank(t[p]))
							++p;
					} else {
						if (p >= t.size() || t[p] != a[i]) {
							ok = false;
							break;
						}
						++p;
						++i;
					}
				}
				if (ok) {
					// the block goes after the rest of the anchor's last line
					const auto nl = t.find('\n', p);
					ends.push_back(nl == std::string::npos ? t.size() : nl + 1);
				}
			}
			return ends;
		}

		inline bool InsertAfter(std::string& t, std::string_view a_anchor, const std::string& a_block, const char* a_what, std::string& o_note)
		{
			const auto ends = FindEnds(t, a_anchor);
			if (ends.size() != 1) {
				o_note = std::string(a_what) + ": anchor found " + std::to_string(ends.size()) + " times";
				return false;
			}
			t.insert(ends[0], a_block);
			return true;
		}

		// where the marks go (and, 0.27.6, where our resources are declared: Bottled Shaders uses t120 and t121 for its landscape seams)
		inline const std::string kWhere =
			"#\tif !defined(LANDSCAPE) && !defined(LODLANDSCAPE) && !defined(LOD) && !defined(WORLD_MAP) && !defined(FACEGEN) && !defined(FACEGEN_RGB_TINT) && !defined(HAIR) && !defined(EYE) && !defined(TREE_ANIM)\n";

		inline const std::string kInclude =
			"\n" + kWhere + "#\tinclude \"PAD/Wear.hlsli\"  // Procedural Armor Destruction\n#\tendif\n";

		inline const std::string kApply =
			kWhere +
			"\t[branch] if (PADWear[0].x > 0.0)  // Procedural Armor Destruction: wear marks on worn armour\n"
			"\t{\n"
			"\t\tPAD_Apply(input.ModelPosition.xyz, uv, baseColor, normalColor);\n"
			"\t}\n"
			"#\tendif\n";
	}

	// how the shader pack turns the albedo into its working colour, read in its Common\Color.hlsli
	enum class Colour
	{
		kCompiled,  // Community Shaders 1.9 / 2.x, Bottled Shaders, Rogue Shaders: ENABLE_LL is a word given at compilation
		kLite,      // 0.29.2: Community Shaders Lite: ENABLE_LL is the in-game switch of Linear Lighting, always defined
		kOpen       // 0.29.5: Open Shaders: the in-game switch too, and the texture calibrated (CalibrateDiffuse) before our place
	};
	inline Colour ColourOf(std::string_view a_colorHlsli)
	{
		if (a_colorHlsli.find("CalibrateDiffuse(") != std::string_view::npos && a_colorHlsli.find("ENABLE_LL SharedData::") != std::string_view::npos)
			return Colour::kOpen;
		if (a_colorHlsli.find("#define ENABLE_LL SharedData::") != std::string_view::npos)
			return Colour::kLite;
		return Colour::kCompiled;
	}

	// the marks are told how the pack's colour is made (PAD_LL_RUNTIME, PAD_OPEN_LL), else they would take every colour for linear
	inline Result Run(std::string_view a_src, Colour a_colour = Colour::kCompiled)
	{
		Result r;
		if (a_src.find(kMark) != std::string_view::npos) {
			r.already = true;
			r.note = "already has the wear code";
			return r;
		}
		std::string t = detail::Unix(a_src);
		std::string note;
		if (!detail::InsertAfter(t, "cbuffer AlphaTestRefBuffer : register(b11)\n{\n\tfloat AlphaTestRefRS : packoffset(c0);\n}\n",
				a_colour == Colour::kLite ? "\n#define PAD_LL_RUNTIME 1  // Procedural Armor Destruction: Linear Lighting is switched in game" + detail::kInclude :
				a_colour == Colour::kOpen ? "\n#define PAD_OPEN_LL 1  // Procedural Armor Destruction: Open Shaders' calibrated colour" + detail::kInclude :
											detail::kInclude,
				"include", note)) {
			r.note = note;
			return r;
		}
		// 0.27.6: the place where the base colour and the normal map are read, as each shader pack writes it (the first one found)
		static constexpr std::pair<const char*, const char*> kForms[]{
			{ "Community Shaders 1.9",  // the base colour, then the normal map read by the macro
				"baseColor = float4(Color::Diffuse(rawBaseColor.rgb), rawBaseColor.a);\n\tfloat4 normalColor;\n"
				"\tMESH_TV_SAMPLE_BIAS(normalColor, TexNormalSampler, SampNormalSampler, uv);\n" },
			{ "Community Shaders 2 / Bottled Shaders",  // the base colour in the working colour space, then the albedo
				"baseColor.rgb = Color::Albedo(baseColor.rgb);\n\tfloat4 normalColor;\n"
				"\tMESH_TV_SAMPLE_BIAS(normalColor, TexNormalSampler, SampNormalSampler, uv);\n" },
			{ "Community Shaders Lite / GitHub",  // the normal map read where it is declared
				"baseColor = float4(Color::Diffuse(rawBaseColor.rgb), rawBaseColor.a);\n"
				"\tfloat4 normalColor = TexNormalSampler.SampleBias(SampNormalSampler, uv, SharedData::MipBias);\n" },
			{ "Open Shaders",  // 0.29.5: its sampling macro takes a fifth word (colour or not); the base colour converted inside it
				"\tfloat4 normalColor;\n\tMESH_TV_SAMPLE_BIAS(normalColor, TexNormalSampler, SampNormalSampler, uv, false);\n" },
		};
		for (auto& [name, anchor] : kForms) {
			std::string n;
			if (detail::FindEnds(t, anchor).size() == 1 && detail::InsertAfter(t, anchor, detail::kApply, "apply", n)) {
				r.form = name;
				break;
			}
		}
		if (r.form.empty()) {
			r.note = "apply: none of the known forms found";
			return r;
		}
		r.injected = true;
		r.text = std::move(t);
		return r;
	}
}
