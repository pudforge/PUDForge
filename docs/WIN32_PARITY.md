# Win32 parity audit

**Closed (December 2026).** Nothing below is MISSING or PARTIAL any more, the
IN PROGRESS items are done (`docs/REWRITE.md`), and the Win32 client is
deleted. The sources named below are at tag `v0.1.80`. Kept as the record of
what the SDL3 program had to match.

Every user-facing feature of the Win32 client (`src/PUDForgeWin`) and where it
stands in the SDL3 app (`src/PUDForgeApp`, `src/PUDForgeEditor`). The Win32
client is deleted only when nothing below is MISSING or PARTIAL, or the item
has been moved to DROPPED-OK on purpose.

Status:

- **HAVE**: the new app does it (same command id, or an equivalent that covers it).
- **PARTIAL**: some of it is there; the last column says what is not.
- **MISSING**: not in the new app.
- **DROPPED-OK**: not needed; the last column says why.
- **IN PROGRESS**: another agent is working on it now (start page, tabs, single
  instance, crash reports, smooth zoom, cards, Display card, pathing overlay,
  theme, options tabs, update check, focus rings). Not counted as missing.

Sources are Win32 ids from `PUDForge.rc` / `resource.h`, or a file and
function. New-app command ids are the `defineCommand` ids.

## File

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| New Map (Ctrl+N): tileset, size | `IDM_FILE_NEW`, `IDD_NEW_MAP` | HAVE | `file.new`, `generate_dialog.cpp` (one New Map window: Blank or Generate) |
| Generate a Map (Ctrl+G) | `IDM_FILE_GENERATE`, `IDD_GENERATE` | HAVE | `file.generate`; see Dialogs |
| Open (Ctrl+O), remembers the folder | `IDM_FILE_OPEN` | HAVE | `file.open`, `File/Folder` setting |
| Open from an Archive | `IDM_FILE_ARCHIVE`, `IDD_ARCHIVE` | HAVE | `file.archive`, `archive_dialog.cpp` (find box, list, Browse) |
| Save (Ctrl+S), Save As (Ctrl+Shift+S) | `IDM_FILE_SAVE`, `IDM_FILE_SAVE_AS` | HAVE | `file.save`, `file.saveAs` |
| Offer to place start locations before a save | `main.cpp OfferStartLocations` | HAVE | `offerStartLocations` |
| Rebuild `REGM` on save | `main.cpp Save` | HAVE | `App::save` calls `pf_map_rebuild_regions` |
| Ask to save unsaved changes (open, new, exit) | `main.cpp ConfirmDiscard` | HAVE | `App::confirmDiscard`, per tab |
| Recent Maps submenu (10) | `IDM_FILE_RECENT_FIRST` | HAVE | "Recent Files" in File, `App::addRecent` |
| Exit | `IDM_FILE_EXIT` | HAVE | `file.exit` (Alt+F4); new `file.close` (Ctrl+W) too |
| Open a map given on the command line (file association) | `wWinMain` argv[1] | HAVE | `main.cpp` opens every path argument |
| Drop a file on the window to open it | `WM_DROPFILES` | HAVE | `setDropHook` |
| Empty 64x64 forest map when started without a file | `wWinMain` `AdoptMap(pf_map_create…)` | IN PROGRESS | start page replaces it |
| Title bar: file name, dirty mark, version | `RefreshTitle` | HAVE | `App::updateTitle` |
| Autosave / backup | (none in Win32) | DROPPED-OK | Win32 has no such feature |

