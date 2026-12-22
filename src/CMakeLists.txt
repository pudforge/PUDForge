# Build for the shared core, the editor library, their tests and the editor
# (PUDForgeApp, SDL3 on the control kit).
#
# Everything is C++17 and builds on Windows (MSVC), macOS and Linux.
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
  Tests/test_overview.cpp
  Tests/test_recovery.cpp
  Tests/test_surprise.cpp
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
  Tests/test_camera.cpp
  Tests/test_triggers.cpp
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
  PUDForgeEditor/map_overview.cpp
  PUDForgeEditor/recovery.cpp
  PUDForgeEditor/surprise_map.cpp
  PUDForgeEditor/map_camera.cpp
  PUDForgeEditor/unit_tools.cpp
  PUDForgeEditor/recent_files.cpp
  PUDForgeEditor/workspaces.cpp
  PUDForgeEditor/triggers.cpp
  PUDForgeEditor/triggers_json.cpp
  PUDForgeEditor/triggers_blocks.cpp
  PUDForgeEditor/triggers_check.cpp
  PUDForgeEditor/location_edit.cpp
  PUDForgeEditor/triggers_view.cpp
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
  PUDForgeEditor/mods/campaign_art.cpp
  PUDForgeEditor/mods/project_maps.cpp
  PUDForgeEditor/mods/mod_graphics.cpp
)
target_link_libraries(pf_tests PRIVATE pudforge)
target_include_directories(pf_tests PRIVATE PUDForgeCore)
target_include_directories(pf_tests PRIVATE PUDForgeEditor)  # (the mods library's own includes: "json.h", "mods/...")
# Register each group separately so `ctest -j` runs them in parallel, in their
# own processes. Per-test registration would be finer but slower: every process
# rediscovers the map corpus, and that walk costs more than most single tests.
foreach(group format terrain units art api editor update dock custom_terrain immersive shell pathing overview recovery surprise cli w2r_art mods mod_project mod_install mod_workspaces scenario camera triggers)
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
  PUDForgeEditor/map_overview.cpp
  PUDForgeEditor/recovery.cpp
  PUDForgeEditor/surprise_map.cpp
  PUDForgeEditor/map_camera.cpp
  PUDForgeEditor/unit_tools.cpp
  PUDForgeEditor/recent_files.cpp
  PUDForgeEditor/workspaces.cpp
  PUDForgeEditor/triggers.cpp
  PUDForgeEditor/triggers_json.cpp
  PUDForgeEditor/triggers_blocks.cpp
  PUDForgeEditor/triggers_check.cpp
  PUDForgeEditor/location_edit.cpp
  PUDForgeEditor/triggers_view.cpp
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
  PUDForgeEditor/mods/campaign_art.cpp
  PUDForgeEditor/mods/project_maps.cpp
  PUDForgeEditor/mods/mod_graphics.cpp)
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
    set(pf_guide_icon "${CMAKE_CURRENT_SOURCE_DIR}/../packaging/linux/icons/hicolor/128x128/apps/io.github.pudforge.PUDForge.png")  # (missing: a header without the icon)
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
  # The commit and the build's date for the title bar, written again at every build (cmake/build_info.cmake).
  set(pf_build_info "${CMAKE_CURRENT_BINARY_DIR}/generated/build_info.cpp")
  add_custom_target(pf_build_info
    COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DIN=${CMAKE_CURRENT_SOURCE_DIR}/PUDForgeApp/build_info.cpp.in
            -DOUT=${pf_build_info} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_info.cmake
    BYPRODUCTS ${pf_build_info})
  target_sources(PUDForgeApp PRIVATE ${pf_build_info})
  add_dependencies(PUDForgeApp pf_build_info)
  # An alpha build (.github/workflows/alpha.yml passes its time, yyyymmddhhmm in UTC) follows the alpha track by
  # default, and names itself <version>-alpha.<time> to the update check (updates.cpp).
  set(PF_ALPHA_STAMP "" CACHE STRING "The alpha build's time, yyyymmddhhmm (empty: a stable build)")
  if (PF_ALPHA_STAMP)
    target_compile_definitions(PUDForgeApp PRIVATE PF_ALPHA_STAMP=${PF_ALPHA_STAMP})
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
    target_sources(PUDForgeApp PRIVATE PUDForgeApp/mac_shell.mm PUDForgeApp/mac_input.mm)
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
    # (MSVC takes these from the #pragmas: help dialogs, updates, crash reports, the game watcher, file types, mods)
    target_link_libraries(PUDForgeApp PRIVATE winhttp bcrypt dbghelp psapi shell32 advapi32)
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
