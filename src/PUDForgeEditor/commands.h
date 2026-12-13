#pragma once

// The program's commands as data: each user action has an id, a label, a place in the menus, a shortcut, and
// functions that say whether it can run now, whether it is checked, and that run it. A shell (the Win32 one today)
// makes its menus and keys from this table and calls a command by its id; the action itself is in one place.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace pfe {

// A key with its modifiers, as a shortcut text names it: "Ctrl+Shift+S", "T", "Ctrl+0", "F2", "+", "Del".
struct KeyChord {
    bool ctrl = false, shift = false, alt = false;
    std::string key;  // one character (upper case for letters) or a name: "F1".."F24", "Del", "Tab", "Enter", ","
    bool operator==(const KeyChord&) const = default;
};
// The chord of a shortcut text; nothing when the text is not one.
std::optional<KeyChord> parseShortcut(const std::string& text);
// The text of a chord, the modifiers in the order Ctrl, Alt, Shift: "Ctrl+Alt+N", "Alt+Shift+PgUp" (parseShortcut reads it).
std::string chordText(const KeyChord& c);

// The keys of a shortcut: one chord ("Ctrl+S"), or two chords one after the other ("Ctrl+K, G": the two-key shortcuts).
struct KeySeq {
    KeyChord first;
    std::optional<KeyChord> second;
    bool operator==(const KeySeq&) const = default;
};
// "Ctrl+S" or "Ctrl+K, G"; nothing when the text is not one.
std::optional<KeySeq> parseKeys(const std::string& text);
std::string keysText(const KeySeq& k);

// Where a key runs: in the whole window, or only in the Map workspace.
enum class KeyScope : uint8_t { Everywhere, Map };
// Two scopes overlap when one key in both would be one key with two meanings at one time.
inline bool scopesOverlap(KeyScope a, KeyScope b) { return a == b || a == KeyScope::Everywhere || b == KeyScope::Everywhere; }

// A command that the user can give keys: its id ("file.save"), where its keys run, and its default keys.
struct KeyCommand {
    std::string id;
    KeyScope scope = KeyScope::Everywhere;
    std::vector<KeySeq> defaults;
};
// A key that does not change (a tool letter, a player key, a key of the system or of the window). `command`: the
// command id that it runs, when it has one (its row shows it); `what`: what the key does (the refusal says it).
struct FixedKey {
    KeySeq keys;
    KeyScope scope = KeyScope::Everywhere;
    std::string command;
    std::string what;
};

// The keymap: the one source of the commands' keys. The defaults are data; the user's changes are differences from
// them, by command id (a command with a change has exactly the keys of its change: an empty list is "no key").
class Keymap {
public:
    // (`problems`: the key texts of a kept change that it leaves out, as loadOverrides names them)
    void setCommands(std::vector<KeyCommand> commands, std::vector<std::string>* problems = nullptr);
    void setFixed(std::vector<FixedKey> fixed);
    const std::vector<KeyCommand>& commands() const { return commands_; }
    const std::vector<FixedKey>& fixed() const { return fixed_; }
    const KeyCommand* command(const std::string& id) const;

    // The keys of a command now (the user's, else the defaults that no changed command took). Empty: no key, or no
    // such command.
    const std::vector<KeySeq>& keys(const std::string& id) const;
    bool changed(const std::string& id) const { return overrides_.count(id) != 0 && command(id) != nullptr; }
    // Gives a command these keys (the same as its defaults: the change goes).
    void setKeys(const std::string& id, std::vector<KeySeq> keys);
    void reset(const std::string& id);
    void resetAll();

    // A command or a fixed key that has `k` (or a two-key shortcut whose first key is `k`'s single key, or the other
    // way round) in a scope that overlaps `scope`. `except`: a command that is not counted (the one that gets the key).
    struct Clash {
        std::string command;  // empty for a fixed key
        const FixedKey* fixed = nullptr;
    };
    std::vector<Clash> clashes(const KeySeq& k, KeyScope scope, const std::string& except = {}) const;

    // The commands whose key now is the single chord `c` (in any scope: the caller checks the scope), and those that
    // have a two-key shortcut that starts with `c`.
    std::vector<const KeyCommand*> single(const KeyChord& c) const;
    bool isPrefix(const KeyChord& c) const;
    std::vector<const KeyCommand*> second(const KeyChord& first, const KeyChord& c) const;

