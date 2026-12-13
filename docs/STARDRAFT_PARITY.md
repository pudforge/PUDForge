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
| A gray command's tooltip says why it cannot run | UX-41, SHL-I3 | MISSING | Give `pfe::Commands` an optional "why not" text and show it in tooltips and Find command. |
| A shortcut for a command that cannot run says what to do in the status bar | SHL-22 | MISSING | When `runShortcut` finds the command disabled, put its reason in the status bar. |
| Two-key shortcuts with "press the second key" status; Esc cancels | SHL-33, SHL-133 | HAVE | Check that an unknown second key says "no command has that second key". |
| Default two-key shortcut for every menu command with no key | SHL-32 | MISSING | Give View, Tools, Help items chord defaults (Ctrl+K x etc.) in `pfe::Keymap`. |
| Keyboard Shortcuts editor: search by name, menu or key; record; conflict "Use here"; reset one/all | SHL-128 to SHL-136 | HAVE | Move it into Options as a tab when Options gets tabs. Check AltGr refusal. |
| Rail of workspaces with Ctrl+1..9 | SHL-11 to SHL-17 | N/A | Data, Triggers, Briefing, Assets, Project and AI Scripts workspaces are StarCraft/EUD. See the map-pages row under Dialogs. |
| Two dock columns, tabbed groups, splitters, drag to dock or float, saved layout | SHL-4 to SHL-9 | HAVE | PUDForge goes further (drag between groups, floating title strip). |
| Floating palettes, copies with their own pick | SHL-5, SHL-140, `panel_state.inc` | HAVE | - |
| Main window size, place and monitor kept across starts; a window from a missing monitor opens on the main one | UX-36, RND-46 | HAVE | `window_place.cpp`: `Window/*` in the settings (the last place that was not maximized, and Maximized); 1600 x 1000 points at most 90 % of the work area the first time. |
| Map only (F11): map fills the window, menus hidden, Esc or F11 ends | SHL-10, VIEW-32 | HAVE | View > Map Only (`view.mapOnly`, F11) hides menus, bars, tabs and docks; floating panels stay; Esc ends it when there is no paste, stamp or selection. It does not end on a tab change (the tabs are hidden). |
| Document tabs: name, unsaved dot, x and middle click close, drag to reorder | SHL-42 to SHL-46 | HAVE | - |
| + after the last tab runs File > New | SHL-45 | HAVE | The kit `TabStrip` has `onAdd` (a + after the last tab, `addIcon`); it shows the start page over the maps. The tabs now show whenever a map is open. |
| Ctrl+Tab / Ctrl+Shift+Tab go through the tabs | SHL-47 | HAVE | `window.nextTab` / `window.prevTab` (View > Map Tabs), round at the ends. |
| Tabs wider than the strip scroll; the active tab scrolls into view | SHL-44 | PARTIAL | Kit has it; verify with 10 maps open. |
| Opening a map that is open activates its tab with a status message | SHL-48 | HAVE | "<name> is open already." in the status bar. |
| An open replaces an untouched blank map's tab | SHL-50 | HAVE | `Document::blank` (File > New): an open while it is untouched takes its tab (`App::adoptMap`). |
| Dropped files open; a non-map drop says why in the status bar | SHL-51 | PARTIAL | Drop opens. Check the message for a file that is not a .pud. |
| Close and quit ask Save / Do not save / Cancel per map; Cancel stops the quit | SHL-52, SHL-53, SHL-I8 | HAVE | - |
| Top bar: icon groups, each with a tooltip and its key; gray with its menu item | SHL-57 | HAVE | Tips come from `commandTip(id)` (name and the keymap's key). |
| Mode control as a segmented strip with icon and name (icon only when narrow) | VIEW-1, SHL-58 | PARTIAL | Modes are three plain icon buttons. Make them a segmented control with names. |
| Turn and mirror buttons only while something is on the cursor to place | SHL-58 | MISSING | Show Rotate / Flip / Mirror buttons in the tool bar while pasting (R/F/M already work). |
| Report feedback button at the top bar's right end | SHL-61 | HAVE | - |
| Update button in the top bar while a newer release is known | SHL-61, SVC-19 | HAVE | `updates.cpp`: the tool bar's Update icon while the quiet check knows a newer release; it opens the release notes. |
| Start page: New map / Generate cards, Recent list (list or grid with thumbnails), Open… | SHL-64 to SHL-72 | HAVE | `PUDForgeApp/start_page.*`: game-data banner (Change... / Browse...), cards New Map, Open, Generate, Open from Archive, Recent list, User Guide, GitHub, Report an Issue, version; File > Start Page and the + show it over a map (Esc, a tab, a card or an open puts it away). Left/Right and Enter on the cards, Up/Down/Enter/Delete on the rows. No grid view with thumbnails yet. |
| Recent entry "Not found" in warning color, sorted last; remove button; Show in folder | SHL-67, SHL-69 | HAVE | `pfe::recentRows` (tested): by file date, missing last with "Not found" in the warning color; remove button on hover and always on a missing row; right-click: Open, Show in Folder, Remove from List. |
| File > Recent: numbered 1-9, 0; "None" when empty; a gone file is removed with a message | SHL-37, SHL-28 | HAVE | `pfe::recentMenuLabel` "1  name" (the number key picks it), the folder beside it, "None" when empty; `App::openRecent` removes a gone file with "<path> is gone; removed from the list". Keeps 10. |
| One New page for every way to make a map (Blank / Generate), live preview, Create gray with the reason | SHL-73 to SHL-75, SHL-I-tradeoff "One page for a new map" | PARTIAL | New Map and Generate are two dialogs. Merge into one page with Start from: Blank, Generate; keep the last choices for the session. |
| File > Reopen as (another format) | SHL-144 | N/A | StarCraft Remastered / 1.16.1 / Cosmonarchy. A PUD has one format. |
| Program options: list of tabs at the left, changes apply at once, no OK / Cancel; Ctrl+Tab between tabs | SHL-83, SHL-84 | HAVE | `options_dialog.cpp`: General, Appearance, Map, Sounds, Feedback, Artwork, Keyboard, Advanced; each change applies and saves at once; Close only. (No Folders tab: the game folder is Tools > Game Setup.) |
| Reset (asks first, keeps the recent lists, restarts) | SHL-89 | HAVE | PUDForge's Reset Everything also forgets recents; decide whether to keep them. |
| Start options: reopen last session's tabs; open last map | SHL-85, SHL-125 | PARTIAL | "Open the last session's maps on start" (General); the start page itself is the start page's own work. |
| Single instance: a second start hands its files to the running program | SHL-126 | HAVE | `PUDForgeApp/single_instance.*` (named pipe + mutex on Windows, socket + lock file on Linux; macOS by the system), text `pfe::instanceText` (tested). A start with maps hands them over and ends; snapshots never do. |
| Restart with the open maps (after a language change or an update) | SHL-86, SVC-24 | PARTIAL | After an update: the open paths are saved and the new program opens them once (`Start/ReopenOnce`). No language change yet. |
| Find command (Ctrl+P): every menu item and on/off option, by name, menu or key | SHL-40 | HAVE | `find_command.cpp`: every menu command and tool; words, else letters in order (fuzzy); gray when it cannot run; a check when on. No options outside the menus yet (Options is a dialog). |
| Context menus end with "Report feedback on <thing>…"; right click anywhere gives at least that | SHL-39, SVC-40, SVC-41 | HAVE | `tips.cpp` `contextMenu` / `windowRightClick`: the map, panel tab, palette, custom terrain and Map window table menus; the right-click hook (dialogs, floating panels) and the main window's fallback. Opens Report an Issue with "About <thing>: " in the text. |
| Long menus scroll on a small screen with edge arrows | SHL-138 | HAVE | In the kit. |
| Pop-outs and tooltips stay on the screen's work area | SHL-139 | HAVE | In the kit host. |
| The wheel steps a control only when meant (gesture rule) | SHL-142 | HAVE | In the kit (`wheelMayStep`). |
| Settings in one JSON file; only changes saved; new settings keep the old behavior | SHL-95 to SHL-97 | HAVE | - |
| Hidden extras unlocked by the About logo (20 clicks) | SHL-79 to SHL-82 | HAVE | - |
| Public builds hide tools that wait for review | SHL-78 | MISSING | Add a `PF_PUBLIC_BUILD` define when a tool needs a review gate. |

## Map view

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Zoom at the mouse: the map point under the mouse stays under it | VIEW-21 | HAVE | Ctrl+wheel and pinch zoom at the mouse. |
| Plain wheel zooms (StarDraft) vs plain wheel scrolls (PUDForge) | VIEW-21 | HAVE | View > Map Motion > The Wheel Zooms (`View/WheelZooms`, off: the classic scroll stays the default); Shift+wheel still scrolls, a trackpad still pans. Not yet in Options (the Options rework owns that page). |
| Smooth zoom: the zoom glides to its goal (~0.1 s); more notches move the goal | VIEW-24, SHL-92 | HAVE | `MapView::zoomAt`/`glideTick`, between rungs through the core's `pf_view_set_glide_zoom`; View > Map Motion > Smooth Zoom (on); none in snapshots. |
| Smooth pan: jumps glide (~0.2 s): minimap click, Fit, Find a Unit, zoom to selection | VIEW-27, SHL-92 | HAVE | `MapView::glideOp` (the target from a scratch `pf_view`, the real op at the end so a fit stays a fit); the arrow keys and the wheel's notches glide their step; a drag, a trackpad scroll or a pinch stops it. View > Map Motion > Smooth Pan (on). |
| Inertia / momentum after a drag | - | N/A | StarDraft has none either; macOS trackpad momentum comes from the system. |
| Middle button drags the map | VIEW-13 | HAVE | - |
| Middle button hold option: "pan toward the mouse" | VIEW-13, SHL-91 | HAVE | View > Map Motion > The Middle Button Scrolls Toward the Pointer (`View/MiddleScrolls`, off: grab and drag stays the default). |
| Space+drag pans | REWRITE | HAVE | - |
| Trackpad two-finger pan and pinch zoom | VIEW-23 | HAVE | - |
| macOS smart zoom (two-finger double tap) | VIEW-23, RND-69 | MISSING | Needs the macOS event monitor (`mac_input.mm`). |
| Fit map (Ctrl+H) | VIEW-25 | HAVE | - |
| Actual size (Ctrl+0) | VIEW-26 | PARTIAL | View > Zoom > 100% exists; give it Ctrl+0. |
| Zoom keys Ctrl++ / Ctrl+- about the middle | VIEW-22 | HAVE | - |
| Arrow keys scroll the map | VIEW-28 | HAVE | - |
| Arrow keys move the selected units (Shift: more) | OBJ-25, OBJ-26 | MISSING | In Units mode with a selection, arrows nudge by a tile, with the refusal rule. |
| Overview: hold Ctrl+Space to see the whole map with an outline; release jumps there | VIEW-29 | MISSING | Useful on 128 x 128 maps. |
| In-game view: zoom to what the game shows (640 x 480 minus the HUD) | VIEW-30 | MISSING | Frame or zoom of the game's visible area in tiles. |
| Grid: G toggles | VIEW-31 | HAVE | - |
| Grid sizes (Ctrl+K and a digit) and Custom size and offset | VIEW-31 | MISSING | Add sizes (1, 2, 4, 8 tiles, Custom) to View > Grid. |
| The camera stays near the map (half a view past each edge); a small map stays centered | VIEW-20 | HAVE | `pf_view_clamp`. |
| Esc in steps: stroke, then tool, then selection | VIEW-15 | PARTIAL | Esc leaves paste and the tool. Make a further Esc clear the selection. |
| Right click stops place / paste / paint; in Select it opens the map menu, selecting the thing under it first | VIEW-12 | HAVE | - |
| Pipette (Ctrl+click) | VIEW-14, TER-27 | HAVE | - |
| Spray repeats faster while held | VIEW-16 | HAVE | - |
| Cursor shapes: move over a selected unit, fill bucket, resize arrows on handles, hand on minimap | VIEW-17 | PARTIAL | Fill, pan, minimap hand, a cross over the map with a tool that aims at a tile, an eyedropper with Ctrl, and the move cursor over a selected unit. Resize handles: verify. |
| Number row by key place picks or gives the player | VIEW-18, OBJ-30 | HAVE | - |
| Alt+wheel changes the brush size | VIEW-19, TER-19 | HAVE | - |
| Alt+wheel on a tile with no brush steps its variation | VIEW-19, TER-47 | MISSING | Step the tile under the mouse through its group's variations, one undo step. |
| Pie palette on Space | VIEW-10, `views_pick_pie.inc` | HAVE | Terrain ring (a tap; hold is the hand). Units have no pie; consider one in Units mode. |
| Quick picker (Q) | VIEW-9, `views_quick_pick.inc` | PARTIAL | Find a Unit covers units. Let Q list the active mode's items (terrains, custom terrain in Terrain mode). |
| Copy position (map menu) | VIEW-78 | MISSING | "x, y" in tiles to the clipboard, one line per selected unit. |
| Undo names every step; status "Undo: <name>"; history list | VIEW-37 to VIEW-45 | HAVE | - |
| Undo and redo wait for the end of a stroke, with a status message | VIEW-40 | PARTIAL | Verify the message. |
| Resize map on the map: frame with 8 handles, dim outside, Enter / Esc | VIEW-52 to VIEW-54 | HAVE | - |
| Crop or extend on a picture, in Map properties | VIEW-55 | PARTIAL | The on-map tool covers it; a preview picture in Properties is optional. |
| Stack of units: click again cycles; Alt+click lists the stack | OBJ-23 | MISSING | WC2 stacks air over ground; cycle on a second click. |
| Unit properties on double click and Enter | OBJ-31 | PARTIAL | Double click works; add Enter. |
| Select same type / same owner | OBJ-44 | HAVE | - |
| Paste follows the mouse; R / F / M turn and mirror; player keys retarget | OBJ-37, OBJ-39 | HAVE | - |
| Drag to move with a refusal ghost | OBJ-27, REWRITE | HAVE | - |
| Units list: all placed units, search by type or owner, pick jumps there | OBJ-34, `units_list.inc` | MISSING | A panel or window; Delete and undo work in it. |
| Modifier mark at the mouse: what a held key does there | `map_mod_mark.inc` | MISSING | Small icon at the pointer while Shift / Ctrl / Alt changes the tool. |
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
| Map content toggles (terrain, units, start locations) | VIEW-79 | PARTIAL | Units (all or none) is on the card; the per-layer unit filters stay in View > Show Units. |
| Terrain flag views: walkable, buildable, water, forest, rock, wall | TER-83 | PARTIAL | Movement mode shows passability. Add a one-at-a-time terrain flag overlay from the tileset flags. |
| Ranges of the selected units | OBJ-80 | HAVE | Sight and Range. |
| Resource / start markers; zone where a town hall may not go near a gold mine | OBJ-81, OBJ-88 | PARTIAL | Mark Resources and Start Locations exists; add the "too close to the mine" zone. |
| Walkable ground islands; paths between start locations with length | `path_overlay.inc`, OBJ-86 to OBJ-90 | HAVE | `PUDForgeEditor/pathing.*` (tested: `pathing` group): a footman's ground less buildings and mines, eight-way steps, no corner squeeze. View > Display > Walkable Ground (an island a tint, the rest dark) and Rush Routes (each pair's shortest walk with tiles and seconds). |
| Rush distance between bases (tool window) | `sdl_rush_panel.inc` | HAVE | Map > Rush Distance: a card listing each pair of start locations, its tiles and about how many seconds a footman takes at Normal speed (an estimate: 16 game cycles a tile, 30 a second); the row under the mouse is drawn stronger on the map, a click glides to the route. No live simulation. |
| Measure: ruler line in tiles; area by brush, rectangle, polygon | TER-121, `area_measure.inc` | MISSING | A read-only tool; not in undo. |
| Pathing problems (vortex), psi power, creep, fog MASK, stars in space, collision boxes, mining simulation | OBJ-82 to OBJ-84, OBJ-96 to OBJ-99, TER-77 to TER-82, `sdl_mining_panel.inc` | N/A | StarCraft rules (regions, power, creep, MASK section, space tiles, units.dat boxes, the StarCraft mining engine). |

