# PUDForge user guide

PUDForge is a map editor and a mod tool for Warcraft II. It reads and writes
`.pud` files for both the Battle.net edition and Warcraft II Remastered, and it
makes, installs and plays mods (`.w2mod`) for Warcraft II Remastered.

PUDForge runs on Windows, macOS and Linux. This guide describes the window, the
tools, the map properties, mod projects, the Mods window and the keyboard.
RuneFoundry is now part of PUDForge: if you used it, read
[Coming from RuneFoundry](#coming-from-runefoundry).

## Requirements

An installed copy of Warcraft II. Either Warcraft II Battle.net Edition or Warcraft II Remastered works.

The editor reads the tilesets, sprites and portraits from that installation and
draws maps with them.

The installation is required. PUDForge reads its terrain, units, names and
sounds from it, and closes with a message if it cannot find one.

## Choosing the installation

On first start, PUDForge lists the installations it found and asks which to
use. Select one and choose **OK**. The choice is stored and the question is not
asked again, unless that installation later moves or is removed.

If the list is empty, or the copy is somewhere unusual, choose **Browse** and
select the folder the game is installed in. Select the top of the installation,
not the folder the data files happen to sit in; PUDForge searches inside it.

Closing the window closes PUDForge without starting it.

To change the installation later, use **Tools ▸ Select Warcraft II data…**, which
reopens the same list.

### Setting the path from a file

A `PUDForge.ini` file next to `PUDForge.exe` takes precedence over both the
stored choice and the search:

```ini
[Game]
Path=D:\Games\Warcraft II
```

Use this to configure a machine you cannot install to, or several machines at
once.

### Where PUDForge looks

In order: `PUDForge.ini`, the installation paths recorded in the registry, the
folder holding `PUDForge.exe` and its parent folders, then the default
installation folders. Placing `PUDForge.exe` inside the Warcraft II folder is
therefore sufficient on its own.

Data is read from `War2Dat.mpq` where the edition provides one, and from loose
files where it does not. There is no unpacking step in either case.

## The window

| Area | Contents |
|---|---|
| Start page | With no map open: the game data in use, the ways to a map, the recent maps (as pictures or as a list: the two buttons beside **Recent**), and links to this guide, Discord, GitHub and **Report issue** |
| Menu bar and toolbar | Commands, and the search box that finds each command by its name, menu or key (**Ctrl+P**) |
| Terrain panel | The terrain palette and brush settings |
| Map | The editing surface |
| Minimap | The whole map, and the visible region marked on it |
| Units panel | The player selector, the search box, the filter button (units from all races, unused and special units; also on the palette's right-click menu) and the unit palette |
| Status bar | Eight cells of state, described below |

Every element except the map can be hidden from the **View** menu. The map
takes any space that is freed.

The dividers between the panels and the map can be dragged. Double-clicking a
divider restores that panel's default width. Right-clicking a panel offers to
move it to the other side of the window.

### The selection bar

While units or tiles are selected, a small bar on the map next to them has the
commands for them. Rest the mouse on a button to see its name and its key.

| Selected | Buttons |
|---|---|
| Units | Player, unit properties, duplicate, copy, select the same type, delete |
| Tiles | Fill, copy, save as custom terrain, randomize light and dark, grow, shrink, clear |
| A paste on the pointer | Turn, flip, mirror, cancel |

The bar goes while you drag. **View ▸ Selection bar on map** hides it for good.

When something cannot be done, the reason shows at the bottom of the map for a
few seconds, as well as in the status bar. Click it to close it.

### The status bar

| Cell | Contents |
|---|---|
| Message | The most recent message. Click the cell to open the log. |
| Tool | The active tool: *Painting*, *Selecting tiles*, *Placing units* |
| Hints | The modifier keys the active tool accepts |
| Pointer | The tile under the pointer and its terrain |
| Selection | The number of units selected, or the tile count and bounding box |
| Zoom | The current zoom percentage |
| Size | The map dimensions in tiles |
| Verdict | *Ready to play*, the steps still to do, or the number of problems. Click it to see them in the Inspector. |

The message cell holds one line and is overwritten by the next message.
Messages worth keeping, such as the result of a bulk edit or the number of
units a paste could not place, are also written to the log
(**Tools ▸ Log…**, or Ctrl+L).

### The panels

The panels are docked at the left and the right of the map, or float in
windows of their own. Drag a panel's tab to move it; right-click the tab to
duplicate, float, dock or close it. The **View** menu shows a closed panel
again.

| Panel | Contents |
|---|---|
| Minimap | The whole map; click or drag to move the view |
| Terrain, Units, Movement | The palettes of the three modes |
| Inspector | The selected units' properties; with nothing selected, the map (see [Checking a map](#checking-a-map)) |
| History | Every edit; click a step to go back to it |
| Custom Terrain | Saved pieces of terrain to place again |
| Log | The messages of this session |

Press **F1** to open the part of this guide about the panel or dialog that has
the focus.

### The log

The log keeps every message of the session with its time, newest last. A
message that is the same as the one before it is counted (×2, ×3) instead of
added again; an error is always added. The log opens by itself when an error
comes, and its tab shows how many errors there are. Right-click the log to
copy all of it or to clear it.

## Modes

The editor has two modes: terrain and units. **T** selects terrain mode and
**U** selects unit mode. The panels follow the mode, and a click on a mode's
panel tab (Terrain, Units, Movement) selects that mode. The tab of the mode in
use is highlighted.

A mode always has an active tool. Selecting a terrain arms the paint tool with
it; selecting a unit arms the placement tool with it. Each mode's tools are in
its panel: the Terrain panel has a row of tool buttons (Select, Brush, Spray,
Fill and the shapes); the Units panel has Select, Place and Erase at its top. The
toolbar has only the commands for the whole program.

Tools that do the same job share a button, which shows the tool in use or the one
used last. A small triangle in its corner marks a shared button. A click selects
the tool it shows and opens a row of the others under it; a click on the
triangle, or a right click, opens only the row. A button with an arrow holds a
setting: a click opens its choices.

## Terrain mode

The terrain panel holds a palette of terrains above three rows: the tools, the
brush's shape and size, and the settings for each stroke (Detail, Shade and
Mirror, then Replace and Decorate).

| Setting | Values |
|---|---|
| Palette | One cell per terrain. The final cell is *Custom*: a single tile chosen from the whole tileset. |
| Detail | *Plain*, *Mixed* or *Detail*. How much of the painted ground carries rocks and flowers: none, about three tiles in ten, or all of it. Terrain the tileset draws only one way ignores the setting. Default *Plain*. |
| Tools | Select (Select Tiles, Lasso, Magic Wand, Measure), Brush, Spray (Spray, Jumble), Fill, and the shapes (line, rectangle, filled rectangle, ellipse, filled ellipse, contour, polygon). Spray continues to apply while the button is held. |
| Shape | Square or round, in front of Size. The brush and the shapes lay it. |
| Size | ½, then 1 to 21 tiles. The whole sizes are odd, so the brush has a center tile. ½ is the rung below one tile: it lays a single corner of the terrain grid, a quarter of what the 1 tile brush lays, and is the smallest mark a map can hold. It aims at the nearest corner rather than the tile under the pointer, and ignores the Shape setting — a single corner has nothing to round off or scatter. Walls and the custom tile have no corner to sit on, so they fall back to one tile. |
| Mirror | None, left to right, top to bottom, either diagonal, a half turn or quarter turns. They combine. Diagonals and quarter turns require a square map. See [Symmetry](#symmetry). |
| Shade | *Light*, *Dark* or *Mix*. *Mix* varies the two shades while painting. |

Ground, water and coast each exist in a light and a dark version. The **Shade**
row selects which version the brush lays. Holding **Alt** paints with the other
shade for as long as the key is held.

Painting adjusts the surrounding terrain so that edges resolve. Painting water
into open ground produces the shoreline tiles automatically, because those are
the tiles that express the corners produced by the stroke.

| Action | Result |
|---|---|
| Drag | Paint along the pointer |
| Shift+drag | Constrain the stroke to a straight horizontal or vertical line |
| `[` and `]`, or Alt+wheel | Change the brush size |
| Shift+click with the fill shape | Fill every tile of that terrain on the map, not only the contiguous region |

**Replace…** and **Decorate…** at the right of the settings row apply one operation to
an area: repainting one terrain as another, or scattering a terrain through it.
Both act on the selected tiles if there is a tile selection, and on the whole
map otherwise. Both report how many tiles they will change before changing
them.

## Unit mode

The units panel holds a player selector above a palette of the units that
player can own.

The player selector lists the eight playable slots and the neutral slot. The
game does not support the remaining slots, so they are not offered.

By default the palette shows the selected player's race together with units
that belong to no race, such as neutral units and heroes. Assigning a unit to a
player of the other race converts it to that race's equivalent. To list every
race and disable conversion, use **Tools ▸ Options…**.

The **…** button beside the player selector opens that player's settings: race,
controller, starting resources and AI script.

| Action | Result |
|---|---|
| Click | Place one unit |
| Drag | Place a row of units as a single undo step |
| Ctrl+click | Adopt the type and owner of the unit under the pointer |
| Q | Find a unit (in Terrain mode: a terrain or custom terrain) by typing part of its name |
| Double-click | Open the unit under the pointer |
| Enter | Open properties for the selected unit |
| 1 to 8 | Assign the selection to that player |
| Ctrl+D | Place another of the selected unit |

A unit covers the tiles the game gives it, and the editor keeps that area
clear. Most units cover one tile, buildings cover two to four, and ships and
flying units cover four in a two by two square.

The editor refuses placements the game would refuse: a ship on land, a ship in
water too small for it, a town hall too close to a gold mine, a unit on the map
edge. The status bar names the unit and the reason. Each refusal can be
disabled in **Tools ▸ Options…**.

Existing maps that break these rules load unchanged. On the first sight of such
a map the editor says how many units are in a position the game cannot use, and
offers to remove them; see **Checking a map**. If you decline, the map stays as
it is.

## Movement mode

**View ▸ Mode ▸ Movement** (M) paints the layer under the artwork: what may
walk, swim, sail or fly over each tile. The terrain palette becomes the eight
movement values the game uses, in the colors the movement overlay draws them,
and the overlay comes on while you are in the mode.

Click or drag to lay the selected value over any tile, whatever is drawn there.
The brush size, shape and mirrors are the ones the terrain brush uses, and so
are its keys: **[** and **]** or **Alt** and the wheel size it, and **Ctrl** and
the left button adopt the value already on a tile — which is how you find out
what a map somebody else wrote says, and then paint more of it. The
bucket is not offered: it would follow the terrain, and this layer is the one
that disagrees with the terrain on purpose.

The palette carries fourteen values. Eight are the ones Blizzard's own maps
use. **Land and water** stops nothing, so a walker and a ship may both be on
it, and **No walking or flying** stops both, which is the only barrier nothing
crosses. The rest stop one thing at a time: ground no flier may cross, water no
platform may be built on, and so on.

The first cell of the palette, **Reset**, is not a value but the absence of
one. Painting with it puts each tile back to what its terrain implies, which is
how a single override comes off.

A value you paint here survives a terrain edit over the same tile, and a save
and a reload. Nothing in the format records which tiles you meant, and nothing
needs to: a value that disagrees with the tile under it is the answer.

## Locations mode

**View ▸ Mode ▸ Locations** (L) edits the locations that triggers use. A
location is a named rectangle of tiles. The **Locations** panel lists them all.

| Action | Result |
|---|---|
| Drag on free ground | Make a location |
| Click | Select a location, the smallest one under the pointer |
| Drag a location | Move the selected locations |
| Drag an edge or a corner | Resize the selected location |
| Double-click, or **Enter** | Rename |
| **Shift**+click, **Ctrl**+click | Add to the selection or remove from it |
| **Alt**+drag | Select by box |
| Arrows, **Shift**+arrows | Move by one tile, by four tiles |
| **Ctrl+D** | Duplicate |
| **Ctrl+X**, **Ctrl+C**, **Ctrl+V** | Cut, copy and paste, also to another map |
| **Delete** | Delete |
| **Esc** | Stop the drag, then select none |

Right-click a location to set whether it holds land units, ships or flying
units, or to show it in the Triggers workspace. A location that a trigger uses
cannot be deleted.

## Symmetry

With symmetry on, each edit is also made at each copy: painting, the
movement layer, the bucket, placing, erasing, moving and deleting units, and
paste. The mirrors and the turns combine. For example, left to right and a half
turn give four copies, and one mirror with quarter turns gives eight. One edit
with all its copies is one undo step.

**Edit ▸ Symmetry** has the mirrors (F5 to F8), a half turn (F9), quarter turns
(Shift+F9) and None (Shift+F5). Quarter turns require a square map: a turn
makes a tall map wide, so most of each copy would be off the map.

The copies turn and mirror about the center. The default center is the middle
of the map. **Select center on map** (Shift+F7) sets it with the next
click; it snaps to the middle or the edge of a tile. **Center on the Middle of
the Map** (Shift+F8) puts it back. A copy that falls off the map is not made.

A unit at a copy belongs to another player. By default, copy *k* gives the unit
to the *k*-th next player in use, so in a two-player map with a half turn,
player 1's unit becomes player 2's at the turned copy. A copy that cannot stand
where it lands is not placed; the unit you placed stays. Erase, move and delete
also act on the unit at each copy of the same type, or its other race's
counterpart.

**Symmetry options** (Ctrl+Shift+M) shows the mirrors, the turns, the center in
tiles, and one row for each copy: switch the copy off, or choose which player
each player becomes there. The settings are kept for each map name in your
settings, not in the map. The map shows the axes, the center, and an outline of
the brush, the unit or the fragment at each copy.

## Selections

Terrain and units have separate selections and are edited independently.

**Tiles** (Ctrl+T). Drag a rectangle. **Shift+drag** adds a rectangle,
**Alt+drag** subtracts one. The status bar reports the tile count and the
bounding box separately.

**Units** (Ctrl+U). Click a unit, or drag a band around several.
**Shift+click** adds to the selection. Dragging the selection moves it. A move
is all or nothing: if any unit cannot occupy its destination, no unit moves.
During such a drag the units follow the pointer in red and white rectangles
mark where they would land.

The **Select** menu selects in bulk: all units, none, the inverse, the same
type as the selection, the same player as the selection, everything of one
kind, or everything belonging to one player.

## Copy and paste

A copy holds terrain or units, never both. **Copy** (Ctrl+C) uses the current
mode to decide which. **Copy terrain** and **Copy units** state it
explicitly. **Cut** applies to units only.

Paste is armed rather than immediate. After Ctrl+V the fragment follows the
pointer and a click places it. Nothing is written to the map until that click,
and the right button cancels.

| Key | Effect on the armed fragment |
|---|---|
| R | Rotate a quarter turn |
| F | Flip left to right |
| M | Mirror top to bottom |

A fragment stores corner terrains rather than tile values, which is what allows
it to be rotated without the artwork facing the wrong way. A selection with
holes keeps its holes, and the map shows through where the paste will not
write.

**Tools ▸ Options ▸ Map ▸ Adjust edges when pasting** controls whether the seam is
refitted into the terrain it lands on. Disable it to move a fragment unchanged;
enable it to graft a fragment into a coastline.

## Workspaces

The rail at the left edge of the window shows the workspaces of the map in the
active tab. **Ctrl+1** to **Ctrl+6** open them in order, and **View ▸
Workspaces** lists them. **View ▸ Workspace rail** hides the rail.

| Workspace | Contents |
|---|---|
| Map | The map and its panels |
| Data | The Units, Upgrades and Restrictions tabs |
| Properties | The Map, Players and Statistics tabs |
| Triggers | The map's triggers, locations, variables and switches |
| AI Scripts | The AI script table the map's players refer to |
| Help | Opens this guide |

The panels show only in the Map workspace. Each map tab keeps its own
workspace and its own changes. A mod project's tab has other workspaces: see
[Mod projects](#mod-projects).

## Map properties

The map's settings are six tabs in two workspaces. **Ctrl+Shift+P Y U G N I**
opens a specific tab directly.

| Tab | Workspace | Contents |
|---|---|---|
| Map | Properties | Description, tileset and size, including resizing |
| Players | Properties | Race, controller, starting resources and AI script, per slot |
| Statistics | Properties | A summary of the map's contents |
| Units | Data | Every statistic of every unit type (`UDTA`) |
| Upgrades | Data | Costs, research times and icons (`UGRD`) |
| Restrictions | Data | What each player may build, cast or research (`ALOW`) |

Two rules apply to all six tabs:

- Each tab edits a copy and writes nothing until **Apply**. **Revert** discards
  the copy. A tab with changes that are not applied shows a dot, and so does
  its workspace in the rail. Each tab that changed becomes its own undo step,
  so undoing a change to the players does not undo a change made to the unit
  data first. Closing the map with changes that are not applied asks whether
  to apply them.
- A value that differs from the game default is marked in color, and its list
  row carries a star. Right-clicking a row restores it. This works on a single
  field or on a whole unit.

The Units, Upgrades and Restrictions tabs each carry a **Use the game default**
checkbox. Ticking it removes the map's own copy of that section, so the map uses
the game's table. Clearing it gives the map an editable copy to change.

The Units and Upgrades tabs import and export raw section files (`.un`, `.up`),
the PUDDraft plugin format. The buttons are on the tab that shows the section
they carry.

## Triggers

A trigger runs its actions when all its conditions are true: show a message,
create units, change a variable, or end the game. The Triggers workspace edits
them.

A map with triggers is a W2R map. It opens only in Warcraft II: Remastered with
the [W2R Mod Loader](https://w2r.gg/) and its Triggers plugin. PUDForge asks
before a standard map becomes a W2R map: when you add a trigger, a location, a
variable or another trigger setting to it. Select **Do not ask again** to stop
the question; **Options ▸ Map ▸ Triggers** brings it back.

**Map version** in **Properties ▸ Map** shows which kind the map is. Set it to
**Standard** to delete all trigger data and make the map a standard map again.
PUDForge asks first, and **Edit ▸ Undo** brings the data back. Set it to **W2R**
to start a map's triggers with one trigger.

Changes go in the map at once, and **Edit ▸ Undo** takes them back.

| Tab | Contents |
|---|---|
| Triggers | The list of triggers, the selected trigger, and the selected condition or action |
| Locations | Named rectangles of tiles |
| Variables | Variables, unit variables and switches |
| Settings | The victory rules, the briefing and the optional features |

**Triggers.** The list at the left has the triggers, with a search and a player
filter. The middle has the selected trigger: its name, its players, its comment,
its conditions and its actions. A trigger runs once, unless it has the action
Preserve trigger.

Each condition and action is a sentence. Select a value in it to change it, or
turn the mouse wheel over it. For a location, **Select on map…** takes the one
that you click. The column at the right has all the values of the selected
condition or action, and its type.

| Input | Effect |
|---|---|
| **T** | Add a trigger |
| **C**, **A** | Add a condition or an action |
| **Q** | Add a condition or an action from one list |
| Drag, **Ctrl+Up**, **Ctrl+Down** | Move what is selected |
| **Ctrl**+click, **Shift**+click | Select more than one |
| **Ctrl+D** | Duplicate |
| **Ctrl+X**, **Ctrl+C**, **Ctrl+V** | Cut, copy and paste, also to another map |
| **Delete** | Delete |
| **Ctrl**+wheel | Change the text size |
| **Ctrl+Shift+F** | Search the triggers |

**Locations.** Select **+**, then drag on the map; see **Locations mode**. Conditions and actions name
locations to say where. The map shows them; **View ▸ Display ▸ Locations** hides them.

**Variables.** A variable holds a number, a unit variable holds a unit, and a
switch is set or cleared. A variable can have one value for each player. The
triggers follow a new name. A location or a variable that a trigger uses cannot
be deleted.

**Settings.** The briefing shows before the game starts. Write its
objectives one on each line, 8 at most. The optional features have no match in
Warcraft II: score, view and sound cues, pause, AI scripts, objectives,
briefing music, the countdown timer and others. Their conditions and actions
are in the lists only after you turn them on. With Objectives on, each player
has objectives: the briefing's at the start, then those of the Set objectives
action. The first 3 show in the top-left corner of the screen, and the game's
Objectives window shows all of them. With Briefing music on, a briefing can play a song of the game.

The line at the bottom shows the first problem, and **Show** goes to it. An
error (red) stops the save, because the game cannot run the triggers. A warning
(yellow) does not.

## Navigation

| Input | Result |
|---|---|
| Wheel, Ctrl+wheel | Zoom about the pointer, 1.2 times a notch (1/16 to 16 times) |
| Trackpad (macOS) | Two fingers move the map; a pinch zooms; a double tap zooms in two times and back |
| Middle button | Hold and drag the map (Options: or hold and push to scroll toward the pointer) |
| 0 | Fit the map to the window (at most 4 times) |
| + and - | Zoom in 1.25 times or out 0.8 times about the middle |
| Ctrl+0 | Actual size (100%) |
| Arrow keys | Scroll 64 pixels |
| Ctrl+Space (held) | The whole map; release to go to the outline |
| G | Toggle the tile grid |

The grid draws a heavier line every eight tiles for use as a ruler.

Clicking the minimap jumps to that point; dragging scrolls continuously and the
map follows during the drag.

**View ▸ Layer** replaces the artwork with the values the file stores: regions
or raw tile ids. The movement layer is not here — **View ▸ Mode ▸ Movement**
shows it, because that is the mode that edits it, and it puts back whatever
layer you had on the way out.

**View ▸ Sight and range of selected units** draws the sight and attack ranges of
the selected units as circles around their footprints.

## Checking a map

The **Inspector** shows the state of the map while nothing is selected, and
keeps it up to date as you work:

- **The steps to a map you can play**: two or more players, a start location for
  each, gold near each start, and no errors. Click an open step to do it.
- **Players**: the slots in play, with the gold in reach of each start. Click a
  player to go to the start location.
- **Resources**: the gold and the oil on the map.
- **Findings**: what **Check map** reports. Click one to go to it.

**Map ▸ Check map** reports conditions that make a map unplayable or unusual:
players with no start location, units on terrain they cannot occupy, buildings
too close to a gold mine, and start locations with no gold within reach. Errors
sort before warnings.

Conditions that are merely unusual are reported as measurements rather than
faults. An uneven gold split is reported as a number, because the shipped maps
range from even to heavily lopsided.

The editor makes part of this check when you open a map, and asks once whether
to remove the units it finds: units outside the map, units on terrain they
cannot occupy, and units on top of each other. It removes them as one step,
which **Edit ▸ Undo** reverses. The answer is No until you change it.

It asks only about the rules you keep. If **Allow units on top of each other**
is on, it does not ask about units on top of each other.

Some units share tiles because the game intends it, and the editor never
reports those: a start location below a town hall, a ship on an oil patch, and
a ground unit on a Circle of Power. Nothing may share a gold mine.

**Map ▸ Place start locations** adds the missing start locations on open ground,
away from each other and near gold. The editor offers this on save if a map has
units but fewer than two start locations.

## Generating a map

**File ▸ Surprise map** (Ctrl+Alt+G, or the card on the start page) makes a map
without a question: 2 or 4 players, mirrored, with gold near each start and a
way on foot from each start to each other. Do it again for another one: a map
that you did not change gives its tab to the next. The map has a name as its
description, and is not a file until you save it.

**File ▸ Generate map…** (Ctrl+G) builds a map from layered noise. Set the
proportions of water, coast, forest and rock, the number of clearings to carve
for bases, and a seed. Every control redraws a preview of the map that
**Create** would produce.

The **Mirror** row is the one on the terrain panel. Choose an axis and the map
reflects across it, and so do the gold mines and start locations, so each
player gets the same ground. The axes combine; the first button clears them.
With a mirror on, the number of bases is a minimum: a base and its reflection
are carved together.

The seed makes a result reproducible: the same values produce the same map.

## Mod projects

**Mod projects are for Warcraft II Remastered only.** A mod changes
Remastered's own files (its unit values, artwork, sounds and scripts), so
Battle.net Edition, War2Combat and the original game cannot use one. Maps
(`.pud`) work with every edition.

A mod project makes a mod for Warcraft II Remastered: new unit values, icons,
sprites, sounds, movies, AI scripts, campaign text and maps, and campaign rules.
**Build** makes a `.w2mod` file from it, which the Mods window installs.

A mod project is a folder with two items: `<name>.w2proj`, which holds the
mod's details and rules, and `<name>-content`, which has the same layout as the
game's `x86\Data` folder. Each file in the content folder replaces the game's
file at the same path. The game's own files are never changed by the project.

A mod project needs Warcraft II Remastered: the project starts from its files.
Without it, **File ▸ New Remastered mod project…** and the start page's
**Mod project** card are unavailable, and their tooltip gives the reason.

### Making a project

**File ▸ New Remastered mod project…** (or the start page's **Mod project** card) opens
the New page. Enter the name, the location, the mod's id and the author. The id
is lower-case letters, digits and dashes; leave it empty to make it from the
name. **Start from** is one of:

- **Empty**: a project with no files.
- **A RuneFoundry project (.w2proj)**: a copy of that project. The source is
  only read.
- **A mod (.w2mod)**: a project made from an installed or downloaded mod. Its
  files, details, rules and cover come over. The source is only read.

The page shows each folder and file that **Create** makes. Create is not
available while there is a problem; the problem shows at the bottom left.

**File ▸ Import Remastered mod project…** does the same import as a wizard in three steps:
the source, the parts that come over (each with the reason when it does not),
and a summary. The import is new: if a part does not come over correctly, use
**Help ▸ Report issue**.

### Opening a project

**File ▸ Open** opens a `.w2proj` file or a project folder. You can also drop
one on the window, or select it in Recent. A project opens in a tab of its own,
named "*name* (mod project)". If the project is open already, its tab becomes
active.

A project saved by an older release (RuneFoundry 0.6.5 or earlier) asks first.
**Upgrade and open** opens it in the current format and keeps the file as it
was beside it, as `<name>.w2proj.<release>.bak`. A project from a newer release
is refused and not changed.

### The project's workspaces

The rail of a project tab has these workspaces, in this order. **Ctrl+1** to
**Ctrl+9** open the first nine.

| Workspace | Contents |
|---|---|
| Map | The map of the project that is open for editing |
| Data | The map's Units, Upgrades and Restrictions tabs, as in a map's tab |
| Properties | The map's Map, Players and Statistics tabs, as in a map's tab |
| Triggers | The map's triggers, as in a map's tab |
| Project | The mod's details, the cover, and Build |
| Files | Every game file and every file of the project |
| Campaign | The missions: text, recordings, objectives, rules and maps |
| Units | The values of each unit (`unitdata.dat`) |
| Upgrades | The values of each upgrade (`upgrades.dat`) |
| Icons | The command icons |
| Sprites | The units' and buildings' art |
| Media | Pictures, movies, music and sounds |
| AI Scripts | The 84 AI script slots of `ai.bin` |
| Help | Opens this guide |

**Edit ▸ Undo** and **Redo** work on the project in every workspace except Map,
Data and Properties: first on changes in the page that are not applied, then on
the project's history. In Map, Data and Properties they work on the map.

The commands that edit or show the map (the Map, Units and Select menus, the
map's View items and the tools in the mode panels) are available only in Map, Data
and Properties. In the other workspaces they are unavailable, and their tooltip
says to show the map first. **File ▸ Save** saves the map from any workspace.

**Map.** **Edit map** in the Campaign workspace, or **Open** on a `.pud` in
Files, opens a map of the project. The strip over the map selects another
mission or map of the project. A mission that the project has no copy of opens
from the game; **File ▸ Save** puts a copy in the project, so the game's copy
does not change.

If an undo in another workspace changes the map that is open (for example, an
undo of its save), the map opens again as the project now has it. If the map
has changes that are not saved, you are asked first, because they are lost.

**View ▸ Mod graphics** draws the map with the project's own unit art: the
files under `Art/hd/unit` that the project replaces, over the game's. It is on
by default when the project replaces one of these files. The mod's art is
Remastered art, so the map shows it with **View ▸ Remastered artwork** on,
zoomed in past 100%. The first time, the art is read in the background, which
can take some seconds; **Stop** turns Mod Graphics off. Terrain, icons and
placement stay the game's. The choice is kept for each project in your
settings, not in the project.

**Data** and **Properties.** The same pages as in a map's tab, for the map that
is open: the unit stats, upgrades and build restrictions of the map, and its
title, size, tileset, players and statistics. **Apply** puts the changes in the
map; **File ▸ Save** writes the map to the project. With no map open, the pages
show the list of the project's maps.

**Project.** The mod's name, version, author, id, website and description, and
the cover that the Mods window shows (**Choose…** copies a PNG into the
project). **Apply** writes the details to the project file; **Revert** discards
them. Under the fields are the problems that would stop a build. The workspace
also shows the project's folder (**Show folder**) and the result of the last
build.

**Files.** Every game file and every file of the project, once each. Type words
in the search box to find a file; **In this mod** shows only the project's
files. With a file selected:

- **Copy and edit** puts the game's copy of the file in the project, so you can
  change it there. If a mod is applied, the copy comes from the backup vault's
  original, not from the mod.
- **Replace…** puts a file of yours in the project in place of this one.
- **Reset to game** removes the project's copy, so the mod uses the game's own
  file. Undo brings it back.
- **Open** opens a map in a map tab and any other file in the program your
  computer uses for it. **Show in folder** shows it in the file manager.

The preview shows pictures (PNG and PCX), text, the length of a sound, and JSON
files as a table. Double-click a value in the table to change it in the
project's copy.

**Campaign.** The campaign's missions. Select a mission to change its name,
objectives, briefing pages and their recordings (**Replace…** takes a WAV
file), the rule that decides the mission, and the target count of a counting
rule. Changes are written when you leave a field.

- **Rules**: the game's own rule, or rules of the mod's own. The rules editor
  has **Won when** and **Lost when**, each with conditions that must all hold
  or of which any one is enough. **Add group** puts conditions in brackets with
  their own all or any. **Not** inverts a condition. The rules are checked
  against the mission's map, and the problems show under them.
- **Edit map** opens the mission's map (see Map above).
- **Test this mission** does Save and Test with this mission.
- **Reset mission…** puts the mission back to the game's own map, recordings,
  text and rule.

**Units** and **Upgrades.** A table of entries with a search box and the
changed ones marked, and the selected entry's values. Costs keep the steps the
game uses. Frame numbers are shown and cannot be changed here. **Apply** writes
the changes as one step; **Revert** discards them. A unit change is also
written to `Rez/unitdato.dat` and to the unit table of each map in the project
that has one.

**Icons.** The command icons of the selected tileset. Change an icon's picture
or team color, give it the art of another icon, export the
picture as a PNG, or restore the game's art.

**Sprites.** The art of a unit or building, for the selected era. **Export art**
writes the frames to a folder as one picture to draw on; **Import art** reads a
folder that Export art made, into every era that draws the sprite. A folder
exported with RuneFoundry imports the same way.

**Media.** The game's pictures, movies, music and sounds. Pictures show and
sounds play. **Replace…** takes a PNG (scaled to the game's size), a PCM WAV
file or a WebM movie.

**AI Scripts.** The 84 slots of `ai.bin`, each with a meter that shows its
room. Edit a script as rows (action, subject, value or the place a goto jumps
to) or as text, which is checked while you type. **Add wave** adds land, sea
and air attackers in one step. **Game's script** puts the game's script back.
If a script no longer fits its slot, **Make room** makes more room in
`ai.bin`; read its warning first. **Apply** writes `Rez/ai.bin` to the project.

Icons, Sprites, Media, Files and Campaign write each change at once. Units,
Upgrades, AI Scripts and Project have **Apply** and **Revert**; a dot on the
rail shows changes that are not applied.

### Building a mod

**File ▸ Build .w2mod…** (**Ctrl+B**, or **Build** in the Project workspace)
makes the `.w2mod` file. If the details have changes that are not applied, it
asks to apply them first. The build stops at the first step that fails and
names it in the log: the details, then the rules against their maps (named by
mission), then the files. The build runs in the background; the tab can close
while it runs.

## Save and Test

**File ▸ Save and test** (**Ctrl+F5**) builds the project into a temporary
file, adds it to the Mods window's library, applies it and starts the mission
that the Campaign workspace shows. Use it to try a change in the game. It
needs Windows and Warcraft II Remastered, and Warcraft II must not be running:
the files a mod replaces are in use while the game runs.

**Test this mission** in the Campaign workspace does the same for the mission
that is selected.

## Game ▸ Mods

**Game ▸ Mods…** opens the Mods window. It installs mods into Warcraft II
Remastered and plays them. It is a window of its own and does not stop you
working while the game runs.

The list has the mods in your library, with **Vanilla** (the game as Blizzard
ships it) at the top. One mod is applied at a time. The details show the
cover, the author, the version, the description and the program that made the
mod.

| Command | Function |
|---|---|
| Install a Mod… | Add a `.w2mod` file to the library. The game does not change until Apply or Play. You can also drop a `.w2mod` on the window, or open one. |
| Apply | Make the selected mod the one the game plays, without starting the game |
| Play | Apply the selected mod, then start the game |
| Start at | Where Play starts: the main menu, or a mission (this skips the menus and Battle.net) |
| Remove from Library | Take the mod out of the library. The `.w2mod` you installed it from does not change. |
| Make a Project from It | Make a new mod project from the selected mod |
| Verify Files | Check the replaced files against what the last apply wrote, and that the vault still has the originals |
| Open Backup Vault | Show the backup vault in the file manager |
| Game folder, Change… | Select the Warcraft II Remastered folder that mods go into |

**Game ▸ Play** and **Game ▸ Restore vanilla files** do the same without the
window.

Before a mod changes a file of the game, PUDForge keeps the original in the
backup vault, `C:\ProgramData\RuneFoundry\`. Apply and Vanilla put the
originals back from there. If the game folder needs administrator permission,
Windows asks once for the copy; PUDForge itself is not run as administrator.
If the game or Battle.net is set to run as administrator, the window says so:
PUDForge cannot see a game started that way.

Installing, applying and playing need Windows. On macOS and Linux you can make
and build mods from a copy of the game's `x86\Data` folder.

Keep PUDForge open while you play a mod with campaign rules: PUDForge checks
the rules while the game runs. The status line of the Mods window shows what it
is watching.

## Campaign rules permission

Some mods change campaign rules: what wins or loses a mission. These rules are
not in a file that a mod can replace. To use them, PUDForge writes small
numbers into the memory of the running game. Before it does this the first
time, PUDForge asks.

- **Change them anyway** allows it for this launch.
- **Skip the campaign rules** plays the mod without its rules. Everything else
  in the mod still applies: art, sounds, units, maps and text. This is the
  default answer.
- **Remember my choice and stop asking** keeps the answer.

Read the question before you answer. Warcraft II Remastered includes Blizzard's
Warden anti-cheat and signs in to Battle.net. Changing a running Blizzard game
is against the end-user agreement, and the risk is to your Battle.net account.

PUDForge writes nothing unless the game is the exact build that it knows. After
a game update it does not write until a new PUDForge knows the new build;
everything else in the mod still applies.

**Game ▸ Campaign rules permission…** shows the question at any time.
**Tools ▸ Options… ▸ Mods** shows the remembered answer, and **Ask again**
forgets it.

## Coming from RuneFoundry

RuneFoundry is now part of PUDForge: the Launcher is the Mods window and the
Editor is the mod project. You can keep RuneFoundry installed while you move.
The two programs use the same backup vault and never apply at the same time.

- **Installed mods and the vault carry over.** PUDForge uses RuneFoundry's
  backup vault, `C:\ProgramData\RuneFoundry\`, and its library. There is
  nothing to do.
- **Projects open in place.** **File ▸ Open** a `.w2proj`. PUDForge asks
  before it upgrades the project and keeps the old file as
  `<name>.w2proj.<release>.bak`, which RuneFoundry can still open. RuneFoundry
  cannot open the upgraded project. To keep the original as it is, use **File ▸
  Import a Remastered Mod Project…**, which makes a copy.
- **Old `.w2mod` files install in PUDForge.** A mod made with PUDForge needs
  PUDForge: RuneFoundry refuses it as a mod from a newer release.
- **Campaign rules ask for permission again**, also if you allowed them in
  RuneFoundry. PUDForge is a different program.
- **Settings.** On the first start PUDForge reads RuneFoundry's settings: the
  game folder (when it is a Remastered install and no folder is set yet), the
  recent projects, the launch method, the campaign language, the rule checks
  per second and the last AI script. It does not change them.
- **Build restrictions are correct now.** RuneFoundry 0.6.5 and earlier wrote
  the campaign's allow section (`ALOW`) of a map one block off. In a mod built
  that way nobody can build, every spell starts known and every upgrade is in
  research. PUDForge writes the section correctly, and it replaces RuneFoundry's
  section in each map when it builds a mod. A mod that RuneFoundry built keeps
  the old section: build it again with PUDForge to correct it.

## Tools

| Command | Function |
|---|---|
| Convert Units… | Replace units of one type with another, across the map or within the selection |
| AI Scripts | The AI Scripts workspace (a window when no map is open) |
| Export to a PNG… | Render the map to an image file |
| Log… (Ctrl+L) | Every message the editor has produced this session |
| Select Warcraft II Data… | Change the game installation |
| Options… | Editor settings |

## Options

**Tools ▸ Options…** (Ctrl+,) has six tabs. A change applies at once.

**General.** What opens on start, the program for map files, the language, the
volume, unit sounds, what holding the middle button does (drag the map or pan
toward the pointer), updates, crash reports, and **Reset all settings**.

**Appearance.** The theme, the accent color, unit artwork as command-button
icons or as sprites, varied facing, the status bar's key hints and
diagnostics, and the Remastered artwork with its tile size.

**Keyboard shortcuts.** Opens the shortcut editor.

**Map.** Smooth zoom and pan. Whether painting adjusts the surrounding
terrain, whether a paste blends into its surroundings, whether units the
terrain no longer supports are kept, and what the magic wand matches. The unit
placement overrides (illegal positions, units on top of each other), marking
special units, whether the Units panel lists every race, and whether it offers
the unused and special units. Whether a save asks about missing start
locations.

**Mods.** The remembered answer about changing a running game.

**Folders.** The Warcraft II folder in use, and the settings file.

The unused and special units are the ones an editor normally holds back: the
slots the game has no unit for, the corpses and rubble the game makes while it
runs, and the two campaign workers. Leave this off unless you need them. Five
of the slots have no unit behind them, and a map that places one stops the
game. Walls stay out of the palette either way, because walls are terrain here.

Everything in this window is kept between sessions.

## Updates

With **Look for updates** on (**Tools ▸ Options ▸ General**, the default),
PUDForge looks for a newer version when it starts, at most once a day.
**Help ▸ Check for updates…** looks now. When there is a newer version, the
Update button shows in the tool bar, and its window shows what is new and
offers **Install** or **Later**.

There are two tracks:

| Track | What you get | How often PUDForge looks |
|---|---|---|
| Stable | The releases | At start, once a day |
| Alpha | The releases and the alpha builds: the newest changes, which can have more errors | At every start, then every three hours |

**Alpha builds** in the same place chooses the track. An alpha build follows
the alpha track until you turn it off. A stable build follows the stable track
until you turn it on.

On Windows, Install downloads the release's Windows zip, checks it against
the hash GitHub gives for it, and puts the new files where the running ones
are. If that folder needs administrator permission, Windows asks for it once.
The editor then offers to restart; otherwise the new version runs from the next
start. On macOS and Linux, the release page opens.

## Reporting an issue

**Help ▸ Report issue…** sends what you type to the PUDForge issue list on
GitHub. The reply gives a link to the issue. Reports are public, so do not
include personal information.

Every right-click menu ends with **Report issue with …**, which names the
thing you clicked: a unit, a palette entry, a button or a panel. Where a right
click opens no menu of its own, it opens one with only this item. The report
starts with that name.

When PUDForge stops because of an error, it keeps a report in
`%LOCALAPPDATA%\PUDForge\crashes`. At the next start it asks whether to send
it; **Show the report** shows exactly what goes. **Do not send** keeps the
report off the list for good; closing the window asks again next time.

## Unsaved maps after a crash

PUDForge keeps a copy of each open map that has unsaved changes, and writes it
again every half minute while you work. If PUDForge or the computer stops before
you save, the next start lists the maps and asks what to do:

- **Restore** opens each one with its unsaved changes. Your own file stays as it
  is until you save.
- **Delete copies** removes the copies.
- **Ask again later** keeps them for the next start.

If there are two copies of one map, the newest one opens with the map's name, and
the older one opens as a new map.

The copy of a map goes when you save the map or close it. To keep no copies,
clear **Tools ▸ Options… ▸ General ▸ Unsaved maps**.

## Resetting the editor

**Tools ▸ Options… ▸ General ▸ Reset all settings** discards everything PUDForge has
stored: the options, the window size and layout, the view settings, the list of
recent maps, and the game installation path. The command lists what will be
discarded and asks for confirmation.

No map file is affected and the open map stays open. The defaults apply from
the next start, and the editor asks again which installation to use.

## Keyboard reference

Every key the editor accepts. **F1** opens this guide.

### File

| Key | Function |
|---|---|
| Ctrl+N | New map |
| Ctrl+O | Open a map |
| Ctrl+S | Save |
| Ctrl+G | Generate a map |
| Ctrl+Alt+G | Make a surprise map |
| Ctrl+B | Build the mod project's `.w2mod` |
| Ctrl+F5 | Save and Test the mod project |

### Editing

| Key | Function |
|---|---|
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, arm a paste |
| R, F, M | Rotate, flip or mirror the fragment being pasted |
| Ctrl+D | Place another of the selected unit |
| Delete | Delete the selected units |
| Enter | Unit properties, for the one unit selected |
| 1 to 8 | Give the selection to that player |
| Ctrl+Shift+P Y U G N I | The six map property tabs: map, players, units, upgrades, restrictions, statistics |
| Esc | Release the tool, then clear the selection |

### Choosing what to draw

| Key | Function |
|---|---|
| Space (held) | Terrain mode: the terrain ring. Units mode: the units by group. Release to pick |
| Q | Find a unit, or in Terrain mode a terrain, by typing |
| T, U | Terrain mode, unit mode |
| Ctrl+T | Drag a rectangle of terrain |
| Ctrl+U | Click or band-select units |

### The brush

| Key | Function |
|---|---|
| `[`, `]`, Alt+wheel | Brush size, one step at a time |
| Alt, held | Paint with the other shade |
| Shift+drag | Draw a straight line, across or down |
| Shift+click | Filling: fill every tile of that terrain, not just this region |

### Looking around

| Key | Function |
|---|---|
| 0, +, - | Fit the map, zoom in, zoom out |
| G | The tile grid |
| Arrow keys | Scroll 64 pixels |
| Wheel | Zoom about the pointer |
| Middle button | Hold and drag the map |
| Ctrl+L | Log |

### The mouse

| Key | Function |
|---|---|
| Shift+click | Add to the selection. Over terrain, Alt+drag to exclude |
| Ctrl+click | Pick the terrain or unit type under the pointer |
| Double-click | Open the unit under the pointer |
| Right-click | Context menu |

The pie palette is held: hold Space on the map, move the pointer, and release.
In Terrain mode it shows the brushes around the pointer, selected by direction.
In Units mode it shows the palette's groups, with the palette's filters and
search. The group under the pointer shows its units next to the ring, in a grid
in the palette's order. Move out to a unit: the group stays open on the way.
Release in the middle to change nothing. In
Movement mode Space shows the whole map, as Ctrl+Space does in every mode.
View > Terrain Ring opens the terrain ring until it is clicked.

## Command line

`PUDForge.exe` renders a map to a PNG and exits, for screenshots and scripting:

```powershell
PUDForge.exe --render map.pud --out shot.png
PUDForge.exe --render map.pud --out shot.png --tiles 0,0,64,64 --scale 2 --grid
PUDForge.exe --render map.pud --art remastered --out shot-hd.png
PUDForge.exe --render map.pud --art remastered --tile-px 96 --out shot-hd96.png
PUDForge.exe --render map.pud --width 512 --out thumbnail.png
PUDForge.exe --tilesheet 0 --out forest.png
PUDForge.exe --help
PUDForge.exe --version
```

| Option | Does |
|---|---|
| `--art classic` | The game's own artwork, 32 pixels a tile (the default) |
| `--art remastered` | Warcraft II Remastered's artwork, 64 pixels a tile. Needs Remastered on this computer. The first run imports the artwork, which takes some seconds; it is kept, and the editor uses the same copy |
| `--tile-px <n>` | Pixels a tile is drawn at. 96 is the sharpest Remastered picture; with classic art a bigger tile is the same pixels made bigger |
| `--scale <n>` | Each pixel made 1 to 8 pixels square |
| `--width <px>`, `--height <px>` | The picture's width or height; the other side follows the map's shape. Smaller pictures average the pixels, so coasts and forests stay visible in a thumbnail |
| `--size <w>x<h>` | The picture fits inside `w` by `h`, and keeps the map's shape |
| `--tiles x,y,w,h` | Only this part of the map, in tiles |
| `--no-units`, `--grid`, `--overlay <0-3>` | No units; a tile grid; the art, movement, regions or tiles overlay |

With `--art remastered`, a size and no `--tile-px`, the picture is drawn at 96
pixels a tile when 64 would have to be stretched to reach that size.

`--settings <file>` uses that settings file in place of yours. `--silent`
starts the editor for a recording: no sound, no questions at the start, no
update check and no crash recovery. The video tools in `tools/video` use them.

`--crash-test` stops the editor with an error on purpose, to check that a
crash report is written.

`--install-update <path>` is what an update runs, elevated, to copy the new
files over the old ones, and `--mod-apply <request>` is what the Mods window
runs, elevated, to copy a mod's files into the game folder. They are not meant
to be typed.

Rendering uses the same code the canvas paints with, so the output matches the
editor. `--data <folder>` overrides the game installation for that run.

A shell waits for these options and receives the exit code: 0 written, 1 no
map or no game, 2 bad arguments, 3 nothing drawn, 4 not written.
