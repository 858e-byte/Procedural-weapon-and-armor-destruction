-- Procedural Armor Destruction - ProceduralArmorDestruction.dll (SKSE)
-- Copyright (C) 2026 nozarashi001
-- Licensed under the GNU General Public License, version 3 or (at your option) any later version.
--
-- Build: build.cmd (portable xmake, caches under H:\sbx\CLAUDE\MODS-STUDY\toolchain, nothing on C:).
set_xmakever("3.0.0")
set_config("skyrim_vr", false)
includes(path.join(os.getenv("PAD_TOOLCHAIN") or "H:/sbx/CLAUDE/MODS-STUDY/toolchain", "src/commonlibsse-ng"))

set_project("ProceduralArmorDestruction")
set_version("0.27.5")
set_languages("c++23")
set_warnings("allextra")
add_rules("mode.release")

target("ProceduralArmorDestruction")
    add_deps("commonlibsse-ng")
    add_rules("commonlibsse-ng.plugin", {
        name = "ProceduralArmorDestruction",
        author = "nozarashi001",
        description = "Procedural Armor Destruction: armour pieces that wear down, break, fall off and get mended"
    })
    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src", "../extern")
    -- 0.16.2: Core Impact Framework back as an optional, recommended source of blows (the mod stays GPL-3, his decision 10/12)
    add_defines("PAD_WITH_CIF")
    set_pcxxheader("src/pch.h")