    // The user's changes as texts by command id (also those of ids that this program does not know: they are kept as
    // they were read). For the settings file.
    std::map<std::string, std::vector<std::string>> overrides() const;
    // Reads the user's changes (setFixed first). A key text that does not parse, whose key `valid` refuses, or that a
    // fixed key has (in a scope that overlaps the command's), is left out and named in
    // `problems`. An unknown command id is kept (overrides gives it back) and has no effect, until setCommands gives a
    // command with that id: then its keys are that command's (those that parse and that `valid` takes).
    void loadOverrides(const std::map<std::string, std::vector<std::string>>& changes, const std::function<bool(const KeyChord&)>& valid = {},
                       std::vector<std::string>* problems = nullptr);

private:
    void rebuild();
    bool fixedClash(const KeySeq& k, KeyScope scope) const;
    std::vector<KeyCommand> commands_;
    std::vector<FixedKey> fixed_;
    std::map<std::string, std::vector<KeySeq>> overrides_;       // the user's keys, by id
    std::map<std::string, std::vector<std::string>> unknown_;    // the changes of ids that no command has
    std::map<std::string, std::vector<KeySeq>> effective_;       // each command's keys now
    std::function<bool(const KeyChord&)> valid_;                 // loadOverrides' check (for the ids that come later)
};

struct Command {
    std::string id;        // "view.grid": what the shell and the tests call it by
    std::string label;     // the menu text, UTF-8, '&' before the access key: "Show &grid"
    std::string menu;      // the menu it is in, '/' between levels: "View", "View/Layers"; empty: in no menu
    std::string shortcut;  // shown after the label, and the key that runs it: "G" (apps/next; the editor's keys are its Keymap)
    bool radio = false;       // checked() marks it as one of a group (a dot, not a check mark)
    std::function<void()> run;
    std::function<bool()> enabled;  // empty: always
    std::function<bool()> checked;  // empty: never checked (no mark)
    // Why it cannot run now, as a sentence that says what to do ("Select units first"); asked only while it cannot
    // run (StarDraft's UX-41, SHL-22). Empty or an empty text: the reason is clear without one.
    std::function<std::string()> whyNot;

    bool canRun() const { return run && (!enabled || enabled()); }
    // The reason while it cannot run; empty while it can, or when it has none.
    std::string reason() const { return canRun() || !whyNot ? std::string() : whyNot(); }
    bool isChecked() const { return checked && checked(); }
};

class Commands {
public:
    // Adds a command (one with the same id replaces it). In each menu, the commands are in the order they were added.
    void add(Command c);
    const Command* find(const std::string& id) const;
    // Runs a command when it can run; false when there is no such command or it cannot run now.
    bool run(const std::string& id) const;
    const std::vector<Command>& all() const { return commands_; }
    // The commands in one menu (not its submenus), in order.
    std::vector<const Command*> inMenu(const std::string& menu) const;

private:
    std::vector<Command> commands_;
};

// The default two-key shortcuts (StarDraft's SHL-32): every command in a menu with no default key of its own gets
// "<first>, <letter or digit>", the first key by the top menu it is in (`firsts`: "View" -> "Ctrl+K"; a menu with no
// entry gets none). The second key is the label's access key if it is free, else a letter of its words' starts, else
// any letter of the label, else any free letter or digit; when a first key has no second key left, the next first key
// in `firsts` that has one is used. A first key that is a single key anywhere, a fixed key, or a key already given is
// never used, so the result has no clash (Keymap::clashes). `keys` is in the command table's order and gets the new
// defaults; `menuOf` and `labelOf` give a command's menu and label by id (empty: not in a menu).
struct ChordFirst {
    std::string menu;   // a top menu: "View"
    std::string first;  // "Ctrl+K"
};
void addChordDefaults(std::vector<KeyCommand>& keys, const Commands& commands, const std::vector<ChordFirst>& firsts,
                      const std::vector<FixedKey>& fixed = {});

// The shared list picker's search (StarDraft's views_list_pick.inc): `text` matches when it holds every word of
// `query`, in any order and case (ASCII folding; an empty query matches everything).
bool matchesWords(const std::wstring& text, const std::wstring& query);

}  // namespace pfe
