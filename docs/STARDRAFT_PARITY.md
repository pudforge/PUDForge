# StarDraft parity: UI treatments and user-facing features

StarDraft's SDL editor is the model for the new PUDForge app on `next` (see [REWRITE.md](REWRITE.md)). This audit
lists every UI treatment and user-facing feature in StarDraft's specs (`docs/spec/shell.md`, `UX.md`, `map-view.md`,
`terrain.md`, `map-objects.md`, `rendering.md`, `services.md`, `assets.md`, `TRADEOFFS.md`) and its editor sources
(`apps/editor`, `apps/kit`). For each one it records whether the new app (`src/PUDForgeApp`, `src/kit`, `src/kit_sdl`,
`src/PUDForgeEditor`) has it.

Status values:

- **HAVE**: the app has it, in the same way or close enough.
- **PARTIAL**: some of it is there. The row says what is missing.
- **MISSING**: applies to a Warcraft II editor and is not there.
- **N/A**: does not apply. The row says why (StarCraft-only, EUD, triggers, isometric terrain, Cosmonarchy, or a
  section a PUD does not have).

References are StarDraft spec rule ids (SHL-, VIEW-, TER-, OBJ-, RND-, SVC-, UX-, TRD-) or files under
`apps/editor`. The audit is from reading the code on `next`; "verify" means the code suggests it but a snapshot
should confirm it. Sizes in the last section: S (a day or less), M (a few days), L (a week or more).