### Minimap

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Map fitted and letterboxed, one pixel per tile | VIEW-33, SHL-7 | HAVE | - |
| Units as dots in the players' colors | VIEW-33 | PARTIAL | Verify that `pf_map_compose_minimap` draws units; if not, add them. |
| View as a tinted box | VIEW-33 | PARTIAL | A 1 px white frame now; fill it lightly with the accent. |
| Click glides there; drag moves at once | VIEW-34 | HAVE | - |
| Right click opens the dock menu | VIEW-34 | MISSING | Use `MainWindow::panelMenu`. |
| One Tab stop; arrows move the view by a quarter | VIEW-35 | MISSING | Make the panel focusable. |
| Minimap at the top of its column; height follows the map's shape; splitter below | SHL-7 | PARTIAL | A normal panel at 240 px. Size to the map's shape, at most half the column. |
| Wheel on the minimap zooms | - | HAVE | PUDForge's own. |

### Terrain tools

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Brush shapes (square, circle, diamond), sizes, outline | TER-19 | HAVE | - |
| Brush height different from width (linked or not) | TER-20 | MISSING | A W x H field with a link toggle. |
| Spray with a density | TER-24 | HAVE | - |
| Jumble; Fill with several terrains in patches (Mix) | TER-25, TER-26 | MISSING | Optional, after the shape tools. |
| Shape tools with a ghost: Line, Rectangle, Ellipse, Polygon, Contour, filled forms | TER-32 to TER-35 | PARTIAL | Line (I), Rectangle (N, Shift+N filled), Ellipse (C, Shift+C filled): the terrain panel's Draw row; the footprint with the terrain's picture while dragging; Shift locks 45 degrees, a square, a circle; one undo step named after the shape, at every symmetry copy (`Editor::ShapeCells`/`ShapeFootprint`/`PaintShape`, `shape_tools.cpp`). Polygon, Contour and Diamond are not done (a diamond is a rotated square on square tiles). |
| Lasso, Magic wand, Move selection | TER-30 | PARTIAL | Lasso (K) and Magic Wand (W) on the tool bar and in Select; Shift adds, Alt takes away (Ctrl is the eyedropper here). The wand takes the connected tiles of the clicked terrain (mostly that terrain), or with Select > Magic Wand Matches the Exact Tile the same terrain in all four quarters (StarDraft's same tile or same solid terrain). Select > Grow / Shrink the Tile Selection (a tile, the eight neighbours; the map's edge does not shrink), Invert Selection inverts the tiles in Terrain mode. Move selection is not done. |
| Terrain mask (Alt+click a terrain: paint only over these) | TER-29 | MISSING | - |
| Variations strip with hover preview on the map | TER-47, `views_variations.inc` | PARTIAL | The tile picker shows variations; add the strip for a selection with preview on hover. |
| Protected terrain (right click > Protect) | TER-42, TER-43 | MISSING | Store in the user's settings per map, never in the PUD. |
| Custom terrain (stamps): save from a selection, list, copy as text, place | TER-60 to TER-66 | HAVE | Check folders, sort by newest, grid view. |
| Mirrored copy of a selection | TER-67 | HAVE | - |
| Symmetry with turns and per-copy owner | TER-56 to TER-59 | HAVE | - |
| Generator with preview and seed | TER-51 to TER-54 | HAVE | - |
| Isometric model, ramps, bridges, creep, fog of war, mod terrains | TER-1 to TER-16, TER-70 to TER-84 | N/A | StarCraft ISOM, cliffs and mods. |

