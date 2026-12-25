# Map triggers (version 1)

> Copy of the spec proposed in [hastinbe/w2r-sdk#1](https://github.com/hastinbe/w2r-sdk/pull/1). PUDForge will read
> and write the `TRIG` section by it.

Triggers for Warcraft II Remastered maps: StarCraft-style classic triggers, number variables, locations, and unit
variables (EUD-style references to live units). Normative, except where marked informative. Rules have stable
ids; cite them.

- **Engine**: a native W2R Mod Loader plugin (§11) that runs the triggers inside the game.
- **Storage**: a `TRIG` section in the map's PUD file (§4). Maps with triggers have `VER` = `0x14`, so a game
  without the engine refuses them.
- **Multiplayer**: no network traffic. Every machine runs every player's triggers in the same game step, from the
  same map, deterministically (§10).
- **Optional parts**: blocks that do not fit Warcraft II well, such as the countdown timer, are optional
  features (§8.1). A map names the ones it uses; an engine may leave them out.
- **Not in v1**: §14.

Conventions:

- CON-01 "Must" is a requirement. Players are 0–7 (`P1`–`P8`) and 15 (`Neutral`). Time is in game **ticks**.
- CON-02 Numbers are u32 unless a rule says otherwise. Arithmetic on engine state is exact as written in §2's
  pseudocode; widths are given there.
- CON-03 Unit types are PUD `UNIT` type ids. The engine reaches every game function and value through the
  loader's symbol names (LDR-04). A map never contains an address or a game build. Addresses in Appendix B are
  informative.

---

## 1. Runtime state

Per match:

| State | Type | Contents |
|---|---|---|
| `lists[8]` | list of trigger copies | per player, in document order |
| trigger copy | `running`, `preserved`, `done` (bool), `pc` (u8) | one trigger as one player runs it |
| `wait[8]` | u32 | ticks left on that player's Wait |
| `waitOwner[8]` | trigger copy or none | the copy whose Wait `wait[p]` is |
| `timer` | u32 | countdown ticks left; it runs while `timer > 0 && !timerPaused` |
| `timerPaused` | bool | |
| `elapsed` | u32 | ticks since match start |
| `cycleIn` | i32 | ticks until the next cycle |
| `switches[256]`, vars, unit vars | §6, §7 | |
| `locations[1..255]` | rect | current rectangles (§5) |
| `rng` | u32 | DET-03 |
| `results[8]` | none / VICTORY / DEFEAT | set during the current cycle |
| `finished[8]` | bool | the player has a result or left; their list is gone |

## 2. Lifecycle

- RUN-01 **Load**: when the game reads a `0x14` map, the engine parses and validates `TRIG` (§4). A failure fails
  the map load and logs the validation code and JSON pointer.
- RUN-02 **Start** (first game step of the match): read the game's synced random seed into `rng` (DET-03). For
  each trigger, for each owner in its `players` with `inGame(owner)`, append a fresh copy to `lists[owner]`.
  Initialise switches, variables, locations and unit variables (UV-03). All other state is 0, false or none.
- RUN-03 **Step**: after each game step the engine runs `onStep(ticks)`, then performs queued host calls
  (`hud_text_set`, `log`) on the main thread (LDR-05).
- RUN-04 **Leaving**: at the start of `onStep`, a player whose slot left the match or who has a match result
  from the game gets `finished = true`; their list, `wait` and `waitOwner` are cleared.
- RUN-05 `inGame(p)`: `p` is 0–7, its slot is in use, its controller is human (0) or computer (1), and
  `finished[p]` is false. Neutral and passive or absent players are never in the game.

```text
onStep(ticks):                       # ticks: u32, the step's length
  applyLeavers()                     # RUN-04
  elapsed += ticks
  due = false
  for p in 0..7:
    if wait[p] > 0:
      wait[p] = max(0, wait[p] - ticks)
      if wait[p] == 0:
        due = true
  if timer > 0 and not timerPaused:
    timer = max(0, timer - ticks)
    if timer == 0:
      due = true
  cycleIn -= ticks
  if cycleIn <= 0 or due:
    runCycle()
    cycleIn = cycleTicks

runCycle():
  results = [none] * 8
  for p in 0..7:
    if not inGame(p): continue
    current = p
    for t in lists[p]:
      if t.done: continue
      if not t.running:
        if t.conditions is empty: continue
        if not every condition is true, checked in order, stopping at the first false: continue
        t.running = true
        t.pc = 0
      while t.pc < len(t.actions):
        if exec(t.actions[t.pc]) == STOP: break        # resume here next cycle; conditions not rechecked
        t.pc += 1
      if t.pc == len(t.actions):
        t.running = false
        if not t.preserved: t.done = true
  settle(results)

exec(act.wait n):
  if waitOwner[current] == t:
    if wait[current] > 0: return STOP
    waitOwner[current] = none
    return NEXT
  if waitOwner[current] != none: return STOP          # another copy of this player waits; stall
  if n == 0: return NEXT
  wait[current] = n
  waitOwner[current] = t
  return STOP

settle(results):
  if any results[p] == VICTORY:
    for q in 0..7:
      if inGame(q) and results[q] == none: results[q] = DEFEAT
  for q in 0..7:
    if results[q] != none:
      setMatchResult(q, results[q])                    # LDR-06
      finished[q] = true
```

- RUN-06 `current` is the running list's player. `Current` in an argument means `current`.
- RUN-07 An action sees what earlier actions did; nothing is read in advance.
- RUN-08 `cycleTicks` (1–255) sets the cycle interval. A Wait or the timer reaching 0 runs a cycle on that step.
- RUN-09 **Game rules**: with `gameRules` `"off"`, the game's own victory and defeat evaluation is disabled for
  the match; only triggers and leaving players end it. With `"keep"` it runs as well.
- RUN-10 **Saving**: §10.2.
- RUN-11 **Replays**: the engine runs in playback exactly as in the match. Local display (`act.text`, the timer)
  is not shown in playback.

---

## 3. Value types

How arguments are written. An argument is required unless it has a default (`= …`) or is optional (`?`).

| Type | JSON | Values |
|---|---|---|
| `Player` | string | `P1`–`P8`, `Neutral`, `Current` |
| `Players` | string | a `Player`, or a group (PLY-01) |
| `UnitType` | number | a unit type id |
| `UnitFilter` | number or string | a `UnitType`, or `any`, `men`, `buildings`, `workers` (the game's unit type flags) |
| `Location` | number | 0 (Anywhere) or a defined location id |
| `Cmp` | string | `atLeast`, `atMost`, `exactly` |
| `Mod` | string | `set`, `add`, `subtract`, `multiply`, `divide`, `mod` (VAR-02) |
| `Resource` | string | `gold`, `lumber`, `oil`, `all` (conditions: the sum; actions: each of the three) |
| `Count` | number | 0 = all, else 1–255 |
| `Ticks` | number | 0 to 2^31-1 |
| `Int` | number or object | 0 to 2^32-1 (signed variable: -2^31 to 2^31-1), or a value reference (NUM-01) |
| `Text` | string | printable ASCII (0x20–0x7E), at most 199 bytes after placeholders (TXT-01) |
| `Switch` | number | 1–256 |
| `Var` | string | a declared variable |
| `UnitRef` | string or object | `"Hero"`, or `{"var": "Hero", "player": Player = Current}` for a per-player unit variable |
| `Units` | object | a unit selection (UNI-01) |

- PLY-01 Groups, evaluated when the block runs, never containing Neutral: `All` (every `p` with `inGame(p)`),
  `Allies` (in the game, not `current`, allied with `current` in the game's alliance table), `Foes` (in the game,
  not `current`, not allied), `Humans` (in the game, controller human), `Computers` (in the game, controller
  computer).
- NUM-01 Any `Int` or `Count` argument may be `{"var": Var, "player"?: Player}` instead of a number: the
  variable's value when the block runs. For `Count` it is clamped to 0–255; for `Ticks`, to its range.
- PLY-02 `Neutral` where a per-player variable or a per-player memory value is meant is `bad_value`.
- TXT-01 Placeholders: `{name}` is a global variable, or a per-player one for `current`; `{name:P1}`…`{name:P8}`
  names the player. Printed in decimal, signed variables with `-`. `{{` and `}}` are braces. An undeclared name
  is the validation error `unknown_name`. Text over 199 bytes after substitution is cut at 199.

---

## 4. Storage

### 4.1 How the game reads a PUD (informative)

- PUD-I1 A PUD is a list of sections: a 4-byte tag, a u32 length, the data. The game reads known tags in the
  order `TYPE VER DESC OWNR ERA ERAX SIGN DIM UDTA UGRD ALOW SIDE SGLD SLBR SOIL AIPL MTXM SQM OILM REGM UNIT`.
- PUD-I2 An unknown tag, or one whose place in that order was passed, is skipped. Reading stops after `UNIT`.
- PUD-I3 `VER` must be `0x11` or `0x13`, else the load fails; the value is not used after that.
- PUD-I4 The map list reads only `TYPE VER DESC OWNR ERA DIM SIDE SIGN`, with the same `VER` test.

### 4.2 The `TRIG` section

- PUD-01 A map with triggers has exactly one `TRIG` section, after `UNIT`, and `VER` = `0x14`. A map without
  triggers has neither (`VER` = `0x13`).
- PUD-02 Layout, little-endian: `"W2TR"`, u16 format version (1), u16 flags, u32 length `n`, then `n` bytes:
  UTF-8 JSON (§4.3), or with flag bit 0 set, that JSON as a zlib stream (RFC 1950, with its Adler-32). The
  section length is `12 + n`. No other flag is defined. A reader may refuse a document that unpacks to more
  than the document limit (1 MiB, DOC-01); PUDForge does. A writer keeps a map's document compressed when it came compressed.
- PUD-03 The engine makes the game accept `0x14` by replacing the `VER` entry of both section tables (full and
  header-only) with its own reader. That reader accepts `0x11`, `0x13` and `0x14` and stores `0x13` as the game's
  map version. It replaces the `UNIT` entry with a reader that runs the game's `UNIT` reader, then reads the
  following sections with the game's section reader, skipping other tags, until `TRIG` or the end. The tables
  are data: no game code is patched.
- PUD-04 A format version above the engine's fails the load (`bad_version`). The format version goes up only when
  an older engine would misread a document.
- PUD-05 Editors that do not know `TRIG` keep it unchanged.

`bad_section`: `0x14` without `TRIG`; two `TRIG` sections; magic not `W2TR`; a flag other than bit 0; `12 + n` not
the section length; a compressed document that does not unpack, fails its checksum or is too big.

### 4.3 Document

```json
{
  "format": "war2-triggers",
  "cycleTicks": 1,
  "gameRules": "off",
  "requires": [],
  "locations": [
    {"id": 1, "name": "Gate", "rect": [10, 20, 14, 24], "layers": ["land"]},
    {"id": 2, "name": "Castle", "rect": [40, 8, 46, 14]}
  ],
  "switches": [{"id": 1, "name": "Gate opened"}],
  "vars": [{"name": "score", "scope": "player"}],
  "unitVars": [{"name": "Hero", "placed": 12}],
  "triggers": [{
    "name": "Open the gate",
    "players": ["P1"],
    "conditions": [{"type": "cond.command", "player": "P1", "cmp": "atLeast", "n": 1, "unit": "men", "location": 1}],
    "actions": [
      {"type": "act.uvar.set", "var": "Hero", "pick": "first", "units": {"unit": 0, "player": "P1", "location": 1}},
      {"type": "act.order", "units": {"var": "Hero"}, "order": "move", "location": 2},
      {"type": "act.var", "var": "score", "player": "P1", "mod": "add", "n": 10},
      {"type": "act.text", "text": "The gate is open. Score: {score:P1}", "colour": "yellow"},
      {"type": "act.preserve"}
    ]
  }]
}
```

| Object | Key | Type | Rule |
|---|---|---|---|
| top | `format` | string | `"war2-triggers"` |
| top | `cycleTicks` | number | 1–255, default 1 |
| top | `gameRules` | string | `"off"` (default) or `"keep"` |
| top | `briefing` | object | optional: `title`?, `text`, `background`, `objectives`?, `music`? (BRF-01) |
| top | `requires` | array | optional features the document uses (OPT-01), distinct, default empty |
| top | `locations`, `switches`, `vars`, `unitVars` | array | default empty |
| top | `triggers` | array | 1 to 2,048 |
| location | `id` | number | 1–255, unique |
| location | `name` | string | 1–64 bytes, printable ASCII |
| location | `rect` | array | `[left, top, right, bottom]`, tiles, 0–128, `left < right`, `top < bottom` |
| location | `layers` | array | non-empty, from `land`, `sea`, `air`; default all three |
| switch | `id`, `name` | number, string | 1–256 unique; 1–64 bytes |
| var | `name` | string | DOC-03 |
| var | `scope` | string | `"global"` (default) or `"player"` |
| var | `signed` | bool | default false |
| var | `initial` | number | an `Int` for the variable, default 0 |
| unit var | `name`, `scope` | | as for var |
| unit var | `placed` | number | optional; index into the `UNIT` section; global scope only |
| trigger | `name`, `comment` | string | optional, at most 64 and 1,024 bytes; ignored by the engine |
| trigger | `players` | array | 1–9 distinct values from `P1`–`P8`, `All` |
| trigger | `conditions` | array | 0–16 blocks (§8) |
| trigger | `actions` | array | 0–64 blocks (§9) |

- DOC-01 Strict JSON as the SDK's `w2r-formats` parses it (no duplicate keys, no BOM, depth at most 32); its
  `duplicate_key` is reported as `not_json`. The document is at most 1 MiB.
- DOC-02 A block is `{"type": …, <arguments>}`. An undeclared key anywhere is `unknown_field`.
- DOC-03 Variable and unit variable names match `[A-Za-z_][A-Za-z0-9_]{0,31}` and are unique across both lists.
- DOC-04 Editors write canonical JSON: keys in the order of the table and the block tables, defaults omitted, no
  whitespace, integers in decimal, strings escaping only `"`, `\` and control characters (`\u00XX`). The engine
  accepts any valid JSON.
- VAL-01 Validation runs after the whole document is parsed, in this order: top-level keys, `locations`,
  `switches`, `vars`, `unitVars`, `triggers`; within each list in index order; within a block, keys in table
  order. The first failure is reported. Names resolve against the whole document. Codes: `bad_section`,
  `bad_version`, `too_large`, `not_json`, `unknown_field`, `missing_field`, `bad_type`, `bad_value`,
  `unknown_block`, `unknown_name`, `too_many`, `unsupported`.

---

## 5. Locations

- LOC-01 Location 0 is Anywhere: the whole map, all layers, fixed. Locations 1–255 are as declared.
- LOC-02 A unit is **in** a location when any tile of its footprint (its tile at the top-left and its type's size)
  is inside `rect` and its layer (land, sea or air; buildings are land) is one of `layers`. A unit inside a
  transport or a building is in no location.
- LOC-03 A location's center is `((left+right)/2, (top+bottom)/2)`, rounded down. `act.location` moves `rect`,
  keeping its size, so its center is the unit's tile; the rest of the match keeps the new place. It is not clamped
  to the map.

## 6. Variables, switches, timer

- VAR-01 Switches 1–256 start cleared. Their names are for editors.
- VAR-02 Unsigned variables: `add` and `multiply` wrap modulo 2^32, `subtract` stops at 0. Signed (i32): all wrap;
  comparisons are signed. `divide` truncates toward zero and `mod` takes the sign of the dividend; both leave the
  value unchanged when `n` is 0. `multiply`, `divide` and `mod` apply to variables only (`bad_value` elsewhere).
- VAR-03 A per-player variable takes `player`: a `Player` in conditions, `Players` in actions (every player in the
  set changes). A global variable takes no `player` (`unknown_field`).
- VAR-04 A game value written by an action (`act.mem`, `act.mana`, `act.mine`, `act.resources`) is read unsigned
  and the result is clamped to the value's size (for example 0–255 for 1 byte).
- VAR-05 The countdown is the optional feature `timer` (OPT-01). `act.timer` with result 0 stops it. The
  countdown is 0 until set. It is shown while
  `timer > 0`, paused or not (LDR-07).

## 7. Units

- UNI-01 A **selection** (`Units`) is `{"var": …, "player"?}` (that unit, or none when the variable is empty) or
  `{"count": Count = 0, "unit": UnitFilter, "player": Players, "location": Location = 0}`: living units (not
  dying) owned by those players, matching the filter, in the location, passing every `where` filter (UNI-04), in
  unit-array order, the first `count`.
- UNI-02 Conditions count **finished** units only. Actions act on every selected unit, finished or not.
- UNI-03 A unit's position is its tile (top-left of its footprint). Hit point percent is `floor(hp * 100 / max)`;
  setting a percent sets `max(1, floor(max * n / 100))`.
- UNI-04 `where` (optional, at most 8) narrows a selection. Each filter is one of: `{"hp": Cmp, "n": Int,
  "percent"?: bool}`; `{"mana": Cmp, "n": Int}`; `{"finished": bool}`; `{"carrying": "gold" / "lumber" /
  "any" / "none"}` (workers' cargo); `{"type": UnitFilter}`. They are applied in order before `count`.
- UV-01 A unit variable holds `(slot, serial)`: the unit's index in the game's unit array and its creation serial.
  It holds a unit while that slot's unit is alive and has that serial; otherwise it is empty. A change of owner
  does not empty it.
- UV-02 A `UnitRef` to a per-player unit variable without `player` means `current`.
- UV-03 `placed` resolves at start to the unit the game created for that `UNIT` entry; empty if it created none.
- UV-04 An action on an empty variable does nothing (`act.var.copy` from it leaves the target unchanged). A
  condition on it is false, except `cond.unit.alive` with `"alive": false`.
- UV-05 `pick` in `act.uvar.set`: `first` (unit-array order), `random` (index `next() % matches`), `nearest`
  (smallest squared tile distance to the selection's location center; Anywhere uses the map center), `mostHp`,
  `leastHp`. Ties go to unit-array order. No match empties the variable.

---

## 8. Conditions

### 8.1 Optional features

Some StarCraft elements have no counterpart in Warcraft II. They are optional features: a map can use them, but
an engine need not implement them.

| Feature | Blocks | Why it does not fit Warcraft II |
|---|---|---|
| `timer` | `cond.timer`, `act.timer`, `act.timer.pause`, `act.timer.resume` | the game has no countdown timer; the engine draws it as loader HUD text (LDR-07) |
| `invincible` | `act.invincible` | the game has no invincible units; needs a unit flag that may not exist (§13) |
| `commandMost` | `cond.commandMost` | a StarCraft king-of-the-hill idiom; rare in Warcraft II maps |
| `terrain` | `act.terrain` | changing the map during play touches pathing and the minimap; engines may leave it out |
| `score` | `cond.score`, `cond.rank`, `act.score` | the game has no score a map can change; the engine keeps one per player |
| `cues` | `act.center`, `act.ping`, `act.sound` | view, minimap and sound cues are local effects the engine adds |
| `pause` | `act.pause` | a map cannot pause the game |
| `aiScripts` | `act.ai` | starts a computer player on another of the game's AI scripts |
| `objectives` | `act.objectives`; a briefing's `objectives` also set the player's (OBJ-01) | the game shows no objectives during a match; the engine keeps them and draws them on the HUD |
| `music` | a briefing's `music` (BRF-01) | a map cannot choose the song of its briefing |

- OPT-01 A document lists in `requires` every feature whose blocks it uses. A block of a feature not listed is
  `bad_value`. A listed feature the engine does not implement fails the load (`unsupported`).
- OPT-02 An engine implements every block not in this table, and logs at start which optional features it
  implements.
- OPT-03 Editors hide an optional feature's blocks until the map turns the feature on, and say why it does not
  fit Warcraft II.

### 8.2 Condition blocks

`Game`: **R** reads game state, **–** engine state only. Counts and resources over `Players` are summed.

| Type | Arguments | True when | Game |
|---|---|---|---|
| `cond.always` | | always | – |
| `cond.never` | | never | – |
| `cond.switch` | `switch`, `set` (bool) | the switch is set (`true`) or cleared (`false`) | – |
| `cond.var` | `var`, `player`?, `cmp`, `n` (Int) | the variable compares to `n` | – |
| `cond.timer` | `cmp`, `n` (Ticks) | the countdown compares to `n` | – |
| `cond.elapsed` | `cmp`, `n` (Ticks) | `elapsed` compares to `n` | – |
| `cond.command` | `player` (Players), `cmp`, `n` (Int), `unit`, `location` = 0 | their finished matching units in the location compare to `n` | R |
| `cond.commandMost` | `unit`, `location` = 0 | `current` has more finished matching units there than each other `inGame` player; a tie is false | R |
| `cond.commandLeast` | `unit`, `location` = 0 | as `cond.commandMost`, with fewer (feature `commandMost`) | R |
| `cond.score` | `player` (Player), `cmp`, `n` (Int) | the player's score (`act.score`) compares to `n` (feature `score`) | – |
| `cond.rank` | `of`: `kills` / `razings` / `both` / `custom` / `gold` / `lumber` / `oil`, `rank`: `most` / `least` | `current` has more (or fewer) than each other `inGame` player; `custom` is the score; a tie is false (feature `score`) | R |
| `cond.accumulate` | `player` (Players), `cmp`, `n` (Int), `resource` | their stored resources compare to `n` | R |
| `cond.kills` | `player` (Players), `cmp`, `n` (Int), `of`: `units` / `buildings` / `both` | the game's kills, razings, or both compare to `n` | R |
| `cond.opponents` | `player` (Player), `cmp`, `n` (Int) | the `inGame` players other than `player` and not allied with it compare to `n` | R |
| `cond.mem` | `value`, `player`?, `cmp`, `n` (Int) | a memory value (§9.4) compares to `n` | R |
| `cond.unit.alive` | `unit` (UnitRef), `alive` (bool) | the variable holds a unit (`true`) or is empty (`false`) | R |
| `cond.unit.in` | `unit` (UnitRef), `location` | its unit is in the location | R |
| `cond.unit.type` | `unit` (UnitRef), `is` (UnitFilter) | its unit matches | R |
| `cond.unit.owner` | `unit` (UnitRef), `player` (Players) | its unit's owner is one of them | R |
| `cond.unit.hp` | `unit` (UnitRef), `cmp`, `n` (Int), `percent` (bool) = false | its hit points (or percent, UNI-03) compare to `n` | R |
| `cond.unit.mana` | `unit` (UnitRef), `cmp`, `n` (Int) | its mana compares to `n` | R |
| `cond.unit.same` | `unit`, `other` (UnitRef) | both hold the same unit | – |
| `cond.allied` | `player` (Player), `with` (Players), `mutual` (bool) = false | `player` treats every one of `with` as an ally (and, when `mutual`, they all treat `player` as one) | R |

## 9. Actions

`Game`: **W** writes game state, **C** calls a game function; **R**, **–** as above. An action on `Units` applies
to every selected unit, in selection order.

### 9.1 Flow, variables, display

| Type | Arguments | Does | Game |
|---|---|---|---|
| `act.victory` | | `results[current] = VICTORY` | – |
| `act.defeat` | | `results[current] = DEFEAT` | – |
| `act.preserve` | | `t.preserved = true` | – |
| `act.wait` | `n` (Ticks) | §2 `exec(act.wait)` | – |
| `act.comment` | `text` | nothing | – |
| `act.text` | `text`, `colour`: `default` / `yellow` = `default`, `seconds` (1–60) = 8 | TXT-02 | W |
| `act.briefing` | `title` (Text)?, `text`, `background`, `objectives`?, `music`? | BRF-02 | C |
| `act.objectives` | `objectives` (0 to 8 texts) | OBJ-01 (feature `objectives`) | C |
| `act.pause` | | pauses the game as a player does (feature `pause`) | C |
| `act.center` | `player` (Players), `location` | centers those players' view on the location (feature `cues`) | – |
| `act.ping` | `player` (Players), `location` | pings the location on those players' minimap (feature `cues`) | – |
| `act.sound` | `player` (Players), `sound` (1–64 bytes, printable ASCII) | plays the named sound for those players (feature `cues`) | – |
| `act.score` | `player` (Players)?, `mod`, `n` (Int) | changes the score (feature `score`) | – |
| `act.nextScenario` | `map` (string) | NXT-01 | – |
| `act.switch` | `switch`, `do`: `set` / `clear` / `toggle` / `random` | changes the switch; `random` sets it to `next() & 1` | – |
| `act.var` | `var`, `player`?, `mod`, `n` (Int) | changes the variable (VAR-02) | – |
| `act.var.copy` | `var`, `player`?, `from` | sets the variable from one of: `{"var", "player"?}`; `{"random": [lo, hi]}` (`lo <= hi`, in the variable's range; `lo + next() % (hi - lo + 1)` computed in 64 bits); `{"mem", "player"?}`; `{"count": Units}` (how many are selected); `{"unit": UnitRef, "field": "hp" / "mana" / "x" / "y" / "type" / "owner"}` | R |
| `act.timer` | `mod`, `n` (Ticks) | changes the countdown (VAR-05) | – |
| `act.timer.pause`, `act.timer.resume` | | sets `timerPaused` true / false | – |
| `act.location` | `location` (1–255), `to` (Units) | LOC-03, on the first selected unit; nothing when none | R |

- TXT-02 `act.text` acts only on the machine whose local player is `current`, not for an observer and not in
  playback. It puts the text on the game's message line for `seconds` of wall-clock time; a newer text replaces it.
  The game's own messages take the line first, and the engine puts its text back when the line is free and time
  is left. It is a local action (with `act.briefing` and the timer display) and changes no game state.
- BRF-01 A briefing uses the game's campaign briefing screen: `title` at the top, `text` (printable ASCII and
  newlines, at most 2,000 bytes, placeholders as TXT-01) in the scrolling panel, and the chosen `background`:
  `human`, `orc`, `humanExpansion`, `orcExpansion` (the campaign briefing backgrounds; list to confirm, §13).
  `objectives` is up to 8 texts (placeholders as TXT-01), each at most 120 bytes as shown, listed under the text.
  With feature `objectives`, they also set the player's objectives (OBJ-01).
  `music` (feature `music`) is the song played while the briefing shows: `human1` to `human6`, `orc1` to `orc6`,
  `human_war_room`, `orc_war_room`, `human_victory`, `orc_victory`, `human_defeat`, `orc_defeat`, `disco`, or
  `silence` for none. Left out, it is the war room song for the background. Another value is `bad_value`.
- OBJ-01 (feature `objectives`) Each player has one objectives list. `act.objectives` makes its texts the list of
  the player the trigger runs for, in place of the one before; an empty list clears it. There is no `player` key.
  The limits are a briefing's (BRF-01), and a text may not be empty. A briefing that lists `objectives` sets the
  list too: the document's `briefing` for every player from the start, an `act.briefing` for the player it runs
  for; a briefing that lists none shows the player's list. The HUD shows the first 3 texts in the top-left corner,
  each after a dash as the campaign shows them and cut at 64 bytes (the host gives a plugin 4 HUD lines of 64 bytes,
  and the countdown keeps one), with the placeholders printed again at every step. The game's Objectives dialog
  shows the whole list, every text in full. The list is cleared when the match ends.
- BRF-02 The document's `briefing` is shown before the first game step of a single-player match, as a campaign
  mission's briefing; the match starts when the player continues. `act.briefing` shows a briefing during a
  single-player match and pauses the game until the player continues. In a networked match neither is shown and
  `act.briefing` does nothing; game state is the same either way.
- NXT-01 `act.nextScenario` names the map to load after a single-player victory: a file name (1–64 bytes, no
  path separators, ending in `.pud`) in the same folder as the current map. The last one set before victory wins.
  After the victory screen the game loads that map as a new match, as a campaign does; when the file is missing it
  returns to the menu. In a networked match it does nothing, and on defeat it has no effect.

### 9.2 Units and resources

| Type | Arguments | Does | Game |
|---|---|---|---|
| `act.create` | `count` (1–255), `unit` (UnitType), `location`, `player` (Player, not Neutral), `keep`: UnitRef? | creates the units at the location's center, placed by the game's own placement, ignoring food; fewer when there is no room. `keep` gets the first one created, or empties if none | C |
| `act.kill` | `units` | kills them as in combat, with no killer | C |
| `act.remove` | `units` | removes them, with no death | C |
| `act.give` | `units`, `to` (Player) | changes their owner through the game | C |
| `act.move` | `units`, `location` | teleports them to the free tiles nearest the location's center; a unit with no room stays | C |
| `act.order` | `units`, `order`, then by order: `stop`, `stand`: nothing; `move`, `patrol`: `location`; `attack`: exactly one of `location` (attack-move) and `target` (UnitRef); `follow`, `board`: `target`; `unload`: nothing. `board`: land units get into the target, a transport of their owner. `unload`: a transport puts out everyone aboard where it is, so move it to the shore first | gives each unit the order; game order ids `stop` 2, `stand` 13, `move` 3, `patrol` 5, `attack` 8, `follow` 6, `board` 3, `unload` 29. An empty `target` gives no order | C |
| `act.cast` | `caster` (UnitRef), `spell`, `target` (UnitRef) or `location` as §9.3 says, `free` (bool) = false | the caster casts as a player order would, spending mana; nothing without enough mana or the research. `free`: no mana spent, no research needed | C |
| `act.hp` | `units`, `mod`, `n` (Int), `percent` (bool) = false | changes hit points (UNI-03), kept in 1..max (use `act.kill` to kill) | W |
| `act.mana` | `units`, `mod`, `n` (Int) | changes mana (VAR-04); units without mana are skipped | W |
| `act.invincible` | `units`, `do`: `on` / `off` / `toggle` | changes invincibility | W/C |
| `act.mine` | `units`, `mod`, `n` (Int) | changes the gold or oil left in selected gold mines, oil patches and platforms (VAR-04) | W |
| `act.resources` | `player` (Players), `mod`, `n` (Int), `resource` | changes stored resources (VAR-04) | W |
| `act.mem` | `value`, `player`?, `mod`, `n` (Int) | changes a writable memory value (VAR-04) | W |
| `act.ai` | `player` (Players), `script`: `landAttack` / `passive` / `sea` / `air`, or a number 0–127 | starts those computer players on the game's AI script (named ones are 0, 1, 25, 26) (feature `aiScripts`) | W |
| `act.uvar.set` | `var` (UnitRef), `pick`, `units` | UV-05 | R |
| `act.uvar.copy` | `var`, `from` (UnitRef) | copies the reference | – |
| `act.uvar.clear` | `var` (UnitRef) | empties it | – |
| `act.transform` | `units`, `to` (UnitType) | changes each unit's type through the game's own transform, keeping owner, place and hit point percent | C |
| `act.alliance` | `player` (Players), `with` (Players), `do`: `ally` / `enemy`, `mutual` (bool) = true | sets how each of `player` treats each of `with` (both ways when `mutual`) | W/C |
| `act.vision` | `player` (Players), `with` (Players), `do`: `share` / `unshare`, `mutual` (bool) = true | shares `player`'s vision with `with` (both ways when `mutual`) | W/C |
| `act.reveal` | `players` (Players), `location` | reveals the location's tiles (explored and seen this moment) for those players | C |
| `act.allow` | `player` (Players), `what`: `unit` / `upgrade` / `spell`, `id`, `allow` (bool) | changes whether the player may build the unit, research the upgrade, or use the spell (`spell` with `allow` true also counts it as researched). `id` is a unit type for `unit`, an upgrade id (0–33) for `upgrade` and a spell name (§9.3) for `spell`; one the game keeps no allowed bit for is `bad_value`. Both races share a bit, and Arrow 1 and Arrow 2 share one, so a change to one changes the other | W |
| `act.terrain` | `location`, `remove`: `trees` / `rocks` / `walls` | clears that terrain in the location, as if chopped or destroyed (optional feature `terrain`) | C |

### 9.3 Spells

| `spell` | Target | `spell` | Target |
|---|---|---|---|
| `holyVision` | location | `eyeOfKilrogg` | none |
| `healing` | unit | `bloodlust` | unit |
| `exorcism` | unit | `runes` | location |
| `flameShield` | unit | `deathCoil` | unit |
| `slow` | unit | `haste` | unit |
| `invisibility` | unit | `raiseDead` | none |
| `polymorph` | unit | `whirlwind` | location |
| `blizzard` | location | `unholyArmor` | unit |
| `fireball` | location | `deathAndDecay` | location |

A missing target, or one of the wrong kind, is `bad_value`.

### 9.4 Memory values

Synced game state, by name. All are per player except where marked.

| `value` | Size | Writable |
|---|---|---|
| `gold`, `lumber`, `oil` | 4 | yes |
| `goldMined`, `lumberMined`, `oilMined` | 4 | no |
| `unitsAlive`, `buildingsStanding`, `unitsLost`, `buildingsLost` | 2 | no |
| `kills`, `razings`, `rescued`, `delivered` | 2 | no |
| `race` (0 human, 1 orc), `controller` (0 human, 1 computer, 2 passive, 3 none) | 1 | no |

---

## 10. Multiplayer and saving

### 10.1 Determinism

Nothing about triggers crosses the network; every machine must compute the same result.

- DET-01 Inputs are only the document, synced game state (units, resources, counters, players, alliances) and
  engine state built from them. Never the local player (except TXT-02, BRF-02), the screen, the selection, the mouse, the
  wall clock (except TXT-02's display time), frame times, files or plugin settings.
- DET-02 Order is fixed: players 0–7, document order, unit-array order. No hash-map iteration, pointer value or
  floating point decides anything.
- DET-03 `rng` is xorshift32: `next()` does `x ^= x << 13; x ^= x >> 17; x ^= x << 5` and returns `x`. It is
  seeded at RUN-02 from the game's synced random seed (0 becomes 1). Only trigger actions call `next()`; the
  game's own generator is never used.
- DET-04 The engine cannot see when a machine diverges. The game flags out-of-sync turns itself (LDR-09).
- DET-05 `onStep` must run for the same simulation steps, with the same `ticks`, on every machine: it hooks the
  simulation step, never a render or UI frame (open question 12).

### 10.2 Saving

The game's save file holds only the game's own state. Engine state (§1) is not in it, so a save restored without
it would run the triggers from wrong state. An engine implements one of two levels:

- SAV-01 **Level 1** (minimum): saving is disabled in a match on a `0x14` map (the save option is unavailable).
- SAV-02 **Level 2**: engine state is saved and loaded with the game. A level 2 engine follows SAV-03 to SAV-08.
- SAV-03 Saved: the trigger document's exact bytes; for each trigger copy `running`, `preserved`, `done`, `pc`;
  `wait`, `waitOwner` (as the copy's index in its list), `timer`, `timerPaused`, `elapsed`, `cycleIn`, switches,
  variables, unit variables (`slot`, `serial`), location rectangles, `rng`, `finished`, the next scenario
  (NXT-01). Not saved: `results` (empty between cycles), queued host calls, anything local (TXT-02, BRF-02).
- SAV-04 Format: `"W2TS"`, u16 version (1), u16 flags (0), u32 length `n`, then `n` bytes of UTF-8 JSON
  `{"doc": <document>, "state": {…}}` with the keys of SAV-03 by their §1 names, plus `"save"`: the SHA-256 (hex)
  of the game's save data it belongs to.
- SAV-05 Where: appended to the game's save file if the game loads a save with trailing data (open question 8);
  otherwise a file beside it, same name plus `.w2ts`. Either way the engine writes it in the same save operation.
- SAV-06 Loading a save of a `0x14` map with no engine state, or with a `save` hash that does not match, fails
  with a message; the game is never resumed without its trigger state. The document comes from the state, not
  from the map file, so a changed map cannot break a save.
- SAV-07 Unit variables stay valid only if the game restores every unit to the same slot with the same creation
  serial (open question 8). If it does not, the engine stores each held unit's position, type and owner instead
  and re-finds it on load; a unit not found is empty.
- SAV-08 Multiplayer saves (if the game has them): every machine saves its own state at the same step. Because
  the state is deterministic the files are equal; on load each machine uses its own. The engine cannot check that
  they match (DET-04).

## 11. Loader plugin

The engine is a native W2R Mod Loader plugin built on the W2R SDK ABI ([abi.md](https://github.com/hastinbe/w2r-sdk/blob/main/docs/abi.md)).

```json
{"schema": 1, "id": "w2r-triggers", "name": "Triggers", "version": "1.0.0", "author": "…",
 "description": "Runs the triggers of maps made with them.", "entry": "w2r_triggers.dll", "abi": 1,
 "game_builds": ["…"], "capabilities": ["game.read", "hooks.raw"], "affects_simulation": true,
 "dependencies": []}
```

- LDR-01 Native (a DLL): script plugins cannot affect the simulation.
- LDR-02 `affects_simulation: true`, so the engine is in the lobby's simulation fingerprint.
- LDR-03 No plugin setting changes how triggers run (the fingerprint does not cover settings). Settings may only
  change what one player sees.
- LDR-04 Every game function and value is found by the loader's symbol name (`symbol_lookup`, `symbol_address`).
  The engine holds no addresses; game updates are handled by the loader's `game_builds`, never by maps.
- LDR-05 The step: `hook_install` on the game's step function; `onStep` runs in the detour after the original.
  A detour may run off the main thread, so host calls from it are queued and made on the main thread.
- LDR-06 `setMatchResult(p, r)` sets `PlayerMatchResult` for `p` (victory 3, defeat 2) and lets the game's
  match-end path (`CheckMatchEnd`) end that player's match and show its screen. RUN-09 disables the game's
  evaluation of its own rules, not this path.
- LDR-07 The countdown is shown with `hud_text_set` at `W2R_HUD_TOP_CENTER` as `m:ss` of game time (ticks per
  second: open question 6). The loader does not draw HUD text in playback.
- LDR-08 `W2R_EVT_MATCH_START` resets the engine; RUN-02 runs on the first step after it.
- LDR-09 On `W2R_EVT_MATCH_END` with `W2R_MATCH_DESYNC`, log the map name and the cycle count.
- LDR-10 Never use `units_query` (fog-filtered: it differs between machines), `order_issue` (the local player's
  units, through the network), `peer_send` or `chat_send`.
- LDR-11 Same engine everywhere (blocked by open question 7): the `VER` and format checks keep out a missing or
  older engine, and the fingerprint only warns. So a `0x14` map is a loader **map extension** with id
  `w2r-triggers`, which the loader turns on only when every player has the same build. In a networked match, a
  `0x14` map whose extension is not active fails to load (`bad_version`). In single player the engine runs it.

## 12. Editor rules

- EDT-01 Write `TRIG` and `VER` `0x14` together, or neither (PUD-01). Deleting every trigger writes `0x13`.
- EDT-02 Refuse to save a document that fails validation (VAL-01); show the code and the block.
- EDT-03 Warn about: a trigger with no conditions; a Wait in a trigger with several owners (each copy waits on its
  own player); `act.text` that can exceed 199 bytes with placeholders at their widest; a location outside the map.
- EDT-04 Placed-unit references (UV-03) follow their unit when units are reordered; deleting the unit is an error.

---

## 13. Open questions

| # | Question | Blocks |
|---|---|---|
| 1 | Loader symbols: the game step function, its thread and its tick count; both PUD section tables, the section reader, the map version value | RUN-03, PUD-03, LDR-05 |
| 2 | Loader symbols: unit array and count, creation serial, hit points, max hit points, mana, owner, type, state, tile, type size and flags, layer, invincibility, transport | §7, §8, §9.2 |
| 3 | Loader symbols: create (with placement), kill, remove, give, teleport, order, cast; spell order ids | §9.2, §9.3 |
| 4 | The game's own victory and defeat evaluation: how to disable it in custom games and the campaign | RUN-09 |
| 5 | The game's synced random seed, alliance table, slot-in-use and leave state | DET-03, PLY-01, RUN-04 |
| 6 | Ticks per second at each game speed, for the timer display and editors that show seconds | LDR-07 |
| 7 | How a plugin declares a map extension; whether lobby map sharing and recordings carry the whole file, `TRIG` included | LDR-11, RUN-11 |
| 8 | Saving: how to disable the save option (level 1); whether the game loads a save with trailing data; whether loading restores units to the same slots and creation serials; whether the game has multiplayer saves | SAV-01, SAV-05, SAV-07, SAV-08 |
| 9 | In game: a `0x14` map without the engine is left out of the map list and refused in a lobby; the loader's map browser does the same | PUD-01 |
| 10 | The campaign briefing screen: how to show it with custom text, the background list, and pausing for it mid-match; loading a custom map after the victory screen | BRF-01, BRF-02, NXT-01 |
| 11 | Loader symbols: alliance and shared-vision tables, reveal, transform, allowed units/upgrades/spells tables, terrain removal | §9.2 |
| 12 | Multiplayer: which hook runs once per simulation step with the same tick count on every machine; how the game detects and reports desyncs; what happens to the engine when a player drops mid-match | DET-05, DET-04, RUN-04 |

## 14. Not in v1

- Kill counts by unit type (needs a unit-death hook).
- For-each-unit loops, unit groups, if/else, arrays, expressions, unit-variable text placeholders.
- Transmission, portraits, leader boards, briefings in networked matches.
- Raw memory by address; changing unit type data during play.
- StarCraft blocks left out on purpose: Deaths, Set deaths (variables replace them); Draw,
  Mute, Set doodad state, shields, hangar, debug mode.

---

## Appendix A. StarCraft equivalents (informative)

| StarCraft (number) | Here |
|---|---|
| Countdown timer (1), Set countdown timer (14), Pause/Unpause timer (54, 55) | `cond.timer`, `act.timer`, `act.timer.pause` / `.resume` |
| Command (2), Bring (3) | `cond.command` (Bring: with a location) |
| Accumulate (4), Set resources (26) | `cond.accumulate`, `act.resources` |
| Kill (5) | `cond.kills` |
| Command the most (6), at (7) | `cond.commandMost` |
| Switch (11), Set switch (13) | `cond.switch`, `act.switch` |
| Elapsed time (12) | `cond.elapsed` |
| Opponents (14) | `cond.opponents` |
| Always (22), Never (23) | `cond.always`, `cond.never` |
| Victory (1), Defeat (2), Preserve trigger (3), Wait (4), Comment (47) | `act.victory`, `act.defeat`, `act.preserve`, `act.wait`, `act.comment` |
| Display text message (9) | `act.text` |
| Set next scenario (59) | `act.nextScenario` |
| Kill unit (22), at location (23) | `act.kill` |
| Remove unit (24), at location (25) | `act.remove` |
| Move location (38), Move unit (39) | `act.location`, `act.move` |
| Set invincibility (43), Create unit (44), Order (46), Give units (48) | `act.invincible`, `act.create`, `act.order`, `act.give` |
| Modify unit hit points (49), energy (50), resource amount (52) | `act.hp`, `act.mana`, `act.mine` |
| Deaths as counters, EUD memory conditions and actions | variables (§6), `cond.mem`, `act.mem` |

## Appendix B. Where values were seen (informative)

One game build; the engine uses symbol names (LDR-04).

| Value | Seen at |
|---|---|
| `gold`, `lumber`, `oil` | `0x00919128`, `0x009190E8`, `0x00919168` |
| `goldMined`, `lumberMined`, `oilMined` | `0x009194B8`, `0x009194F8`, `0x00919538` |
| `unitsAlive`, `buildingsStanding` | `0x0091B38C`, `0x0091B3AC` |
| `unitsLost`, `buildingsLost`, `kills`, `razings` | `0x00919438`, `0x00919458`, `0x00919478`, `0x00919498` |
| `rescued`, `delivered` | `0x009191F0`, `0x009191D0` |
| `race`, `controller`, slot in use | `0x009191B0`, `0x00918CAC`, `0x00918DE4` |
| per-type unit counts (all / finished) | `0x008C0B80` / `0x008C0D38` |
| unit array: base, count, stride | `[0x0091C704]`, `[0x0091BFB8]`, `0x98` |
| unit fields: tile x/y, flags, state, type, owner | `+0x18`/`+0x1A`, `+0x1C`, `+0x1E`, `+0x27`, `+0x2C` |
| PUD section tables (full, header) | `0x008C44E0`, `0x008C4480` (build of 2026-12-14) |