## Shell & layout

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Window parts: menu bar, top bar, document tabs, work area, status bar | SHL-1, SHL-2 | HAVE | - |
| Menu bar built from the command table; access keys; shortcut after a tab | SHL-19, SHL-29, SHL-32, UX-51 | HAVE | - |
| Every command in the menu bar, gray (not hidden) when it cannot run | SHL-23, SHL-I2, UX-12 | HAVE | - |
| A gray command's tooltip says why it cannot run | UX-41, SHL-I3 | HAVE | `Command::whyNot` (`commands.h`), reasons in `app_commands.cpp`; tooltips (`App::item`, `commandTip`) and Find Command show them. |
| A shortcut for a command that cannot run says what to do in the status bar | SHL-22 | HAVE | `runShortcut` calls `App::refused`: "Did not run <command>: <reason>" in the status bar. |
| Two-key shortcuts with "press the second key" status; Esc cancels | SHL-33, SHL-133 | HAVE | An unknown second key says "No command has <first>, <second>". |
| Default two-key shortcut for every menu command with no key | SHL-32 | HAVE | `pfe::addChordDefaults`: View Ctrl+K x; File, Tools, Help Ctrl+Shift+K x; Edit, Select Ctrl+Shift+L x; Map, Units Ctrl+Shift+J x. Test `every_menu_command_with_no_key_gets_a_two_key_shortcut_with_no_clash`. |
| Keyboard Shortcuts editor: search by name, menu or key; record; conflict "Use here"; reset one/all | SHL-128 to SHL-136 | HAVE | Move it into Options as a tab when Options gets tabs. Check AltGr refusal. |
| Rail of workspaces with Ctrl+1..9 | SHL-11 to SHL-17 | HAVE | 64 px rail at the left edge under the tabs (`workspace_view.*`): Map, Data (units, upgrades, restrictions), Properties (map, players, statistics), AI Scripts, Help at the bottom. Items per document kind in `pfe::railItems` (`workspaces.*`, a mod project's go there); only Help with no map or under the start page; Ctrl+1..9 by place (`view.rail1..9`); the shown item lit with the accent bar; the changed dot; a click takes no focus; Tab, Up, Down, Enter, Space. View > Workspaces lists them with their keys; View > Workspace Rail hides it. The docked panels are the Map workspace's and hide on the others (`layout.inc`'s `mapWs`); floating panels stay. Map-scoped keys do nothing on a page (SHL-130). Tests in `test_shell.cpp`. |
| Two dock columns, tabbed groups, splitters, drag to dock or float, saved layout | SHL-4 to SHL-9 | HAVE | PUDForge goes further (drag between groups, floating title strip). |
| Floating palettes, copies with their own pick | SHL-5, SHL-140, `panel_state.inc` | HAVE | - |
| Main window size, place and monitor kept across starts; a window from a missing monitor opens on the main one | UX-36, RND-46 | HAVE | `window_place.cpp`: `Window/*` in the settings (the last place that was not maximized, and Maximized); 1600 x 1000 points at most 90 % of the work area the first time. |
| Map only (F11): map fills the window, menus hidden, Esc or F11 ends | SHL-10, VIEW-32 | HAVE | View > Map Only (`view.mapOnly`, F11) hides menus, bars, tabs and docks; floating panels stay; Esc ends it when there is no paste, stamp or selection. It does not end on a tab change (the tabs are hidden). |
| Document tabs: name, unsaved dot, x and middle click close, drag to reorder | SHL-42 to SHL-46 | HAVE | - |
| + after the last tab runs File > New | SHL-45 | HAVE | The kit `TabStrip` has `onAdd` (a + after the last tab, `addIcon`); it shows the start page over the maps. The tabs now show whenever a map is open. |
| Ctrl+Tab / Ctrl+Shift+Tab go through the tabs | SHL-47 | HAVE | `window.nextTab` / `window.prevTab` (View > Map Tabs), round at the ends. |
| Tabs wider than the strip scroll; the active tab scrolls into view | SHL-44 | HAVE | `TabStrip::scrolls` (the document tabs); kit test `tab_strip_scrolls_when_the_tabs_do_not_fit`; checked with 10 maps. |
| Opening a map that is open activates its tab with a status message | SHL-48 | HAVE | "<name> is open already." in the status bar. |
| An open replaces an untouched blank map's tab | SHL-50 | HAVE | `Document::blank` (File > New): an open while it is untouched takes its tab (`App::adoptMap`). |
| Dropped files open; a non-map drop says why in the status bar | SHL-51 | HAVE | `App::openDropped`: "Did not open <file>: the file is not a Warcraft II map (.pud)". |
| Close and quit ask Save / Do not save / Cancel per map; Cancel stops the quit | SHL-52, SHL-53, SHL-I8 | HAVE | - |
| Top bar: icon groups, each with a tooltip and its key; gray with its menu item | SHL-57 | HAVE | Tips come from `commandTip(id)` (name and the keymap's key). |
| Modes as the side bars' panel tabs with icon and name (icons only when narrow; the shown tab named) | VIEW-1, views_panel_tabs.inc | DIFFERENT | `DockGroupView` in `main_window.cpp`: the panel tabs are the mode switch (a click on Terrain, Units or Movement picks the mode; the mode in use is filled with the accent's line). No mode control in the top bar (the user's choice): it has the general commands only (SHL-57), and each mode's tools are in its panel (VIEW-3). |
| Turn and mirror buttons only while something is on the cursor to place | SHL-58 | HAVE | Rotate / Flip / Mirror tool bar buttons show only while pasting. |
| Report feedback button at the top bar's right end | SHL-61 | HAVE | - |
| Update button in the top bar while a newer release is known | SHL-61, SVC-19 | HAVE | `updates.cpp`: the tool bar's Update icon while the quiet check knows a newer release; it opens the release notes. |
| Start page: New map / Generate cards, Recent list (list or grid with thumbnails), Open… | SHL-64 to SHL-72 | HAVE | `PUDForgeApp/start_page.*`: game-data banner (Change... / Browse...), cards New Map, Open, Generate, Open from Archive, Recent list, User Guide, GitHub, Report an Issue, version; File > Start Page and the + show it over a map (Esc, a tab, a card or an open puts it away). Left/Right and Enter on the cards, Up/Down/Enter/Delete on the rows. The recent maps as a grid of pictures (the map at a pixel a tile, cached by path and date) or as rows; the two buttons beside Recent switch (`Start/RecentGrid`). |
| Recent entry "Not found" in warning color, sorted last; remove button; Show in folder | SHL-67, SHL-69 | HAVE | `pfe::recentRows` (tested): by file date, missing last with "Not found" in the warning color; remove button on hover and always on a missing row; right-click: Open, Show in Folder, Remove from List. |
| File > Recent: numbered 1-9, 0; "None" when empty; a gone file is removed with a message | SHL-37, SHL-28 | HAVE | `pfe::recentMenuLabel` "1  name" (the number key picks it), the folder beside it, "None" when empty; `App::openRecent` removes a gone file with "<path> is gone; removed from the list". Keeps 10. |
| One New page for every way to make a map (Blank / Generate), live preview, Create gray with the reason | SHL-73 to SHL-75, SHL-I-tradeoff "One page for a new map" | HAVE | `generate_dialog.cpp`: one New Map window, Start from Blank (preview) or Generate; Create gray with the reason in its tip; choices kept for the session. |
| File > Reopen as (another format) | SHL-144 | N/A | StarCraft Remastered / 1.16.1 / Cosmonarchy. A PUD has one format. |
| Program options: list of tabs at the left, changes apply at once, no OK / Cancel; Ctrl+Tab between tabs | SHL-83, SHL-84 | HAVE | `options_dialog.cpp`: General, Appearance, Map, Sounds, Feedback, Artwork, Keyboard, Advanced; each change applies and saves at once; Close only. (No Folders tab: the game folder is Tools > Game Setup.) |
| Reset (asks first, keeps the recent lists, restarts) | SHL-89 | HAVE | PUDForge's Reset Everything also forgets recents; decide whether to keep them. |
| Start options: reopen last session's tabs; open last map | SHL-85, SHL-125 | HAVE | General: "Open the last session's maps on start" (the active tab too) and "Open the last map on start". |
| Single instance: a second start hands its files to the running program | SHL-126 | HAVE | `PUDForgeApp/single_instance.*` (named pipe + mutex on Windows, socket + lock file on Linux; macOS by the system), text `pfe::instanceText` (tested). A start with maps hands them over and ends; snapshots never do. |
| Restart with the open maps (after a language change or an update) | SHL-86, SVC-24 | PARTIAL | After an update: the open paths are saved and the new program opens them once (`Start/ReopenOnce`). No language change yet. |
| Find command (Ctrl+P): every menu item and on/off option, by name, menu or key | SHL-40 | HAVE | `find_command.cpp`: every menu command and tool; words, else letters in order (fuzzy); gray when it cannot run; a check when on. No options outside the menus yet (Options is a dialog). |
| Context menus end with "Report feedback on <thing>…"; right click anywhere gives at least that | SHL-39, SVC-40, SVC-41 | HAVE | `tips.cpp` `contextMenu` / `windowRightClick`: the map, panel tab, palette, custom terrain and Map window table menus; the right-click hook (dialogs, floating panels) and the main window's fallback. Opens Report an Issue with "About <thing>: " in the text. |
| Long menus scroll on a small screen with edge arrows | SHL-138 | HAVE | In the kit. |
| Pop-outs and tooltips stay on the screen's work area | SHL-139 | HAVE | In the kit host. |
| The wheel steps a control only when meant (gesture rule) | SHL-142 | HAVE | In the kit (`wheelMayStep`). |
| Settings in one JSON file; only changes saved; new settings keep the old behavior | SHL-95 to SHL-97 | HAVE | - |
| Hidden extras unlocked by the About logo (20 clicks) | SHL-79 to SHL-82 | HAVE | - |
| Public builds hide tools that wait for review | SHL-78 | HAVE | `-DPF_PUBLIC_BUILD=ON` defines `PF_PUBLIC_BUILD`; `kPublicBuild` in `app_commands.h` for a tool that needs a review gate. |

## Map view

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Zoom at the mouse: the map point under the mouse stays under it | VIEW-21 | HAVE | Ctrl+wheel and pinch zoom at the mouse. |
| Plain wheel zooms (StarDraft) vs plain wheel scrolls (PUDForge) | VIEW-21 | HAVE | The wheel zooms at the mouse, 1.2 times a notch, 1/16 to 16 (`pfe::MapCamera`); `View/WheelZooms` and `view.wheelZooms` are retired. A trackpad's scroll pans (macOS: `mac_input.mm`). |
| Smooth zoom: the zoom glides to its goal (~0.1 s); more notches move the goal | VIEW-24, SHL-92 | HAVE | `pfe::MapCamera::zoomGlide`/`step` (tested in `test_camera.cpp`); Options > Map > Smooth zoom (on); none in snapshots. |
| Smooth pan: jumps glide (~0.2 s): minimap click, Fit, Find a Unit, zoom to selection | VIEW-27, SHL-92 | HAVE | `pfe::MapCamera::glideTo`; a Fit that lands is a fit again; a pan or a wheel zoom stops it. Options > Map > Smooth pan (on). |
| Inertia / momentum after a drag | - | N/A | StarDraft has none either; macOS trackpad momentum comes from the system. |
| Middle button drags the map | VIEW-13 | HAVE | - |
| Middle button hold option: "pan toward the mouse" | VIEW-13, SHL-91 | HAVE | Options > General > Mouse > Middle button hold: Drag map or Pan map (`View/MiddleScrolls`, Drag map is the default). |
| Space+drag pans | REWRITE | RETIRED | Only the middle button moves the map (StarDraft's tradeoff); Space held is the pie palette. |
| Trackpad two-finger pan and pinch zoom | VIEW-23 | HAVE | - |
| macOS smart zoom (two-finger double tap) | VIEW-23, RND-69 | HAVE | `mac_input.mm` (from StarDraft), `MapCamera::smartZoom`. |
| Fit map (Ctrl+H) | VIEW-25 | HAVE | The key is 0 (Ctrl+H is Flip the paste here). At most 4 times; a map opens fitted. |
| Actual size (Ctrl+0) | VIEW-26 | HAVE | View > Zoom > 100% has Ctrl+0 (0 alone is Fit). |
| Zoom keys Ctrl++ / Ctrl+- about the middle | VIEW-22 | HAVE | - |
| Arrow keys scroll the map | VIEW-28 | HAVE | 64 screen pixels a press. |
| Arrow keys move the selected units (Shift: more) | OBJ-25, OBJ-26 | HAVE | Units mode with a selection, not while pasting: a tile, Shift four; all or none by the move's refusal rule (the status bar says why); the presses of a burst (each within a second, no other edit between) are one undo step (`pfe::Nudger`, `PUDForgeEditor/unit_tools.*`, tested). With nothing selected the arrows scroll. |
| Overview: hold Ctrl+Space to see the whole map with an outline; release jumps there | VIEW-29 | HAVE | `map_view_extras.cpp`: Ctrl+Space held fits the map and draws the view's size at the pointer; letting go centres there at the old zoom; a mouse that did not move gives the old view back. The map must have the focus. |
| In-game view: zoom to what the game shows (640 x 480 minus the HUD) | VIEW-30 | HAVE | View > Zoom > In-Game View: zooms to 14 x 14 tiles (the 448 x 448 pixels the game's HUD leaves at 640 x 480) about the middle and frames them; any other zoom ends it. No default key (Ctrl+Shift+G is Upgrade Properties). |
| Grid: G toggles | VIEW-31 | HAVE | - |
| Grid sizes (Ctrl+K and a digit) and Custom size and offset | VIEW-31 | HAVE | View > Grid Size: 1, 2, 4, 8 tiles (Ctrl+K, 1/2/4/8) and Custom... (width, height, x and y offset in tiles). One tile is the core's grid; bigger cells are drawn over the map. Per map, not saved. |
| The camera stays near the map (half a view past each edge); a small map stays centered | VIEW-20 | HAVE | `pfe::MapCamera::clamp`; Resize Map widens the box. |
| Esc in steps: stroke, then tool, then selection | VIEW-15 | HAVE | Esc ends a stroke (paint, spray, place run, stamp, a move) as its one undo step, then puts the tool down, then clears the selection (Select > None). |
| Right click stops place / paste / paint; in Select it opens the map menu, selecting the thing under it first | VIEW-12 | HAVE | - |
| Pipette (Ctrl+click) | VIEW-14, TER-27 | HAVE | - |
| Spray repeats faster while held | VIEW-16 | HAVE | - |
| Cursor shapes: move over a selected unit, fill bucket, resize arrows on handles, hand on minimap | VIEW-17 | HAVE | Fill, pan, minimap hand, a cross over the map with a tool that aims at a tile, an eyedropper with Ctrl, the move cursor over a selected unit, and Resize Map's handles: the arrows of their edge or corner, the move cursor inside. |
| Number row by key place picks or gives the player | VIEW-18, OBJ-30 | HAVE | - |
| Alt+wheel changes the brush size | VIEW-19, TER-19 | HAVE | - |
| Alt+wheel on a tile with no brush steps its variation | VIEW-19, TER-47 | HAVE | With a selection tool or Measure in hand, Alt+wheel steps the tile under the mouse through the drawings the tileset has for its group, one undo step each ("Change Variation"), the symmetry copies too; a brush in hand keeps Alt+wheel for its size (`Editor::StepVariation`, `terrain_overlays.cpp`). |
| Pie palette on Space | VIEW-10, `views_pick_pie.inc` | HAVE | Held (radial.cpp): Terrain mode the terrain ring, Units mode the palette's groups then their units; release picks, the middle changes nothing. Movement mode: Space is the overview. Opens at the mouse, not the map's middle. |
| Quick picker (Q) | VIEW-9, `views_quick_pick.inc` | HAVE | `quick_pick.cpp`: terrains and custom terrain in Terrain mode, units in Units mode. |
| Copy position (map menu) | VIEW-78 | HAVE | The map's right-click menu: "x, y" in tiles to the clipboard, a line for each selected unit; with none, the tile the menu was opened on (a unit's place when one stands there). `pfe::copyPositionText`, tested. |
| Undo names every step; status "Undo: <name>"; history list | VIEW-37 to VIEW-45 | HAVE | - |
| Undo and redo wait for the end of a stroke, with a status message | VIEW-40 | HAVE | During a press that paints, places or moves, Ctrl+Z and Ctrl+Y do nothing and the status bar asks to release the mouse button. |
| Resize map on the map: frame with 8 handles, dim outside, Enter / Esc | VIEW-52 to VIEW-54 | HAVE | - |
| Crop or extend on a picture, in Map properties | VIEW-55 | PARTIAL | The on-map tool covers it; a preview picture in Properties is optional. |
| Stack of units: click again cycles; Alt+click lists the stack | OBJ-23 | HAVE | A click picks the smallest unit there, then the one placed last; a click on the selected unit of a stack selects the next when the button comes up with no move; Alt+click lists the stack in a menu (`pfe::unitsAt`, `nextInStack`, tested). |
| Unit properties on double click and Enter | OBJ-31 | HAVE | Double click on a unit and Enter (map focused, a selection) show the Inspector; Enter on a row of the Unit List too. |
| Select same type / same owner | OBJ-44 | HAVE | - |
| Paste follows the mouse; R / F / M turn and mirror; player keys retarget | OBJ-37, OBJ-39 | HAVE | - |
| Drag to move with a refusal ghost | OBJ-27, REWRITE | HAVE | - |
| Units list: all placed units, search by type or owner, pick jumps there | OBJ-34, `units_list.inc` | HAVE | The Unit List panel (`unitsList`, with the Inspector by default; `units_list.cpp`): unit, player, x, y in the map's order; a search by the words of type and player; a pick selects the units and glides to the first; Delete and undo work in it; it follows the map's selection. No reordering by drag. |
| Modifier mark at the mouse: what a held key does there | `map_mod_mark.inc` | HAVE | A small icon beside the pointer while Shift, Ctrl or Alt changes what a click does there: Add / Remove (a selection), Pipette (Ctrl), Lock / Square / Circle (Shift with a shape or a straight stroke), Fill all (Shift with the bucket), the stack list (Alt on a stack). |
| Selection rendering: unit frames, terrain selection outline in its real shape, band with accent fill | `map_scene.inc` | HAVE | Frames are fixed white; consider a token so the light theme can tune them. |
| Brush outline in the brush's real shape; placement and paste ghosts with sprites | REWRITE | HAVE | - |
| Loading view with progress while a map opens | `views_loading.inc` | N/A | PUDs open in milliseconds. Revisit if the Remastered art load is slow. |
| Immersive mode | VIEW-69 to VIEW-71 | HAVE | - |
| Unit sounds, animated water | REWRITE | HAVE | - |
| Selection on the map for a trigger's value | VIEW-77 | N/A | Triggers are StarCraft-only. |
| Edited graphics, locations, doodads, sprites, layers | VIEW-72 to VIEW-76, OBJ-62 to OBJ-75 | N/A | A PUD has no .dat edits, locations, doodads, sprites or archive files for layers. |

### Overlays

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Display card: every overlay as a row with an eye, in groups; hover previews, click keeps; Turn off all | OBJ-77, OBJ-79 | HAVE | `display_card.cpp`: View > Display > Display Options and the eye in the tool bar. Grid; Map content (units, animated water); Markers (resources and start locations, active and passive, sight and range, symmetry axes); Ground (passability, regions, tile numbers, walkable ground, rush routes). No colour dots on the rows yet. |
| A dot on the tool bar's overlay icon while any overlay is on | OBJ-77 | HAVE | `anyOverlayOn`; the grid, the map content and the axes do not count. |
| Map content toggles (terrain, units, start locations) | VIEW-79 | HAVE | View > Map Content and the Display card's Map content: Terrain, Ground units, Flying units, Buildings, Start locations (core `pf_render_options.hide`), each with its eye; not overlays (no dot, Turn Off All leaves them). Hidden units can still be picked. View > Show Units stays. |
| Terrain flag views: walkable, buildable, water, forest, rock, wall | TER-83 | HAVE | View > Display > Terrain Flags and the Display card: one at a time, the tiles with the flag tinted and its name in the corner; Turn Off All Overlays ends it (`Editor::TerrainFlagAt`). |
| Ranges of the selected units | OBJ-80 | HAVE | Sight and Range. |
| Resource / start markers; zone where a town hall may not go near a gold mine | OBJ-81, OBJ-88 | HAVE | Mark Resources and Start Locations, and Too Close to a Gold Mine (View > Display and the card's Markers): each mine's box grown by the core's clearance (`pf_mine_clearance_tiles`), where a town hall is refused (`pfe::mineZones`, tested against the refusal). |
| Walkable ground islands; paths between start locations with length | `path_overlay.inc`, OBJ-86 to OBJ-90 | HAVE | `PUDForgeEditor/pathing.*` (tested: `pathing` group): a footman's ground less buildings and mines, eight-way steps, no corner squeeze. View > Display > Walkable Ground (an island a tint, the rest dark) and Rush Routes (each pair's shortest walk with tiles and seconds). |
| Rush distance between bases (tool window) | `sdl_rush_panel.inc` | HAVE | Map > Rush Distance: a card listing each pair of start locations, its tiles and about how many seconds a footman takes at Normal speed (an estimate: 16 game cycles a tile, 30 a second); the row under the mouse is drawn stronger on the map, a click glides to the route. No live simulation. |
| Measure: ruler line in tiles; area by brush, rectangle, polygon | TER-121, `area_measure.inc` | HAVE | Tools > Measure (R: a line): the ruler gives tiles, straight length, across and down; an area by brush, rectangle or polygon gives tiles, walkable, buildable and clear of units. Read-only, not in undo; Esc clears it (`Editor::MeasureArea`, `MeasureLineTiles`). |
| Pathing problems (vortex), psi power, creep, fog MASK, stars in space, collision boxes, mining simulation | OBJ-82 to OBJ-84, OBJ-96 to OBJ-99, TER-77 to TER-82, `sdl_mining_panel.inc` | N/A | StarCraft rules (regions, power, creep, MASK section, space tiles, units.dat boxes, the StarCraft mining engine). |

### Minimap

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Map fitted and letterboxed, one pixel per tile | VIEW-33, SHL-7 | HAVE | - |
| Units as dots in the players' colors | VIEW-33 | HAVE | `pf_map_compose_minimap` draws each unit at its footprint in its player's color (mines yellow, oil black). |
| View as a tinted box | VIEW-33 | HAVE | The view's box is filled lightly with the accent under its white frame. |
| Click glides there; drag moves at once | VIEW-34 | HAVE | - |
| Right click opens the dock menu | VIEW-34 | HAVE | `MainWindow::panelMenu` (Float, Dock Left/Right, Close). |
| One Tab stop; arrows move the view by a quarter | VIEW-35 | HAVE | The minimap is focusable (a ring when Tab reached it); the arrows move the view a quarter of its size. |
| Minimap at the top of its column; height follows the map's shape; splitter below | SHL-7 | HAVE | A minimap alone in its group with no dragged height is as high as the map's shape asks at the column's width, at most half the column; dragging the splitter fixes a height. The default layout has no height for it (a layout saved before keeps its 240). |
| Wheel on the minimap zooms | - | HAVE | PUDForge's own. |

### Terrain tools

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Brush shapes (square, circle, diamond), sizes, outline | TER-19 | HAVE | - |
| Brush height different from width (linked or not) | TER-20 | HAVE | The link button in the Size row; unlinked, a second slider sets the height and the value reads W x H. Strokes, lines and spray use the box; saved with the options (`Editor::brush_height`, `BrushFootprint`). The movement brush stays square. |
| Spray with a density | TER-24 | HAVE | - |
| Jumble; Fill with several terrains in patches (Mix) | TER-25, TER-26 | HAVE | Jumble (X, the brush's fifth shape) mixes the terrains already under the brush. Ctrl+click terrains in the palette to fill in patches of them with the brush's terrain; the palette's menu sets the patch size (`Editor::JumbleAt`, `PatchTerrainAt`, `FillPatchesAt`). |
| Shape tools with a ghost: Line, Rectangle, Ellipse, Polygon, Contour, filled forms | TER-32 to TER-35 | HAVE | Line (I), Rectangle (N, Shift+N filled), Ellipse (C, Shift+C filled): the terrain panel's Draw row; the footprint with the terrain's picture while dragging; Shift locks 45 degrees, a square, a circle; one undo step named after the shape, at every symmetry copy (`Editor::ShapeCells`/`ShapeFootprint`/`PaintShape`, `shape_tools.cpp`). Polygon (Y, Shift+Y filled; StarDraft's P places units here): click the corners, Enter, a double click or the first corner closes it, Backspace drops a corner. Contour (O, Shift+O filled): the drag's path. Diamond is not done (a rotated square on square tiles). |
| Lasso, Magic wand, Move selection | TER-30 | HAVE | Lasso (K) and Magic Wand (W) in the Terrain panel's Select row and in Select; Shift adds, Alt takes away (Ctrl is the eyedropper here). The wand takes the connected tiles of the clicked terrain (mostly that terrain), or with Options > Map > Magic wand the same terrain in all four quarters (StarDraft's same tile or same solid terrain). Select > Grow / Shrink the Tile Selection (a tile, the eight neighbours; the map's edge does not shrink), Invert Selection inverts the tiles in Terrain mode. Move: drag inside the selected tiles (StarDraft's M is Movement mode here); the tiles go as one undo step ("Move Tiles"), the place they left takes the ring's terrain and the edges are fitted by the paste path (`Editor::MoveTerrainSelection`). The symmetry's copies do not move. |
| Terrain mask (Alt+click a terrain: paint only over these) | TER-29 | HAVE | Alt+click in the palette, as StarDraft (Alt on the map stays the other shade). The masked terrains carry a mark; strokes, shapes, fills, Replace and Decorate leave other tiles alone; the palette's menu clears it (`Editor::paint_only_over`, `MaskAllows`). |
| Variations strip with hover preview on the map | TER-47, `views_variations.inc` | HAVE | With tiles selected and a selection tool in hand, the terrain panel shows their groups' drawings in place of the brush rows; the mouse over one shows it on the map, a click gives it to the selected tiles of its group, one undo step with the symmetry copies (`Editor::SelectionGroups`, `SetSelectionVariation`). |
| Protected terrain (right click > Protect) | TER-42, TER-43 | HAVE | Right click on selected tiles > Protect / Unprotect, and Edit > Protected Terrain. Kept in the user's settings per map name, never in the PUD; a hatch shows them; no terrain edit changes them (brush, shapes, fills, paste, stamps, Move, variations, movement). Protecting is not an undo step. |
| Custom terrain (stamps): save from a selection, list, copy as text, place | TER-60 to TER-66 | HAVE | Check folders, sort by newest, grid view. |
| Mirrored copy of a selection | TER-67 | HAVE | - |
| Symmetry with turns and per-copy owner | TER-56 to TER-59 | HAVE | - |
| Generator with preview and seed | TER-51 to TER-54 | HAVE | - |
| Isometric model, ramps, bridges, creep, fog of war, mod terrains | TER-1 to TER-16, TER-70 to TER-84 | N/A | StarCraft ISOM, cliffs and mods. |

## Palettes & panels

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Palette search box with the cue "Search <things>" | VIEW-9, `views_search.inc` | PARTIAL | Units palette: "Search units" box. Terrain palette and custom terrain list: not yet (Q's quick picker searches terrain). |
| Recent picks at the top of a palette | `palette_items.inc` | HAVE | Units palette: a Recent row with the last 8 units picked, per map tab (`pfe::recentPicked`, test in `test_shell.cpp`). |
| Palette fit to the panel or scaled; Ctrl+wheel zooms a floating Tiles list | SHL-141 | PARTIAL | Units palette: Ctrl+wheel zooms while floating, the cell under the mouse kept. Terrain palette: not yet. |
| A size change keeps the picked item where it was | SHL-140 | PARTIAL | Units palette keeps the picked cell in place; Terrain palette not checked. |
| Only the panel with the focus has the accent; others are muted | SHL-102 | HAVE | `Theme::mutedAccent`; dock groups and floating frames without the focus paint with it. |
| Undo history panel | VIEW-44 | HAVE | - |
| Inspector panel | - | HAVE | PUDForge's own. |
| Log: time on each line; no repeats; an error always added; opens by itself on an error; error count on its bar | SHL-117 to SHL-119 | HAVE | Every status message goes to the log with its time (`App::log`, `App::logText`); the same message again counts on its line (x3), an error is always a line; an error shows the Log panel; its tab says "Log (2 errors)". |
| The latest message in the Log's bar, not repeated in the status bar | SHL-117 | N/A | PUDForge keeps the message in the status bar; the Log is a panel. Keep it. |
| Empty states stay empty: "None", dim, no full stop | UX-22, AST-4 | HAVE | The lists' empty hint is "None" (Log, History, Custom Terrain, the units lists, the game folders, Quick Pick); how to fill one is its tooltip. `scripts/ui_text_lint.py` checks it (empty-none). |
| Floating panel title strip: close, collapse, duplicate; drag to dock | REWRITE | HAVE | - |

## Dialogs & windows

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Message box: icon (Error, Warning, Question, Info), text wrapped at 420 px, buttons named by their action, & letters press buttons | SHL-120 | HAVE | `ask` / `message` take a `MsgIcon` (Automatic: Question with choices, Info with one button); & letters press buttons (kit `Dialog::key`). |
| Floating cards over the map: header with title and close, drag inside the map's area, Esc closes, 12 px margin, stacked placement; kept place | SHL-122, VIEW-81 | HAVE | `floating_card.*`: children of the map view (so Map Only keeps them). Symmetry Options (now applied as it changes), Display and Rush Distance use it. |
| Progress pills at the top middle of the map | SHL-122 | HAVE | `work_pill.*`: a pill per piece of long work at the top middle of the map (text, bar, Stop), stacked; the Remastered import and Export to a PNG use it. Generate makes its map in the dialog in a few milliseconds a step (no pill needed); no check is long yet. |
| Map pages as pages that show a changed dot and Apply / Revert | VIEW-67 | HAVE | The Map window's pages are the Data and Properties workspaces, non-modal, per map tab: StarDraft's page frame (title, tabs, bar with the dot, "Unapplied changes", Apply, Revert). Apply puts each changed page in as its own undo step; a page with no edits reads the map again when it changes; closing a map with unapplied changes asks Apply, Don't apply or Cancel. |
| Players page lists what the game needs to start | VIEW-60 | HAVE | "To start a game" on the Players page: Check Map's errors, or that nothing is missing. |
| Before a save: missing start locations: Place them / Save anyway / Cancel, with "do not ask again" | VIEW-61, SHL-92 | HAVE | `offerStartLocations`: Place Them / Save Anyway / Cancel with "Do not ask again"; Options > Map > Saving maps asks again. |
| Text prompt, number prompt, searchable list picker | `views_text_prompt.inc`, `views_number_prompt.inc`, `views_list_pick.inc` | HAVE | `prompts.cpp`: `promptText`, `promptNumber`, `pickFromList` (search by `pfe::matchesWords`, tested); custom terrain names use `promptText`. |
| Dialog keys: Enter is the default button, Esc cancels | UX-50 | HAVE | In the kit. |
| Release notes window (Help > What is new; the Update button opens it) | SVC-28, `views_changelog.inc` | HAVE | `updates.cpp`: the release body as text, Install (Windows zip asset) / Release Page / Later; Help > What Is New while one is known. |
| Feedback dialog: anonymous, Send off while empty, Ctrl+Enter, list of sent reports, "Sent as #n" | SVC-42 to SVC-46 | HAVE | `help_dialogs.cpp`: Send is off while the text is empty, Ctrl+Enter sends, the sent reports are listed newest first (setting `Feedback/Sent`; a double click opens the page), the status bar says "Sent the report as #n" and the log has the page. A report that fails stays in the window (not queued for the next start: SVC-44 is open). |
| Crash dialog at the next start: Send / Always send / Do not send, with a note | SVC-32, SVC-100 | HAVE | `askAboutCrashes` (crash.cpp): "PUDForge closed unexpectedly. Send a report?" with "What did you do before the crash? (optional)"; Send / Always Send / Do Not Send. No Options entry for the mode yet (`Crash/Send` = always). |
| Options marks changed values | - | HAVE | PUDForge's own (green labels). |

## Feedback & polish

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Tooltips: 500 ms delay, next one at a tenth of it, wrap at 360 px, gone on press / wheel / key | SHL-114, SHL-115, UX-23 | HAVE | `tips.cpp` (StarDraft's HoverTipper and TipView). `--hover x,y` shows one in a snapshot. Mac key symbols on macOS (`keysText`). |
| A tooltip's key comes from the keymap (the user's key) | SHL-115 (`tipKey`) | HAVE | `commandTip(id)` in `app_commands.h`; use it for every button that runs a command. |
| Status bar key hints: what the modifiers and the wheel do with the current tool | SHL-116, `tool_hints.inc` | HAVE | `key_hints.cpp`; bright while the key is held; Options > Appearance > Status bar (no menu item, as StarDraft). |
| Status bar parts: mode and tool, pointer place, zoom, selection, count; size grip | SHL-116 | HAVE | Mode and tool, selection, place, zoom, size, tileset, count; 16 px for the grip. |
| Status messages: past-tense verb, no full stop | UX-66 | HAVE | StarDraft's style: one sentence has no full stop and starts with a past-tense verb ("Saved the map"); two sentences have full stops. The lint fails on a full stop or "..."; `--warnings` lists the ones that do not start with a past-tense verb (instructions and refusals are status messages too). |
| Focus ring: 2 px accent, only after a key moved the focus | SHL-124, UX-52 | HAVE | `kit::paintFocusRing` on buttons, icon buttons, check boxes, radios, dropdowns, lists, trees, tabs, sliders, links, text fields, scroll views and segmented rows; the Router shows it after Tab and hides it on a press. Kit test `focus_ring_only_after_a_key_moved_the_focus`. |
| Tab order through the whole window in screen order; Esc gives the keyboard back to the map | SHL-123 | PARTIAL | Verify Tab from the menu bar through tool bar, tabs, panels, map. |
| Hover states on buttons, rows, tabs | kit | HAVE | - |
| Drag feedback: dock targets, tab reorder, move refusal ghosts | REWRITE | HAVE | - |
| Animations: zoom and pan glides | VIEW-24, VIEW-27 | HAVE | See Map view. |
| Animations: About logo squash, Immersive shards, shake | SHL-81, VIEW-70 | HAVE | - |
| Long work shows progress and can be stopped | UX-44 | HAVE | The progress pills: the Remastered import (Stop turns the artwork off), Export to a PNG (made on a thread from a copy of the map; Stop drops the picture). The network calls run on a thread with the window drawing. |
| Notifications / toasts | UX-43 | N/A | StarDraft has none by design: results go to the status bar and the Log. |
| Diagnostics: frames per second and memory in the status bar | SHL-90 | HAVE | Options > Appearance > Diagnostics (`View/Diagnostics`, `diagnostics.cpp`): the frames presented a second and the working set, measured once a second. |
| Theme: Dark and Light, Automatic from the system on macOS and Linux | SHL-98 to SHL-101 | HAVE | `kit::setThemeColors` (StarDraft's tokens); Options > Appearance (no View menu item, as StarDraft): Dark, Light, Automatic (follows the system on every OS); switches live, title bars too on Windows. `--theme` for pictures. |
| Accent color: eight swatches, Automatic | SHL-100 | HAVE | Automatic (the first swatch, `View/AccentAuto`) reads the system's accent (`system_look.cpp`: Windows' DWM colorization, macOS' AppleAccentColor, the Linux portal's accent-color): the nearest of the eight within 15 degrees of hue, else its own hue at the accents' lightness (`kit::setThemeColors(light, accent, hue)`); it follows a change. |
| Game pictures stay dark in both themes | SHL-103 | HAVE | The map, minimap and palettes are game pictures and are drawn the same in both themes. |
| Contrast of every text token at least 4.5:1 in both themes | SHL-I10 | HAVE | Kit test `theme_text_contrast_in_both_themes`: text and dim on bg and ctl at least 4.5:1, all accents, both themes. |
| Colors only from tokens; sizes only from the kit scale | SHL-I1, UX-33, UX-34 | HAVE | The panels and dialogs take their colors from `kit::theme()` and their sizes through `kit::px`. Fixed colors stay only in the map's overlays (selection, symmetry, resize, the tile flags) and on game pictures, as StarDraft keeps them (SHL-103). |

## Help & onboarding

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Start page as the first screen (what to do first) | SHL-64 | HAVE | See Shell. |
| No game data: a banner with Browse; map cards gray with the reason | SHL-66 | HAVE | The start page's banner: the data folder in use with Change..., or a warning with Browse...; cards gray with the reason. The first run shows the install list (`showGameSetup(true)`) even when one is found, with the guide link; Quit closes. |
| Alpha notice, Discord button, website and Report feedback links on the start page | SHL-71 | PARTIAL | User guide, Discord, GitHub and Report issue links and the version; Help > Discord too. No alpha notice. |
| Help built into the program (works offline), search, Back / Forward | SHL-109, SHL-112 | PARTIAL | Help > User Guide opens `user-guide.html` (or the web) in the browser. An in-app view needs an HTML view; the browser is acceptable. |
| F1 opens the help of what has the focus | SHL-111, SHL-137 | HAVE | F1 opens the user guide at the part about the focused panel (by its id), else the editor's mode; in a dialog (`kit::Dialog::onHelp`, set by `runDialog`) at the dialog's part. The guide is `src/PUDForgeApp/res/user-guide.html` (made from `docs/user_guide.md` by `scripts/make-help.ps1`, the PUDForgeGuide target). An anchor goes through a small page in the data folder, because Windows drops a file URL's #anchor. |
| "Send feedback about this page" in help | SHL-113 | MISSING | Low priority while help is in the browser. |
| About window: logo, version, build time, thanks, links | SHL-80 | HAVE | - |
| Check for updates on request | SVC-23 | HAVE | - |
| Quiet update check at the start and each hour; preview track option | SVC-19 to SVC-22 | HAVE | The alpha track (`alpha.yml`, every three hours from `next`): Options > General > Alpha builds, on by default in an alpha build. Stable: at the start, once a day. Alpha: at every start, then every three hours. |
| Install the update in place and restart | SVC-24 to SVC-26 | PARTIAL | Windows: the release's `-windows.zip` asset, SHA-256 from GitHub, files swapped with `.old` roll-back, elevated `--install-update` when the folder needs it, restart with the open maps. macOS and Linux open the release page. |
| Tooltips as the main help | UX-71 | HAVE | The panel controls have tips: the Inspector's fields, the History and Log lists (`kit::ListView::setTip`, `rowTip`), the Custom Terrain pieces, the text fields (`kit::TextField::setTip`). The palettes and the tool bar had theirs. |

## Platform

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Display scale per monitor, `--scale`, sizes from the kit | RND-43, RND-44 | HAVE | - |
| Icon atlases at several sizes | RND-51, RND-52 | HAVE | - |
| UI font is the system's font (Segoe UI, SF Pro, desktop font), CJK merged | RND-47 | HAVE | `kit_sdl::loadFonts` (StarDraft's): Segoe UI with Malgun Gothic and Microsoft YaHei merged; SF Pro then Noto Sans, Korean, Chinese; Linux the desktop's font (fontconfig, KDE, GNOME) then Noto Sans. A `fonts/` folder beside the program is the fallback where a system font is missing (none is bundled now: ImGui's own font then). |
| Translations: `tr()`, a table per language, restart to apply | SHL-104 to SHL-108 | HAVE | `pfe::tr` (`ui_text.h`); a language is `src/PUDForgeApp/res/lang/<code>.tsv` (`# name:` gives its own name), `scripts/ui_lang_gen.py` makes `res/lang/languages.cpp` (checked in; ctest `ui_lang_gen` fails when it is stale). Options > General > Language (Automatic: the system's first language that has a table), `--lang`/`PUDFORGE_LANG` for a run; a change offers to restart with the open maps (`restartProgram`). English only now. The user-visible text of `src/PUDForgeApp` goes through `tr()`; the menus translate the commands' labels where they are built, and the canvas translates a drawn text that is a key (as StarDraft's `sdlTranslate`). |
| UI text lint in CI | SHL-107, UX-60 | HAVE | `scripts/ui_text_lint.py` (StarDraft's lexer): status messages, labels, sections, buttons, titles, tooltips and empty states of `src/PUDForgeApp`; accepted exceptions in `scripts/ui_text_lint_baseline.txt`. A ctest (`ui_text_lint`), so every CI job runs it. |
| Crash handler: report.txt (and minidump on Windows), send at the next start | SVC-29 to SVC-37, RND-62, RND-75 | HAVE | `PUDForgeApp/crash.*` (SEH + dbghelp stack on Windows, signals + backtrace elsewhere; no minidump), report.txt in <settings>/crashes/<time>/, text `pfe::crashReportText` with the home folder as "~" (tested); sent through the Report an Issue Worker (`sendReport`). `--crash-test [<folder>]` checks it without a window. Reports older than 30 days are deleted. |
| Single instance | SHL-126 | HAVE | See Shell. |
| File association for .pud; the OS opens maps in the running program | RND-64, RND-66 | HAVE | Options > General > Map files > Set as default app (asks; also asked once after the first run's setup): HKCU\Software\Classes with the document icon on Windows, ~/.local/share .desktop + MIME on Linux (`packaging/linux` has both files), `CFBundleDocumentTypes` in Info.plist on macOS. Never silent. |
| macOS: system menu bar, document window (proxy icon, edited dot), Cmd keys and symbols | SHL-34, RND-69 | PARTIAL | `native_shell.*` + `mac_shell.mm` (StarDraft's sdl_native_menus.inc, mac_menus.mm, mac_window.mm): the menu bar from buildMenus (each menu read again as it opens), application menu (About, Settings, Hide, Quit), Window menu with the open maps, context menus as NSMenu, proxy icon and edited dot, full screen; the Mac symbols in menus, tooltips and key hints (`keysText`). Compiled by the macOS CI jobs, not yet run on a Mac. Open: alert sheets, the theme on the title bar, `--check menus`. |
| macOS: Quick Look thumbnails; Linux thumbnailer | RND-66 | MISSING | Optional. |
| Linux: XDG folders, portal theme and accent, one app id | RND-71 to RND-73 | HAVE | Settings follow XDG; the theme's Automatic reads the portal's color-scheme (else SDL's) and Automatic accent its accent-color, and both follow the portal's SettingChanged (`system_look.cpp`, libdbus loaded at run time); the app id is `io.github.pudforge`. |
| Volume slider for every sound | SHL-88 | HAVE | Options > General > Volume (`Sound/Volume`, 0 to 100 %), applied in `sound.cpp` to the unit voices and Immersive mode's sounds. |
| Graphics driver choice (Windows) | SHL-90 | MISSING | Low priority. |
| Tests never take the focus, play sound or touch settings | SHL-I5, TRD-43 | HAVE | - |
| Headless snapshots of the window and dialogs | RND-79 | HAVE | - |
| Release packages signed and notarized for macOS; AppImage for Linux | RND-65 to RND-74 | HAVE | `ci.yml` on master; `packaging/macos/mac_dist.sh` (Developer ID and notarization when the secrets are set, ad hoc otherwise), `packaging/linux/appimage.sh`. docs/releasing.md. No .dmg (a zip, as the previews). |
| Accessibility: full keyboard use, visible focus, color never alone, scale to 200 % | UX-33, UX-34, UX-52 | PARTIAL | Scale works; focus and Tab order need the work above. |
| Collaborative editing (shared map sessions) | SVC section "Collaborative editing" | OUT OF SCOPE | Left out for now by the owner's decision; not part of the migration. |
| Command-line program and feedback from the CLI | SVC-48, services "The command-line program" | PARTIAL | `--snapshot` / `--run` exist; `--render` draws a map to a PNG (classic or Remastered art, any size); `--tilesheet` is open in REWRITE. |

## Top 20 to do next

Biggest user impact first.

1. **Show tooltips** (S). Done. Set `SdlHost::setHoverHook` and port StarDraft's tip window: the tips and keys are already
   written for the tool bar and many controls, and nobody sees them.
2. **Start page** (M). Done. New map / Generate cards, Recent list with "Not found", Open…, the game-data banner, Discord and
   feedback links. It replaces the empty map's one-line text and is the onboarding.
3. **Status bar key hints and mode / tool part** (S). Done. Port `tool_hints.inc`: what Shift, Ctrl, Alt and the wheel do
   with the tool that is on.
4. **Report feedback everywhere** (S). Done. Right-click hook, "Report feedback on <thing>…" at the end of every context
   menu, and a top bar button.
5. **Crash reports** (M). Done. Handler, report.txt, the ask-at-next-start dialog with a note, sent through the feedback
   worker.
6. **Smooth zoom and smooth pan glides** (S). Done. One frame timer on `pf_view`; options on by default, off in snapshots.
7. **Map only (F11)** (S). Done. Hide menus, tabs, docks and bars; Esc or F11 ends it.
8. **Find command (Ctrl+P)** (S). Done. The quick picker's look over every command, by name, menu or key.
9. **Floating cards over the map** (M). Done. One card host in the map view; move Symmetry options into it; base for the
   Display card and Measure.
10. **Display card for overlays** (M). Done. Grid, map content and every overlay with eyes, hover preview, Turn off all, and
    a dot on the tool bar icon while an overlay is on.
11. **Pathing overlay and rush distance** (L). Done. Walkable islands and paths between start locations with their
    lengths; the rush distance window on top.
12. **Shape tools, lasso and magic wand** (M). Done but the polygon and the contour. Line, rectangle and ellipse with a
    ghost; lasso and magic wand selection; grow and shrink.
13. **Light theme and accent colors** (M). Done (system accent not read). `setThemeColors` in the kit, Appearance options, Automatic from the
    system; game pictures stay dark.
14. **Program options as tabs that apply at once** (M). Done. General, Appearance, Keyboard shortcuts, Map, Folders; no OK
    / Cancel; start options (reopen last tabs).
15. **Quiet update check and Update button, release notes window** (M). Done, with the Windows install. `UpdateFeed` on a thread at start and each
    hour.
16. **Units list** (M). Done (the Unit List panel). All placed units with search; a pick selects and glides there; Delete and undo work.
17. **Single instance and file association** (M). Done. A second start hands its files over; .pud opens in PUDForge on
    all three systems.
18. **Main window size and place remembered** (S). Done. With the missing-monitor fallback.
19. **Document tab polish** (S). Done. + button, Ctrl+Tab / Ctrl+Shift+Tab, an open replaces an untouched blank map,
    numbered recent menu with "None" and the gone-file message.
20. **Message box icons and focus rings everywhere** (S). Done. Icon per kind, & access letters on buttons, and the 2 px
    keyboard-only focus ring on every focusable control, with a Tab-order check.
