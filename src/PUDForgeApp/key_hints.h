#pragma once
// The status bar's map parts (StarDraft's SHL-116 and tool_hints.inc): the mode and tool in hand, the selection, and
// the key hints, which say what the modifier keys and the wheel do with that tool before a key is down.

#include <string>
#include <vector>

#include "canvas.h"

namespace pfapp {

struct KeyHint {
    std::wstring keys;  // the key, or the keys with the mouse ("Shift+click")
    std::wstring what;  // what they do, in a few words
    unsigned mod = 0;   // the modifier of the keys (draw::kShift, kCtrl, kAlt): the hint is bright while it is down
};
// The hints for the mode, the tool and the pick in hand: the most useful first, five at most. They follow
// MapView::press and MapView::wheel: a new modifier there gets its hint here too.
std::vector<KeyHint> mapKeyHints();
// Each hint as its keys in a key cap, then its text, in the middle of `room`; what does not fit is left out from the
// end. `mods`: the modifier keys down now (their hints are bright, the others dim).
void paintKeyHints(ui::draw::Canvas& c, ui::draw::Rect room, unsigned mods);
// "Terrain: Paint", "Units: Place": the mode and the tool in hand (empty: no map).
std::wstring modeToolText();
// "3 units selected", "12 x 8 tiles selected" (empty: nothing is).
std::wstring selectionText();

}  // namespace pfapp
