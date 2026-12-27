# Changelog

What changed in each release, newest first. CI reads the section for the
version in `version.h` and posts it as the GitHub release notes. What you write
here is what people read.

Write it in ASD-STE100 (Simplified Technical English), as a short list of what
is different for a user. One bullet for each change, under **Fixed**, **New**
or **Changed** — a person reads a release to find out whether a fault they hit
is gone, and that is a different question from what is new.

**Terse is the house style.** One line for one change, and nothing around it.
Boring is correct here: this is a list of what moved, not an account of it.

- One idea in each sentence. No more than 25 words, and usually far fewer.
- The active voice, the present tense, and the same word for the same thing.
- No metaphors, no jargon, and no words that only the code explains.
- Give the change and nothing else. Not the reason, not what it was like
  before, not why it matters, not what else it touches. All of that is in the
  commit message, which is where it belongs.
- Leave out the conditions, the defaults and the exceptions. Most people want
  to know what is different, not when it applies. The user guide has the rest.
- Nothing unrelated to what shipped.

So:

    - Report an Issue, on the Help menu.

and not:

    - Help, Report an Issue sends a report to the PUDForge issue list. You can
      include the message log with it, and the reply gives you a link to follow.

A section is for a *release*, not for a commit. `version.h` gets a patch bump
on every commit, but only the version on `master` when CI runs gets a tag. A
section therefore covers all the commits after the previous tag.
`scripts/prep-release.ps1` collects those commits as a start. See
`docs/releasing.md`.

## 0.5.3

**Fixed**

- Active and passive are no longer the wrong way around. Set Active makes a unit active in the game, and Set Passive makes it passive.
- The Inspector and View, Active and Passive show the state that the game uses.
- A unit that you place is passive in the game.

**Changed**

- Units that you placed with an earlier version show as active, because the game reads them as active. To change them, select them and use Set Passive.

## 0.5.2

**Changed**

- Alpha builds come from the branch `master`.

## 0.5.1

**Fixed**

- Allow or forbid, a trigger action, shows only the units and upgrades that the game can allow or forbid.
- An error shows for a unit, an upgrade or a spell that the action cannot use.

**New**

- Allow or forbid can use the wall.
- Restrictions shows the name of the wall.

## 0.5.0

**New**

- PUDForge runs on Windows, macOS and Linux.
- The program icon is the pixel scroll again, on Windows, macOS and Linux, and in the About window.
- The Triggers workspace edits a map's triggers, locations, variables and
  switches. A map with triggers needs the Triggers plugin for Remastered.
- Maps with compressed triggers open.
- New trigger blocks from the Triggers plugin: Score, Rank, Fewest units controlled, Change score, Run AI script, Center view, Ping minimap, Play sound and Pause game. Each is an optional feature in the Settings tab.
- A briefing can have objectives.
- Set objectives, a trigger action, changes a player's objectives. The first 3 show on the screen during the game.
- A briefing can play a song of the game.
- Map version in Properties: Standard or W2R. A W2R map has triggers and needs the W2R Mod Loader and its Triggers plugin. Set Standard to delete the trigger data.
- PUDForge asks before a standard map becomes a W2R map. You can turn off the question.
- The spell Fireball is available in the Cast spell action.
- Memory conditions and actions can leave out the player. Then they use the current player.
- Locations mode on the View menu makes, moves, resizes and names locations on
  the map.
- Conditions and actions are sentences. Select a value in one to change it.
- Mod projects make mods for Warcraft II Remastered only. File, New Remastered
  Mod Project.
- RuneFoundry is now part of PUDForge. Its projects, mods and backup vault
  carry over.
- A mod project has the workspaces Data, Properties, Project, Files, Campaign,
  Units, Upgrades, Icons, Sprites, Media and AI Scripts.
- View, Mod Graphics shows a mod project's map with the mod's unit art.
- File, Build .w2mod makes the mod. Ctrl+B.
- File, Save and Test plays the mod in the game. Ctrl+F5.
- Game, Mods installs, applies and plays mods.
- File, Import a Remastered Mod Project makes a project from a RuneFoundry project or a
  `.w2mod`.
- Campaign rules, with a permission question before PUDForge changes the
  running game.
- Tabs: several maps and projects are open at the same time.
- A rail of workspaces at the left of the window. Ctrl+1 to Ctrl+9.
- Panels dock, float and can have copies.
- Shape tools, lasso and magic wand selection, generalized symmetry and
  stamps.
