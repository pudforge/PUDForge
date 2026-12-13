# Build for the shared core, its tests and the Windows client.
#
# The core is platform-independent C++17 and builds anywhere; the client is
# guarded on WIN32 and builds with MSVC, or cross-compiled with
# cmake/mingw-w64.cmake.
#
#   cmake -S src -B build && cmake --build build && ./build/pf_tests

cmake_minimum_required(VERSION 3.16)
project(pudforge LANGUAGES C CXX)
if (APPLE)
  enable_language(OBJCXX)  # (mac_shell.mm: here, before any target, or the language's rules are missing where it is used)
endif()

if(MSVC)
  # fopen is portable and used correctly; MSVC's "unsafe" advice would
  # otherwise bury real warnings.
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
  # /MT rather than /MD: the difference between "unzip and run" and "install
  # the Visual C++ redistributable first", and the second one loses people.
  # It has to be set before any target is declared rather than on the client
  # alone — the runtime is recorded in every object file, and linking a /MD
  # core into a /MT executable is a hard LNK2038 rather than a warning.
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  # /utf-8: the sources are UTF-8 and have no BOM, and MSVC reads a BOM-less
  # file as the system ANSI code page. GCC assumes UTF-8, so this only ever
  # breaks here — and it breaks silently, in the output rather than the build.
  # The terrain panel's shape and mirror glyphs (L"●", L"↔") reached the screen
  # as "â—" and "â†”" until this line existed. It sets the execution charset
  # too, which is what the core already assumes: every narrow literal it hands
  # across the C ABI is UTF-8 and every client calls FromUtf8 on it.
  add_compile_options(/W4 /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_library(pudforge STATIC
  PUDForgeCore/pud.cpp
  PUDForgeCore/tbl.cpp
  PUDForgeCore/terrain.cpp
  PUDForgeCore/view.cpp
  PUDForgeCore/art.cpp
  PUDForgeCore/constants.cpp
  PUDForgeCore/default_data.cpp
  PUDForgeCore/mpq.cpp
  PUDForgeCore/overrides/portrait_frames.cpp
  PUDForgeCore/overrides/hidden_units.cpp
  PUDForgeCore/overrides/named_heroes.cpp
  PUDForgeCore/overrides/race_counterparts.cpp
  PUDForgeCore/overrides/movement_classes.cpp
  PUDForgeCore/overrides/alow_upgrade_bits.cpp
  PUDForgeCore/overrides/alow_defaults.cpp
  PUDForgeCore/overrides/player_slots.cpp
  PUDForgeCore/overrides/neutral_owners.cpp
  PUDForgeCore/overrides/unit_sounds.cpp
  PUDForgeCore/overrides/ai_scripts.cpp
  PUDForgeCore/overrides/terrain_names.cpp
  PUDForgeCore/overrides/flat_colours.cpp
  PUDForgeCore/overrides/editing_policy.cpp
  PUDForgeCore/overrides/hall_clearance.cpp
  PUDForgeCore/overrides/tile_variations.cpp
  PUDForgeCore/overrides/ai_opcodes.cpp
  PUDForgeCore/overrides/unit_footprints.cpp
  PUDForgeCore/overrides/shared_tiles.cpp
  PUDForgeCore/overrides/shore_centre.cpp
  PUDForgeCore/overrides/oil_clearance.cpp
  PUDForgeCore/ai_script.cpp
  PUDForgeCore/noise.cpp
  PUDForgeCore/png.cpp
  PUDForgeCore/png_decode.cpp
  PUDForgeCore/hd_art.cpp
  PUDForgeCore/capi.cpp
  PUDForgeCore/w2r/deflate.cpp
  PUDForgeCore/w2r/zip.cpp
  PUDForgeCore/w2r/sha256.cpp
  PUDForgeCore/w2r/capi_w2r_files.cpp
  PUDForgeCore/w2r/art_json.cpp
  PUDForgeCore/w2r/art_image.cpp
  PUDForgeCore/w2r/atlas_write.cpp
  PUDForgeCore/w2r/sprite_index.cpp
  PUDForgeCore/w2r/icons.cpp
  PUDForgeCore/w2r/sprite_grid.cpp
  PUDForgeCore/w2r/pcx.cpp
  PUDForgeCore/w2r/wav.cpp
  PUDForgeCore/w2r/media.cpp
  PUDForgeCore/w2r/campaign.cpp
  PUDForgeCore/w2r/ai_bin.cpp
  PUDForgeCore/w2r/ai_link.cpp
  PUDForgeCore/w2r/ai_text.cpp
  PUDForgeCore/w2r/dat.cpp
  PUDForgeCore/w2r/strings.cpp
  PUDForgeCore/w2r/exe_tables.cpp
  PUDForgeCore/w2r/capi_w2r_data.cpp
  PUDForgeCore/overrides/ai_tables.cpp
  PUDForgeCore/overrides/dat_hints.cpp
  PUDForgeCore/overrides/w2r_objectives.cpp
  PUDForgeCore/overrides/w2r_addresses.cpp
  PUDForgeCore/overrides/w2r_alow_fanout.cpp
  PUDForgeCore/capi_w2r_art.cpp
)
target_include_directories(pudforge
  PUBLIC  PUDForgeCore/include
  PRIVATE PUDForgeCore
)

enable_testing()

# One translation unit per subject area rather than one big file. As a single
# 3,200-line file the tests took 11 s to compile against 4 s to run, so editing
# a test cost three times as much as running the whole suite. Split, only the
# edited file rebuilds and the rest overlap under -j.
add_executable(pf_tests
  Tests/harness.cpp
  Tests/test_format.cpp
  Tests/test_terrain.cpp
  Tests/test_units.cpp
  Tests/test_art.cpp
  Tests/test_corpus.cpp
  Tests/test_api.cpp
  Tests/test_editor.cpp
  Tests/test_update.cpp
  Tests/test_dock.cpp
  Tests/test_custom_terrain.cpp
  Tests/test_immersive.cpp
  Tests/test_pathing.cpp
  Tests/test_shell.cpp
  Tests/test_cli.cpp
  Tests/test_unit_tools.cpp
  Tests/test_w2r_data.cpp
  Tests/test_mod_formats.cpp
  Tests/test_w2r_art.cpp
  Tests/test_mod_project.cpp
  Tests/test_mod_install.cpp
  Tests/test_mod_workspaces.cpp
  Tests/test_scenario.cpp
  # The editor's state is window-free, which is what lets its behaviour be
  # tested with no window at all; the releases feed likewise.
  PUDForgeEditor/Editor.cpp
  PUDForgeEditor/Symmetry.cpp
  PUDForgeEditor/UpdateFeed.cpp
  PUDForgeEditor/dock_layout.cpp
  PUDForgeEditor/palette_state.cpp
  PUDForgeEditor/custom_terrain.cpp
  PUDForgeEditor/edit_watch.cpp
  PUDForgeEditor/pathing.cpp
  PUDForgeEditor/unit_tools.cpp
  PUDForgeEditor/recent_files.cpp
  PUDForgeEditor/workspaces.cpp
  PUDForgeEditor/instance_text.cpp
  PUDForgeEditor/crash_report.cpp
  PUDForgeEditor/win32_settings.cpp
  PUDForgeEditor/render_cli.cpp
  PUDForgeEditor/mods/sprite_folder.cpp
  PUDForgeEditor/mods/format_release.cpp
  PUDForgeEditor/mods/net_json.cpp
  PUDForgeEditor/mods/path_safety.cpp
  PUDForgeEditor/mods/scenario_rules.cpp
  PUDForgeEditor/mods/scenario_engine.cpp
  PUDForgeEditor/mods/game_memory.cpp
  PUDForgeEditor/mods/mission_reset.cpp
  PUDForgeEditor/mods/mod_manifest.cpp
  PUDForgeEditor/mods/project_migrations.cpp
  PUDForgeEditor/mods/mod_project.cpp
  PUDForgeEditor/mods/mod_package.cpp
  PUDForgeEditor/mods/install_state.cpp
  PUDForgeEditor/mods/vault.cpp
  PUDForgeEditor/mods/rf_settings.cpp
  PUDForgeEditor/mods/json_tree.cpp
  PUDForgeEditor/mods/project_history.cpp
  PUDForgeEditor/mods/project_doc.cpp
  PUDForgeEditor/mods/rf_settings_import.cpp
  PUDForgeEditor/mods/hashing.cpp
  PUDForgeEditor/mods/install_plan.cpp
  PUDForgeEditor/mods/install_apply.cpp
  PUDForgeEditor/mods/vault_lock.cpp
  PUDForgeEditor/mods/game_launch.cpp
  PUDForgeEditor/mods/project_data.cpp
  PUDForgeEditor/mods/dat_table.cpp
  PUDForgeEditor/mods/ai_blocks.cpp
  PUDForgeEditor/mods/art_edits.cpp
)
target_link_libraries(pf_tests PRIVATE pudforge)
target_include_directories(pf_tests PRIVATE PUDForgeCore)
target_include_directories(pf_tests PRIVATE PUDForgeEditor)  # (the mods library's own includes: "json.h", "mods/...")
# Register each group separately so `ctest -j` runs them in parallel, in their
# own processes. Per-test registration would be finer but slower: every process
# rediscovers the map corpus, and that walk costs more than most single tests.
foreach(group format terrain units art api editor update dock custom_terrain immersive shell pathing cli w2r_art mods mod_project mod_install mod_workspaces scenario)
  add_test(NAME ${group}
           COMMAND pf_tests "${CMAKE_CURRENT_SOURCE_DIR}/.." --group ${group})
endforeach()

# The corpus group is 85 % of the suite's runtime — it walks every shipped map
# several times over — so as one job it sets the floor for a parallel run no
# matter how many cores are free. Split into shards it runs alongside itself.
# The count is one number so shards always tile the group exactly.
set(PF_CORPUS_SHARDS 3)
math(EXPR pf_last_shard "${PF_CORPUS_SHARDS} - 1")
foreach(shard RANGE ${pf_last_shard})
  add_test(NAME corpus.${shard}
           COMMAND pf_tests "${CMAKE_CURRENT_SOURCE_DIR}/.."
                   --group corpus --shard ${shard}/${PF_CORPUS_SHARDS})
endforeach()

# ------------------------------------------------------------ Windows client
#
# Guarded so a configure on macOS or Linux still works: the core, the tests and
# the wasm build are cross-platform and this is the only Windows-only target.
#
# Builds two ways: MSVC on Windows, or cross-compiled from anywhere with
# cmake/mingw-w64.cmake — which is how it was first compiled, run and debugged,
# under Wine, before ever touching a Windows machine. That file says how.
option(PF_BUILD_CLASSIC "Build the retired Win32 client (PUDForgeWin)" OFF)
if (WIN32 AND PF_BUILD_CLASSIC)
  # ---------------------------------------------------------- artwork
  #
  # Three things the resources embed are generated: the app icon
  # (app-icon-src.png -> app.ico), the button sheet (ui-icons.png ->
  # ui-icons.bmp), and the user guide (docs/user_guide.md -> user-guide.html).
  # The PNGs and the Markdown are the originals; the .ico, .bmp and .html are
  # build output that happens to be checked in, and editing one of those by hand
  # is editing the wrong file.
  #
  # Rebuilt whenever the PNG is newer, so drawing an icon and pressing build
  # is the whole of the work. Before this the conversion was a script somebody
  # had to remember, which meant the exe could ship yesterday's drawing while
  # the PNG in the tree showed today's — a stale artefact that looks exactly
  # like a bug in the loader.
  #
  # Converted rather than embedded raw because rc.exe understands .ico and
  # .bmp and understands no PNG, and the core has a PNG encoder but no decoder.
  #
  # Why the outputs stay checked in: this needs PowerShell and System.Drawing,
  # so it cannot run on the cross-build (MinGW under Wine, which is how this
  # client was first compiled). Where there is no PowerShell the checked-in
  # .ico and .bmp are used as they are and the build says so once.
  find_program(PF_POWERSHELL NAMES pwsh powershell)
  if (PF_POWERSHELL)
    set(pf_win_dir "${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeWin")
    # One entry per conversion: source PNG, script, generated file.
    set(pf_art_outputs)
    foreach(pf_art "app-icon-src.png|make-icon.ps1|app.ico"
                   "ui-icons.png|make-ui-icons.ps1|ui-icons.bmp")
      string(REPLACE "|" ";" pf_art_parts "${pf_art}")
      list(GET pf_art_parts 0 pf_art_png)
      list(GET pf_art_parts 1 pf_art_script)
      list(GET pf_art_parts 2 pf_art_out)
      add_custom_command(
        OUTPUT "${pf_win_dir}/${pf_art_out}"
        COMMAND "${PF_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/${pf_art_script}"
                -Sheet "${pf_win_dir}/${pf_art_png}"
                -Out "${pf_win_dir}/${pf_art_out}"
        # The script itself is a dependency as well as the drawing: changing
        # how a cell is cut has to rebuild the artefact just as redrawing does.
        DEPENDS "${pf_win_dir}/${pf_art_png}"
                "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/${pf_art_script}"
        COMMENT "Converting ${pf_art_png} -> ${pf_art_out}"
        VERBATIM)
      list(APPEND pf_art_outputs "${pf_win_dir}/${pf_art_out}")
    endforeach()

    # The user guide is made by PUDForgeGuide (beside PUDForgeApp, below) into PUDForgeApp/res/, and the .rc embeds it
    # from there, so the guide outlives this client.
    # A target rather than listing the outputs as sources of the client: what
    # consumes them is the resource compiler, and CMake cannot see inside a
    # .rc to know that. An ordering dependency is the honest way to say it.
    add_custom_target(PUDForgeArt DEPENDS ${pf_art_outputs})
  else()
    message(STATUS
      "No PowerShell found: using the checked-in app.ico and ui-icons.bmp "
      "as they are. Re-run scripts/make-icon.ps1 and scripts/make-ui-icons.ps1 "
      "on a Windows machine after changing either PNG.")
  endif()

  # Report an Issue was compiled out from 0.1.69 to 0.1.79 on the theory that
  # its WINHTTP import and its POST to a workers.dev host were what got the exe
  # called a virus. Measured afterwards, that was wrong: 0.1.67, which carries
  # all of it, is clean on every engine; docs/releasing.md has the numbers. It
  # is built always now, because the right-click item and crash reports rest
  # on it too.

  # The Remastered edition ships its artwork as PNG atlases rather than the
  # .grp files the Battle.net edition keeps in archives, and reading them is a
  # module still being built: an import pass, a cache, and a second path
  # through the drawing code. Off until it is finished, so a release carries
  # neither the half of it that works nor the setting that offers it. The
  # decoder it rests on is in the core and builds either way, because a PNG
  # reader is worth having whatever happens to this.
  # The default stayed OFF after the module was finished; CI has configured the
  # shipped build with it ON since then. The gate is the classic client's only:
  # the core module is portable and always built, and the SDL editor always
  # carries the Remastered artwork (PUDForgeApp/hd_art.cpp), off until asked.
  option(PF_ENABLE_HD_ART "Build the Warcraft II Remastered artwork module" OFF)

  add_executable(PUDForgeWin WIN32
    PUDForgeWin/main.cpp
    PUDForgeWin/Capture.cpp
    PUDForgeWin/Dialogs.cpp
  PUDForgeWin/Strings.cpp
    PUDForgeWin/MapWindow.cpp
    PUDForgeWin/GameData.cpp
    PUDForgeEditor/Editor.cpp
    PUDForgeEditor/Symmetry.cpp
    PUDForgeWin/Form.cpp
    PUDForgeWin/Icons.cpp
    PUDForgeWin/Log.cpp
    PUDForgeWin/Radial.cpp
    PUDForgeWin/Tools.cpp
    PUDForgeWin/PaletteGrid.cpp
    PUDForgeWin/Docks.cpp
    PUDForgeWin/Minimap.cpp
    PUDForgeWin/Toolbar.cpp
    PUDForgeWin/UiIcons.cpp
    PUDForgeWin/Sounds.cpp
    PUDForgeEditor/UpdateFeed.cpp
    PUDForgeWin/Update.cpp
    PUDForgeWin/Report.cpp
    PUDForgeWin/Crash.cpp
    PUDForgeWin/PUDForge.rc)
  target_include_directories(PUDForgeWin PRIVATE
    PUDForgeCore
    PUDForgeEditor
    PUDForgeCore/include)
  # The client is a Unicode application and says so, rather than relying on the
  # toolchain to assume it. Visual Studio defines these for new projects and
  # MinGW does not, and the difference is not a compile error: the generic
  # macros quietly resolve to their ANSI forms, so SB_SETTEXT becomes
  # SB_SETTEXTA and a wide string handed to it shows up as its first letter.
  # That is what the status bar did until this line existed.
  # NOMINMAX for the same reason: windows.h defines min and max as macros, so
  # every std::max( in the client parses as a macro call with a stray '::' in
  # front of it. MinGW's headers leave them out, so this only ever breaks on
  # MSVC — and it breaks in every file that reaches for <algorithm>.
  target_compile_definitions(PUDForgeWin PRIVATE UNICODE _UNICODE NOMINMAX)
  # The resource scripts are UTF-8 and both resource compilers assume the
  # system codepage unless told. Without this an em dash in Strings.rc reaches
  # the screen as three characters — which is what the palette headings and the
  # title bar did the moment their text moved out of the .cpp files, where the
  # C++ compiler had been reading them as UTF-8 all along.
  if (MSVC)
    string(APPEND CMAKE_RC_FLAGS " /c65001")
  else()
    string(APPEND CMAKE_RC_FLAGS " --codepage=65001")
  endif()
  # msimg32 is AlphaBlend, and only AlphaBlend: it is declared in wingdi.h with
  # everything else but lives in its own import library, so a blended blit
  # links nowhere without it (see BlitRgbaBlended in Blit.hpp).
  # winmm: PlaySound, for the unit voices. The clips are the game's own bytes,
  # so nothing is decoded here and no third-party audio library is involved.
  # winhttp and bcrypt: Check for Updates reads the releases feed and checks
  # the download against the hash the release notes state; winhttp is also
  # Report an Issue. dbghelp walks the stack of a crash (Crash.cpp).
  target_link_libraries(PUDForgeWin PRIVATE pudforge comctl32 shell32 ole32 shlwapi msimg32 winmm winhttp bcrypt dbghelp)
  # The source, the library and the definition move together: the definition
  # reaches the resource compiler too, which is what drops the menu item, the
  # dialog and its strings, so an off build carries none of the words either.
  if (PF_ENABLE_HD_ART)
    target_compile_definitions(PUDForgeWin PRIVATE PF_ENABLE_HD_ART=1)
  endif()
  set_target_properties(PUDForgeWin PROPERTIES OUTPUT_NAME PUDForge)
  # Before the resource compiler runs, so the .rc always embeds artwork built
  # from the PNGs as they are now.
  if (TARGET PUDForgeArt)
    add_dependencies(PUDForgeWin PUDForgeArt)
  endif()
  if (MSVC)
    # PUDForge.rc embeds the manifest itself, as resource 1, which is the only
    # way MinGW can do it. MSVC's linker generates one as well and then refuses
    # to merge two: CVT1100, duplicate resource. Keep the one that is checked
    # in — it is the same file both toolchains read — and turn the other off.
    target_link_options(PUDForgeWin PRIVATE /MANIFEST:NO)
  endif()
  if (MINGW)
    # The entry point is wWinMain. MSVC's CRT finds it by itself; MinGW links
    # the ANSI startup (expecting WinMain) unless told the app is Unicode.
    # Target-scoped: pf_tests has a plain main and must not inherit this.
    target_link_options(PUDForgeWin PRIVATE -municode)
  endif()

  # The same binary under a second name, for anyone who wants to *run* the
  # editor while still being able to build it.
  #
  # Windows holds an executable open for as long as it is running, so a live
  # PUDForge.exe fails the next link with LNK1104 and there is nothing the
  # build can do about it. Running this copy instead leaves PUDForge.exe free.
  # A copy rather than a second compile: it is the same code, and building the
  # client twice to get two names would double the slowest target in the tree.
  add_custom_target(PUDForgeTest ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:PUDForgeWin>
            $<TARGET_FILE_DIR:PUDForgeWin>/PUDForgeTest.exe
    DEPENDS PUDForgeWin
    COMMENT "Copying PUDForge.exe to PUDForgeTest.exe")
endif()

# ---------------------------------------------------------------- the editor
#
# The cross-platform editor, built on the control kit StarDraft's editor uses:
# kit/ is a retained-mode widget set drawn on an abstract Canvas, kit_sdl/
# shows those views in SDL3 windows through Dear ImGui's SDL_GPU backend (ImGui
# only rasterises; none of its widgets are used). PUDForgeEditor/ holds what is
# testable without a window: the editing state, settings, commands and keymap.
option(PF_BUILD_APP "Build the SDL3 editor (PUDForge)" ON)

add_library(pudforge_editor STATIC
  PUDForgeEditor/Editor.cpp
  PUDForgeEditor/Symmetry.cpp
  PUDForgeEditor/UpdateFeed.cpp
  PUDForgeEditor/settings.cpp
  PUDForgeEditor/commands.cpp
  PUDForgeEditor/dock_layout.cpp
  PUDForgeEditor/palette_state.cpp
  PUDForgeEditor/custom_terrain.cpp
  PUDForgeEditor/edit_watch.cpp
  PUDForgeEditor/pathing.cpp
  PUDForgeEditor/unit_tools.cpp
  PUDForgeEditor/recent_files.cpp
  PUDForgeEditor/workspaces.cpp
  PUDForgeEditor/instance_text.cpp
  PUDForgeEditor/crash_report.cpp
  PUDForgeEditor/win32_settings.cpp
  PUDForgeEditor/render_cli.cpp
  PUDForgeEditor/mods/sprite_folder.cpp
  PUDForgeEditor/mods/format_release.cpp
  PUDForgeEditor/mods/net_json.cpp
  PUDForgeEditor/mods/path_safety.cpp
  PUDForgeEditor/mods/scenario_rules.cpp
  PUDForgeEditor/mods/scenario_engine.cpp
  PUDForgeEditor/mods/game_memory.cpp
  PUDForgeEditor/mods/mission_reset.cpp
  PUDForgeEditor/mods/mod_manifest.cpp
  PUDForgeEditor/mods/project_migrations.cpp
  PUDForgeEditor/mods/mod_project.cpp
  PUDForgeEditor/mods/mod_package.cpp
  PUDForgeEditor/mods/install_state.cpp
  PUDForgeEditor/mods/vault.cpp
  PUDForgeEditor/mods/rf_settings.cpp
  PUDForgeEditor/mods/json_tree.cpp
  PUDForgeEditor/mods/project_history.cpp
  PUDForgeEditor/mods/project_doc.cpp
  PUDForgeEditor/mods/rf_settings_import.cpp
  PUDForgeEditor/mods/hashing.cpp
  PUDForgeEditor/mods/install_plan.cpp
  PUDForgeEditor/mods/install_apply.cpp
  PUDForgeEditor/mods/vault_lock.cpp
  PUDForgeEditor/mods/game_launch.cpp
  PUDForgeEditor/mods/project_data.cpp
  PUDForgeEditor/mods/dat_table.cpp
  PUDForgeEditor/mods/ai_blocks.cpp
  PUDForgeEditor/mods/art_edits.cpp)
target_include_directories(pudforge_editor PUBLIC PUDForgeEditor)
target_link_libraries(pudforge_editor PUBLIC pudforge)
target_compile_features(pudforge_editor PUBLIC cxx_std_20)

# The editor's C++20 parts (the command table and the keymap) have their own test program: pf_tests stays C++17.
# (the harness itself is C++17: its paths are u8 strings, which C++20 makes char8_t)
add_library(pf_editor_harness OBJECT Tests/harness.cpp)
target_link_libraries(pf_editor_harness PRIVATE pudforge)
target_include_directories(pf_editor_harness PRIVATE PUDForgeCore)
add_executable(pf_editor_tests Tests/test_commands.cpp $<TARGET_OBJECTS:pf_editor_harness>)
target_link_libraries(pf_editor_tests PRIVATE pudforge_editor)
target_include_directories(pf_editor_tests PRIVATE PUDForgeCore)
add_test(NAME commands COMMAND pf_editor_tests "${CMAKE_CURRENT_SOURCE_DIR}/.." --group commands)

file(GLOB pf_kit_sources CONFIGURE_DEPENDS kit/*.cpp)
add_library(pf_kit STATIC ${pf_kit_sources})
target_include_directories(pf_kit PUBLIC kit)
# The kit and everything over it are C++20 (defaulted comparisons, designated
# initialisers); the core and its tests stay C++17.
target_compile_features(pf_kit PUBLIC cxx_std_20)
if (MSVC)
  # The kit came over warning-clean at StarDraft's /W4 without /permissive-.
  target_compile_options(pf_kit PUBLIC /wd4244)
else()
  # The kit's option structs (DropdownItem, Tab, ...) are brace-filled with the
  # first few members and leave the rest at their defaults, by design; GCC's
  # and Clang's -Wextra would flag every one. StarDraft builds it the same way.
  target_compile_options(pf_kit PUBLIC -Wno-missing-field-initializers)
endif()

file(GLOB pf_kit_tests CONFIGURE_DEPENDS kit/tests/*.cpp)
add_executable(kit_test ${pf_kit_tests})
target_include_directories(kit_test PRIVATE kit/tests)
target_link_libraries(kit_test PRIVATE pf_kit)
add_test(NAME kit COMMAND kit_test)
# The UI text's rules and the translation tables (StarDraft's SHL-107): the lint of src/PUDForgeApp's strings, and the
# generated res/lang/languages.cpp against its .tsv files. Python only; a machine without it skips them.
find_package(Python3 COMPONENTS Interpreter QUIET)
if (Python3_Interpreter_FOUND)
  add_test(NAME ui_text_lint COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/ui_text_lint.py")
  add_test(NAME ui_lang_gen COMMAND Python3::Interpreter -I "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/ui_lang_gen.py" --check)
endif()

if (PF_BUILD_APP)
  include(FetchContent)
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.18
    GIT_SHALLOW TRUE)
  FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.92.9b
    GIT_SHALLOW TRUE)
  FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG 2c980bb59875b0d32144a71867fbdebb2f77cd20)
  # Our -Wall -Wextra -Wpedantic is for our code: with GCC and Clang it would
  # otherwise reach SDL's own sources and bury our warnings under theirs.
  if (NOT MSVC)
    get_directory_property(pf_warning_options COMPILE_OPTIONS)
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "")
  endif()
  FetchContent_MakeAvailable(SDL3 imgui stb)
  if (NOT MSVC)
    set_directory_properties(PROPERTIES COMPILE_OPTIONS "${pf_warning_options}")
  endif()

  add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlgpu3.cpp)
  target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_compile_definitions(imgui PUBLIC IMGUI_USE_WCHAR32)
  target_link_libraries(imgui PUBLIC SDL3::SDL3-static)
  if (MSVC)
    target_compile_options(imgui PRIVATE /W0)
  else()
    target_compile_options(imgui PRIVATE -w)
  endif()

  add_library(pf_kit_sdl STATIC kit_sdl/canvas_imgui.cpp kit_sdl/sdl_host.cpp)
  target_include_directories(pf_kit_sdl PUBLIC kit_sdl)
  target_include_directories(pf_kit_sdl SYSTEM PRIVATE ${stb_SOURCE_DIR})  # (SYSTEM: stb's warnings are not ours)
  target_link_libraries(pf_kit_sdl PUBLIC pf_kit imgui SDL3::SDL3-static)
  if (MSVC)
    target_compile_options(pf_kit_sdl PRIVATE /W3)
  endif()

  file(GLOB pf_app_sources CONFIGURE_DEPENDS PUDForgeApp/*.cpp PUDForgeApp/mods/*.cpp)
  # res/lang/languages.cpp: the translation tables, made by scripts/ui_lang_gen.py from res/lang/*.tsv (checked in;
  # the test ui_lang_gen says when it is stale).
  add_executable(PUDForgeApp WIN32 MACOSX_BUNDLE ${pf_app_sources} PUDForgeApp/res/lang/languages.cpp)
  # The user guide (docs/user_guide.md -> PUDForgeApp/res/user-guide.html, scripts/make-help.ps1): build output that is
  # checked in, because the conversion needs PowerShell. Made again when the Markdown changes and PowerShell is there;
  # elsewhere the checked-in page is used as it is.
  find_program(PF_GUIDE_POWERSHELL NAMES pwsh powershell)
  if (PF_GUIDE_POWERSHELL)
    set(pf_guide "${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeApp/res/user-guide.html")
    set(pf_guide_icon "${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeWin/app-icon-src.png")  # (missing: a header without the icon)
    add_custom_command(
      OUTPUT "${pf_guide}"
      COMMAND "${PF_GUIDE_POWERSHELL}" -NoProfile -ExecutionPolicy Bypass
              -File "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/make-help.ps1"
              -Sheet "${CMAKE_CURRENT_SOURCE_DIR}/../docs/user_guide.md"
              -Icon "${pf_guide_icon}"
              -Out "${pf_guide}"
      DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../docs/user_guide.md" "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/make-help.ps1"
      COMMENT "Converting user_guide.md -> user-guide.html"
      VERBATIM)
    add_custom_target(PUDForgeGuide DEPENDS "${pf_guide}")
    add_dependencies(PUDForgeApp PUDForgeGuide)
  endif()
  target_include_directories(PUDForgeApp PRIVATE PUDForgeApp PUDForgeApp/res PUDForgeCore)
  target_include_directories(PUDForgeApp SYSTEM PRIVATE ${stb_SOURCE_DIR})
  target_link_libraries(PUDForgeApp PRIVATE pudforge_editor pf_kit_sdl)
  set_target_properties(PUDForgeApp PROPERTIES OUTPUT_NAME PUDForge)
  # A preview build (.github/workflows/preview.yml passes its run number) looks for newer previews too, and names
  # itself <version>-preview.<run> to the update check (updates.cpp).
  set(PF_PREVIEW_RUN "" CACHE STRING "The preview's run number (empty: a stable build)")
  if (PF_PREVIEW_RUN)
    target_compile_definitions(PUDForgeApp PRIVATE PF_PREVIEW_RUN=${PF_PREVIEW_RUN})
  endif()
  # A public build (a release) leaves out the tools that wait for a review (StarDraft's SHL-78; app_commands.h:
  # kPublicBuild).
  option(PF_PUBLIC_BUILD "A public build: the tools that wait for a review are left out" OFF)
  if (PF_PUBLIC_BUILD)
    target_compile_definitions(PUDForgeApp PRIVATE PF_PUBLIC_BUILD=1)
  endif()
  if (MSVC)
    # The program writes what it does to stdout in its test modes, and a
    # console subsystem is what lets a shell see that and the exit code. The
    # console that a double-click would open is detached at startup instead.
    target_link_options(PUDForgeApp PRIVATE /SUBSYSTEM:CONSOLE)
    target_compile_definitions(PUDForgeApp PRIVATE NOMINMAX)
  endif()
  # The app icon (tools/icongen, imported by tools/import_icons.py): the .ico as
  # the exe's first icon on Windows (SDL takes the window's icon from it too),
  # the .icns in the bundle on macOS.
  if (WIN32)
    target_sources(PUDForgeApp PRIVATE PUDForgeApp/res/pudforge.rc)
  elseif (APPLE)
    target_sources(PUDForgeApp PRIVATE PUDForgeApp/res/pudforge.icns)
    target_link_libraries(PUDForgeApp PRIVATE "-framework CoreFoundation")  # (system_look.cpp: the accent color)
    # The macOS shell (native_shell.h): the system's menu bar, context menus and the title bar's document, in
    # Objective-C++ (mac_shell.mm, without ARC).
    target_sources(PUDForgeApp PRIVATE PUDForgeApp/mac_shell.mm)
    target_link_libraries(PUDForgeApp PRIVATE "-framework Cocoa")
    set_source_files_properties(PUDForgeApp/res/pudforge.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(PUDForgeApp PROPERTIES MACOSX_BUNDLE_ICON_FILE pudforge.icns)
  endif()
  # The icon atlases go beside the program (res/), and on macOS in the bundle's
  # Contents/Resources: SDL_GetBasePath() is that folder for a program in a
  # bundle, so main.cpp finds them the same way on every system.
  if (APPLE)
    file(STRINGS PUDForgeEditor/version.h pf_version_line REGEX "#define PF_APP_VERSION_STR ")
    string(REGEX MATCH "[0-9]+(\\.[0-9]+)*" pf_bundle_version "${pf_version_line}")
    set_target_properties(PUDForgeApp PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeApp/Info.plist.in
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${pf_bundle_version}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${pf_bundle_version}")
    set(pf_resource_dir $<TARGET_BUNDLE_CONTENT_DIR:PUDForgeApp>/Resources)
  else()
    set(pf_resource_dir $<TARGET_FILE_DIR:PUDForgeApp>)
  endif()
  file(GLOB pf_atlases ${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeApp/res/atlas-*.png)
  add_custom_command(TARGET PUDForgeApp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${pf_resource_dir}/res
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${pf_atlases} ${pf_resource_dir}/res
    # Help > User Guide opens it from beside the program, so F1 works offline.
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeApp/res/user-guide.html ${pf_resource_dir}/)
  # PUDForge Testing.exe, at the top of the checkout: builds the newest commit of next and runs it (src/tools).
  if(MSVC)
    add_executable(PUDForgeTesting tools/testing_launcher.cpp)
    target_compile_features(PUDForgeTesting PRIVATE cxx_std_17)
    target_compile_definitions(PUDForgeTesting PRIVATE UNICODE _UNICODE PF_TESTING_REPO=L"${CMAKE_CURRENT_SOURCE_DIR}/..")
    set_target_properties(PUDForgeTesting PROPERTIES OUTPUT_NAME "PUDForge Testing"
      RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}/.."
      RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}/..")
  endif()
  # w2r_probe: reads the running game's campaign state to check the addresses against a new build (src/tools, read
  # only, not shipped).
  if(MSVC)
    add_executable(w2r_probe tools/w2r_probe.cpp)
    target_link_libraries(w2r_probe PRIVATE pudforge_editor)
    target_compile_definitions(w2r_probe PRIVATE UNICODE _UNICODE)
  endif()
  if(WIN32 AND NOT MSVC)
    target_link_libraries(PUDForgeApp PRIVATE winhttp bcrypt)  # (MSVC takes them from the #pragmas: help dialogs, updates)
  endif()
  # Check for Updates and Report an Issue off Windows: libcurl, loaded at run
  # time (help_dialogs.cpp), so only its header is needed here. Without it the
  # two items open the web page instead.
  if (NOT WIN32)
    find_package(CURL QUIET)
    if (CURL_FOUND)
      target_include_directories(PUDForgeApp PRIVATE ${CURL_INCLUDE_DIRS})
      target_compile_definitions(PUDForgeApp PRIVATE PF_HAVE_CURL=1)
      target_link_libraries(PUDForgeApp PRIVATE ${CMAKE_DL_LIBS})
    else()
      message(STATUS "No libcurl headers: Check for Updates and Report an Issue will open the web page instead")
    endif()
  endif()
endif()
