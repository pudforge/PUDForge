# PUDForge

PUDForge is a Warcraft II map editor and mod tool for Windows, macOS and Linux.
It reads and writes `.pud` maps for both the Battle.net edition and Warcraft II
Remastered, and it makes, installs and plays mods (`.w2mod`) for Warcraft II
Remastered.

**RuneFoundry is now part of PUDForge.** Its Editor is the mod project and its
Launcher is Game > Mods. Installed mods, the backup vault and `.w2mod` files
carry over, and RuneFoundry projects open in PUDForge. See
[Coming from RuneFoundry](docs/user_guide.md#coming-from-runefoundry).

![Downloads](https://img.shields.io/github/downloads/pudforge/PUDForge/total)

[Download the latest release](https://github.com/pudforge/PUDForge/releases/latest)
[Feature walkthrough](https://www.youtube.com/watch?v=nTLuCuUqlOg)

A browser or a scanner sometimes calls the download a virus. It is not one - an
unsigned release is a file nothing has seen before and nobody's name is on, and
some scanners guess at that. Releases are being signed by SignPath Foundation
to stop it, and each one publishes the SHA-256 of the file GitHub Actions built;
[`docs/releasing.md`](docs/releasing.md) has the detail.

## Documentation

- [`docs/user_guide.md`](docs/user_guide.md) - the editor and the mod tools:
  what is on screen, what the tools do, and the behaviours that are not obvious.
- [`CHANGELOG.md`](CHANGELOG.md) - what changed in each release. It is also
  what the GitHub release notes are made of.
- [`docs/releasing.md`](docs/releasing.md) - how a release is cut, which is a
  push to `master` with a new version in `version.h`.
- [`docs/MOD_PROJECTS.md`](docs/MOD_PROJECTS.md) - how RuneFoundry moved into
  PUDForge: the formats, the compatibility rules and the running game.
- [`docs/REWRITE.md`](docs/REWRITE.md) - the SDL3 program's layout.
- [`docs/hd_art.md`](docs/hd_art.md) - the Remastered artwork module and what
  was measured for it.

## Building

CMake 3.16 or later and a C++17 compiler: Visual Studio 2022 on Windows, Clang
or GCC elsewhere. SDL3 and Dear ImGui are fetched by the configure step. From
the repo root:

```powershell
cmake -S src -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -- -m      # build/Release/PUDForge.exe
ctest --test-dir build -C Release -j4
```

On Windows, `.\scripts\run.ps1 [map.pud]` builds and starts it in one step (it
closes a PUDForge running from `build` first, which would block the link).

```sh
cmake -S src -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build && ctest --test-dir build -j4
```

On Linux, SDL needs its development packages; `.github/workflows/ci.yml` lists
them. Check a change to the window without showing one:

```sh
build/PUDForge --snapshot shot.png map.pud
build/PUDForge --render map.pud --out map.png
build/PUDForge --render map.pud --art remastered --width 2048 --out map-hd.png
```

## Game data

The editor draws with the tilesets, sprites and portraits from a Warcraft II
install, which are not redistributable and are not in this repository. Either
Battle.net Edition or Warcraft II Remastered works. Mod projects and the Mods
window need Warcraft II Remastered; installing and playing mods needs Windows.

**An install is required.** On its first run PUDForge lists the copies it found
and asks which to use; closing that window closes the editor. Tools > Select
Warcraft II Data changes the choice later.

## Tests

`ctest` runs the C++ suite. The tests that need real maps, artwork or a
Remastered install skip cleanly when none is present, so a fresh clone gets a
meaningful run from the fixtures in `test/fixtures/`. No test writes to the
game folder, the backup vault or the game's memory.

```sh
./build/pf_tests . --group terrain --filter shore
```

## Layout

```
src/PUDForgeCore/     the core - every map and game-file rule, behind a C ABI
  include/pudforge/pudforge.h   the ABI itself
  overrides/                    hand-written judgement, one file per decision
src/PUDForgeEditor/   the editor library (pfe::): window-free and tested
  mods/                         mod projects, packages, install, vault, scenario rules
src/kit/, kit_sdl/    the control kit and its SDL3 host
src/PUDForgeApp/      the program
src/Tests/            the C++ suite - one file per subject area
data/                 the retail UDTA/UGRD payloads default_data.cpp is built from
test/fixtures/        community maps and RuneFoundry's files, so the suite means something without the corpus
tools/icongen/        the UI icons
tools/app-icon/       the program's icon, the pixel-art scroll (tools/make_app_icon.py)
packaging/            the macOS and Linux packages
scripts/              the help builder, release preparation and the text checks
```

## Credits, Acknowledgements & Inspiration

- **Daniel Lemberg**, **Simon Pelsser** and **Lasse Jensen** - Community driven PUD format spec.
- **Alexander Cech** - PUDDraft and WarDraft, PUD format spec.
- **Simon Pelsser** - War2Unit.
- **Scott Sipe** - UDTAed.
- **[Mistral](https://github.com/Mistral-war2ru)** - War2mod and the War2 Trigger Editor.
- **Ladislav Zezula** - StormLib.

Warcraft II and all related intellectual property are owned by Blizzard
Entertainment. This project is an unofficial fan-made tool and is not affiliated
with, endorsed by, or sponsored by Blizzard Entertainment. All rights reserved.

## Licence

MIT, with one exception it names: the PKWARE decoder in
`src/PUDForgeCore/mpq.cpp` is derived from Mark Adler's zlib-licensed `blast.c`
and carries its attribution in place.

No Warcraft II data or artwork is included in this repository.