- Resize Map, the pathing overlay and the rush distance.
- The start page.
- Dark and light themes.
- Keyboard Shortcuts lets you change each key.
- The Remastered artwork in the palettes and on the map.
- Hold Space on the map to open the palette at the mouse. Units mode has a
  ring of unit groups.
- A trackpad moves the map with two fingers and zooms with a pinch.
- The title bar shows the version, the commit and the build date.
- **File ▸ Surprise map** makes a map that is ready to play: 2 or 4 players, mirrored, with gold near each start and a way on foot between them. Do it again for another one.
- A bar next to the selection on the map has its commands: player, properties, duplicate, copy, same type and delete for units, and fill, copy, save as custom terrain, grow and shrink for tiles. **View ▸ Selection bar on map** hides it.
- A message shows on the map when something cannot be done.
- PUDForge keeps a copy of each map with unsaved changes. After a crash or a power loss, the next start offers to restore them. You can turn this off in Options.
- With nothing selected, the Inspector shows the map: what it needs before you can play it, its players, its gold and oil, and what Check map found. Click a line to do the step or to go there.
- The status bar shows if the map is ready to play.
- A search box in the tool bar finds each command. The commands that you used last are first.

**Changed**

- A new look: the panels, the map and the workspaces are round cards on a darker window, in the dark and the light theme.
- Menus, buttons, titles and undo steps use sentence case and "…", by StarDraft's text rules. Some names are shorter: **Copy terrain**, **Generate map**, **Report issue**, **Release notes**, **Install mod**.
- The editor is tighter: the Terrain panel takes only the height it needs and the Units palette gets the rest. Bars and panel headers are lower, and the palettes show 5 terrains and 5 units in a row.
- Icons have the correct size at a display scale of 125% and 150%.
- The Terrain, Movement and Locations tabs show their names. The Terrain panel shows the name of the tool in use.
- The Inspector says **Mixed** when the selected units have different players or states.
- The status bar shows the tool, the zoom and the key hints only with the map.
- The start page has large cards for a new map, an open and a surprise map, and small cards for the other ways to a map.
- The start page shows the recent maps as pictures, or as a list: the two buttons beside **Recent** switch. It also has a Discord link, as does **Help ▸ Discord**.
- The Units panel's **Units from all races** and **Unused and special units** are in the menu of the new filter button beside the search box, and in the palette's right-click menu.
- The alpha track: when `next` has changed, an alpha build is published for Windows, Linux and macOS. **Tools ▸ Options ▸ General ▸ Alpha builds** offers them as updates. On the alpha track, PUDForge looks for updates at every start and then every three hours. The alpha builds replace the previews.
- The Space unit ring shows a group's units as a grid in the Units palette's order, next to the ring. The ring offers the units the palette offers, also when you search. When you move the mouse out of the ring to a unit, the group stays open.
- With no map open, the start page uses the whole window.
- The settings are in a JSON file. The settings of PUDForge 0.1.80 and earlier
  come over at the first start.
- Help, Check for Updates installs the Windows zip.
- The wheel zooms at the mouse. Only the middle button moves the map.
- The mode tabs are on the panels. Each mode's tools are in its panel, not
  in the tool bar.
- Settings are in Tools, Options, not in the menus.
- `--render` has `--art classic` or `--art remastered`, `--tile-px`, `--width`,
  `--height` and `--size`: a map picture at any size, with either artwork.
- Options has the tabs and layout of StarDraft: General, Appearance,
  Keyboard shortcuts, Map, Mods and Folders. Each row has a name.
- Similar tools share one button in the Terrain and Movement panels. Click
  its corner to see the others.
- A release has a Windows zip, a macOS app and a Linux AppImage and tar.

**Fixed**

- The Generate button in the tool bar works.
- Place start locations adds no start location for Neutral.
- A mod that PUDForge builds gives each map the correct campaign allow
  section. RuneFoundry 0.6.5 and earlier wrote it one block off.

## 0.1.80

**New**

- Help, Report an Issue sends your text to the PUDForge issue list. The reply
  gives a link to the issue.
- Each right-click menu has Report an Issue with the item that you clicked.
- After a crash, PUDForge asks at the next start to send a crash report.

## 0.1.79

**Fixed**

- Ctrl+Shift+P opens the map properties again. Set Passive moves to
  Ctrl+Shift+D.

## 0.1.78

**New**

- Edit, Set Active and Set Passive change the selected units. Ctrl+Shift+A and
  Ctrl+Shift+P.
- View, Active and Passive shows the state of each unit. Press A. Active units
  get a green box, passive units a blue one.

**Changed**

- A unit that you place is passive.
- You can put a unit on the map edge. The option for it is gone.

**Fixed**