## Edit

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Undo (Ctrl+Z), Redo (Ctrl+Y, Ctrl+Shift+Z) | `IDM_EDIT_UNDO/REDO` | HAVE | `edit.undo/redo`, names the step |
| Cut, Copy, Copy the Terrain, Copy the Units, Paste | `IDM_EDIT_CUT/COPY/COPY_TERRAIN/COPY_UNITS/PASTE` | HAVE | `edit.cut/copy/copyTerrain/copyUnits/paste` |
| Turn the paste: Ctrl+H, Ctrl+J, Ctrl+R | `IDM_EDIT_PASTE_FLIP/MIRROR/ROTATE` | HAVE | `edit.flipClip/mirrorClip/rotateClip` |
| Blend a Paste into Its Surroundings | `IDM_OPT_FIT_PASTE` | HAVE | `edit.fitPaste` |
| Fill the Terrain Rectangle | `IDM_EDIT_FILL` | HAVE | `edit.fill` |
| Assign to Player submenu (every supported slot, named with colour) | `IDM_EDIT_OWNER_FIRST` | HAVE | `edit.assign.<slot>` for every `pf_player_is_supported` slot (Neutral too), named by `pf_player_name`, enabled on a map and doing what the number keys do (`giveToPlayer`) |
| 1-8 give the selection / set the next unit's player / retarget an armed paste | accelerators `1`-`8`, `GiveSelectionTo` | HAVE | `units.owner.N`, `map_view.cpp` paste retarget |
| Set Active / Set Passive (Ctrl+Shift+A / D), ticked for the selection's state | `IDM_EDIT_SET_ACTIVE/PASSIVE` | HAVE | ticked from `Editor::SelectedActivity` (neither when mixed); the status bar counts what changed |
| Select Tiles (Ctrl+T), Select Units (Ctrl+U) | `IDM_TOOL_TERRAIN_SELECT/UNIT_SELECT` | HAVE | `edit.selectTiles/selectUnits` |
| Duplicate the Selected Unit (Ctrl+D) | `IDM_EDIT_DUPLICATE` | HAVE | `edit.duplicate` |
| Delete Selected Units (Del) | `IDM_EDIT_DELETE` | HAVE | `edit.delete` |
| Smaller / bigger brush ([ and ]) | `IDM_EDIT_BRUSH_SMALLER/BIGGER` | HAVE | `brush.smaller/bigger` |

## View

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Mode: Terrain (T), Units (U), Movement (M) | `IDM_VIEW_MODE_*` | HAVE | `mode.terrain/units/movement` |
| Units filter: All, None, Ground, Flying, Buildings | `IDM_VIEW_UNITS_*` | HAVE | `view.units.*` |
| Layer: None, Regions, Tile IDs | `IDM_VIEW_LAYER_*` | HAVE | `view.layer.*` |
| Tile Grid (G) | `IDM_VIEW_GRID` | HAVE | `view.grid` |
| Active and Passive (A) | `IDM_VIEW_ACTIVITY` | HAVE | `view.activity` |
| Animate the Water | `IDM_VIEW_WATER` | HAVE | `view.water`, saved |
| Sight and Range of the selected units | `IDM_VIEW_REACH` | HAVE | `view.reach`, saved |
| Find a Unit (Q) | `IDM_VIEW_QUICK_PICK`, `IDD_QUICK_PICK` | HAVE | `view.quickPick` |
| Terrain Ring (Space) | `IDM_VIEW_TERRAIN_RING` | HAVE | `view.terrainRing` |
| Zoom: Fit (0), In (+), Out (-), 50/100/200/400 %, number pad +/- | `IDM_VIEW_ZOOM_*` | HAVE | `view.fit/zoomIn/zoomOut/zoomN`; keypad mapped in `sdl_host.cpp` |
| Zoom to the Selection (Ctrl+E) | `IDM_VIEW_ZOOM_SELECTION` | HAVE | `view.zoomSel`, Ctrl+E (no other command has it) |
| Go to Start submenu (one item per player, greyed without a start location) | `IDM_VIEW_GOTO_START_FIRST`, `GoToStart` | HAVE | `view.gotoStart.0`-`7` under View > Go to Start; the view glides there |
| Toolbar toggle | `IDM_VIEW_TOOLBAR` | HAVE | `view.bars` (tool bar and status bar together) |
| Status Bar toggle | `IDM_VIEW_STATUSBAR` | DROPPED-OK | joined with the tool bar in `view.bars`; `view.mapOnly` (F11) hides everything |
| Tool Panels toggle | `IDM_VIEW_TOOLBARS` | HAVE | `view.mapOnly` (F11), and View > Panels per panel |
| Minimap toggle | `IDM_VIEW_MINIMAP` | HAVE | View > Panels > Minimap |
| Remastered artwork | `IDC_OPT_HD_ART` | HAVE | `view.remastered` (Ctrl+Shift+H) and Options |

