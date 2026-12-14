# UI text

The rules for every text the program shows: menus, buttons, labels, titles, tooltips, statuses, messages. They are
StarDraft's (its `docs/dev/PRINCIPLES.md`, "Text"), with Warcraft II's words in place of StarCraft's.
`scripts/ui_text_lint.py` checks most of them in CI (the `ui_text_lint` ctest group). An accepted exception goes in
`scripts/ui_text_lint_baseline.txt` with its reason; `--warnings` lists the softer checks (word budgets, articles in
names, semicolons, statuses that do not start with a past-tense verb).

UI text is plain American English that a mapper reads at a glance. It is not a manual and not a chat. The help page
(`docs/user_guide.md`) and the docs follow ASD-STE100; UI text takes only the parts in the criteria below.

## Criteria

1. **A name or a sentence, never between.** A menu item, button, label, tab, column, heading or title is a name: a
   noun phrase, or a verb and its object, with no article and no clause. "Copy terrain", not "Copy the terrain". A
   tooltip, status, error or question is a sentence, with its articles.
2. **Word budget.** Menu item 4 words. Button, label, tab, column, heading 3. Tooltip one sentence of 15 words, then
   the shortcut. Status 12. Error 3 sentences. Question one question and at most one more sentence.
3. **One idea.** No semicolon. At most one colon, as "Name: what it does". Parentheses hold a key, a number, a unit or
   a file type, not a second thought.
4. **What, not how.** A tooltip says what the control does. How to use it, the exceptions and the reasons go to the
   help page (F1).
5. **The usual word.** allow, enable, automatic, valid, reset, default, visible, hidden, now (not "at once" or
   "straight away").
6. **The game's word.** A thing of the game has the game's name: Gold Mine, Oil Patch, Circle of Power, Dark Portal,
   Peasant, Grunt, tileset, start location, PUD, upgrade. One meaning has one word in the whole program.
7. **No voice.** No idiom, joke, praise, "you can", "if you want", "just".
8. **Compound before "of the".** "Unit list", not "List of the units".
9. **When two pull apart:** clear, then short, then like the texts next to it.

## Form

- **Sentence case on every surface.** Only proper nouns and the game's names keep capitals: Warcraft II, Remastered,
  Battle.net, PUDForge, RuneFoundry, GitHub, Gold Mine, Human, Orc.
- **Ellipsis** is "…" (`\x2026` in wide literals), never "...". A command has it only when it opens a dialog that needs
  more input before anything happens ("Save as…", "Browse…"); not when it runs now or opens a panel or workspace. A
  progress status ends with it ("Building the mod…"). Code that drops the ellipsis from a label (the refusal status,
  tooltips, Keyboard shortcuts) strips "…".
- **Full stops.** None on names or on a tooltip or status of one sentence. With two or more sentences, each has one.
- No colon after a form label. "and", not "&". Ranges as "1 to 8".
- **No contractions** ("Do not save", not "Don't save"), no "we", "our" or "I", no filler (please, simply,
  successfully, currently, note that, in order to, basically, very), no "may", "should" or "whether", no exclamation
  marks.

## Terms

| Use | Not |
|---|---|
| select | pick, choose |
| cannot, could not, did not pass | can't, unable, failed |
| color, center, gray, canceled, recognize (US spelling) | colour, centre, grey, cancelled, recognise |
| delete (an object), remove (from a list); "Erase" only as the tool | erase |
| build (a mod) | compile |
| mod project; Remastered for Warcraft II Remastered | RuneFoundry project |
| Player 1 to Player 8 | P1, player 1 |

## Surfaces

| Surface | Form | Example |
|---|---|---|
| Menu command | Verb and object, or a state. No article, 4 words, access key. | "Copy t&errain", "&Release notes…" |
| Button | Verb, with an object when needed. 1 to 3 words. | "Install", "Do &not save", "Cancel" |
| Label | Noun phrase, no colon. | "Middle button hold" |
| Section heading | Noun phrase. | "Painting terrain" |
| Window title | The command that opened it without "…", or what it shows. | "Export to PNG" |
| Message box title | The command the user ran, or the problem. Never "Error" or "Warning". | "Install mod" |
| Tooltip | What the control does, one sentence of 15 words, shortcut at the end. | "Select the folder the project goes in" |
| Status | Past-tense verb first, no full stop. | "Copied 4 x 4 tiles" |
| Undo step | The action as a name, sentence case. | "Paint terrain", "Move 3 units" |
| Empty value | "None". | "None" |

## Errors

"Could not <verb> the <object>", using the user's command, then if it helps one sentence with the cause and one with
what to do. Do not blame the user ("invalid", "wrong"): say what is needed.
