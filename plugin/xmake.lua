-- Procedural Armor Destruction, VR edition - ProceduralArmorDestruction.dll (SKSEVR)
-- Copyright (C) 2026 nozarashi001
-- Licensed under the GNU General Public License, version 3 or (at your option) any later version.
--
-- Build: build.cmd. The library is the shared one (read only); its packages, caches and objects are all in this folder.
-- PAD_RUNTIMES=all builds one DLL for SE, AE and VR instead (only to check that it compiles: PASSATION.md).
set_xmakever("3.0.0")
local all = os.getenv("PAD_RUNTIMES") == "all"
set_config("skyrim_vr", true)
set_config("skyrim_se", all)
set_config("skyrim_ae", all)

-- CommonLibSSE-NG reads the VR Address Library with rapidcsv: ours (extern/rapidcsv-mini), nothing is downloaded
package("rapidcsv")
    set_kind("library", { headeronly = true })
    set_description("the few lines of a CSV reader CommonLibSSE-NG needs")
    set_license("GPL-3.0-or-later")
    set_sourcedir(path.join(os.scriptdir(), "../extern/rapidcsv-mini"))
    on_install(function(package)
        os.cp("rapidcsv.h", package:installdir("include"))
    end)
package_end()

-- the names of OpenVR its headers mention; one of its headers corrected (an id VR may lack), before its own
add_includedirs(path.join(os.scriptdir(), "../extern/commonlib-fix"))
add_includedirs(path.join(os.scriptdir(), "../extern/openvr-names"))
includes(path.join(os.getenv("PAD_TOOLCHAIN") or "C:/skyrim-dev/toolchain", "src/commonlibsse-ng"))

set_project("ProceduralArmorDestructionVR")
set_version("0.3.1")
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.release")

target("ProceduralArmorDestruction")
    add_deps("commonlibsse-ng")
    add_rules("commonlibsse-ng.plugin", {
        name = "ProceduralArmorDestruction",
        author = "nozarashi001",
        description = "Procedural Armor Destruction, VR edition: armour pieces that wear down, break, fall off and get mended"
    })
    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src", "../extern")
    -- 0.16.2: Core Impact Framework back as an optional, recommended source of blows (the mod stays GPL-3, the author's decision 10/12)
    add_defines("PAD_WITH_CIF")
    set_pcxxheader("src/pch.h")
    -- which functions of the library are in the DLL: tools/address_test/ids.py checks that VR has them all
    add_shflags("/MAP", { force = true })