## Map

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Map Properties (Ctrl+Shift+P) | `IDM_MAP_PROPERTIES` | HAVE | `map.properties` |
| Player Properties (Ctrl+Shift+Y) | `IDM_MAP_PLAYERS` | HAVE | `map.players` |
| Unit Properties (Ctrl+Shift+U) | `IDM_MAP_UNIT_DATA` | HAVE | `map.units` |
| Upgrade Properties (Ctrl+Shift+G) | `IDM_MAP_UPGRADES` | HAVE | `map.upgrades` |
| Restrictions (Ctrl+Shift+N) | `IDM_MAP_RESTRICTIONS` | HAVE | `map.restrictions` |
| Map Statistics (Ctrl+Shift+I, Ctrl+I) | `IDM_MAP_STATS` | HAVE | `map.statistics` |
| Place Start Locations | `IDM_MAP_PLACE_STARTS` | HAVE | `map.placeStarts` |
| Randomize Light and Dark | `IDM_MAP_RANDOM_SHADES` | HAVE | `map.randomShades` |
| Check Map | `IDM_MAP_VALIDATE` | HAVE | `map.check` |

## Units and Select

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Units menu: every placeable unit by race and kind, arms the place tool | `IDM_UNITS_FIRST`, `FillUnitsMenu` | HAVE | `units.place.N`, plus "Unused and Special Units" |
| Select All (Ctrl+A), None (Esc), Invert | `IDM_SELECT_ALL/NONE/INVERT` | HAVE | `edit.selectAll/selectNone/invert` |
| Same Type, Same Player as Selection | `IDM_SELECT_SAME_TYPE/OWNER` | HAVE | `edit.sameType/sameOwner` |
| Select By Kind (10 groups) | `IDM_SELECT_KIND_FIRST` | HAVE | `select.kind.N` |
| Select By Player | `IDM_SELECT_OWNER_FIRST` | HAVE | `select.owner.<slot>`, the same slots and names as Assign; the status bar says how many (`selectByPlayer`) |

## Tools

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Convert Units (from, into, only the selection) | `IDM_TOOLS_CONVERT`, `IDD_CONVERT_UNITS` | HAVE | `tools.convert` |
| AI Scripts (list, summary, listing) | `IDM_TOOLS_AI_SCRIPTS`, `IDD_AI_SCRIPTS` | HAVE | `tools.ai`: the AI Scripts workspace; with no map open, a window |
| Export to a PNG (units, grid, only the rectangle, scale) | `IDM_TOOLS_EXPORT_PNG`, `IDD_EXPORT_PNG` | HAVE | `tools.png` |
| Log (Ctrl+L): dialog with Copy all and Clear | `IDM_TOOLS_LOG`, `IDD_LOG` | HAVE | Log panel's right-click menu: Copy All (the whole log) and Clear. Ctrl+C is the map's Copy while the keymap has it |
| Select Warcraft II Data | `IDM_TOOLS_GAME_FOLDER`, `IDD_GAME_SETUP` | HAVE | `tools.data` (list of installs, Browse) |
| Options | `IDM_TOOLS_OPTIONS`, `IDD_OPTIONS` | HAVE | `tools.options`; options tabs IN PROGRESS |
| Replace Terrain | terrain dock button, `IDD_REPLACE_TERRAIN` | HAVE | `tools.replaceTerrain` and the panel button |
| Decorate with a Terrain (terrain, density) | terrain dock button, `IDD_DECORATE` | HAVE | `tools.decorateTerrain` and the panel button |
| Tile Movement Data dialog | `IDM_TOOLS_MOVEMENT`, `IDD_MOVEMENT` | DROPPED-OK | already off the Win32 menu: painting keeps `SQM ` in step; Movement mode covers the rest |
| Keyboard Shortcuts | (none in Win32) | HAVE | new: `tools.shortcuts` |

