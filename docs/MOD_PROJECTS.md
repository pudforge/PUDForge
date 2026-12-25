# Mod Projects: bringing RuneFoundry into PUDForge

Status: phases 1 to 8 built (December 2026); the sunset (section 5) is the owner's. Branch `master`.

RuneFoundry (the `pudforge/RuneFoundry` repository, C# and .NET 8, about 41,600 lines) is a pair of
Windows programs for Warcraft II Remastered: a **Launcher** that installs `.w2mod` files and plays
them, and an **Editor** that makes them. This document plans how its features move into PUDForge
as one feature, **Mod Project**, after which RuneFoundry is retired.

The design follows StarDraft's EUD projects (StarDraft's `docs/spec/projects.md`, `shell.md`,
`formats.md`, `data-editor.md`, `assets.md`, `map-view.md`, `ai-scripts.md`). Where RuneFoundry and
StarDraft differ, **the UI and the document model follow StarDraft, and the file formats and the
compatibility rules follow RuneFoundry**. Each part below names the StarDraft spec ids it follows.

Contents:

1. Inventory: every RuneFoundry feature, from the code
2. Overlap with what PUDForge has now
3. Architecture in PUDForge
4. Phases
5. Sunset: owner actions

---

## 1. Inventory

Sizes are RuneFoundry's lines of C# (comments included) and an estimate of the C++ that replaces
them. The estimate is lower where PUDForge already has the part (section 2). "Win" means it can
only work on Windows; everything else works on a copy of the Remastered `x86\Data` folder on any
system.

### 1.1 Totals

| Project | Lines | What it is |
|---|---:|---|
| `src/RuneFoundry.Core` | 13,312 | game location, formats, packages, vault, installer, scenario engine, launcher, updates |
| `src/RuneFoundry.Editor` | 12,162 C# + 2,840 XAML | the Editor's window and its eight tabs |
| `src/RuneFoundry.UI` | 5,325 C# + 1,230 XAML | shared controls, `ModApplier`, undo, sprite grid IO, AI blocks, settings |
| `src/RuneFoundry.Launcher` | 657 C# + 275 XAML | the Launcher's window |
| `tools/RuneFoundry.Tests` | 6,473 | 179 end-to-end tests on a synthetic install, some also on a real one |
| `tools/RuneFoundry.Probe` | 2,318 | reverse-engineering probe of the running game (read-only, plus experiments) |
| `tools/RuneFoundry.UiCheck` | 1,168 | UI automation checks |
| `tools/RuneFoundry.Scan` | 231 | parser check and benchmark on a real install |

Estimated C++ in PUDForge for everything in 1.2 to 1.8: **about 22,000 to 26,000 lines**, of which
about 7,000 are tests. The rest of the reduction comes from the parts PUDForge already has and from
WPF ceremony that the kit does not need.

### 1.2 Formats and game knowledge (from `RuneFoundry.Core/Formats`, 6,900 lines)

| Feature | RF source | Lines | Est. C++ | Depends on | Platform |
|---|---|---:|---:|---|---|
| PUD chunks: read, rewrite `UDTA`, `ALOW` | `PudFile` | 387 | 50 | PUDForge core has it all | any |
| `.dat` tables as raw bytes, field schema with editor hints | `DatTable`, `DatSchema`, `DatNames` | 636 | 350 | the `UDTA`/`UGRD` schema already in core | any |
| `unitdata.dat` (5,948 B) and `unitdato.dat` (5,694 B), `upgrades.dat` | `UnitDataFile`, `UpgradeDataFile` | 228 | 150 | the above | any |
| `ai.bin`: decode, encode byte-for-byte, the shared routine, stubs, aliased slots | `AiFile` | 786 | 700 | PUDForge's `ai_script.cpp` reader | any |
| `ai.bin` relink: grow a script, "Make room", trailers, pointer fixups, report | `AiLinker` | 496 | 450 | `AiFile` | any |
| AI names, variable names, wait conditions, sentences, setup template, advice | `AiTables`, `AiNames`, `AiText`, `AiTemplates`, `AiAdvice` | 760 | 550 | PUDForge's `overrides/ai_opcodes.cpp`, `ai_scripts.cpp` | any |
| TBL string tables (read, write) | `TblFile` | 101 | 40 | PUDForge's `tbl.cpp` reads them | any |
| `Strings/<locale>.json` language file (read, byte-for-byte rewrite) | `GameStrings` | 282 | 250 | a JSON reader | any |
| GRP sprites, 6-bit and 8-bit palettes, PCX | `GrpFile`, `Palette`, `PcxFile`, `IndexedImage` | 492 | 150 | PUDForge's `art.cpp` reads GRP and palettes | any |
| TexturePacker atlases: read, frame tables, trim offsets, write back | `SpriteAtlas`, `FrameAtlas` | 379 | 350 | PUDForge's `hd_art.cpp` reads them; PNG decode and encode in core | any |
| Which atlas and prefix each sprite is in; seasonal twins | `SpriteIndex` | 183 | 150 | the above | any |
| Icon atlas and unit-to-icon table (`forest_`, `ice_`, ...) | `IconAtlas`, `IconNames` | 287 | 200 | PUDForge's portrait import | any |
| Campaign art (sheet frames and whole files), game art (logo, menu, win and lose) | `CampaignArt`, `GameArt` | 249 | 200 | atlases, PNG | any |
| Movies, sound cues, music (`_r` and `_opl` recordings) | `GameMedia`, `GameMusic` | 217 | 180 | none | any |
| WAV header, silence in the game's shape, pad to a length | `WaveFile` | 262 | 200 | none | any |
| Unit sounds (picker tables), building sounds (event constants), sound name rule | `UnitSounds`, `BuildingSounds`, `SoundLibrary` | 600 | 450 | PUDForge's `overrides/unit_sounds.cpp` | any |
| Campaign tech tables (build restrictions in the exe) | `CampaignTech` | 151 | 120 | exe bytes | any (reads bytes) |
| Campaign objective and threshold tables in the exe; rule names | `CampaignObjectives`, `CampaignObjectiveNames` | 253 + part of `Campaigns` | 300 | exe bytes | any (reads bytes) |
| Missions: map, briefing pages, speech, recap, 52-slot table, acts, closing screens | `Campaigns` | 481 | 400 | strings, media | any |
| Launch targets (main menu or a mission: `title tigerlily human01`) | `LaunchTargets` | 41 | 30 | none | any (used on Win) |
| File inspector: kind, summary, preview pixels | `AssetInspector` | 303 | 250 | every reader above | any |

### 1.3 RuneFoundry's own formats, versioning and migrations

| Feature | RF source | Lines | Est. C++ | Platform |
|---|---|---:|---:|---|
| `.w2proj` project file and its content folder (a mirror of `x86\Data`) | `ModProject` | 450 | 400 | any |
| Project migrations: check, ask, apply to raw JSON, keep `<name>.w2proj.<old>.bak` | `ProjectMigrations` | 68 | 120 | any |
| `.w2mod` zip: `mod.json`, `preview.png`, `files/<path>`; hash-checked extract | `ModPackage` | 230 | 250 + zip | any |
| `mod.json` manifest, validation, `ModManifest.Upgrade` | `ModManifest` | 181 | 220 | any |
| Release stamps `builtWith` and `editorVersion`, release comparison | `AppVersion` | 52 | 60 | any |
| Scenario rules: `Condition`, `ConditionSet` (nested groups), `ScenarioRules`, `scenarioVersion` 2 | `ScenarioRules` | 172 | 200 | any |
| Install state `state.json` (mods in load order, applied files, owners) | `InstallState` | 127 | 150 | any |
| Path safety for untrusted zips; mod id rule | `PathSafety` | 111 | 120 | any |
| Sprite grid export sidecar `frames.json` (users hold exported folders) | `SpriteSheetIO` | part of 545 | in 1.5 | any |
| Settings `%APPDATA%\RuneFoundry\settings.json` (and the older `RuneFoundryStudio`) | `Settings` | 136 | 80 (import only) | Win |

**Versioning rules, from RuneFoundry's CLAUDE.md, which PUDForge keeps:**

- A file written by an older release always opens in a newer one. A file from a newer release is
  refused: a `.w2mod` with "Update", a `.w2proj` untouched.
- No stamp means 0.6.2 or earlier. Shipped: 0.5.0, 0.6.0, 0.6.1, 0.6.2, 0.6.3, 0.6.4, 0.6.5 (all
  `-alpha`). Format changes: 0.6.0 added `scenarios` (project and mod) and `scenarioVersion` 1;
  0.6.1 appended `ConditionKind.OwnUnits` (9) and `scenarioVersion` 2; 0.6.2's editor wrote a
  `baseSha256` equal to the payload's hash, which `ModManifest.Upgrade` drops; 0.6.3 added the
  stamps. `ProjectMigrations.All` is still empty.
- Enums are stored as numbers and are only ever appended: `Match` (All 0, Any 1),
  `ConditionKind` (OwnCount 0 ... OwnUnits 9), `Compare` (AtLeast 0, AtMost 1, Exactly 2).
- The JSON shape is .NET's: manifest and project keys are camelCase (`contentFolder`,
  `lastGameRoot`), but the scenario rules are positional records with **PascalCase** keys
  (`Victory`, `Match`, `Conditions`, `Groups`, `Kind`, `Player`, `Counter`, `Op`, `Count`,
  `Heroes`, `FinishedOnly`, `Invert`, `Latch`), and `Condition.AnyPlayer` is `-1`. Nulls are
  left out (`WhenWritingNull`): an unset `Player` or `Counter`, a missing `baseSha256` and a null
  `Groups` have no key at all, which 0.6.5's own output confirms. Dictionary keys are slot numbers as strings (`"31"`). The
  manifest also carries a computed `"TotalSize"` that .NET wrote because it was not ignored.
- `Schema` is 1 in project, manifest and state. A higher schema is refused.
- The text is .NET's indented writer: two spaces, CRLF, no newline at the end, `[]` and `{}` when
  empty, and the default encoder's escapes: every non-ASCII character as `\uXXXX` (a surrogate pair
  past the basic plane), and `"&'+<>` and the backtick as `\u0022`-style escapes too.

### 1.4 Launcher (Launcher 932 lines, `ModApplier` 442, Core 1,900)