## Palettes & panels

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Palette search box with the cue "Search <things>" | VIEW-9, `views_search.inc` | PARTIAL | Units: Find a Unit (Q) only. Add a search box to the Units palette and the custom terrain list. |
| Recent picks at the top of a palette | `palette_items.inc` | MISSING | Last 8 units used, per map tab. |
| Palette fit to the panel or scaled; Ctrl+wheel zooms a floating Tiles list | SHL-141 | PARTIAL | Right-click scale exists; add Ctrl+wheel zoom in floating palettes with the tile under the mouse fixed. |
| A size change keeps the picked item where it was | SHL-140 | PARTIAL | Verify in each palette. |
| Only the panel with the focus has the accent; others are muted | SHL-102 | MISSING | A `mutedAccent` token in the kit theme. |
| Undo history panel | VIEW-44 | HAVE | - |
| Inspector panel | - | HAVE | PUDForge's own. |
| Log: time on each line; no repeats; an error always added; opens by itself on an error; error count on its bar | SHL-117 to SHL-119 | PARTIAL | The Log panel is a plain list. Add the time, dedupe, the error count and auto-show. |
| The latest message in the Log's bar, not repeated in the status bar | SHL-117 | N/A | PUDForge keeps the message in the status bar; the Log is a panel. Keep it. |
| Empty states stay empty: "None", dim, no full stop | UX-22, AST-4 | PARTIAL | The empty map view is the start page now (Recent says "None"). Some other lists still say "Nothing has happened yet." or "No map". |
| Floating panel title strip: close, collapse, duplicate; drag to dock | REWRITE | HAVE | - |

