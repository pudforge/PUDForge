# The rewrite: PUDForge on SDL3

Built on the branch `next`, now on `master`. The goal was one program for Windows, macOS and Linux, built the
way StarDraft's SDL editor is built, with **feature parity** with the Win32
client before the Win32 client is deleted.

**Status: complete** (December 2026). Every item below is done, and the Win32
client (`src/PUDForgeWin`) is deleted; it stays in the history and at tag
`v0.1.80`. `docs/WIN32_PARITY.md` is the record of the parity check.

## Architecture

| Layer | Path | |
|---|---|---|
| Core | `src/PUDForgeCore/` | unchanged: every map rule, behind the C ABI |
| Editor | `src/PUDForgeEditor/` | window-free and tested: `Editor`, `UpdateFeed`, `Settings` (JSON), `Commands`/`Keymap`, `DockLayout` |
| Kit | `src/kit/` | StarDraft's control kit: `Canvas`, `View`, `Router`, `Host`, the widgets (namespace `ui::kit`) |
| Kit on SDL | `src/kit_sdl/` | `ImguiCanvas` (Dear ImGui as a rasterizer only), `SdlHost` (a window per root view, popups, dialogs, snapshots) |
| App | `src/PUDForgeApp/` | the program: `App` state, `MainWindow`, `MapView`, panels, dialogs, commands |

- The map is drawn by the core (`pf_map_compose_region`) in chunks of 16x16
  tiles with a margin, so a big sprite over a chunk's edge stays whole; the
  chunks are kit bitmaps and only the touched ones are composed again.
- Pan, zoom and the hovered tile go through the core's `pf_view`, so the zoom
  ladder and pixel rounding match every client.
- Commands are data (`pfe::Commands`): the menus, the tool bar, the context
  menus and the keys all run them by id. Keys are a `pfe::Keymap` the user can
  change; changes are saved as differences.
- Panels dock in two columns of tabbed groups, can be dragged between groups
  and columns, dropped on the map's edge to make a column, or dragged out to
  float in a window of their own. `pfe::DockLayout` is the model and is saved in
  the settings. A floating window has StarDraft's title strip (close, collapse,
  duplicate; drag it over a group or an edge to dock it again). The palettes
  (Terrain, Units, Movement, Custom Terrain) can be duplicated: "terrain#2" is
  a panel with a pick of its own, and the one touched last drives the map's
  tools (`pfe::PaletteStates`).
- Settings are one JSON file: `%APPDATA%\PUDForge\settings.json`,
  `~/Library/Application Support/PUDForge/`, `~/.local/share/PUDForge/`.
- `PUDForge --snapshot out.png map.pud` draws the main window without showing
  it: the headless check for every change to the UI.
- `PUDForge --render map.pud [--out f.png] [--tiles x,y,w,h] [--scale n]
  [--grid] [--no-units] [--overlay n] [--data dir]` draws the map itself (not
  the UI) to a PNG with no window, and `--tilesheet <0-3>` every megatile of a
  tileset; `--help` prints the options. The Win32 client's options, output and
  exit codes (0 written, 1 no map or no game, 2 bad arguments, 3 nothing
  composed, 4 not written). The picture is Tools > Export to a PNG's
  (`pfe::composeMapImage`, `PUDForgeEditor/render_cli.*`;
  `PUDForgeApp/cli_render.cpp` runs it before SDL starts).