| Feature | RF source | Est. C++ | Depends on | Platform |
|---|---|---:|---|---|
| Library: list of installed mods, one enabled at a time, detail with preview, author, `builtWith` | `LibraryView`, `ModRow` | 450 | state | any to show, Win to apply |
| Install a mod (File > Install a mod, drop a `.w2mod` on the window), re-adding keeps "enabled" | `ModInstaller.AddPackage` | 150 | package, vault | any |
| Remove from library | `ModInstaller.RemoveMod` | 60 | vault | Win (if applied) |
| Apply (without playing), Play (apply and launch), Vanilla (no mod) | `ModApplier`, `SetOnlyEnabled`, `Apply` | 500 | reconcile, elevation, launch | Win |
| Reconcile: work out the owner of each file, compare with disk, move the difference; roll back on failure | `ModInstaller.Apply` | 400 | vault, hashing | any (tested on a fake game) |
| Verify files (every applied file still has the hash the mod wrote) | `ModInstaller.Verify` | 60 | hashing | any |
| Backup vault at `C:\ProgramData\RuneFoundry\` (`originals\`, `packages\`, `state.json`, `executable\`); keeps the old `War2ModLoader` folder if it exists | `BackupVault` | 250 | none | Win path, logic any |
| Vault lock, `Global\RuneFoundry.Vault` named mutex; scenario lock | `VaultLock`, `ScenarioLock` | 120 | none | Win (a file lock elsewhere) |
| Vault writability probe and ACL repair for the calling user | `BackupVault.CanWrite`, `ElevatedApply` | 150 | none | Win |
| Elevated helper: the same exe with `--apply-elevated <request.json>`, `runas`, writes `<request>.result`; the app itself runs `asInvoker` | `ElevatedApply` | 250 | reconcile | Win |
| Run-as-administrator detection on the game and Battle.net (`AppCompatFlags\Layers`) | `RunAsAdmin` | 100 | registry | Win |
| Game install detection, `x86\Data`, `x86\Warcraft II.exe`, writability test | `GameInstall` | 150 | PUDForge's `game_data.cpp` | Win paths |
| Exact build gate: SHA-256 of `Warcraft II.exe` (one known build, 5,558,992 bytes) | `GameBuild` | 60 | sha256 | any |
| Launch through Battle.net (`--exec="launch W2R"`, client first, uppercase uid), never from an elevated token | `GameLauncher` | 300 | none | Win |
| Choose what to play: main menu or one of the 56 missions | `LaunchTargets` | 50 | none | Win |
| Watch state line ("watching", "decided", why not) while the game runs | `LibraryView.ShowWatchState` | 80 | scenario engine | Win |
| Parallel SHA-256 of many files (3,007 ms to 418 ms on the whole install) | `Hashing` | 80 | sha256 | any |
| Check for updates: GitHub releases, zip or standalone exe, PowerShell finish script | `Updates`, `UpdateCommand` | 0 | PUDForge's own updater replaces it | Win |

### 1.5 Editor (Editor 15,000 lines, UI 5,300)

| Tab or feature | What it does | RF source | Est. C++ | Platform |
|---|---|---|---:|---|
| Start view | New project, Open, recent projects | `StartView` | 0 (start page) | any |
| **Files** | The game tree (1,952 files) and the "In this mod" lens; Copy and edit (seeded from the vault's original when a mod is applied, never from another mod), Replace with a file, Open in the default app, Show in Explorer, Copy path, Reload, Reset to game default; filter; "identical to stock" warning measured against the vault | `EditorView` (part), `ModProject.SeedFromGame`, `FindUnchangedOverrides` | 900 | any |
| Files: JSON table | Edit any game `.json` as a collapsed tree with filter, type kept on write, read-only tree for game files | `JsonTable`, `JsonTreeNode` | 450 | any |
| Files: preview | PNG, PCX, GRP with palette, WAV play, TBL, JSON summary | `AssetInspector`, `PreviewRenderer`, `AudioPlayer` | 300 | any |
| **Mod details** | Name, version, author, description, website, id (folder-safe), cover picture; the game's own pictures (logo, loading, menu, win, lose; scaled to the size); movies; music (both recordings); sound cues | `EditorView`, `GameArtView`, `MediaListView`, `PictureChooser` | 900 | any |
| **Campaign: missions** | The four campaigns and their 56 missions (52 table slots); replace or edit the map; Reset this mission (map, briefing recordings, text keys, rule and threshold) | `CampaignView`, `MissionReset` | 900 | any |
| **Campaign: briefings and speech** | Mission name, objectives text (one per line), briefing pages' text and recordings (Replace, Silence keeps the length), recap, closing screen (text and speech), typed line breaks stored as the game reads them | `CampaignView`, `SoundPickerWindow`, `WaveFile` | 700 | any (Play: any with audio) |
| **Campaign: objectives** | Use a rule from the game (any of the game's scenario rules on any slot, threshold packing count and heroes) or Write your own | `CampaignView.Rules*` | 300 | any |
| **Campaign: scenario rules** | Won when / Lost when, conditions and nested groups (O1 and (O2 or O3)), any player, counters catalogue, validator against the map's starting units | `CampaignView.Rules*`, `ScenarioValidator`, `CounterCatalog` | 1,100 | any |
| **Campaign: acts** | Act names and pictures, act title card timing (pad the fanfare) | `ActTimingView`, `CampaignArt` | 300 | any |
| Campaign: build restrictions | Lives in the map's `ALOW` now; the tab says so and hands the map to a map editor | `CampaignView` | 0 (map workspace) | any |
| Campaign: pictures | Replace a campaign picture (both halves of a pair), export at full size (whole file copied byte-for-byte, a sheet frame cut at full size) | `CampaignView.Export` | 300 | any |
| **Units** | Unit stats from `unitdata.dat` (and `unitdato.dat`), one control per field, flag banks, reset a record; sounds per unit (Replace, Silence, Swap for another game sound); building event sounds; the sides' names (human nations, orc clans, expansion clans) | `EditorView.Records`, `DatRow`, `EditorView.Clans`, `UnitSounds` | 1,000 | any |
| **Upgrades** | Cost and research time from `upgrades.dat` | `EditorView.Records` | 200 | any |
| **AI scripts** | The 84 scripts as blocks (`AiBlock`, 645) or text; room used and left; Add wave (wizard: land and air at once, builds what it gathers), Add setup; Copy and Replace (text, checked before use); Make room (relink every script); separate aliased slots; advice | `EditorView` (part), `AiBlock`, `WaveWizard`, `ScriptText`, `EditorView.AiDrag` | 1,800 | any |
| **Icons** | Portraits and command buttons: replace with a picture, replace the team-colour mask, use another icon's art (all four tilesets), reset | `IconsView`, `IconSheet` | 700 | any |
| **Sprites** | Frames of a unit or building, by season; Export art (grid PNG, mask PNG, `frames.json`), Import art (trim, pack into the space left, rewrite the frame table; into every season), allow different frame counts, use another sprite's art, export all frames | `SpritesView`, `SpriteSheetIO`, `AtlasImage` | 1,400 | any |
| **Save & test** (F5) | Build to staging, install, apply, launch (straight into a chosen mission), then watch the rules | `ModApplier`, `Session` | 200 over 1.4 | Win |
| **Build .w2mod** (Ctrl+B) | Hash every override, refuse a base hash equal to the payload, include rules, objectives, thresholds | `ModProject.Build`, `BuildManifest` | 150 over 1.3 | any |
| **Undo** | Ctrl+Z and Ctrl+Y over overrides (copies kept only for the session, outside the project) and text and records | `UndoStack`, `OverrideUndo` | 350 | any |
| Save as, close, open project folder, open backup vault, theme, settings | | `MainWindow`, `SettingsWindow` | 200 | any |
| Choose a different map editor | Hands a `.pud` to another program | `Settings.MapEditor` | 0 (dropped: the map workspace) | — |

### 1.6 Runtime: the running game (Core `Scenarios`, 1,700 lines, `RunningGame` 237)

All of it is Windows only and talks to `Warcraft II.exe` through `ReadProcessMemory` and one kind of
`WriteProcessMemory`.

| Feature | RF source | Est. C++ |
|---|---|---:|
| Campaign objectives and thresholds: one 2-byte write per changed slot into the 52-entry table in the loaded image at launch; every table checked whole against the file first | `RunningGame` | 250 |
| Addresses, one list, each with its evidence; only used when `GameBuild` recognises the exe | `GameAddresses`, `GameBuild` | 150 |
| Read handle for the session, write handle opened only for the write; ASLR slide | `GameMemory` | 200 |
| Snapshot interface, live snapshot, fake snapshot for tests | `GameSnapshot`, `FakeSnapshot` | 250 |
| Evaluator: pure, null never satisfies, defeat before victory | `ScenarioEvaluator` | 250 |
| Engine: arm, disarm, hold twice before acting, re-arm on replay, refuse when unsure, write the victory pointer `0x0093766C` | `ScenarioEngine` | 450 |
| Session record (pid and start time) so a crashed watcher resumes only against its own game | `ScenarioSession` | 60 |
| **Consent**: "allow", "skip" or ask; asked before the first write, explains Warden and the account risk; declining keeps everything else | `CampaignRulesConsent`, `Settings.CampaignRulesConsent` | 150 |

The consent and the exact-version gate are kept exactly (section 3.7).

### 1.7 Tools

| Tool | What it does | Plan |
|---|---|---|
| Probe | Reads the running game: objective table, `OBJ_STATE`, victory pointer, counters, missions, text, rule doctor; `watch` and `scenario` experiments write | Port the read-only commands that re-check the addresses against a new game build (`missions`, `counters`, `rule`) as `src/tools/w2r_probe.cpp`, a developer tool that is not shipped. The writing experiments stay in the RuneFoundry history. |
| Scan | Parses every file of a real install; `--bench` | Becomes a corpus test group (`w2r_corpus`) that skips without an install, the way `corpus` does for maps. |
| UiCheck | Drives the WPF windows | Replaced by `--snapshot` cases for each workspace and dialog. |
| Tests | 179 tests | Ported per phase (section 4). |

### 1.8 Inventory count

About **95 user-visible features** (about 30 in the Launcher, 55 in the Editor, 10 in the runtime),
**about 40 file formats and game tables**, **5 formats of RuneFoundry's own** that must stay
readable (`.w2proj`, `mod.json` in `.w2mod`, `state.json`, `frames.json`, RF `settings.json` for a
one-time import), and **179 tests**.

---

## 2. Overlap with PUDForge

| Area | PUDForge now | RuneFoundry | One implementation |
|---|---|---|---|
| PUD read and write, `UDTA`, `UGRD`, `ALOW` | core `pud.cpp`, the Map window's Units, Upgrades and Restrictions pages | `PudFile` reads chunks, rewrites `UDTA` and `ALOW` | **PUDForge's core.** `PudFile` is not ported. Build restrictions are the Restrictions page. |
| Unit and upgrade field schema | `pf_udta_field_*`, `pf_ugrd_field_*`, the Map window's tables | `DatSchema` (same layout: "Layout is `DatSchema.UnitFields`, the same one the PUD `UDTA` section" uses) | **PUDForge's schema**, given `unitdata.dat`/`upgrades.dat` as a second source. The Units and Upgrades workspaces and the Map window's pages share one table view (`map_window_tables.cpp` becomes a reusable view). RF's editor hints (flag banks, combo boxes) are added to the core schema where it lacks them. |
| AI scripts | core `ai_script.cpp` reads `rez/ai.bin`: summary, waves, listing; Tools > AI Scripts is a viewer | Full round trip, relink, blocks, text, wizard | **One `ai.bin` model in the core**, grown from `ai_script.cpp` with RF's encoder and linker. The viewer and the AI Scripts workspace read the same model. Opcode names stay in `overrides/ai_opcodes.cpp`; RF's `AiTables` (from WarDraft's `AIEd.ini` and `aidefs.inc`) go beside them. |
| Strings | core `tbl.cpp` reads TBL, `pf_strings` | `TblFile` read and write, `GameStrings` (locale JSON) | Core: `tbl.cpp` gets a writer; the locale JSON reader is new. |
| Classic art | core `art.cpp`: GRP, palettes | `GrpFile`, `Palette`, `PcxFile` | **PUDForge's** GRP and palettes; PCX is new. |
| Remastered HD art | core `hd_art.cpp`: TexturePacker JSON, atlases, masks, portraits; PNG decode and encode | `SpriteAtlas`, `FrameAtlas`, `SpriteIndex`, `IconAtlas`, `IconNames`, sheet writing | **PUDForge's reader**, with RF's writing half added: frame tables rewritten, frames packed into a sheet, PNG written. `hd_sprite_stems` and RF's `SpriteIndex` are one table. `pf_hd_cache_portrait` and RF's `IconNames` agree on `forest_`, `ice_`, `swamp_` prefixes: one table. |
| Unit sounds | `overrides/unit_sounds.cpp`, `pf_unit_sound_path` | `UnitSounds` (picker tables from the exe), `SoundLibrary` | **One table**, RF's, which was checked against every file the game ships. |
| Archives | core `mpq.cpp`, `pf_data_source` (directories, archives, files) | none (Remastered files are loose) | A project's content folder is a directory source over the game's (3.5). Zip is new (`.w2mod`). |
| Inflate, deflate, CRC-32 | in `png_decode.cpp` and `png.cpp` | .NET | Moved to `PUDForgeCore/deflate.*` and used by PNG and zip. |
| SHA-256 | `updates.cpp` (`sha256Hex`, app only, Windows `bcrypt`) | .NET | Portable `PUDForgeCore/sha256.*`; the updater uses it too. |
| JSON | `PUDForgeEditor/json.h`; a reader inside `hd_art.cpp` | System.Text.Json | `pfe::Json` for project, manifest, state, rules. It must keep numbers exact up to 2^53 and object key order (a test). |
| Game install detection | `game_data.cpp`: registry, common paths incl. `Warcraft II Remastered`, `x86/Data` | `GameInstall.Detect` | **PUDForge's.** A mod project needs a Remastered install; `GameData` says which kind the chosen folder is. |
| Updates | `updates.cpp`, `UpdateFeed`, elevated `--install-update` | `Updates`, `UpdateScript` | **PUDForge's.** Nothing of RF's updater is ported. |
| Elevation | `--install-update` (`runas`, `ERROR_CANCELLED`) | `--apply-elevated` | One pattern: `--mod-apply` follows `--install-update` (3.6). |
| File types | `.pud` (`file_types.cpp`, asks first) | none | Extended to `.w2proj` and `.w2mod` (3.8). |
| Campaign | none for War2 (StarDraft's campaign projects are StarCraft's) | Campaign tab | RF's, as a workspace. |
| Settings | one JSON, `pfe::Settings` | `%APPDATA%\RuneFoundry\settings.json` | PUDForge's; RF's values are read once (3.9). |
| Undo | core per-map history | `UndoStack`, `OverrideUndo` | Map undo stays the core's. Project undo is new, in the editor library (3.3). |

---

## 3. Architecture

### 3.1 Layers

| Layer | Path | Holds |
|---|---|---|
| Core, C ABI, bytes only | `src/PUDForgeCore/w2r/` (new folder), headers `include/pudforge/w2r_*.h` | Every Remastered game format and table from bytes; zip; SHA-256; deflate; exe tables and addresses with the known build hash |
| Editor library, window-free, tested | `src/PUDForgeEditor/mods/` (new folder) | Project model, migrations, manifest, package build, install state, vault layout, reconcile plan and its execution on a folder, scenario rules, evaluator and engine (over a snapshot interface), mission reset, project undo |
| App | `src/PUDForgeApp/mods/` (new folder) | The Mod Project document and its workspaces, the Mods window, the elevated helper mode, Windows game process access, Battle.net launch, consent dialog |

Rules this keeps from `CLAUDE.md`: the core never touches the filesystem and nothing C++ crosses the
ABI; behaviour goes in the window-free layer, not the window; user text goes through `tr()`.

Why the project model is in the editor library and not the core: it is files and folders (a content
folder that mirrors `x86\Data`), which the core may not touch, and JSON, which `pfe::Json` already
reads. The formats inside the folder are the core's. This is StarDraft's split too: `eud_project.*`
is a library over the filesystem, the `.dat` and `aiscript.bin` codecs are below it.

### 3.2 Core additions (C ABI)

Each is a new file under `src/PUDForgeCore/w2r/` with its ABI in its own header, so phases do not
edit one header together. `pudforge.h` includes the new headers at its end (one line each).

| Header | Functions (sketch) | From RF |
|---|---|---|
| `w2r_zip.h` | `pf_zip_open_memory`, `pf_zip_entry_count/name/size`, `pf_zip_read`, `pf_zip_writer_*` (stored and deflate) | `ModPackage` (zip part) |
| `w2r_hash.h` | `pf_sha256`, `pf_sha256_hex`, and `pf_sha256_begin/update/end_hex/free` for a file read in pieces | `Hashing` |
| `w2r_dat.h` | `pf_dat_open_memory(bytes, kind)` for `unitdata`, `unitdato`, `upgrades`; fields through the existing `pf_udta_field_*`/`pf_ugrd_field_*`; `pf_dat_set_field`, `pf_dat_bytes` | `DatTable`, `UnitDataFile`, `UpgradeDataFile` |
| `w2r_ai.h` | `pf_ai_bin_open_memory`, script count, decode to rows, encode a script, `pf_ai_bin_room`, `pf_ai_bin_make_room`, `pf_ai_bin_bytes`, text form in and out, advice, wave and setup templates | `AiFile`, `AiLinker`, `AiText`, `AiTemplates`, `AiAdvice`, `AiNames` |
| `w2r_text.h` | TBL write; `pf_game_strings_open_memory`, get, set, bytes (byte-for-byte when untouched) | `TblFile`, `GameStrings` |
| `w2r_media.h` | WAV header, `pf_wav_silence_like`, `pf_wav_pad_to`; PCX decode and encode; game media, music, sound cues lists | `WaveFile`, `PcxFile`, `GameMedia`, `GameMusic` |
| `w2r_atlas.h` | atlas frame table read (existing parser) and write; sprite index; grid export and import (pixels in, sheet and table out); icon table; campaign and game art places | `SpriteAtlas`, `FrameAtlas`, `SpriteIndex`, `IconAtlas`, `IconNames`, `CampaignArt`, `GameArt`, `SpriteSheetIO` (the pixel part) |
| `w2r_campaign.h` | missions, files per mission, text keys per mission, acts, closing screens; unit and building sounds | `Campaigns`, `UnitSounds`, `BuildingSounds` |
| `w2r_exe.h` | `pf_w2r_build_known(sha256)`; from exe bytes: objective table, threshold table, tech tables; rule names; address accessors for the runtime | `GameBuild`, `CampaignObjectives`, `CampaignTech`, `GameAddresses` |

Addresses and the known build hash are one table in `overrides/w2r_addresses.cpp`, each with its
evidence at the top, the `overrides/` way. Adding a build is a claim that its addresses were checked
(RF's `GameBuild` rule).

### 3.3 Editor library (`src/PUDForgeEditor/mods/`)

| File | Holds |
|---|---|
| `format_release.*` | The format stamp and release comparison (3.4) |
| `mod_manifest.*` | `mod.json` read (with `Upgrade`), write, `validate`, `validateMetadata` |
| `mod_project.*` | `.w2proj` read and write, content root, overrides list, seed planning (vault original first, never another mod's file), unchanged-override check with a hash cache |
| `project_migrations.*` | The step list (empty now), check, apply to raw JSON, commit with `.bak` |
| `scenario_rules.*` | The rule records and their exact JSON shape (PascalCase, numbers for enums) |
| `scenario_engine.*` | Snapshot interface, fake snapshot, evaluator, engine, session record, counters catalogue, validator against a `pf_map` |
| `mod_package.*` | Build a `.w2mod` from a project (bytes through the core's zip and hash), open and verify one |
| `install_state.*`, `vault.*` | `state.json`, the vault layout and root choice |
| `install_plan.*` | The reconcile as a pure plan (writes, restores, deletes, backups) from state, manifests and disk hashes |
| `install_apply.*` | Runs a plan on a folder with rollback; the same code runs in the app and in the elevated helper; tested on a fake game folder on every system |
| `mission_reset.*` | What resetting a mission drops, and doing it |
| `project_history.*` | Project undo: named steps of file bytes before and after (StarDraft's DAT-102 to DAT-104: 200 steps, one group per change, the status says "Undo: ..."). Copies of large files live in the settings folder for the session only, as RF's `OverrideUndo` did. |
| `rf_settings.*` | RF's `settings.json` read as RF read it (phase 1) |
| `rf_settings_import.*` | What the one-time import takes from it (3.9) |

### 3.4 Formats and compatibility

**One format line, separate from the app's version.** RuneFoundry stamps files with its own release
(`0.6.5-alpha`). PUDForge's version is `0.1.x` (`version.h`), so comparing a file's stamp with
PUDForge's version would call every RuneFoundry file "newer" and refuse it. PUDForge therefore keeps
a **format release** that continues RuneFoundry's numbering, in `format_release.h`:

```cpp
// The release of the Mod Project formats this build writes. It continues RuneFoundry's
// numbering (RuneFoundry 0.6.5-alpha was the last) and moves only when a format changes.
constexpr const char* kModFormatRelease = "0.7.0";
```

- `editorVersion` and `builtWith` are written as `kModFormatRelease`. A new field
  `"writtenBy": "PUDForge 0.1.123"` says which program wrote the file; nothing reads it for
  decisions.
- The comparison rules are RuneFoundry's `AppVersion.Compare`: release number only, a pre-release
  tag ignored, unparseable reads as 0.0.0.
- A RuneFoundry copy reads a PUDForge file as "from a newer release" and refuses it with "Update
  RuneFoundry". That is the right answer, and the final RuneFoundry release says where to go
  (section 5). The final RuneFoundry release must be numbered below 0.7.0.
- `CLAUDE.md` gets RuneFoundry's "Format versioning and migrations" section, with
  `kModFormatRelease` in place of `<Version>`, and the shipped-releases table continued.

**What is written** is the shape RuneFoundry 0.6.5 writes, key for key: camelCase project and
manifest keys, PascalCase rule keys, enums as numbers, no key for an unset `Player`, slot keys as
strings, `"TotalSize"` in the manifest. Unknown fields in an older file are dropped, as RF did; in a
file already at `kModFormatRelease` they are kept, so a newer PUDForge's additions survive an older one
saving.

**Fixtures** (ported in phase 1, never deleted): `Manifest062`, `Project050`, `Project060`,
`Project062` from RuneFoundry's tests, the mutations those tests make (0.5.0 and 0.6.0 mods, a
`99.0.0` stamp), and in `test/fixtures/mods/` the files RuneFoundry 0.6.5 itself wrote, by a small
generator against its Core and UI assemblies built from the 0.6.5 source: a `.w2proj` (every rule
field, a description with every escape), `Project050` and `Project060` after its upgrade, `Manifest062`
after its read, a `.w2mod` from its packager (a deflated entry, a non-ASCII name, a map given its
ALOW, a preview) and its `mod.json`, a `state.json`, a `settings.json` and both shapes of `frames.json`. `test-files/slayermod.w2mod` (62 MB) is too big for the
repository and may hold game files; its `mod.json` alone is a fixture (`slayermod-mod.json`, the owner agreed).

**The vault and `state.json` stay where they are.** PUDForge uses
`C:\ProgramData\RuneFoundry\` (or `War2ModLoader\` when that is the one that exists, RF's
`ChooseRoot`), the same `state.json` schema 1, the same `packages\` copies and the same mutex name
`Global\RuneFoundry.Vault`. A user who installed mods with RuneFoundry sees them in PUDForge's Mods
window, and while both programs are on the machine they cannot apply at the same time. A second
vault under a new name was rejected: two vaults over one game folder would each back up the other's
files as originals, and uninstalling would restore the wrong bytes.

**Exported sprite folders** (`frames.json` and the grid PNGs) import in PUDForge exactly as in RF.

### 3.5 The Mod Project document (StarDraft PRJ-1 to PRJ-17, PRJ-70 to PRJ-86, SHL-42 to SHL-55)

A **Mod Project** is a folder with a `.w2proj` file and its content folder (FMT-68, PRJ-1). The
content folder mirrors `x86\Data`; a file in it is an override. This is RuneFoundry's format, kept.

| StarDraft | PUDForge Mod Project |
|---|---|
| PRJ-1, FMT-68: a folder with `project.stardraft` | A folder with `<name>.w2proj` and `<name>-content\` |
| PRJ-13: each part in its own file | Each part is the game file it replaces, in the content folder; rules, objectives and thresholds are in the `.w2proj` |
| PRJ-5, PRJ-I7: lines it does not write stay | Unknown keys of a current-format `.w2proj` are kept on save (new: RF dropped them). Older files go through migrations. |
| PRJ-6, PRJ-7: New project makes `<parent>/<name>/`; name rules; folder empty | New mod project makes `<parent>/<name>/<name>.w2proj` and `<name>-content/`. The name rules are PRJ-7's; the id is RF's (`PathSafety.SuggestModId`, editable). |
| PRJ-8: a folder with only a `.eds` opens and the project file is written | A `.w2proj` from any RuneFoundry release opens in place. An older one asks first, then upgrades and keeps `<name>.w2proj.<old>.bak` (RF's rule, not StarDraft's silent rewrite). A newer one is refused and left alone. |
| PRJ-27, PRJ-39: Build (Ctrl+B), only for a project, on a thread, into the Log | **Build .w2mod** (Ctrl+B), only for a mod project; on a thread; hashes in parallel; validation problems go to the Log as errors, one line each |
| PRJ-28, PRJ-I5: steps in order, the first that fails stops and is named | Steps: save open edits, validate metadata, validate rules against their maps (`ScenarioValidator`), hash, write the zip. The failed step is named. |
| PRJ-70, PRJ-71: a tab is in project mode or classic mode; project commands gray in a map | A tab is a map or a mod project. Mod project commands (Build, Save & test, the project workspaces) are gray in a map tab. |
| PRJ-73, SHL-48: opening an open project activates its tab | Same, for `.w2proj` paths and project folders |
| PRJ-74: a project's map opens with the game's data | A project's map opens with the game's data; View > Mod Graphics (below) shows the project's own |
| PRJ-75: a map in a project's folder opens the project | A `.pud` inside a project's content folder opens the project, with that map in its Map workspace |
| PRJ-76, SHL-51: drops | A dropped `.w2proj` or project folder opens the project; a dropped `.w2mod` opens the Mods window with "Install this mod?" |
| PRJ-78: recent projects | Mod projects go in the recent projects; the start page's Recent is one list (SHL-67) |
| PRJ-80 to PRJ-83: unsaved projects under the unsaved root | Not now. A mod project is made with a name and a place (the New page), because it can be gigabytes once art is imported. Listed as an open question. |
| SHL-43: "(project)" after the name | "Mod name (mod project)"; an unsaved change shows the dot |
| SHL-52, SHL-53: the save question | Work is unsaved text in a workspace, a changed map in the Map workspace, or a project field not written yet. Overrides are written at once, as in RF and in StarDraft's Data workspace (DAT-88), so most work is already saved. |

**The project's maps.** A mod project holds many maps (the 56 campaign maps and any other `.pud`
under `Campaign/`). Following PRJ-70 (a project tab has its map), the project tab's **Map** workspace
shows one of them at a time: the mission picked in the Campaign workspace ("Edit map") or a `.pud`
picked in Files. The Map workspace's title strip names the map and has a dropdown of the project's
maps to switch. Switching asks the save question when the map changed. Editing a stock map copies it
into the content folder at the first save (copy on write, "Copy and edit" without the extra click),
seeded from the vault's original as RF does. Build restrictions are edited there, on the Map
window's Restrictions page, because they live in the map's `ALOW`.

**View > Mod Graphics** (StarDraft VIEW-72 to VIEW-76): in a mod project's tab, the map is drawn with
the project's own unit art. A Remastered mod replaces the sheets under `Art/hd`, which the map draws
with View > Remastered Artwork on and zoomed in past 100%, so the project's art is a second Remastered
cache: the unit sheets and their team colours cut from the project's `Art/hd` over the game's, one
file at a time (`mods/mod_graphics.*`). Default on when the project replaces a file under
`Art/hd/unit`; the choice is kept per project in the user's settings (`ModGraphics/<project path>`),
not in the `.w2proj`. Terrain, icons and placement rules stay the game's (VIEW-74, VIEW-75).

### 3.6 Workspaces and the rail (StarDraft SHL-11 to SHL-17, SHL-42, SHL-57 to SHL-62)

PUDForge's SDL app has no rail yet. This design adds StarDraft's: a 64 px column at the left of the
tab's area (SHL-2), items top down in a fixed order, the active one marked with the accent and a
3 px bar (SHL-15), Ctrl+1 to Ctrl+9 (SHL-14), Tab and the arrows (SHL-17), Help last at the bottom
(SHL-11). The rail is built: `RailView` and `WorkspaceView` (with Apply and Revert) in
`PUDForgeApp/workspace_view.*`, and its items from a window-free table in
`PUDForgeEditor/workspaces.*` (`DocKind` None, Map, ModProject; the `Workspace` enum; `railItems`),
so the order is tested. The mod project's row is there and empty until phase 5 fills it.

| Tab | Rail, top down |
|---|---|
| A map | Map, Data, Properties, AI Scripts, Help |
| A mod project | **Map**, Data, Properties (the project's map), **Project**, **Files**, **Campaign**, **Units**, **Upgrades**, **Icons**, **Sprites**, **Media**, **AI Scripts**, Help |
| Start page, New page | Help only (SHL-13, SHL-76) |

AI Scripts is last before Help, as in StarDraft (SHL-14: "AI Scripts is the last item, so that the
other items keep their numbers"). Each workspace remembers its selection when the user moves away and
back (SHL-42, DAT-7).

| Workspace | RuneFoundry tab | StarDraft model |
|---|---|---|
| **Map** | (RF handed maps to an external editor) | The Map workspace; PRJ-70, PRJ-75, VIEW-72 |
| Data, Properties | (none) | The map tab's: the project's map's unit table, upgrades, restrictions (`ALOW`), properties, players and statistics, at the places they have in a map's tab (SHL-11: an EUD project's rail has its map's Properties) |
| **Project** | Mod details (name, version, author, id, description, website, cover), plus the build output, the last build's problems and Save & test's target mission | The Project page (PRJ-21, PRJ-42, PRJ-86) |
| **Files** | Files: the game tree, "In this mod", Copy and edit, Replace, Reset, JSON table, preview | Assets "All files" (`assets.md`) |
| **Campaign** | Campaign: missions, briefings, speech, objectives, scenario rules, acts, pictures, closing screens, Reset this mission | A list, a form, and a references panel, as the Data workspace (DAT-9) |
| **Units** | Units: stats, sounds, building sounds, the sides' names | The Data workspace: entry list with search and "Changed" (DAT-9, DAT-6), the form, undo (DAT-102 to DAT-104), storage as a complete file written only when it differs (DAT-88) |
| **Upgrades** | Upgrades | The Data workspace, as Units |
| **Icons** | Icons | Assets: a list and a preview |
| **Sprites** | Sprites: frames by season, Export art, Import art | Assets: a list and a preview |
| **Media** | Mod details' game pictures, movies, music, sound cues | Assets: Music (AST-24 to AST-35: a table with Play, name, kind, length, size; F2, Del, Space) |
| **AI Scripts** | AI scripts: the 84 slots, blocks and text, room, Add wave, Copy and Replace, Make room | The AI Scripts workspace (`ai-scripts.md`): blocks, a text form (AIS-20, AIS-21), checks that name the script (AIS-12), the room shown (AIS-17, AIS-18) |

The top bar (SHL-57 to SHL-62) in a mod project: after the usual icons, **Build** (icon and name)
and **Save & test** (Windows only; gray with the reason elsewhere). While a build or an apply runs
both are gray and Build says "Building" (SHL-59, PRJ-39).

**Undo.** The Map, Data and Properties workspaces undo the map (the core's history). The other
workspaces undo the project's history (3.3). As AST-35 does for its lists and the map, Edit > Undo
takes the newest step of the workspace that shows. A step of the project's history that writes the
map on screen (an undo of its save, Reset, a unit table written into the project's maps) reads the
map again; when the map has changes that are not saved, it asks first.

**The map's commands** (the Map, Units, Select and View menus' map items, the tool bar's modes) are
for the workspaces that show the map: Map, Data and Properties. In the project's other workspaces
they are gray in the menus, the tool bar and Find Command, with "Show the project's map first", as
their keys are by scope (`App::canRun`, `pfe::isMapWorkspace`). File > Save and Save As write the map
from any workspace.

### 3.7 New, Open and Import (StarDraft SHL-64 to SHL-75, PRJ-84 to PRJ-86, PRJ-95 to PRJ-104)

- **Start page** (SHL-65): the cards become New Map, Open, Generate, Open from an Archive and
  **Mod Project**. Without a Remastered install, the Mod Project card is gray and its tooltip says
  to select Warcraft II Remastered (SHL-66).
- **New page** for a mod project (SHL-73 to SHL-75, PRJ-84, PRJ-86): Name, Location, Id, Author;
  "Start from": **Empty**, **A RuneFoundry project** (Import, below) or **A .w2mod** (Import).
  The page shows the folder it will make, with each file and what it is (PRJ-86). Create is off
  while there is a problem, which shows at the left of the bottom bar (SHL-75).
- **Open** (File > Open, Ctrl+O) takes `.pud`, `.w2proj` and project folders. A `.w2proj` opens in
  place with RF's upgrade question (3.5).
- **File > Import project** (PRJ-95 to PRJ-104) makes a **new** project from:
  - a RuneFoundry `.w2proj` (any release): its file and content folder are copied, the copy is
    upgraded, the old project is never written (PRJ-99, PRJ-I2). This is the way to move a project
    and keep RuneFoundry able to open the original.
  - a `.w2mod`: `files/` becomes the content folder, `mod.json` gives the details, rules,
    objectives and thresholds, `preview.png` the cover. Hashes are checked as they are extracted.
  The wizard has the steps Project, Parts, Summary (PRJ-96); each part comes over as Native or None
  with the reason (PRJ-97, PRJ-103). The import is marked Experimental with Report feedback
  (PRJ-104) until it has had real users.

### 3.8 The Mods window (the Launcher)

The Launcher becomes **Game > Mods...**, a window of its own (a kit dialog, like the Map window),
open from any tab and from the start page. It is not a rail workspace, because it acts on the game,
not on the document. Content, from `LibraryView`:

- The list of installed mods, one at a time, and **Vanilla** at the top. The detail shows the cover,
  author, version, description and "Made with RuneFoundry 0.6.x" or "Made with PUDForge" from the
  stamps.
- **Install a mod...** (and a `.w2mod` dropped on the main window or opened from Explorer),
  **Remove from library**, **Apply**, **Play** (apply, then launch), **Verify files**, **Open backup
  vault**, **Choose what to play** (main menu or a mission).
- A watch line while the game runs ("Watching Human 4 for its rules", "Not watching: ...").
- The window is not modal: the game runs while it is open, and closing it does not stop the watcher.
  The watcher lives in the app (3.10), so PUDForge must stay open while a modded campaign is played.
  The Mods window and the README say so, as RF's Campaign tab did.

**Elevation.** PUDForge stays an ordinary program (`asInvoker`). Only the copying into Program Files
is elevated, exactly as RF's `ElevatedApply` and PUDForge's own `--install-update` do:

1. The app writes a request JSON (`gameRoot`, `vaultRoot`, `callerSid`, `modId` or none for vanilla)
   to a temp file.
2. It starts `PUDForge.exe --mod-apply <request.json>` with the `runas` verb. Windows asks once.
   `ERROR_CANCELLED` means the user said no; nothing changed.
3. `main.cpp` sees `--mod-apply` before SDL starts (as `cli_render` and `--install-update` do), takes
   the vault lock, runs `install_apply`, repairs the vault's ACL for `callerSid` (inheritable modify,
   only widening, only inside the vault), writes `<request>.result` and exits. No window.
4. The app reads the result and reloads `state.json`.
5. The game is never launched from the helper: an elevated game cannot reach the user's Battle.net
   session. Launch is the app's.

The app first tries without elevation (`GameInstall.CanWrite`, `BackupVault.CanWrite`); a game folder
the user can write needs no prompt. Run-as-administrator flags on the game or Battle.net are found
and named when the game cannot be read (RF's `RunAsAdmin`).

RF's README says "Both programs ask for administrator rights", but both manifests are `asInvoker`
and only the helper elevates. PUDForge's user guide describes what the code does.

### 3.9 Settings and file types

- Settings are PUDForge's JSON. On the first run that finds RF's `%APPDATA%\RuneFoundry\settings.json`
  (or `RuneFoundryStudio\`), PUDForge reads `gameRoot` (only if it is a Remastered install and no game
  folder is set), `recentProjects` (into the recent projects), `launchMethod`, `campaignLocale`,
  `ticksPerSecond` and `lastAiScript`. It reads, never writes or deletes, as with the Win32 client's
  registry (`win32_settings.*`). `mapEditor` and `theme` are not taken. **`campaignRulesConsent` is
  not taken**: the consent is asked again in PUDForge, because it is a different program asking for
  the same risk (3.10).
- **File types** (StarDraft's `file_types.h`, as `file_types.cpp` does for `.pud`): Tools > "Open
  .pud, .w2proj and .w2mod Files with PUDForge", only when the user asks, in `HKCU\Software\Classes`
  (no administrator). `.w2proj` opens the project; `.w2mod` opens the Mods window and asks to install.
  macOS `Info.plist` and the Linux `.desktop` and MIME files get `.w2proj` (and `.w2mod` for viewing
  and importing; installing is Windows only).

### 3.10 The running game (Windows only)

In `PUDForgeApp/mods/game_process_win.cpp` and `game_watch.cpp`; the logic in the editor library.

- **Exact-version gate.** Nothing is read or written in the game's memory unless the SHA-256 of
  `x86\Warcraft II.exe` is in `w2r_addresses.cpp`'s known list. Unknown build: refuse with the reason;
  everything else in the mod still applies. The tables are compared whole with the exe file before
  any write.
- **Consent.** Before the first write, a dialog (RF's `CampaignRulesConsent` text, ported) explains
  that the game is signed in to Battle.net and runs Warden, what is written, and that the risk is to
  the player's account. Answers: Allow, Do not allow; remembered as `"allow"` or `"skip"` in
  PUDForge's settings, empty means ask. Options > Mods shows it and can reset it. Declining
  applies the files and skips only the memory writes. There is no default of yes.
- **Objectives and thresholds**: one 2-byte write per changed slot, at launch, through a write handle
  opened for that moment.
- **Scenario rules**: the watcher polls (`ticksPerSecond`, default 52), takes the scenario lock, arms
  per mission, holds a verdict twice before acting, reads defeat before victory, writes the victory
  pointer once, and records the session (pid and start time) so it resumes only against its own game.
- Save & test and Play both start the watcher after the launch.

### 3.11 Scenario rules: the next kinds (planned, not built)

Today a rule only reads the game and decides the mission (`ConditionKind` 0 to 9, then one write of the
victory pointer). Rules for the classic game have long gone further, by hooking the game's code from a
plugin; that model is a guide to *what* mission makers ask for, not to *how*: PUDForge never loads code
into the game or patches its code, because Remastered is signed in to Battle.net and runs Warden. What
follows uses three routes: the files the mod ships, reads of the game's memory, and data writes
through the existing gate (exact build and the player's consent, section 3.10).

**The stock missions are the test corpus.** All 52 of the game's own mission rules must be expressible
as scenario rules, each with a test on a `FakeSnapshot`. The ones the present kinds cannot say:

| Stock rule | Needs |
|---|---|
| A named unit on the Circle of Power, or two together | `Delivered` per unit type, "all of" a set |
| Buildings of a kind inside the mission's victory region | Region condition (below) over the game's own victory squares |
| A hero must survive | `UnitAlive` per player, with defeat at zero (have it) |
| Destroy all of the enemy's refineries, shipyards or transports | `EnemyHasNone` per counter (have it) |
| Town hall at the third tier and no enemies left | `OwnCount` and `EnemyHasNone` in one group (have it) |

**Conditions (reads only; append to `ConditionKind` from 10, never renumber):**

| Kind | Meaning | Read |
|---|---|---|
| `InRegion` | at least/at most/exactly N units of a set of a player inside a rectangle of tiles | the unit records (as `OwnUnits`) and their tile position |
| `Losses` | units or buildings a player has lost | the per-player loss counters, beside `Kills` |
| `Controller` | the slot is a person, a computer, a passive computer or nobody | the controller table |
| `NoOpponents` | no living player is hostile to this one, alliances counted | the alliance table and the elimination test |
| `Allied` | player A treats player B as an ally (one-sided) | the alliance table |
| `Elapsed` | game time since the mission started, in game seconds | the game's tick counter, not the wall clock, so pause and speed are right |
| `Researched` | an upgrade level or a spell a player has | the upgrade levels and the learned-spell bits |
| `UnitHealth` | a unit of a set at or below a share of its hit points | the unit records |

A region is stored as tiles (`x1, y1, x2, y2`, inclusive) and drawn on the map in the Map workspace;
the validator warns when it is outside the map or holds no square the units named can stand on.

**State between evaluations.** Named flags and counters kept by the watcher, not in the game's memory:
a rule can set a flag when it fires and test it later ("once the gate is down, bring the hero home").
They do not survive the game's own save and load; a loaded save restarts the mission's rules
(the engine re-arms already), and the rules editor says so. Keeping them in a saved game would need
bytes the game saves and does not use, and a write there; that is left open (below).

**Everything classic rule sets do, sorted by how PUDForge can do it.** Community rule sets for the
classic game, and the editors made for them, cover about 130 operations. Where they were stored (byte
code in a spare section of the map, with a size budget) is not a limit here: rules live in the
project. What decides each one is the route it needs, cheapest first:

| Route | What | Classic operations it covers |
|---|---|---|
| **Have** | Read and decide | counters of units, buildings, kills, rescues, the Circle of Power; resources; elimination; default "kill all"; win, lose |
| **Read (planned conditions above)** | Read and decide | regions, losses, controller of a slot, opponents left, alliances, research and spells, a unit's stats, game time, counting a unit set; "is the player at the keyboard"; "an earlier mission of this campaign is won" (the vault's progress, not memory) |
| **Watcher state (planned)** | Kept by PUDForge | flags, counters, timers, once-only rows, repeat a section; values kept between missions of a campaign |
| **Files the mod ships** | No memory write: `unitdata.dat`, `upgrades.dat`, the map's own sections, the language files, the Campaign workspace | unit stats per type (hit points, damage, armour, range, costs, build time); upgrade costs and times; restrictions at the start (`ALOW`); mission objective text, briefing text and title, a unit's name; starting units and resources |
| **Files, to check** | Probably data in Remastered's files, not yet mapped | spell mana costs, spell durations (invisibility, shield, bloodlust, haste, slow), fireball damage, how much an upgrade adds, game speed steps, alliances and shared vision at the start |
| **Data write at run time (planned, gated)** | One value through `MemoryWrites` | win or lose with or without the score table; give, take or set gold, lumber, oil; allow or forbid a unit, upgrade or spell for a player; alliance and vision, one-sided; computers share vision with allies; hand a unit set to another player; a unit set's stat (hit points, mana, owner); reveal an area; centre the camera; mission objective number |
| **Data write, to probe** | Possible as data, but the game may keep the value elsewhere too | kill or remove a unit set (hit points to zero may skip the death handling), heal a set, change a unit type, remove trees, rocks or walls in a region (the tile and the passability map), the check interval |
| **Needs code in the game** | Not possible from the watcher | create or teleport units; give orders; damage pairs ("only Hadgar can hurt the portal"); capture at low hit points; auras and runestone effects; portals; new buttons, new buildings for workers, heroes from the town hall; shipyards repairing ships; theft of resources; messages and sounds on screen; AI and pathfinding fixes |
| **Not ours** | Multiplayer only, or the byte code's own mechanics | synchronised actions, lobby modes, observers, cheats in multiplayer, version handshakes; jump offsets, register arithmetic, the budget |

A data write needs the gate (exact build and consent) and is named in the consent text; none ships
until the consent text covers it and `w2r_probe` has checked the write on a live game. The **Files**
rows are the best value: they need no consent, work for every player, and the Units and Upgrades
workspaces already edit most of them. The next step there is to find the "Files, to check" values in
Remastered's data and add them to the workspaces. "Needs code" is recorded as demand only: PUDForge
does not load code into the game or patch it.

**What mission makers write.** Classic-game rule sets made by the community are evidence of what is
asked for, and six kinds recur; each becomes a test, a rule set built from the planned kinds on a
`FakeSnapshot`:

1. Lose when every unit is dead; win on N farms, barracks, mills and grunts *and* a named enemy's
   fortress destroyed.
2. Lose if the hero dies; win on the hero in a region *and* a player's knights dead *and* every
   hostile shipyard gone except one ally's.
3. Lose unless at least 2 of one player's footmen and 3 of another's ogres live; win on the enemy hero
   dead.
4. Lose if a hero dies; win when the neutral player's portals and runestones are destroyed.
5. Lose when every unit is dead *or* a computer holds over 50,000 gold; win on one player eliminated.
6. Win on every enemy dead; when the hero reaches a region the first time, a message once (a flag).

Every part of those six sets is a condition or a once-only flag except the extras of 2 to 5 (portals
and teleports, runestone effects, damage pairs, a hero from the town hall), which need code in the
game (table above).

**How it is written.** A rule reads as a sentence with blanks to fill (a player, a count, a unit set,
a region), never as numbered operations, and each row says whether it runs **once when the mission
starts** or **at every check**; that split is all the control flow most sets use. Classic rule editors
had a debugger that stepped the rules against a pretend game; the counterpart here is the validator
plus a dry run of a mission's rules on the map's starting units (Test This Mission stays the real
test).

**Rules in the format.** New kinds and actions are additive (section 3.4): `Kind` numbers from 10,
an `Actions` list beside `Conditions` with its own appended enum, `scenarioVersion` 3. A build that
meets a kind or action it does not know keeps it as read (it already does for kinds), and the engine
refuses to arm that mission rather than guess, saying which rule it cannot run.

---

## 4. Phases

Each phase builds and passes its tests alone. Phases 1, 2 and 3 can run at the same time; 4 and 5
need 1; 6 needs 2, 3 and 5; 7 needs 2, 4 and 5; 8 is last. Files listed are created by the phase
unless marked *(edit)*. The shared edits are one line each and are the only merge points:
`src/CMakeLists.txt` (a source list and a test group per phase), `pudforge.h` (one `#include` per
core header), `main.cpp` (phase 4's switch).

Each phase also adds its tests to a new `src/Tests/test_<area>.cpp` and its group to the
`foreach(group ...)` line, and ports the RuneFoundry tests named. Tests that need a real install skip
cleanly without one, as the map corpus does; `<root>/reference/w2r` is a junction to an install's
`x86\Data` (CLAUDE.md gets the line).

### Phase 1: own formats and the project model (about 3,500 lines, 1,200 of them tests)

Core: `w2r/deflate.cpp` (inflate and deflate moved out of `png_decode.cpp` and `png.cpp`, which keep
calling them; *edit* both), `w2r/zip.cpp`, `w2r/sha256.cpp`, `include/pudforge/w2r_zip.h`,
`w2r_hash.h`, `capi_w2r_files.cpp`.

Editor: `mods/format_release.*`, `mod_manifest.*`, `mod_project.*`, `project_migrations.*`,
`scenario_rules.*` (records and JSON only), `mod_package.*`, `install_state.*`, `vault.*` (layout
and root choice only), `path_safety.*`; *edit* `json.h` if it loses precision or key order.

Tests (`test_mod_formats.cpp`, group `mods`): RF tests 1, 2, 23 to 25, 36, 37, 120, 121, 138,
165 to 173, 178 (path safety, two projects in one folder, validation before hashes, save as, rules
through the project and the mod, every version fixture, migrations order, newer refused,
release comparison); new: the exact JSON shape written equals RF 0.6.5's for the same project; a zip
written here opens in .NET's reader (a fixture zip made by RF opens here); `state.json` from RF reads
and writes back unchanged.

Done when: every fixture opens, upgrades with a `.bak`, builds a `.w2mod` that RF 0.6.5 refuses only
because of the stamp.

**Status: done.** All of the above, and 34 tests in `test_mod_formats.cpp` (group `mods`, which phase 2's `test_w2r_data.cpp` shares). Checked by hand as well: a `.w2mod`
built here opens and verifies in RF 0.6.5's own `ModPackage.Open` and `VerifyPayload` when stamped
0.6.5, and is refused only for its stamp at `kModFormatRelease` (the test
`a_package_built_here_has_the_manifest_runefoundry_065_writes` leaves a copy of both where
`PF_MODS_KEEP_PACKAGE` says). Where it differs from the plan or from RF:

- Also here: `mods/net_json.*` (.NET's text shape over `json.h`) and `mods/rf_settings.*` (RF's
  `settings.json`, read only; phase 5's `rf_settings_import.*` decides what to take). `frames.json`
  is phase 3's `sprite_folder.*`; its test against RF's two files is in group `mods`.
- *edit* `json.h`: `\b`, `\f` and surrogate pairs, which .NET writes for every character past the
  basic plane.
- The zip writer keeps an entry stored when deflate would make it bigger (.NET deflates everything;
  both read either), and writes no Zip64 (refused over 4 GB or 65,535 entries, which no mod nears).
  Reading takes Zip64.
- Rules compare by value, so setting an equal copy is no change (RF compared references).
  `setScenario` does not save; the caller does, as every other setter.
- Messages say "Update PUDForge" where RF's said "Update RuneFoundry".
- `suggestModId` turns a non-ASCII letter into `-` (.NET's `char.IsLetterOrDigit` kept it, then the
  id check refused it).
- `InstallState::save` writes through `file_write.h`; RF's `File.Replace`, which keeps the vault's
  ACL, is phase 4's along with the vault's permissions.
- The updater still hashes with Windows' API: it is in the app, which phase 1 does not touch.

### Phase 2: game data formats (about 4,000 lines, 1,000 tests)

Core: `w2r/dat.cpp`, `w2r/ai_bin.cpp`, `w2r/ai_link.cpp`, `w2r/ai_text.cpp` (and the AI tables in
`overrides/ai_tables.cpp`), `w2r/strings.cpp` (locale JSON), `w2r/exe_tables.cpp`,
`overrides/w2r_addresses.cpp`, `include/pudforge/w2r_dat.h`, `w2r_ai.h`, `w2r_text.h`, `w2r_exe.h`,
`capi_w2r_data.cpp`; *edit* `ai_script.cpp` to read through the new model (the viewer keeps working),
`tbl.cpp` (writer), the `UDTA`/`UGRD` schema for RF's editor hints.

Tests (`test_w2r_data.cpp`, group `mods`): RF tests 3, 20 to 22, 48 to 67, 70 to 73, 75, 80, 81,
100 to 108, 114, 115, 143 to 147, 153 to 157, 159 to 164 (every `ai.bin` script re-encodes
byte-for-byte, growth, room, aliased slots, jumps, waves, advice; `.dat` rebuilds byte-for-byte and
field edits change one field; the language file rewrites byte-for-byte; exe tables where the notes
say; unknown exe refused).

**Status: done.** 46 tests in `test_w2r_data.cpp` (group `mods`, shared with phase 1). Against the
installed game (known build) and RF's vault: `ai.bin` (22,377 bytes, 84 slots, 5,683 instructions)
rewrites byte-for-byte untouched and per script; Make room grows a stub by 60 bytes, moving 80
scripts and rewriting 320 pointers, with every instruction but the jumps unchanged; the three
`.dat` files rebuild byte-for-byte; 10 of the 11 locale files rewrite byte-for-byte and the 11th
(already reformatted in the vault) is stable; `stat_txt.tbl` reads back the same 479 strings. Where
it differs from the plan or from RF:

- The tests share group `mods` instead of `w2r_data`.
- `ai_script.cpp` keeps its own walk: it derives the table length from the file, which classic and
  modded files need, where `AiBin` fixes it at 84. What it now shares is the reading of opcode 3,
  which is a wait for a condition (0x4ca2d0), not a build order; the listing names the condition.
- RF's `CampaignTech.AllowArrays` and the `ALOW` tests 154 and 155 came in phase 7, which settled
  the order of the six blocks in PUDForge's favour (`overrides/w2r_alow_fanout.cpp`).
- UI tests go to phase 6: 52, 53 and 102 and 160 (the block editor and its jump layout), 62 to 64
  (the stat rows). 65 to 67 are covered by the row model's rules without the UI. 54 needs community
  AI sets nobody has here; 105 is phase 3; 80's slot arithmetic is phase 3's `w2r_campaign.h`.
- `UDTA` flag bit 13 stays unnamed, where RF calls it Corpse: it is set on exactly units 105 to
  109 in the retail table and nothing more is known (`udta_field_kinds` holds it absent). Bits 2,
  14 and 25 are named but marked uncertain (`pf_udta_field_option_certain`).
- The TBL writer encodes cp1252, as PUDForge's reader decodes, where RF wrote Latin-1; unmappable
  characters become `?`.
- RF's relaxed JSON unescape regex quirk is not reproduced: the relaxed writer escapes only what
  JSON requires, which is what the shipped files contain.
- Addresses go over the ABI by name (`pf_w2r_address("ObjectiveState")`), not one function each.

### Phase 3: art and media formats (about 3,500 lines, 900 tests)

Core: `w2r/atlas_write.cpp`, `w2r/sprite_index.cpp`, `w2r/icons.cpp`, `w2r/sprite_grid.cpp` (export
and import of the grid, pixels only), `w2r/pcx.cpp`, `w2r/wav.cpp`, `w2r/media.cpp`,
`w2r/campaign.cpp` (missions, acts, art places, unit and building sounds),
`include/pudforge/w2r_media.h`, `w2r_atlas.h`, `w2r_campaign.h`, `capi_w2r_art.cpp`; *edit*
`hd_art.cpp` to share the frame table and stems, `overrides/unit_sounds.cpp` to be RF's table.

Editor: `mods/sprite_folder.*` (the `frames.json` sidecar and the PNG files of an exported grid).

Tests (`test_w2r_art.cpp`, group `w2r_art`): RF tests 4 to 7, 15 to 19, 34, 76, 85 to 93, 95 to 97,
99, 105, 109 to 113, 116 to 119, 141, 142, 148, 149, 151 (a unit exported and imported is the same
unit, into every season; the sheet keeps its size; masks stay greyscale; silence matches the clip;
every sound and track names a shipped file; every mission's files exist).

**Status: done.** All of the above, and 40 tests in group `w2r_art`, which pass against the
installed game (they read RF's vault originals where a mod is applied, as RF's own tests do). On the
real install: the peon exported to a 13 x 5 grid and imported back draws all 65 frames identical
through new rectangles, the sheet growing from 7644 to 7856 rows (under 8192); putting the peasant
back leaves the sheet's 638 other frames untouched; all 596 WAVs are plain PCM; 52 missions and 97
briefing pages find their files; 418 sound names, 22 shipped twice, none ambiguous; the icon table
matches the executable. Where it differs from the plan or from RF:

- Also here: `w2r/art_json.*` (a JSON tree that keeps key order and number text, so a frame table
  or `sprites.json` writes back with only what changed) and `w2r/art_image.cpp` (pictures in their
  own format: grey, RGB or RGBA, decoded, scaled, cut, encoded).
- `hd_art.cpp` is not edited: `SpriteAtlas::to_hd` gives the same table, and a test holds the two
  readers together frame by frame. `hd_sprite_stems` stays where it is.
- `overrides/unit_sounds.cpp` is RF's table, and `unit_sound_path` is derived from it. The classic
  paths change where RF fixed the old table: Deathwing (0x23) speaks from `deathwng`, the Skeleton
  and the heroes who ride a Knight or wear an Ogre-Mage's robe get their voices, ships use `ships`.
- A mask icon swap moves the mask's frames. RF looked the source frame up without the `_team`
  suffix, so it found nothing and left the mask as it was.
- A grid imported into a sheet takes the sheet's format (a painted RGBA mask grid goes back grey).
- PCX is written as well as read; RF only read it.
- JSON is written as RF wrote it: indented two spaces, CRLF, .NET's escapes.
- Campaign text is asked through a `has_key` callback, so this does not depend on phase 2's reader.
- Not ported: RF test 7 (the flat-payload GRP fallback, which PUDForge's `art.cpp` does not have)
  and 111 (line breaks in the language file, which is phase 2's). Test 19's `upgrades.dat` check and
  118's unit names belong to phase 2 too.

### Phase 4: install, vault, elevation, launch, the Mods window (about 3,000 lines, 700 tests)

Editor: `mods/install_plan.*`, `install_apply.*`, `vault.*` (*edit*: writability, executable copy),
`hashing.*` (parallel).

App: `mods/mods_window.cpp`, `mods/mod_elevated.cpp` (`--mod-apply`), `mods/vault_lock_win.cpp`
(named mutex; a lock file elsewhere), `mods/game_launch_win.cpp` (Battle.net, launch targets,
run-as-administrator flags), `mods/game_install.cpp` (Remastered checks over `game_data.cpp`);
*edit* `main.cpp` (the switch before SDL), `app_commands.cpp` (Game > Mods, drops of `.w2mod`).

Tests (`test_mod_install.cpp`, group `mod_install`): RF tests 8 to 11, 13, 14, 35, 38 to 42, 68,
69, 74, 77, 79, 82, 83, 179 (install, restore leaves the game byte-identical; switching mods; a
tampered package refused; rollback; one apply at a time; the helper's result is an ordinary result;
the vault RF made is used). Snapshot cases: `mods-window`, `mods-window-empty`.

Done when: a user's RuneFoundry vault shows in the Mods window, and Play applies, elevates once and
starts the game through Battle.net.

**Status: built, partly checked.** 21 tests in `test_mod_install.cpp` (group `mod_install`), all on a
fake game folder and a vault in a temporary folder: RF 8 to 13, 35, 38 to 42, 68, 69 (and the
helper's whole path, `executeApplyRequest` on a request file), 82, 83 and 179; rollback after a
failed write, a cancel and a state that cannot be saved; the plan's keep-the-modded-file case; the
0.6.5 vault fixture read as the library. RF 14, 74, 77 and 79 are phase 1's tests; 77/79 is run
again here after a real apply. Checked by hand: `PUDForge.exe --mod-apply` run (not elevated) on a
request in a temporary folder applies the 0.6.5 sample and restores vanilla, and the Mods window
shows that vault (snapshots with `PUDFORGE_MOD_VAULT` and `PUDFORGE_MOD_GAME`; without them it shows
an empty library). Not checked: the elevated path for real (UAC, the ACL repair) and a launch
through Battle.net, which need the game. Where it differs from the plan or from RF:

- The vault lock is `mods/vault_lock.*` in the editor library, not `vault_lock_win.cpp` in the app, so
  the tests reach it. The app holds it across the elevated helper, and the helper does not take it
  (it would wait for its own caller).
- A mod added to the library is off until Apply or Play (RF turned it on), so "Playing" is always
  what the game folder holds.
- Each replaced or deleted game file is moved aside (`<name>.pudforge-undo`) until the state is
  saved; a kept original that is no longer needed is deleted only after that. RF rolled back from
  its own records.
- `InstallState::save` keeps the file (`ReplaceFileW`, as RF's `File.Replace`), so the vault's
  permissions and the file's creation time survive a save.
- PUDForge running as an administrator does not start the game: it says why. RF handed the start to
  Explorer.
- The app files are `mods/mods_window.cpp`, `mod_elevated.cpp`, `game_launch_win.cpp`,
  `game_install.cpp` and `mods_app.h`. A `.w2mod` opened or dropped comes through phase 5's
  `modPackageOpener`; it offers Add or a project made from it. The watch line (3.10) is not here.

### Phase 5: the shell, the Mod Project document, Project and Files (about 3,500 lines, 600 tests)

Editor: *edit* `workspaces.*` (the mod project's rail row), `mods/project_history.*`, `mods/project_doc.*` (the document state behind a
tab: which workspace, selections, the map open in it), `mods/rf_settings_import.*`.

App: *edit* `workspace_view.*`, `mods/project_tab.cpp`, `mods/new_project_page.cpp`, `mods/import_wizard.cpp`,
`mods/project_page.cpp` (Project workspace and Build), `mods/files_workspace.cpp`,
`mods/json_table.cpp`, `mods/file_preview.cpp`; *edit* `app.h`/`app.cpp` (a `Document` is a map or a
mod project), `start_page.cpp` (the card),
`file_types.cpp` (`.w2proj`, `.w2mod`), `recent_files.cpp` (recent projects).

Tests (`test_mod_project.cpp`, group `mod_project`): RF tests 12, 26 to 33, 43 to 47, 78, 84, 98
(the JSON table, overrides seeded from the game not from an applied mod, the hash cache, undo and
redo of overrides); the rail's order for each kind of tab; open a project twice gives one tab;
import never writes the source. Snapshot cases: `rail-map`, `rail-project`, `new-mod-project`,
`import-1` to `import-3`, `project-page`, `files-workspace`, `project-build-log`.

**Status: done**, with the deviations below. 27 tests in `test_mod_project.cpp` (group `mod_project`):
the rail's order and keys for each kind of tab and which workspaces are built; a project named by its
file or its folder is one tab; open of a current, an older (declined, and upgraded with its `.bak`)
and a newer project; the New page's plan and Create; import of a RuneFoundry project and of a `.w2mod`
(the source's bytes unchanged, parts left out on request, a folder that is not empty refused); the
Files rows; RF tests 12, 27 to 30, 32, 33, 43 to 46, 78, 84 and 98; RuneFoundry's settings (consent,
theme and map editor not taken).

- **The tab.** A `Document` with `project` set and no map. `App::doc()` is the active *map* (null in a
  project tab, so every map command is gray there); `App::activeDoc()` is either. `App::openPath`
  takes `.w2proj` files and project folders (`openModPath`), so File > Open, drops, the command line,
  Recent, the session and a second start all open projects; a `.w2mod` goes to the Mods window
  (`modPackageOpener`, which phase 4 sets), or offers the import without it. The tab is named
  "Name (mod project)" and starts in the Project workspace.
- **Rail.** Map, Project, Files, Campaign, Units, Upgrades, Icons, Sprites, Media, AI Scripts, Help.
  Campaign to Media and AI Scripts showed what they would hold until phases 6 and 7; Map says no map is
  open (a `.pud` from Files opens in a map tab of its own: the project's copy in place, the game's own
  as a copy that is never saved over). Every `workspace.*` command is enabled when the active tab's
  rail has it.
- **Project workspace** (`project_page.cpp`): name, version, author, id, website, description and the
  cover (Choose copies a picture from elsewhere in as `cover.<ext>`), as a working copy with Apply and
  Revert in the bar; the problems a build would refuse under the fields; the project's file with Show
  Folder; Build .w2mod (Ctrl+B, also File > Build .w2mod) and the last build with what refused it.
- **Build**: asks to apply unapplied details, refuses with the details' problems (each one a Log
  error), then builds on a thread with a pill, from a copy of the project (the tab can close).
  Rule validation against the maps (`ScenarioValidator`) is phase 7's.
- **Files workspace** (`files_workspace.cpp`, `file_preview.cpp`, `json_table.cpp`): every game file
  and every override once, search by words, In this mod; Copy and Edit (from the vault's original
  first), Replace, Reset to Game, Open, Show in Folder; Undo and Redo of the project's file history in
  the bar; the preview shows pictures (PNG, PCX), JSON as the table (values change in the project's
  copy only, written at once as one undo step), text, a sound's length.
- **New** (`new_project_page.cpp`): a page over the start page (the start page's fifth card, Mod
  Project, gray with the reason without a Remastered install; File > New Remastered Mod Project). Starting from a
  RuneFoundry project or a `.w2mod` goes on in the import wizard with the name and place chosen.
- **Import** (`import_wizard.cpp`, File > Import a Remastered Mod Project): Project, Parts, Summary; each part Native
  or None with the reason; marked new, with Report an Issue.
- **Settings and file types**: RuneFoundry's settings are read once at the start (before the game
  folder is restored). Tools > Open .pud, .w2proj and .w2mod Files with PUDForge registers all three
  (Windows ProgIds, the Linux MIME types and `.desktop`, `Info.plist`).

Deviations: Undo and Redo of the project's files are buttons in the Files bar, not Edit > Undo
(Edit stays the map's until phase 6 has data workspaces to share it with). View > Mod Graphics,
the Map workspace's map of the project, its dropdown and copy on write are phase 7's, with the
Campaign workspace that picks the mission. The snapshot cases take a project from the command line;
`PUDFORGE_NEW_NAME`, `PUDFORGE_NEW_LOCATION`, `PUDFORGE_IMPORT_SOURCE`, `PUDFORGE_IMPORT_STEP`,
`PUDFORGE_FILES_SELECT` and `PUDFORGE_BUILD_TO` set their state (read only in a snapshot).

### Phase 6: the data and art workspaces (about 3,500 lines, 400 tests)

App: `mods/units_workspace.cpp`, `mods/upgrades_workspace.cpp` (both over a table view taken out of
`map_window_tables.cpp`; *edit* it), `mods/ai_workspace.cpp`, `mods/ai_blocks.cpp`,
`mods/wave_wizard.cpp`, `mods/icons_workspace.cpp`, `mods/sprites_workspace.cpp`,
`mods/media_workspace.cpp`; *edit* `tools_dialogs.cpp` (the AI viewer reads the active project's
`ai.bin` when the tab is a project).

Tests: the block editor's RF tests (52, 53, 65 to 67, 102 to 104, 115, 147, 161) where they are not
already in phase 2; snapshot cases for each workspace, empty and filled.

Built (December 2026):

- **Editor** (window-free, tested): `mods/project_data.*` (the game's file a project starts from, the
  vault's original first; a write that is the game's again removes the override, DAT-88);
  `mods/dat_table.*` (a `unitdata.dat` or `upgrades.dat` as rows: numbers, toggles, choices, flag
  banks; costs kept in their steps and refused otherwise; frame fields shown, never written; the save
  mirrors a unit change into `Rez/unitdato.dat` by field and into the unit table of every `.pud` of
  the project that has one); `mods/ai_blocks.*` (a script as rows, laid out again after each change so
  every goto follows the row it aimed at; only the changed range is spliced, so undecoded instructions
  are kept; the named jump places; Make room's check); `mods/art_edits.*` (icons over the face and
  team-colour sheets, sprites through Export Art and Import Art into every era, media lists, replace
  and restore; a sheet or table written back that says what the game's says is the game's file).
- **Shared table view** (`table_view.*`), taken out of `map_window_tables.cpp`: the map's Units and
  Upgrades pages and the project's Units and Upgrades workspaces are one view over a `TableModel`.
- **Units and Upgrades** (`mods/dat_workspace.cpp`), **AI Scripts** (`mods/ai_workspace.cpp`,
  `mods/wave_wizard.cpp`): a working copy with Apply and Revert in the bar and the rail's dot; Apply
  is one step of the project's history. AI Scripts: the 84 slots with a room meter and the changed
  dot, rows (action, subject, value or goto place) or text (checked as it is typed), Add Wave (land,
  sea and air at once), Copy and Replace through the clipboard (checked first), the game's own script
  back, Make Room with RuneFoundry's warning and its compare. Tools > AI Scripts in a project tab
  shows this workspace.
- **Icons, Sprites, Media** (`mods/icons_workspace.cpp`, `mods/sprites_workspace.cpp`,
  `mods/media_workspace.cpp`): written at once, each action one step. Icons: per tileset, Use the Art
  of, a new picture or team colour, export, restore. Sprites: the grid of the chosen era, Export Art,
  Import Art (every era), restore. Media: pictures shown, sounds played (`sound.h` gained a WAV
  stream), Replace (PNG scaled to the game's size, PCM WAV only, WebM), restore.
- **Edit > Undo and Redo** act on the project in a project tab outside the Map workspace: first the
  shown page's changes that are not applied, then the project's history. Every page reads the files
  again after a step or an undo (`ProjectTab::revision`).
- **Tests** (`test_mod_workspaces.cpp`, group `mod_workspaces`): RF 52, 53, 62 to 67, 102, 160, the
  unit save and its mirrors with one undo, icons, sprites and media on temporary projects; RF 103,
  104, 115, 147 and 161 were already phase 2's. A core fix came with them: `pf_ai_with_action` read
  past a bare instruction's operands.

Deviations: Units, Upgrades and AI Scripts apply a working copy (as the map's Data workspace and
RuneFoundry's Save do) rather than writing each field at once; Icons, Sprites and Media write at
once. The two tables share one file (`dat_workspace.cpp`) instead of `units_workspace.cpp` and
`upgrades_workspace.cpp`, and the rows' rules live in the editor library (`mods/ai_blocks.*`), not
the app. No new UI icons were needed.

### Phase 7: Campaign, scenario rules, the running game, Save & test, the map (about 3,500 lines, 800 tests)

Editor: `mods/scenario_engine.*` (evaluator, engine, session, counters, validator), `mods/mission_reset.*`.

App: `mods/campaign_workspace.cpp`, `mods/rules_editor.cpp`, `mods/consent_dialog.cpp`,
`mods/game_process_win.cpp`, `mods/game_watch.cpp`, `mods/save_and_test.cpp`; *edit*
`map_view.cpp`/`game_data.cpp` (View > Mod Graphics: the content folder over the game's data),
`project_tab.cpp` (the Map workspace's map picker).

Tools: `src/tools/w2r_probe.cpp` (read-only, not shipped).

Tests (`test_scenario.cpp`, group `scenario`): RF tests 122 to 137, 139, 140, 150, 152, 158 (the
validator against the map, every counter, null never satisfies, arm and disarm, hold twice, defeat
first, crashed session, any player, groups, reset a mission, every rule told apart, destroy-all into
the mod). Snapshot cases: `campaign-workspace`, `rules-editor`, `consent-dialog`.

**Status: built, partly checked.** 27 tests in `test_scenario.cpp` (group `scenario`), every one on a
scripted game (`FakeSnapshot`) or a byte buffer (`BufferProcess`): no test opens a process, and none
writes to the game folder or the vault. Where it differs from the plan or from RF:

- **The `ALOW` order, settled from the game's code** (`overrides/w2r_alow_fanout.cpp`). The mission
  handler fills six arrays of 16 players at 0x919210 to 0x919350 in that order, and the fan-out at
  0x004D2B40 subtracts 4 from the table pointer before each store, so the stores land one block
  below the displacement written in them: the unit table goes to block 0, 0x8C1C88 to block 2 and
  0x8C1D58 to block 4, seeded 0x4020 in block 1 and zero in blocks 3 and 5. The command card tests
  block 0 against the unit bits; the research handler ORs the two vision spells into block 1. RF
  read every store one block off, so its open section `{0, all, 0x4020, all, 0, all}` lets nobody
  build, starts every spell known and leaves every upgrade researching. It also had the two tables
  the other way round: 0x8C1D58 gives Human 4 Arrow 1 and 2, Ship Cannon 1 and Ship Armor 1 (the
  first naval mission) with bits shared by both races; 0x8C1C88 is zero for the first seven missions
  of each side and splits Human spells (bits 0 to 9) from Orc ones (10 to 15), as the spell names
  do. So: `kTechUpgradesTable` is 0x8C1D58 and `kTechSpellsTable` 0x8C1C88; `pf_w2r_campaign_alow`
  and `pf_w2r_tech_alow_block` give the arrays in the format's order; `ensureAllow` writes
  `{all, 0x4020, all, 0, all, 0}` and replaces RF 0.6.5's section where a map carries it, so the
  0.6.5 fixture now differs from a PUDForge build in that map's 0x180 bytes and its hash only.
- RF tests 154 and 155 are in group `mods`, beside 153 (`test_w2r_data.cpp`), with `readAllow`,
  `writeAllow`, `removeAllow` and `humanPlayers` in `mod_package.h`.
- The memory gate is its own type: only a `MemoryWrites` made from a `MemoryPermission` that has
  both the exact build (`pf_w2r_build_known` of the executable's SHA-256) and the player's "allow"
  writes; every other write is refused and counted. An unknown build is refused before anyone is
  asked. The consent is PUDForge's own (`Mods/CampaignRulesConsent`), asked with Skip as the
  default button, remembered only when the player ticks it; Options > Mods shows it and Ask again
  forgets it; Game > Campaign Rules Permission shows the question on its own. RF's answer is never
  taken.
- The watcher writes the objective and target tables one 2-byte slot at a time, after comparing
  each whole table in memory with the executable's own bytes, and reads each write back. A slot with
  rules of the mod's own gets the inert objective, so the game waits for the rules. It holds RF's
  named mutex, so RF and PUDForge never watch at once, and keeps RF's session record shape.
- Save and Test is Ctrl+F5, not F5: F5 is Mirror Left and Right. It builds into the temp folder,
  then the Mods window's task adds the package to the library, applies it and starts the mission the
  Campaign workspace shows; Play and Save and Test both start the watcher. The Mods window's status
  line carries the watcher's state.
- Build checks the rules against their maps (the map as the mod ships it) after the details, and a
  Problem refuses the build, named by mission ("Human 3: ...").
- The Campaign workspace writes each change as it is made (text when its field is left), as Files
  does; files are steps of the project's history. It has the missions, name, objectives, briefing
  pages and their recordings, the game's rule or a chosen one and the target, the rules editor with
  the validator's findings, Edit Map, Test This Mission and Reset Mission.
- Each campaign is a row of its own above its missions (RF's Campaign tab). Its page says how many
  missions the mod replaces and where the game takes over, then the campaign chooser's picture (the
  at-rest and pointed-at pair; a replacement is drawn as is pointed at and at 80% at rest, RF's
  `UnhoveredAlpha`), then each act: its name (the language file's `<campaign>_act_<n>`), its
  missions and how many are replaced, and its three pictures (the mission list's card, a frame of
  `Maps.png`; the title card; the briefing splash, which a race's two campaigns share). Each picture
  shows its size and whether the mod replaces it, with Replace (a PNG scaled to the game's size) and
  Reset; Reset All of It puts back an act's pictures and its name in one step. A picture the game
  ships unchanged is not kept (DAT-88). The closing screen's pages are edited as briefing pages.
  Rules in `PUDForgeEditor/mods/campaign_art.*`, tested in `test_mod_workspaces.cpp`.
- A mission's page has a briefing preview: the act's splash with the mission's name and first page
  over it.
- The Map workspace shows the project's map (PRJ-70, PRJ-74, PRJ-75): a strip over the map with a
  dropdown of the campaign's missions and the project's other maps (`mods/project_maps.*`); with no
  map, the page has the same dropdown. Edit Map, Files' Open and an open of a `.pud` inside a
  project's content folder all show the map there. A mission the project has no copy of opens from
  the game; Save (Ctrl+S) writes it into the project as a step of the project's history, so the
  first save is the copy (copy on write), and a map saved as the game has it is not kept. Save As
  writes a copy elsewhere and the tab keeps the project's map. Switching maps and closing the tab
  ask the save question.
- The project's map has the map tab's Data, Properties and Triggers workspaces (units, upgrades,
  restrictions; properties, players, statistics; the map's triggers), second to fourth on the rail as in
  a map's tab, so Ctrl+2 to Ctrl+4 are the same in both; the project's own workspaces follow. With no map they show the Map
  workspace's picker. Apply puts a page's changes in the map as undo steps; Save writes the map into
  the project. Switching maps and closing the tab ask about pages that are not applied, then about
  the map. Edit > Undo there undoes the map.
- A step of the project's history that writes the map on screen reads the map again (the view keeps
  its place): an undo or redo of its save from another workspace, Files' Reset, a unit table written
  into the project's maps. With unsaved changes to the map it asks first (`stepTouchesMap`,
  `ProjectHistory::undoPaths`, `reloadProjectMap`).
- The map's commands are gray in the menus, the tool bar and Find Command while a workspace other
  than Map, Data or Properties shows (`App::canRun` asks each command with the map aside; the keys
  were already scoped). File > Save, Save As and Close are the tab's and stay.
- **View > Mod Graphics** (VIEW-72 to VIEW-76). The content folder as a directory source in front of
  the game's would not reach the art a mod replaces: the classic sprites the map draws at 100% and
  below come from the DOS archives (`MAINDAT.WAR`), which Remastered mods do not replace; a mod
  replaces the Remastered sheets under `Art/hd`, which the map draws with View > Remastered Artwork
  on. So:
  1. `HdRequest::overlay`: `buildHdArt` reads each sheet's `.json` and `.png` from the project's
     `Art/hd` when it has that file, else the game's, each file on its own (a sheet whose pixels
     changed keeps only its PNG, DAT-88); a sheet is known to the cache by its game name, so the
     masks still pair. `unitsOnly` cuts the unit sheets and their masks alone.
     `pfe::mods::hdSheetNames` and `hdSheetFile` (tested).
  2. A cache per project tab (`ProjectTab::modArt`, `PUDForgeApp/mods/mod_graphics.cpp`), cut on a
     thread with the import's pill (Stop turns Mod Graphics off), never kept in the shared
     `hd-<px>.cache` (no cache path), and cut again when the project's unit art changes
     (`unitArtStamp`: the files with their sizes and times, read when the history moves) or the
     game's cache changes. The last cut draws while the next is made.
  3. `GameData::addMissingSprites` takes the cache to read from; `MapView::ensureHdSprites` gives
     the tab's when Mod Graphics is on and the project has unit art (else the game's), and makes the
     sprite set again when the cut changes (`Document::hdModGeneration`). The minimap draws a
     tile's colour and a unit's dot, no sprites, so it has nothing to follow.
  4. The command, kept per project in the user's settings (`ModGraphics/<project path>`, compared as
     PRJ-77 compares paths; `modGraphicsSetting`), default on when the project replaces a file under
     `Art/hd/unit` (`modGraphicsDefault`). Terrain and icons stay the game's: the tileset art is
     shared by every tab (`pf_map_set_tileset_art`), and a per-tab tileset is a further step.
     Placement rules keep the game's data (VIEW-75) and are not touched.
  Not done: the classic sprites at 100% and below stay the game's (a Remastered mod has none), and
  a sheet changed with the file manager is seen at the next step of the project's history.
- `w2r_probe` (`missions`, `counters`, `rule`) is built with MSVC and not shipped; it opens the game
  with read rights only and its process refuses writes.
- Unverified: nothing here has run against a live game. The engine, the reads and the table writes
  are tested against scripted state only; the Windows process code, the watcher loop and Save and
  Test's install and launch have not been run.

### Phase 8: documents and the sunset (about 400 lines of docs)

`docs/user_guide.md` (Mod Projects and Mods chapters, then `scripts/make-help.ps1`), `CHANGELOG.md`,
`CLAUDE.md` (the format rules and the shipped-formats table from 3.4, the `reference/w2r`
junction), a migration note for RuneFoundry users (section 5), `README.md`. No code.

**Status: done.** `docs/user_guide.md` has Mod projects (making, opening and upgrading, each workspace,
building), Save and Test, Game > Mods, Campaign rules permission and Coming from RuneFoundry (the vault,
projects in place with their `.bak` or through Import, old `.w2mod` files, consent asked again, the
settings that are read, and the `ALOW` fix: RuneFoundry 0.6.5 and earlier wrote the campaign allow
section one block off, `overrides/w2r_alow_fanout.cpp`); `user-guide.html` made again by the
PUDForgeGuide target. `README.md` says PUDForge is the map editor and the mod tools and that
RuneFoundry is folded in. `CHANGELOG.md` has an Unreleased section for the rewrite and the merge.
`CLAUDE.md` has the format rules (3.4) and the Mod Projects safety rules. The Win32 client was
deleted in the same change (`docs/REWRITE.md`).

| Phase | Lines | Needs | Can run beside |
|---|---:|---|---|
| 1 Own formats, project model | 3,500 | — | 2, 3 |
| 2 Game data formats | 4,000 | — | 1, 3 |
| 3 Art and media formats | 3,500 | — | 1, 2 |
| 4 Install and Mods window | 3,000 | 1 | 5, 2, 3 |
| 5 Shell, document, Project, Files | 3,500 | 1 | 4 |
| 6 Data and art workspaces | 3,500 | 2, 3, 5 | 7 |
| 7 Campaign and the running game | 3,500 | 2, 4, 5 | 6 |
| 8 Docs and sunset | 400 | all | — |

---

## 5. Sunset: owner actions

Nothing here changes the RuneFoundry repository from this side; these are for the owner, in order.
The README notice and the final release's body are written, ready to paste, in `docs/runefoundry-sunset/`.

1. **Ship PUDForge with phases 1 to 8** on `master` (a version bump, the Unreleased section of
   `CHANGELOG.md` renamed to it), then announce.
2. **A final RuneFoundry release, numbered below 0.7.0** (for example `0.6.6-alpha`), so that its
   format checks still refuse PUDForge's files rather than half-reading them. Its release body (the
   text the in-app update prompt shows) says that RuneFoundry is now part of PUDForge, with the
   link to the PUDForge release and to the user guide's "Coming from RuneFoundry". It must keep the
   asset names the updater expects (`RuneFoundry-<Version>.zip` with both exes and `README.txt` at
   its root, `RuneFoundry.Editor.<Version>.exe`, `RuneFoundry.Launcher.<Version>.exe`), or copies out
   there cannot update to it. Its start views say "RuneFoundry is now part of PUDForge" with a link,
   and nothing else changes. Its shipped-releases table gets the row ("No format change").
3. **README notice** at the top of `pudforge/RuneFoundry`: moved to PUDForge, what carries over
   (the list in 4), the link to the migration note.
4. **Migration note**: written, in PUDForge's user guide ("Coming from RuneFoundry"); link it from
   the RuneFoundry README and the final release. What it says:
   - Installed mods and the vault at `C:\ProgramData\RuneFoundry\` carry over; nothing to do.
   - Projects open in PUDForge (File > Open). It asks before it upgrades one and keeps a `.bak` that
     RuneFoundry can still open. To keep the original untouched, use File > Import a Remastered Mod Project.
   - Old `.w2mod` files install in PUDForge. Mods made with PUDForge need PUDForge.
   - Campaign rules ask for consent again in PUDForge.
   - RuneFoundry 0.6.5 and earlier built the campaign allow section one block off; build the mod
     again with PUDForge.
   - Keep PUDForge open while playing a modded campaign with rules, as with RuneFoundry.
   - Both programs can stay installed during the move; they share the vault and never apply at the
     same time.
5. **Archive the repository** after the final release and the README notice. Keep every release and
   its assets: shared `.w2mod` files and forum links point at them, and copies out there update
   from the last one.
6. **Videos**: the feature walkthrough and the example campaign videos are linked from RF's README;
   decide whether to record PUDForge versions.
7. **Fixtures**: done in phase 1 from the 0.6.5 source (3.4), and `slayermod.w2mod`'s `mod.json`
   (`slayermod_manifest_from_runefoundry_reads_and_round_trips`).
8. **Discord and Battle.net forum posts** about the move, when the release ships.
9. **Check against a live game** before the release: phase 7's process code, the watcher and Save
   and Test have only run against scripted state (phase 7, "Unverified").

---

## Open questions

- Scenario state across a saved game (3.11): a flag kept in game memory the game saves but does not
  read would survive save and load, at the cost of a write on every change. The classic game has such
  bytes (community rule sets keep about a hundred values in them); whether Remastered's saved game
  still carries them is for `w2r_probe` to find out. Worth it only if mission
  makers ask for long missions that depend on flags.
- Scenario actions (3.11) widen what the consent covers. Whether a mod that uses them asks again, with
  its own list of writes, or the one answer covers every mod.

- Unsaved mod projects (StarDraft PRJ-80 to PRJ-83): left out because a project can be gigabytes;
  revisit if users ask for "try something without naming it".
- Several maps of one project open at once: the design has one in the Map workspace (PRJ-70). If
  people want two missions side by side, a project's map could open in a map tab linked to the
  project instead.
- macOS and Linux users with a copy of the Remastered `x86\Data` can make and build mods, but cannot
  install or play them; whether the start page offers the Mod Project card there at all.
- Warden: RuneFoundry's consent text states what is unknown. Nothing in this move changes the risk;
  if Blizzard changes the game, `w2r_addresses.cpp` refuses the new build until someone re-checks it
  with `w2r_probe`.