## Dialogs & windows

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Message box: icon (Error, Warning, Question, Info), text wrapped at 420 px, buttons named by their action, & letters press buttons | SHL-120 | HAVE | `ask` / `message` take a `MsgIcon` (Automatic: Question with choices, Info with one button); & letters press buttons (kit `Dialog::key`). |
| Floating cards over the map: header with title and close, drag inside the map's area, Esc closes, 12 px margin, stacked placement; kept place | SHL-122, VIEW-81 | HAVE | `floating_card.*`: children of the map view (so Map Only keeps them). Symmetry Options (now applied as it changes), Display and Rush Distance use it. |
| Progress pills at the top middle of the map | SHL-122 | MISSING | For Generate and long checks. |
| Map pages as pages that show a changed dot and Apply / Revert | VIEW-67 | PARTIAL | The Map window is modal with OK / Cancel (a deliberate choice in `map_window.cpp`). Consider non-modal pages with Apply and an undo step per Apply. |
| Players page lists what the game needs to start | VIEW-60 | PARTIAL | Check Map has the checks; show them on the Players page. |
| Before a save: missing start locations: Place them / Save anyway / Cancel, with "do not ask again" | VIEW-61, SHL-92 | PARTIAL | The question exists; add Cancel and "do not ask again". |
| Text prompt, number prompt, searchable list picker | `views_text_prompt.inc`, `views_number_prompt.inc`, `views_list_pick.inc` | PARTIAL | Dialogs use forms; add a shared list picker with search. |
| Dialog keys: Enter is the default button, Esc cancels | UX-50 | HAVE | In the kit. |
| Release notes window (Help > What is new; the Update button opens it) | SVC-28, `views_changelog.inc` | HAVE | `updates.cpp`: the release body as text, Install (Windows zip asset) / Release Page / Later; Help > What Is New while one is known. |
| Feedback dialog: anonymous, Send off while empty, Ctrl+Enter, list of sent reports, "Sent as #n" | SVC-42 to SVC-46 | PARTIAL | Report an Issue exists, with the right-click entry points. Add Ctrl+Enter, the sent list and the status message. |
| Crash dialog at the next start: Send / Always send / Do not send, with a note | SVC-32, SVC-100 | HAVE | `askAboutCrashes` (crash.cpp): "PUDForge closed unexpectedly. Send a report?" with "What did you do before the crash? (optional)"; Send / Always Send / Do Not Send. No Options entry for the mode yet (`Crash/Send` = always). |
| Options marks changed values | - | HAVE | PUDForge's own (green labels). |