- The tile grid shows when you use the Remastered artwork.

## 0.1.77

**New**

- Use the Warcraft II Remastered artwork. Options, Artwork.
- Press a number key while you paste to put the units on that player.

**Fixed**

- A shore building must have its middle tile on water.
- A gold mine must be 3 tiles from a town hall, and a town hall 3 tiles from a
  gold mine.
- Oil must be 4 tiles from a shipyard or a refinery.

## 0.1.76

**Fixed**

- You can place a flying unit on a tile that holds a ground or sea unit.
- You can place a unit on a start location or a Circle of Power.

## 0.1.75

**Fixed**

- Check Map no longer offers to remove a flying unit standing over another unit.
- Check Map lists what it would remove, not just a count.
- Gold Cost, Lumber Cost and Oil Cost on the Unit Data page show the real amount.

**Changed**

- Unit Type reads Land, Air or Sea.

## 0.1.74

**Changed**

- The release notes tell you that Help, Check for Updates installs the release.

## 0.1.73

**Changed**

- The release notes no longer carry the text about virus warnings.

## 0.1.72

**New**

- You can update PUDForge from the Help menu.

## 0.1.71

**New**

- Check for Updates, on the Help menu. It downloads and installs a new release
  and offers a restart.
- PUDForge checks for a new release once a day when it starts. Options has the
  switch.

## 0.1.70

**New**

- Generate a Map has a Mirror row. The map, its gold mines and its start
  locations reflect across the axes you choose.

**Changed**

- The Generate a Map preview is square and larger.

## 0.1.69

**Changed**

- Report an Issue is not in this release.

## 0.1.67

**New**

- Report an Issue, on the Help menu. It can include the message log, and gives
  you a link to your report.

## 0.1.66

**New**

- Report an Issue, on the Help menu. It can include the message log.

## 0.1.65

**Fixed**

- The movement layer goes off when you leave movement mode. It stayed on the
  map until you set View, Layer, None.

## 0.1.64

**Fixed**

- A unit that you place is active. PUDForge made every unit passive.

**Changed**

- Unit properties give the active and passive states two buttons, in place of
  a number.

## 0.1.63

**New**

- Map validation reports units that have no hit points, and says how to put
  them back. A map made before the expansion gives the expansion units no
  statistics.

## 0.1.62

**Fixed**

- The unit and upgrade pages show the values Warcraft II uses when a map is set
  to use the default tables. Expansion heroes showed zero for every statistic.
- A change to a unit or an upgrade clears the "use the game default table"
  tick. The change had no effect in the game while the tick stayed on.

**New**

- A Reset All button on the unit and upgrade pages puts the whole table back to
  the values Warcraft II uses.

## 0.1.61

**Fixed**

- The Daemon and the Eye of Kilrogg follow the rules for air units. They
  occupy 2 x 2 tiles and go on every other tile.

## 0.1.60

**New**

- A movement editing mode, at View, Mode, Movement. It paints what may cross
  each tile, whatever the tile looks like: ground units over water, no flying
  over open ground, or one tile that a ship and a ground unit share.
- The brush is the terrain brush, with the same sizes and keys. Ctrl and the
  left button take the value under the pointer.

**Fixed**

- Oil patches and oil wells go on every other tile, as the game places them.

## 0.1.59

**New**

- A movement editing mode, at View, Mode, Movement. It paints what may cross
  each tile, whatever the tile looks like: ground units over water, no flying
  over open ground, or one tile that a ship and a ground unit share.
- The brush is the terrain brush, with the same sizes and keys. Ctrl and the
  left button take the value under the pointer.

**Fixed**

- Oil patches and oil wells go on every other tile, as the game places them.

## 0.1.40

**Fixed**

- Placement rules for water and air units.

## 0.1.37

**Fixed**

- Computer players use transports again.
- PUDForge writes correct region data for tiles on the waterline.
- Saving a map rebuilds its region data.

## 0.1.35

**Fixed**


- Ships and flying units occupy 2 x 2 tiles, the area Warcraft II gives them.
  The editor gave them one tile, and let you put a ship in a space that is too
  small.
- The editor keeps the unit placement and terrain options after you close it.
  Each session started with the default values.
- The Units menu shows each group one time after you change the Warcraft II
  folder. It showed every group two times.

**New**

- When you open a map, the editor finds the units that the game cannot place
  and offers to remove them.
- Convert Units can change only the units that you select.
- An option adds the unused and special units to the palette and the menus.
  The option is off, because some of these units can stop the game.

**Changed**

- The Generate a Map window is larger, with a much bigger preview.

## 0.1.26

- The first public release.