- On the first run on Windows, with no `settings.json` yet, the Win32 client's
  settings (`HKCU\Software\PUDForge`: the game folder, the recent maps, the
  editor options, the view settings, the window's place) are copied into it.
  The registry is only read. What each value becomes is
  `PUDForgeEditor/win32_settings.*`.

## Strings

The Win32 client's rule was that user-visible text lived in its string table,
by id, so a translation was one file. The new program takes StarDraft's way instead
(`apps/editor/ui_lang.h` there): the key is the English text itself, written
where it is used, and `pfe::tr(L"...")` (`PUDForgeEditor/ui_text.h`) gives the
translation in the language in use, or the text itself. A language is a table
of English and translated pairs (StarDraft generates them from one `.tsv` a
language); a missing pair shows English, so a half-done translation still works,
and code reads as it shows with no id to look up.

The user-visible text of `src/PUDForgeApp` goes through `tr()` (a format string
before it is filled: `format(tr(L"%d units owned by %ls"), n, who)`, so a
translator sees the whole sentence). A literal in a table made before the
language is chosen (a static, a member's default) stays bare: the canvas
translates a drawn text that is a key (`kit_sdl::setTextTranslator`, as
StarDraft's `sdlTranslate`). Command labels (`defineCommand`) are UTF-8 English
and stay so: `buildMenus` translates them where the menus are built, and the
command finder and the shortcuts list translate them where they show them.

A language is `src/PUDForgeApp/res/lang/<code>.tsv` (English, a tab, the
translation; a `# name:` line gives the language's own name).
`scripts/ui_lang_gen.py` makes `res/lang/languages.cpp` from them; it is checked
in, and the `ui_lang_gen` test fails while it is stale. There is only English
now. Options > General > Language picks one (Automatic: the system's first
language that has a table; `--lang <code>` or `PUDFORGE_LANG` for one run); a
change asks to restart and reopens the open maps (`restartProgram`, the update's
restart).

The style of the text is StarDraft's: a status message is one sentence without
a full stop, starting with a past-tense verb ("Saved the map"), and an empty
list says "None". `scripts/ui_text_lint.py` checks it as the `ui_text_lint`
test (exceptions, each with its reason, in `scripts/ui_text_lint_baseline.txt`;
`--warnings` lists the statuses that do not start with a past-tense verb).

## Parity checklist

Done is checked. The reference was the Win32 client (tag `v0.1.80`).

### Shell
- [x] SDL3 window, GPU device, fonts, icon atlases, display scale
- [x] Menu bar from the command table; context menu on the map
- [x] Tool bar from the command table, with checks and enabled state
- [x] Status bar: message, hovered tile and unit, zoom, size, tileset, unit count
- [x] Several maps open at once, in tabs; drag a file onto the window to open it
- [x] Docking: two columns, tabbed groups, splitters, drag to dock or float, saved
- [x] Palette copies with their own state (StarDraft's panel_state); floating title strip, dock back by dragging; tab menu: Duplicate, Float, Dock Left/Right, Close
- [x] Settings JSON; recent files (10)
- [x] Headless snapshot; `--run <command>` draws the dialogs it opens too
- [x] Keyboard Shortcuts dialog (filter, record, a taken key moves, reset)
- [x] Undo history panel; every step has a name (core `pf_map_history_*`); Edit > Undo names the step
- [x] Terrain ring (tap Space; Space+drag still pans) and Find a Unit (Q)
- [x] StarDraft's rail of workspaces (SHL-11 to SHL-17): Map, Data, Properties, AI Scripts, Help; Ctrl+1..9; the map pages as non-modal pages with Apply and Revert (VIEW-67). The items per document kind are `pfe::railItems` (`PUDForgeEditor/workspaces.*`); the views `PUDForgeApp/workspace_view.*`

### Map view
- [x] Chunked compose, pan (middle button, Space+drag, arrows, wheel, trackpad), zoom (Ctrl+wheel, pinch, keys, ladder)
- [x] Paint, corner brush, spray, fill, fill everywhere (Shift), line (Shift)
- [x] Terrain rectangle select (add, subtract), unit select, band, move with refusal ghost
- [x] Place (with drag runs), erase, eyedropper (Ctrl+click), paste armed with R/F/M and 1-8
- [x] Brush outline, placement and paste ghosts as outlines, symmetry axes
- [x] The unit's sprite in the placement ghost
- [x] Sprites in the paste and refused-move ghosts
- [x] Sight and range rings; animated water
- [x] Unit sounds (an Options change does not cut a clip already playing)
- [x] Double-click opens the unit's properties

### Panels
- [x] Minimap (click and drag to move the view, wheel to zoom), Log
- [x] Terrain: brushes, custom tile picker, detail, shape, sizes, mirrors, shade, Replace, Decorate
- [x] Palette right-click menu: fit to the panel, or scale the tiles (terrain, movement, units)
- [x] Units: player, palette by race, inspector; Units menu, Select > By Kind, 1-8 give or pick the player
- [x] Movement

### Dialogs
- [x] New map, Generate (sliders, seed, mirrors, preview)
- [x] Open from an archive
- [x] Map window: Properties, Players, Units (UDTA), Upgrades (UGRD), Restrictions (ALOW), Statistics; now the Data and Properties workspaces
- [x] Place start locations, randomize light and dark, Check map
- [x] Convert units, AI scripts, Export PNG, Options, Select Warcraft II data
- [x] About, User guide, Check for updates, Report an issue
- [x] Update install on Windows from the `-windows.zip` asset (`updates.cpp`); a release from master carries the zip (`ci.yml`)
- [x] Networking on macOS and Linux (libcurl, loaded at run time; without it the two items open the web page)

### Platform
- [x] Crash reports (`PUDForgeApp/crash.*`, asked about at the next start; `--crash-test`), single instance (`single_instance.*`), .pud file type (Tools menu, Info.plist, `packaging/linux`)
- [x] `--render`, `--tilesheet`, `--help` (see above)
- [x] The Win32 client's settings brought over on the first run (Windows)
- [x] Update install (Windows; macOS and Linux open the release page)
- [x] Strings: StarDraft's `tr()` for new text; no bulk conversion until a translation is planned (see Strings)
- [x] CI for Windows, macOS and Linux; preview packages (Windows zip, Linux tar.gz, macOS .app zipped, signed ad hoc)
- [x] Release packaging on master (`ci.yml`, docs/releasing.md): the Windows zip and `PUDForge.exe` (the Win32 client's updater takes it; the new program then fetches the rest, `completeInstall`), the macOS .app universal, signed and notarized when the Apple secrets are set (`packaging/macos/mac_dist.sh`), the Linux AppImage and tar (`packaging/linux/appimage.sh`)
- [x] macOS shell: the system's menu bar, context menus as NSMenu, the title bar's document and edited dot, Mac key symbols (`native_shell.*`, `mac_shell.mm`); built by CI, not yet tried on a Mac
- [x] Delete `src/PUDForgeWin`, update CLAUDE.md and the docs

### StarDraft extras
- [x] Generalized symmetry (rotations, owner remap per copy): `PUDForgeEditor/Symmetry.*`, Edit > Symmetry, Symmetry Options
- [x] Immersive mode (hidden: the About logo's 20th click unlocks it): edits give sounds, tile shards, dust and a shake; `PUDForgeEditor/edit_watch.*` finds the edits, `PUDForgeApp/immersive.*` plays them
- [x] Start page (`PUDForgeApp/start_page.*`): game data, the four ways to a map, recent maps, help links
- [x] Pathing overlay and rush distance (`PUDForgeEditor/pathing.*`), floating cards over the map (Display, Symmetry Options, Rush Distance), smooth zoom and pan
- [x] Resize and crop tool (Map > Resize Map), shape tools, stamps (Custom Terrain). Shape tools done: Line, Rectangle and Ellipse (outlined or filled) with a ghost, Shift's lock, one undo step, the symmetry copies; Lasso and Magic Wand select, Select > Grow / Shrink (`Editor::PaintShape`, `SelectPolygon`, `SelectConnected`; `PUDForgeApp/shape_tools.cpp`). Polygon and Contour done too (`terrain_overlays.cpp`, `Editor::PathCells`)

### Remastered artwork
- [x] View > Remastered Artwork (Ctrl+Shift+H) and Options > Appearance > Graphics, greyed with the reason where there is none; import on a thread with progress in the status bar, cache in the settings folder; terrain and sprites drawn at 64 px a tile when zoomed in past 100% (`PUDForgeApp/hd_art.*`, `MapView::composeTilePx`)
- [x] The palettes, the unit icons and the minimap in Remastered art; the HD cache's command icons: the terrain palettes, the tile picker and the Custom Terrain panel draw the Remastered tiles whenever it is on; the unit palette, the inspector and the quick pick its command icons (`HUD/Portrait-face`, imported at twice the game's size with the team colour from `Portrait-mask`, `pf_hd_cache_portrait`); the placement, paste and stamp ghosts are Remastered when the map is. The minimap stays the game's: one pixel a tile, a tile's mean colour, which reads terrain and units better than texture would and is what the game's own minimap shows
- [x] The tilesets' own buildings, gold mines, oil patches, walls, runestones, portals and critters (`pf_hd_cache_tileset_sprite`, `hd_sprite_stems`); the animated frames (`_f0`) the first import missed, which gave the Circle of Power its artwork
- [x] Tile size 64 or 96 (Options > Appearance > Graphics, `View/RemasteredTilePx`), a cache for each; measured 89 MB at 64 and 168 MB at 96 (docs/hd_art.md)