## Feedback & polish

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Tooltips: 500 ms delay, next one at a tenth of it, wrap at 360 px, gone on press / wheel / key | SHL-114, SHL-115, UX-23 | HAVE | `tips.cpp` (StarDraft's HoverTipper and TipView). `--hover x,y` shows one in a snapshot. No Mac key symbols yet. |
| A tooltip's key comes from the keymap (the user's key) | SHL-115 (`tipKey`) | HAVE | `commandTip(id)` in `app_commands.h`; use it for every button that runs a command. |
| Status bar key hints: what the modifiers and the wheel do with the current tool | SHL-116, `tool_hints.inc` | HAVE | `key_hints.cpp`; bright while the key is held; View > Key Hints in the Status Bar. |
| Status bar parts: mode and tool, pointer place, zoom, selection, count; size grip | SHL-116 | HAVE | Mode and tool, selection, place, zoom, size, tileset, count; 16 px for the grip. |
| Status messages: past-tense verb, no full stop | UX-66 | PARTIAL | Many messages end with a full stop ("Paste cancelled."). Pick one style and lint it. |
| Focus ring: 2 px accent, only after a key moved the focus | SHL-124, UX-52 | HAVE | `kit::paintFocusRing` on buttons, icon buttons, check boxes, radios, dropdowns, lists, trees, tabs, sliders, links, text fields, scroll views and segmented rows; the Router shows it after Tab and hides it on a press. Kit test `focus_ring_only_after_a_key_moved_the_focus`. |
| Tab order through the whole window in screen order; Esc gives the keyboard back to the map | SHL-123 | PARTIAL | Verify Tab from the menu bar through tool bar, tabs, panels, map. |
| Hover states on buttons, rows, tabs | kit | HAVE | - |
| Drag feedback: dock targets, tab reorder, move refusal ghosts | REWRITE | HAVE | - |
| Animations: zoom and pan glides | VIEW-24, VIEW-27 | HAVE | See Map view. |
| Animations: About logo squash, Immersive shards, shake | SHL-81, VIEW-70 | HAVE | - |
| Long work shows progress and can be stopped | UX-44 | PARTIAL | Network calls run on a thread; give Generate and export a progress bar and Stop. |
| Notifications / toasts | UX-43 | N/A | StarDraft has none by design: results go to the status bar and the Log. |
| Diagnostics: frames per second and memory in the status bar | SHL-90 | MISSING | Option in Appearance. |
| Theme: Dark and Light, Automatic from the system on macOS and Linux | SHL-98 to SHL-101 | HAVE | `kit::setThemeColors` (StarDraft's tokens); Options > Appearance and View > Theme: Dark, Light, Automatic (follows the system on every OS); switches live, title bars too on Windows. `--theme` for pictures. |
| Accent color: eight swatches, Automatic | SHL-100 | PARTIAL | Eight swatches in Options > Appearance (`--accent`). The system's own accent (Automatic) is not read yet. |
| Game pictures stay dark in both themes | SHL-103 | HAVE | The map, minimap and palettes are game pictures and are drawn the same in both themes. |
| Contrast of every text token at least 4.5:1 in both themes | SHL-I10 | HAVE | Kit test `theme_text_contrast_in_both_themes`: text and dim on bg and ctl at least 4.5:1, all accents, both themes. |
| Colors only from tokens; sizes only from the kit scale | SHL-I1, UX-33, UX-34 | PARTIAL | The map overlays use fixed white; panels mostly use tokens. |

## Help & onboarding

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Start page as the first screen (what to do first) | SHL-64 | HAVE | See Shell. |
| No game data: a banner with Browse; map cards gray with the reason | SHL-66 | HAVE | The start page's banner: the data folder in use with Change..., or a warning with Browse...; cards gray with the reason. The first run shows the install list (`showGameSetup(true)`) even when one is found, with the guide link; Quit closes. |
| Alpha notice, Discord button, website and Report feedback links on the start page | SHL-71 | PARTIAL | User Guide, GitHub and Report an Issue links and the version are there. No Discord button: the app has no invite link yet. No alpha notice. |
| Help built into the program (works offline), search, Back / Forward | SHL-109, SHL-112 | PARTIAL | Help > User Guide opens `user-guide.html` (or the web) in the browser. An in-app view needs an HTML view; the browser is acceptable. |
| F1 opens the help of what has the focus | SHL-111, SHL-137 | PARTIAL | F1 opens the guide's start. Add anchors per dialog and panel. |
| "Send feedback about this page" in help | SHL-113 | MISSING | Low priority while help is in the browser. |
| About window: logo, version, build time, thanks, links | SHL-80 | HAVE | - |
| Check for updates on request | SVC-23 | HAVE | - |
| Quiet update check at the start and each hour; preview track option | SVC-19 to SVC-22 | PARTIAL | At the start, once a day, on a thread (Options > General); a preview build follows the previews. Not each hour. |
| Install the update in place and restart | SVC-24 to SVC-26 | PARTIAL | Windows: the release's `-windows.zip` asset, SHA-256 from GitHub, files swapped with `.old` roll-back, elevated `--install-update` when the folder needs it, restart with the open maps. macOS and Linux open the release page. |
| Tooltips as the main help | UX-71 | PARTIAL | Tooltips show; many panel controls still need tips. |

## Platform

| Treatment | StarDraft ref | PUDForge status | What to do |
|---|---|---|---|
| Display scale per monitor, `--scale`, sizes from the kit | RND-43, RND-44 | HAVE | - |
| Icon atlases at several sizes | RND-51, RND-52 | HAVE | - |
| UI font is the system's font (Segoe UI, SF Pro, desktop font), CJK merged | RND-47 | PARTIAL | Fonts load from the bundled `fonts/` folder. Use the system font with Noto as fallback. |
| Translations: `tr()`, a table per language, restart to apply | SHL-104 to SHL-108 | MISSING | REWRITE: "Strings in one table". Start with one table of English strings. |
| UI text lint in CI | SHL-107, UX-60 | MISSING | After the string table. |
| Crash handler: report.txt (and minidump on Windows), send at the next start | SVC-29 to SVC-37, RND-62, RND-75 | HAVE | `PUDForgeApp/crash.*` (SEH + dbghelp stack on Windows, signals + backtrace elsewhere; no minidump), report.txt in <settings>/crashes/<time>/, text `pfe::crashReportText` with the home folder as "~" (tested); sent through the Report an Issue Worker (`sendReport`). `--crash-test [<folder>]` checks it without a window. Reports older than 30 days are deleted. |
| Single instance | SHL-126 | HAVE | See Shell. |
| File association for .pud; the OS opens maps in the running program | RND-64, RND-66 | HAVE | Tools > Open .pud Files with PUDForge (asks; also asked once after the first run's setup): HKCU\Software\Classes with the document icon on Windows, ~/.local/share .desktop + MIME on Linux (`packaging/linux` has both files), `CFBundleDocumentTypes` in Info.plist on macOS. Never silent. |
| macOS: system menu bar, document window (proxy icon, edited dot), Cmd keys and symbols | SHL-34, RND-69 | MISSING | `sdl_native_menus.inc`, `mac_menus.mm`, `sdl_window.inc`. |
| macOS: Quick Look thumbnails; Linux thumbnailer | RND-66 | MISSING | Optional. |
| Linux: XDG folders, portal theme and accent, one app id | RND-71 to RND-73 | PARTIAL | Settings follow XDG; theme from the portal waits for the light theme. |
| Volume slider for every sound | SHL-88 | MISSING | One setting applied in `sound.cpp`. |
| Graphics driver choice (Windows) | SHL-90 | MISSING | Low priority. |
| Tests never take the focus, play sound or touch settings | SHL-I5, TRD-43 | HAVE | - |
| Headless snapshots of the window and dialogs | RND-79 | HAVE | - |
| Release packages signed and notarized for macOS; AppImage for Linux | RND-65 to RND-74 | PARTIAL | REWRITE: previews exist; release packaging is open. |
| Accessibility: full keyboard use, visible focus, color never alone, scale to 200 % | UX-33, UX-34, UX-52 | PARTIAL | Scale works; focus and Tab order need the work above. |
| Collaborative editing (shared map sessions) | SVC section "Collaborative editing" | MISSING | Applies in principle; large; not before parity. |
| Command-line program and feedback from the CLI | SVC-48, services "The command-line program" | PARTIAL | `--snapshot` / `--run` exist; `--render` and `--tilesheet` are open in REWRITE. |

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
16. **Units list** (M). All placed units with search; a pick selects and glides there; Delete and undo work.
17. **Single instance and file association** (M). Done. A second start hands its files over; .pud opens in PUDForge on
    all three systems.
18. **Main window size and place remembered** (S). Done. With the missing-monitor fallback.
19. **Document tab polish** (S). Done. + button, Ctrl+Tab / Ctrl+Shift+Tab, an open replaces an untouched blank map,
    numbered recent menu with "None" and the gone-file message.
20. **Message box icons and focus rings everywhere** (S). Done. Icon per kind, & access letters on buttons, and the 2 px
    keyboard-only focus ring on every focusable control, with a Tab-order check.
