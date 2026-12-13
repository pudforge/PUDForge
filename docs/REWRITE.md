# The rewrite: PUDForge on SDL3

Branch `next`. The goal is one program for Windows, macOS and Linux, built the way
StarDraft's SDL editor is built, with **feature parity** with the Win32 client
before the Win32 client is deleted.

## Architecture

| Layer | Path | |
|---|---|---|
| Core | `src/PUDForgeCore/` | unchanged: every map rule, behind the C ABI |
| Editor | `src/PUDForgeEditor/` | window-free and tested: `Editor`, `UpdateFeed`, `Settings` (JSON), `Commands`/`Keymap`, `DockLayout` |
| Kit | `src/kit/` | StarDraft's control kit: `Canvas`, `View`, `Router`, `Host`, the widgets (namespace `ui::kit`) |
| Kit on SDL | `src/kit_sdl/` | `ImguiCanvas` (Dear ImGui as a rasterizer only), `SdlHost` (a window per root view, popups, dialogs, snapshots) |
| App | `src/PUDForgeApp/` | the program: `App` state, `MainWindow`, `MapView`, panels, dialogs, commands |
| Classic | `src/PUDForgeWin/` | the Win32 client, built only with `-DPF_BUILD_CLASSIC=ON`, the reference until parity |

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

## Parity checklist

Done is checked. The reference is the Win32 client on `master`.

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
- [x] Map window: Properties, Players, Units (UDTA), Upgrades (UGRD), Restrictions (ALOW), Statistics
- [x] Place start locations, randomize light and dark, Check map
- [x] Convert units, AI scripts, Export PNG, Options, Select Warcraft II data
- [x] About, User guide, Check for updates, Report an issue
- [ ] Update install (the release asset is still the Win32 exe; previews and the release need one asset per OS first)
- [x] Networking on macOS and Linux (libcurl, loaded at run time; without it the two items open the web page)

### Platform
- [ ] Crash reports, update install, `--render` / `--tilesheet` CLI
- [ ] Strings in one table (the Win32 client's Strings.rc)
- [x] CI for Windows, macOS and Linux; preview packages (Windows zip, Linux tar.gz, macOS .app zipped, signed ad hoc)
- [ ] Release packaging for macOS and Linux on master (signing, notarization, an icon for the .app)
- [ ] Delete `src/PUDForgeWin`, update CLAUDE.md and the docs

### StarDraft extras
- [x] Generalized symmetry (rotations, owner remap per copy): `PUDForgeEditor/Symmetry.*`, Edit > Symmetry, Symmetry Options
- [x] Immersive mode (hidden: the About logo's 20th click unlocks it): edits give sounds, tile shards, dust and a shake; `PUDForgeEditor/edit_watch.*` finds the edits, `PUDForgeApp/immersive.*` plays them
- [ ] Resize and crop tool, shape tools, stamps, pathing overlay, start page

### Remastered artwork
- [x] View > Remastered Artwork (Ctrl+Shift+H) and Options > Artwork, greyed with the reason where there is none; import on a thread with progress in the status bar, cache in the settings folder; terrain and sprites drawn at 64 px a tile when zoomed in past 100% (`PUDForgeApp/hd_art.*`, `MapView::composeTilePx`)
- [ ] The palettes, the unit icons and the minimap in Remastered art; the HD cache's command icons
