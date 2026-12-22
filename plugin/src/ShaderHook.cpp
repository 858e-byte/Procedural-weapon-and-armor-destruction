// Procedural Armor Destruction - puts the wear code into Lighting.hlsl while Community Shaders compiles it.
// Copyright (C) 2026 nozarashi001
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Community Shaders compiles Data\Shaders\*.hlsl with D3DCOMPILER_47.dll, imported by name. Three entries of
// CommunityShaders.dll's import table are pointed here:
//   - D3DCompileFromFile: Lighting.hlsl is read, the wear code put in (InjectCore.h), the text compiled with D3DCompile.
//   - D3DPreprocess: same, for builds that preprocess first. The original is preprocessed too and kept for this thread:
//   - D3DCompile: if the text we produced does not compile, the kept original is compiled instead.
// Whatever goes wrong, the original shader is compiled: the marks are lost, never the shader.
// Nothing is injected without Data\Shaders\PAD\Wear.hlsli next to Lighting.hlsl, or with bShaderInject=0.
// Community Shaders keeps compiled shaders in a disk cache: it has to be cleared after installing or removing this mod.
#include "ShaderHook.h"

#include "InjectCore.h"
#include "Settings.h"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>

namespace PAD::ShaderHook
{
	namespace
	{
		using PreprocessFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, ID3DBlob**, ID3DBlob**);
		using CompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
			ID3DBlob**, ID3DBlob**);
		using CompileFromFileFn = HRESULT(WINAPI*)(LPCWSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob**,
			ID3DBlob**);

		PreprocessFn      g_preprocess = nullptr;
		CompileFn         g_compile = nullptr;
		CompileFromFileFn g_compileFromFile = nullptr;
		std::atomic<bool> g_installed{ false };

		std::atomic<std::uint32_t> g_injected{ 0 }, g_skipped{ 0 }, g_fellBack{ 0 };

		std::mutex            g_onceLock;
		std::set<std::string> g_once;
		void                  LogOnce(const std::string& a_line)
		{
			{
				std::scoped_lock l(g_onceLock);
				if (!g_once.insert(a_line).second)
					return;
			}
			logger::info("{}", a_line);
		}

		std::string_view Text(ID3DBlob* a_blob)
		{
			std::string_view s(static_cast<const char*>(a_blob->GetBufferPointer()), a_blob->GetBufferSize());
			while (!s.empty() && s.back() == '\0')
				s.remove_suffix(1);
			return s;
		}

		std::string FirstLine(ID3DBlob* a_blob)
		{
			if (!a_blob)
				return {};
			std::string s(Text(a_blob));
			if (auto nl = s.find_first_of("\r\n"); nl != std::string::npos)
				s.resize(nl);
			return s.size() > 300 ? s.substr(0, 300) : s;
		}

		void Release(ID3DBlob** a_blob)
		{
			if (a_blob && *a_blob) {
				(*a_blob)->Release();
				*a_blob = nullptr;
			}
		}

		bool HasWearInclude(const std::filesystem::path& a_shader)
		{
			std::error_code ec;
			return std::filesystem::exists(a_shader.parent_path() / L"PAD" / L"Wear.hlsli", ec);
		}

		std::filesystem::path PathFromName(const char* a_name)
		{
			const int len = static_cast<int>(std::strlen(a_name));
			int       n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, a_name, len, nullptr, 0);
			UINT      cp = CP_UTF8;
			if (n <= 0) {
				cp = CP_ACP;
				n = MultiByteToWideChar(CP_ACP, 0, a_name, len, nullptr, 0);
			}
			std::wstring w(n > 0 ? n : 0, L'\0');
			if (n > 0)
				MultiByteToWideChar(cp, 0, a_name, len, w.data(), n);
			return w;
		}

		// 0.18.0: the layout of the marks changed, and "compiled 0 times" is also what a normal session says once Community Shaders
		// has our code in its cache: a small file next to the log keeps which layout was last compiled
		constexpr std::string_view kLayout = "PADWear 0.29.0";  // 0.26.0: a weapon's blood in [3].x; 0.29.0: the finer matter in [0].y

		std::filesystem::path StampPath()
		{
			auto dir = SKSE::log::log_directory();
			return dir ? *dir / "ProceduralArmorDestruction_shader.txt" : std::filesystem::path{};
		}

		bool Stamped()
		{
			static const bool was = []() {
				std::ifstream in(StampPath(), std::ios::binary);
				std::string   line;
				std::getline(in, line);
				return std::string_view(line).starts_with(kLayout);
			}();
			return was;
		}

		void Stamp()
		{
			static std::once_flag once;
			std::call_once(once, []() {
				std::ofstream out(StampPath(), std::ios::binary | std::ios::trunc);
				out << kLayout << "\nThe layout of the wear marks last compiled by Community Shaders (Procedural Armor Destruction). Safe to delete.\n";
			});
		}

		// the source with our code, or nothing (then the original goes on unchanged)
		std::optional<std::string> Prepare(std::string_view a_src, const std::filesystem::path& a_path)
		{
			if (!Settings::Get().shaderInject)
				return std::nullopt;
			if (!HasWearInclude(a_path)) {
				LogOnce("shader: Shaders\\PAD\\Wear.hlsli not found next to Lighting.hlsl - no marks");
				++g_skipped;
				return std::nullopt;
			}
			// 0.29.2: Community Shaders Lite says so in its Common\Color.hlsli (ENABLE_LL is its in-game switch); 0.29.5: Open Shaders too
			static const Inject::Colour colour = [&]() {
				std::ifstream in(a_path.parent_path() / "Common" / "Color.hlsli", std::ios::binary);
				const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
				return Inject::ColourOf(text);
			}();
			auto r = Inject::Run(a_src, colour);
			if (r.already) {
				++g_skipped;
				return std::nullopt;
			}
			if (!r.injected) {
				LogOnce("shader: this Lighting.hlsl does not fit (" + r.note + ") - left as it is, no marks");
				++g_skipped;
				return std::nullopt;
			}
			LogOnce("shader: Lighting.hlsl read as " + r.form + (colour == Inject::Colour::kLite ? ", Linear Lighting switched in game" : colour == Inject::Colour::kOpen ? ", Open Shaders' calibrated colour" : ""));  // 0.27.6
			++g_injected;
			Stamp();
			return std::move(r.text);
		}

		// what D3DCompile needs if the preprocessed text we handed back does not compile
		struct Fallback
		{
			std::size_t injectedHash = 0;
			std::string original;  // the original, preprocessed
			bool        valid = false;
		};
		thread_local Fallback t_fallback;

		HRESULT WINAPI HookPreprocess(LPCVOID a_src, SIZE_T a_size, LPCSTR a_name, const D3D_SHADER_MACRO* a_defines,
			ID3DInclude* a_include, ID3DBlob** a_out, ID3DBlob** a_errors)
		{
			if (a_src && a_name && Inject::IsLighting(a_name)) {
				t_fallback.valid = false;
				const std::string_view src(static_cast<const char*>(a_src), a_size);
				if (auto injected = Prepare(src, PathFromName(a_name))) {
					ID3DBlob* orig = nullptr;
					ID3DBlob* origErr = nullptr;
					const HRESULT ho = g_preprocess(a_src, a_size, a_name, a_defines, a_include, &orig, &origErr);
					Release(&origErr);
					if (SUCCEEDED(ho) && orig) {
						const HRESULT hr = g_preprocess(injected->data(), injected->size(), a_name, a_defines, a_include, a_out, a_errors);
						if (SUCCEEDED(hr) && a_out && *a_out) {
							t_fallback.injectedHash = std::hash<std::string_view>{}(Text(*a_out));
							t_fallback.original.assign(Text(orig));
							t_fallback.valid = true;
							Release(&orig);
							return hr;
						}
						LogOnce("shader: preprocessing Lighting.hlsl with the wear code failed (" + FirstLine(a_errors ? *a_errors : nullptr) +
								") - the original is used");
						Release(a_out);
						Release(a_errors);
						--g_injected;
						++g_fellBack;
					}
					Release(&orig);
				}
			}
			return g_preprocess(a_src, a_size, a_name, a_defines, a_include, a_out, a_errors);
		}

		HRESULT WINAPI HookCompile(LPCVOID a_src, SIZE_T a_size, LPCSTR a_name, const D3D_SHADER_MACRO* a_defines, ID3DInclude* a_include,
			LPCSTR a_entry, LPCSTR a_target, UINT a_flags1, UINT a_flags2, ID3DBlob** a_code, ID3DBlob** a_errors)
		{
			HRESULT hr = g_compile(a_src, a_size, a_name, a_defines, a_include, a_entry, a_target, a_flags1, a_flags2, a_code, a_errors);
			if (SUCCEEDED(hr) || !a_src || !t_fallback.valid)
				return hr;
			std::string_view src(static_cast<const char*>(a_src), a_size);
			while (!src.empty() && src.back() == '\0')
				src.remove_suffix(1);
			if (std::hash<std::string_view>{}(src) != t_fallback.injectedHash)
				return hr;  // not our text
			LogOnce("shader: Lighting.hlsl with the wear code does not compile (" + FirstLine(a_errors ? *a_errors : nullptr) +
					") - compiling the original instead");
			Release(a_code);
			Release(a_errors);
			const std::string& o = t_fallback.original;
			hr = g_compile(o.data(), o.size(), a_name, a_defines, a_include, a_entry, a_target, a_flags1, a_flags2, a_code, a_errors);
			--g_injected;
			++g_fellBack;
			return hr;
		}

		std::string Narrow(LPCWSTR a_w)
		{
			const int   n = WideCharToMultiByte(CP_ACP, 0, a_w, -1, nullptr, 0, nullptr, nullptr);
			std::string s(n > 1 ? n - 1 : 0, '\0');
			if (n > 1)
				WideCharToMultiByte(CP_ACP, 0, a_w, -1, s.data(), n, nullptr, nullptr);
			return s;
		}

		HRESULT WINAPI HookCompileFromFile(LPCWSTR a_file, const D3D_SHADER_MACRO* a_defines, ID3DInclude* a_include, LPCSTR a_entry,
			LPCSTR a_target, UINT a_flags1, UINT a_flags2, ID3DBlob** a_code, ID3DBlob** a_errors)
		{
			if (a_file) {
				const std::filesystem::path path(a_file);
				const std::string           name = Narrow(a_file);
				if (Inject::IsLighting(name)) {
					std::ifstream     in(path, std::ios::binary);
					const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
					if (!src.empty()) {
						if (auto injected = Prepare(src, path)) {
							const HRESULT hr = g_compile(injected->data(), injected->size(), name.c_str(), a_defines, a_include, a_entry, a_target,
								a_flags1, a_flags2, a_code, a_errors);
							if (SUCCEEDED(hr))
								return hr;
							LogOnce("shader: Lighting.hlsl with the wear code does not compile (" + FirstLine(a_errors ? *a_errors : nullptr) +
									") - compiling the original instead");
							Release(a_code);
							Release(a_errors);
							--g_injected;
							++g_fellBack;
						}
					}
				}
			}
			return g_compileFromFile(a_file, a_defines, a_include, a_entry, a_target, a_flags1, a_flags2, a_code, a_errors);
		}

		// points one import of a_module at a_hook; a_old receives what was there
		bool PatchImport(HMODULE a_module, const char* a_dll, const char* a_func, void* a_hook, void** a_old)
		{
			auto  base = reinterpret_cast<std::uint8_t*>(a_module);
			auto  dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
			auto  nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
			auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
			if (dos->e_magic != IMAGE_DOS_SIGNATURE || !dir.VirtualAddress)
				return false;
			for (auto imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
				if (_stricmp(reinterpret_cast<const char*>(base + imp->Name), a_dll) != 0 || !imp->OriginalFirstThunk)
					continue;
				auto thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
				auto names = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->OriginalFirstThunk);
				for (; thunk->u1.Function; ++thunk, ++names) {
					if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
						continue;
					auto byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
					if (std::strcmp(reinterpret_cast<const char*>(byName->Name), a_func) != 0)
						continue;
					DWORD old = 0;
					if (!VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), PAGE_READWRITE, &old))
						return false;
					*a_old = reinterpret_cast<void*>(thunk->u1.Function);
					thunk->u1.Function = reinterpret_cast<ULONG_PTR>(a_hook);
					VirtualProtect(&thunk->u1.Function, sizeof(thunk->u1.Function), old, &old);
					return true;
				}
			}
			return false;
		}
	}

	bool Install(bool a_lastTry)
	{
		if (g_installed)
			return true;
		if (!Settings::Get().shaderInject) {
			if (a_lastTry)
				logger::info("shader: off (bShaderInject=0) - no marks");
			return a_lastTry;
		}
		HMODULE cs = GetModuleHandleW(L"CommunityShaders.dll");
		if (!cs) {
			if (a_lastTry)
				logger::info("shader: Community Shaders not loaded - no fine wear marks (optional; plates still break)");
			return a_lastTry;
		}
		g_installed = true;
		constexpr auto dll = "D3DCOMPILER_47.dll";
		if (!PatchImport(cs, dll, "D3DCompile", reinterpret_cast<void*>(&HookCompile), reinterpret_cast<void**>(&g_compile))) {
			logger::warn("shader: CommunityShaders.dll does not import D3DCompile - no marks");
			return true;
		}
		const bool pp = PatchImport(cs, dll, "D3DPreprocess", reinterpret_cast<void*>(&HookPreprocess), reinterpret_cast<void**>(&g_preprocess));
		const bool cf = PatchImport(cs, dll, "D3DCompileFromFile", reinterpret_cast<void*>(&HookCompileFromFile),
			reinterpret_cast<void**>(&g_compileFromFile));
		logger::info("shader: hooked CommunityShaders.dll (D3DCompile yes, D3DPreprocess {}, D3DCompileFromFile {})", pp ? "yes" : "no",
			cf ? "yes" : "no");
		return true;
	}

	// Community Shaders draws with a cache that has not our code, or an older one: no marks are sent then (they would be misread)
	bool Installed() { return g_installed && Settings::Get().shaderInject && !CacheKept(); }

	bool CacheKept()
	{
		if (!g_installed || g_injected + g_skipped + g_fellBack > 0)
			return false;
		return !Stamped();
	}

	void LogSummary()
	{
		logger::info("shader: Lighting.hlsl compiled with the wear code {} time(s), left alone {}, fell back {}{}", g_injected.load(),
			g_skipped.load(), g_fellBack.load(),
			CacheKept() ? " (Community Shaders' shader cache has not this version's marks: clear it, then restart the game)" :
			g_installed && g_injected == 0 ? " (from Community Shaders' shader cache)" : "");
	}
}