## Help

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| User Guide (F1), embedded HTML, no network | `IDM_HELP_GUIDE`, `IDR_USER_GUIDE` | HAVE | `help.guide` opens `user-guide.html` beside the exe, else the web page. Make sure every package ships the file |
| Check for Updates (by hand) | `IDM_HELP_UPDATE`, `IDD_UPDATE` | HAVE | `help.update` (`updates.cpp`), plus a quiet check at the start |
| Update Now: download, check the hash, replace the exe, elevate when needed, offer a restart, remove the old exe next start | `Update.cpp`, `--install-update`, `RemoveOldExe` | HAVE | `updates.cpp` (Windows): the release's Windows zip, its GitHub SHA-256, every file swapped with roll-back, elevated when denied, restart, `.old` files removed at the next start. A release without the zip offers the page |
| Report an Issue (text, include log, version, sent link) | `IDM_HELP_REPORT`, `IDD_REPORT` | HAVE | `help.report` |
| About | `IDM_HELP_ABOUT` | HAVE | `help.about` |

## Map window pages

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| One window with six tabs, OK commits all, Cancel discards | `IDD_MAP_SHEETS` | HAVE | The six pages are the Data (Units, Upgrades, Restrictions) and Properties (Map, Players, Statistics) workspaces of the rail, not a modal window (StarDraft's VIEW-67): Apply commits the workspace's changed pages, Revert discards (`workspace_view.cpp`, pages in `map_window*.cpp`) |
| Properties: description with character count and refusal of characters the game cannot show | `IDD_MAP_PROPERTIES` | HAVE | |
| Properties: tileset change repaints with nearest terrain | `IDC_MAP_TILESET` | HAVE | |
| Properties: resize, new size, 9-way anchor, units lost note, OILM trigger warning | `IDC_RESIZE_*` | HAVE | plus `map.resize` tool (Ctrl+Shift+R) |
| Players: every slot's owner, race (converts units), gold, lumber, oil, AI script, unit count | `IDD_PLAYERS` | HAVE | table layout |
| Players: AI script note, and a button that opens AI Scripts at that script | `Dialogs.cpp BuildPlayerForm activate_side` | HAVE | "View AI Scripts" beside the note opens the AI Scripts workspace (`showAiScripts(start)`) at the row's script |
| Units (UDTA): use game defaults, Reset All, Import, Export, changed mark, right-click reset of a unit or field | `IDD_UNIT_DATA` | HAVE | `map_window_tables.cpp` |
| Upgrades (UGRD): same set | `IDD_UPGRADES` | HAVE | |
| Restrictions (ALOW): defaults, Import, Export, What, per player, allow all / none | `IDD_RESTRICTIONS` | HAVE | grid with a whole-row tick instead of the two buttons |
| Statistics | `IDD_MAP_STATS` | HAVE | |
| Open on a given page and row (from the inspector, units panel, players button) | `OpenMapSheets(page, row)` | HAVE | `showMapWindow(page, row)`: the page's workspace and tab, on that row |

## Dialogs

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Generate: size, tileset, water, coast, forest, rock, landmass, coastline, detail, bases and radius, seed, Another, gold mines, start locations, mirrors, preview, Randomize, Create | `IDD_GENERATE` | HAVE | `generate_dialog.cpp` (refits after create) |
| Select a Tile (custom tile picker) | `IDD_TILE_PICKER` | HAVE | `terrain_panel.cpp` |
| Unit inspector: icon, type, position, player, gold/oil amount, active/passive, unit properties | `IDD_UNIT_INSPECTOR` | HAVE | Inspector panel and `unit.properties` (Enter, double-click) |
| Options: all 11 ticks and the unit artwork list | `IDD_OPTIONS` | HAVE | `showOptions` |
| Options: Reset Everything | `IDC_OPT_RESET` | HAVE | `forgetEverything` |
| First-run setup: asked on the first run even when a game is found, list of installs, Browse, guide button, quit when declined | `IDD_GAME_SETUP`, `ShowGameSetup(…, true)` | HAVE | `showGameSetup(true)` (tools_dialogs.cpp) on the first run (`Game/SetupSeen`) and whenever the remembered folder has gone: the installs found, Browse..., the User Guide link, Quit closes the app. The start page's banner opens the same chooser |
| Report a crash at next start | `Crash.cpp OfferCrashReports` | IN PROGRESS | crash reports |

## Map interaction

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Paint, corner brush, line with Shift | `MapWindow.cpp OnMouseDown/StrokeAt` | HAVE | `map_view.cpp` |
| Spray with a ramp while held | `kSprayTimer` | HAVE | |
| Fill; Shift+fill every tile of that terrain | `FillTerrainEverywhere` | HAVE | |
| Alt held: borrow the other shade | `ApplyShiftShade` | HAVE | `applyShade` |
| Alt+wheel: brush size | `OnWheel` | HAVE | |
| Ctrl+wheel zoom, wheel scroll, Shift+wheel sideways | `OnWheel` | HAVE | smooth zoom IN PROGRESS |
| Arrow keys pan by a tile | `OnKey` | HAVE | Shift pans by 8 |
| Middle button: velocity pan (hold away from the press point, unbounded) | `kPanTimer` | HAVE | grab-and-drag stays the default; View > Map Motion > The Middle Button Scrolls Toward the Pointer gives the velocity pan |
| Ctrl+click eyedropper (terrain, movement value, unit type) | `OnMouseDown` | HAVE | |
| Tile rectangle: Shift adds, Alt subtracts | `rect_pick_` | HAVE | |
| Unit select, Shift adds, band select, drag moves with refusal | `Tool::kSelect` | HAVE | |
| Place, held to place a run, one undo step | `Tool::kPlace` | HAVE | |
| Erase by dragging | `Tool::kErase` | HAVE | |
| Movement paint | `Tool::kWalkable` | HAVE | |
| Armed paste: click places, right button cancels, R/F/M turn it | `OnMouseDown`, `OnKey` | HAVE | |
| Right press puts the tool in hand down without opening a menu | `LeaveActiveTool`, `right_press_consumed_` | HAVE | `rightConsumed_` |
| Double-click a unit opens its properties | `WM_LBUTTONDBLCLK` | HAVE | |
| Unit sounds on select and place | `OnUnitSound` | HAVE | |
| Cursor shows what a click does (cross when aiming a tile or placing, up arrow with Ctrl) | `CursorForTool` | HAVE | a cross for the tools that aim at a tile, paste and stamp; an eyedropper (the Pipette icon) while Ctrl is held; the move cursor over a selected unit |
| Context menu: Unit Properties, Delete, Select all of <type>, Duplicate <type>, Copy, Cut, Paste, Fill, Map Statistics, Report | `main.cpp OnContextMenu` | HAVE | the stray `edit.assign` is an Assign to Player submenu now; Select Every <type> (named), Fill (with a terrain selection), Display Options and Map Statistics added |
| Context menu from the keyboard (Menu key, Shift+F10) at the hovered tile | `WM_CONTEXTMENU` lparam -1 | HAVE | `MapView::key`; the kit has `Key::Menu` |
| Hovered tile and terrain in the status bar | `OnHoverTile` | HAVE | |

## Panels

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Terrain dock: brushes, custom tile, detail, shape, size, mirror, shade, Replace, Decorate, brush name | `Docks.cpp TerrainPanel` | HAVE | `terrain_panel.cpp` |
| Movement palette (classes and Reset) | `TerrainPanel` movement half | HAVE | Movement panel |
| Units dock: player list, Player Properties button, palette by race, all races | `Docks.cpp UnitsPanel` | HAVE | `units_panel.cpp` |
| Palette right-click: columns / fit, unit properties of the cell | `AskDockMenu`, `PickColumns` | HAVE | |
| Dock left or right, widths saved, double-click a seam to reset | `OnDockSide`, `left_dip/right_dip` | HAVE | docking, View > Panels > Reset the Panels |
| Minimap: click and drag to move the view | `Minimap.cpp` | HAVE | plus wheel zoom |
| Tool bar: New, Open, Save, Undo, Redo, Delete, Copy, Cut, Paste, Select Tiles, Select Units | `Toolbar.cpp` | HAVE | |
| Status bar cells: message, hover, zoom, size, selection | `RefreshStatusCells` | HAVE | |
| Report an Issue on every right click (named after what is under the pointer) | `Report.cpp TrackContextMenu`, `ReportAfterRightClick` | HAVE | `contextMenu`, `windowRightClick` |

## CLI

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| `PUDForge map.pud` opens it | `wWinMain` | HAVE | |
| `--version` | `Capture.cpp` | HAVE | |
| `--render map.pud [--out] [--tiles x,y,w,h] [--scale n] [--grid] [--no-units] [--overlay n] [--data dir]`: map to PNG, no window | `Capture.cpp RunCapture` | HAVE | `PUDForgeApp/cli_render.cpp` (before SDL starts), `PUDForgeEditor/render_cli.*` shared with Export PNG; pixel-identical to the Win32 client's on the fixtures |
| `--tilesheet 0-3 [--out] [--columns n]` | `Capture.cpp` | HAVE | same place |
| `--help` (usage) | `Capture.cpp kUsage` | HAVE | the same text; `--version` gives the core's version too, as before |
| `--test-crash` | `Crash.cpp WantsTestCrash` | IN PROGRESS | crash reports |
| `--install-update <target>` (elevated copy) | `Update.cpp RunInstallUpdate` | HAVE | `runInstallUpdate` (`updates.cpp`) |
| `--data`, `--snapshot`, `--run`, `--click`… | (new only) | HAVE | |

## Settings

| Feature | Win32 source | Status | What to do |
|---|---|---|---|
| Editor options (`Editor::SavedOptions`) | `RestoreSettings/SaveSettings` | HAVE | JSON |
| Unit art, vary facing, unit sounds, water, reach | registry `UnitArt`, `VaryFacing`, `UnitSounds`, `Water` | HAVE | `View/*` |
| Window placement, maximized | `Placement` | HAVE | `window_place.cpp` |
| Panel layout, palette columns, panel sides | `LeftDock`, `TerrainColumns`… | HAVE | `DockLayout`, palette scale |
| Recent files, game folder, setup seen | `Recent` key, `GamePath` | HAVE | JSON |
| Reset deletes everything and writes nothing back | `SettingsWereReset` | HAVE | `settingsOff` |
| Bring over a Win32 user's settings (`HKCU\Software\PUDForge`: recent maps, game path, options) on the first SDL run | (new need) | HAVE | `importWin32Settings` (read-only) and `pfe::win32SettingsImport`; dock widths and sides, palette column counts and `SetupSeen` have nothing to become |
| Strings in one table (`Strings.rc`), so a translation is one file | `Strings.rc`, `strings.h` | HAVE | decided (REWRITE.md, Strings): StarDraft's `tr()` keyed by the English text (`PUDForgeEditor/ui_text.h`) for new text; no bulk conversion until a translation is planned |

## MISSING and PARTIAL, by importance

| # | Item | Status | Size |
|---|---|---|---|
| 1 | Update install (download, hash, replace, elevate, restart, remove old exe, `--install-update`) | HAVE | L |
| 2 | Import a Win32 user's registry settings (recent maps, game path, options) on first run | HAVE | M |
| 3 | First-run setup: confirm which install even when one is found; list, Browse, guide link | HAVE | S |
| 4 | Context menu: fix the stray "edit.assign" item; add Select Same Type (named), Fill, Map Statistics | HAVE | S |
| 5 | Go to Start submenu | HAVE | S |
| 6 | `--render` headless map PNG (with `--out`, `--tiles`, `--scale`, `--grid`, `--no-units`, `--overlay`) | HAVE | M |
| 7 | Assign to Player and Select By Player: Neutral slot and colour names | HAVE | S |
| 8 | Log panel: Copy All and Clear | HAVE | S |
| 9 | Cursor per tool (crosshair, eyedropper) | HAVE | S |
| 10 | Keyboard context menu (Menu key, Shift+F10) | HAVE | S |
| 11 | Ctrl+E for Zoom to the Selection | HAVE | S |
| 12 | Set Active / Set Passive check marks for the selection | HAVE | S |
| 13 | Players page: open AI Scripts at the chosen script | HAVE | S |
| 14 | Middle-button velocity pan (or decide grab-and-drag replaces it) | HAVE | S |
| 15 | `--tilesheet` and `--help` | HAVE | S |
| 16 | Strings table (or drop on purpose) | HAVE | M |
