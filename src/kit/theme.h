#pragma once
// The control kit's look as data: colors, sizes and the display scale. The editor sets it from its theme
// (apps/editor/theme.inc) and for each change of theme, accent or DPI; every kit widget draws with it, so the widgets
// need nothing from the editor. docs/dev/CONTROLS.md says what each token is for.

#include "canvas.h"

namespace ui::kit {

using draw::Color;

struct Theme {
    // What the panels lie on: the window's own ground (bars, tabs, the gaps between panels), darker than they are.
    Color backdrop = draw::rgb(18, 19, 22);
    // Surfaces: the window, side panels, a control's face (under the mouse, pressed), a read-only field.
    Color bg = draw::rgb(28, 29, 33), panel = draw::rgb(29, 30, 35), ctl = draw::rgb(43, 45, 51), ctlHot = draw::rgb(54, 56, 64),
          ctlDown = draw::rgb(36, 37, 43), readOnly = draw::rgb(32, 33, 38), readOnlyLine = draw::rgb(48, 50, 57);
    // Text: normal, dim (labels, notes), faint (what cannot be used now).
    Color text = draw::rgb(230, 231, 235), dim = draw::rgb(156, 159, 168), faint = draw::rgb(98, 101, 110);
    // Lines.
    Color border = draw::rgb(54, 56, 64), borderHot = draw::rgb(88, 91, 102), borderStrong = draw::rgb(108, 111, 122);
    // The accent: links, the selected item's text, focus; selected rows and primary buttons: sel with accentLine.
    Color accent = draw::rgb(98, 176, 240), accentBright = draw::rgb(130, 200, 255), accentLine = draw::rgb(47, 109, 153),
          accentFill = draw::rgb(47, 109, 153), sel = draw::rgb(23, 48, 63), selHot = draw::rgb(30, 62, 82), onText = draw::rgb(230, 240, 250);
    // The accent of a panel that does not have the focus (StarDraft's SHL-102, MutedAccent): only the panel with the
    // focus shows the accent, so the eye finds where the keys go.
    Color mutedAccent = draw::rgb(128, 128, 134);
    // Value chips, scroll bar thumbs, a table's row line, a grip's dots.
    Color chip = draw::rgb(34, 42, 52), chipLine = draw::rgb(52, 66, 80), badFill = draw::rgb(64, 32, 32), badFillHot = draw::rgb(84, 40, 38),
          chipDim = draw::rgb(38, 38, 41);
    Color thumb = draw::rgb(84, 84, 90), thumbHot = draw::rgb(120, 120, 128), rowLine = draw::rgb(44, 46, 52), gripDot = draw::rgb(110, 110, 116);
    // A list row under the mouse; hot: menus, tabs.
    Color rowHot = draw::rgb(44, 46, 53), hot = draw::rgb(56, 58, 67);
    // Status: changed or right, a warning, an error or a removal.
    Color good = draw::rgb(127, 201, 138), goodFill = draw::rgb(28, 49, 34), goodLine = draw::rgb(61, 107, 71), warn = draw::rgb(224, 164, 88),
          bad = draw::rgb(232, 104, 96);
    bool light = false;
    int dpi = 96;

    // `v` px at 100 % in the display's pixels (as Win32 MulDiv: rounded half away from zero).
    int px(int v) const {
        const long long n = (long long)v * dpi;
        return int(n >= 0 ? (n + 48) / 96 : -((-n + 48) / 96));
    }
};

// The theme every widget uses.
Theme& theme();
inline int px(int v) { return theme().px(v); }

// Sizes at 100 % (docs/dev/CONTROLS.md): spacing 4 / 8 / 12 / 16 / 24 / 32.
constexpr int kRadius = 6;       // every box: buttons, fields, chips, cards, pop-outs
constexpr int kPanelRadius = 10;  // a panel, a card or the map on the window's backdrop
constexpr int kRowH = 26;        // a list row, a row of a dense form
constexpr int kFormRowH = 32;    // a row of a dialog's form
constexpr int kFieldH = 24;      // a field, a dropdown, a search box
constexpr int kButtonH = 28;
constexpr int kButtonMinW = 88;  // a button with a short name
constexpr int kButtonGap = 8;    // between the buttons of a row
constexpr int kDialogPad = 16;   // a dialog's edge to its content
constexpr int kIconBox = 24;     // an icon button in a row
constexpr int kGlyph = 12;       // a glyph in a row

}  // namespace ui::kit

namespace ui::kit {

// The themes and the accent colors (StarDraft's apps/editor/theme.inc). Each accent has the perceived brightness
// (OKLCH lightness) of the default blue, so text and lines in it read the same whichever the user picks; the tokens
// that come from the accent (accentBright, accentLine, sel, chips) take its hue at the blue's lightness and chroma.
struct AccentChoice {
    const wchar_t* name;
    double hue;  // OKLCH hue; -1: the default blue's own
};
extern const AccentChoice kAccents[];
constexpr int kAccentCount = 8;
// The accent in the dark theme: what a swatch shows in either theme.
Color accentSwatch(int i);
// Every token of theme() for the dark or the light theme and accent `accent` (an index of kAccents); dpi stays.
// `hue` (0 to 360) gives the accent tokens that OKLCH hue instead (the system's own accent: Automatic, SHL-100).
void setThemeColors(bool light, int accent, double hue = -1);
// The accent whose hue is within `maxDegrees` of `c`'s, or -1; `hue` is `c`'s own OKLCH hue.
int nearestAccent(Color c, double maxDegrees, double& hue);
// A swatch of the hue `hue`, at the lightness and chroma of the accents.
Color hueSwatch(double hue);
// WCAG contrast of two colors (1 to 21).
double contrast(Color a, Color b);

// Whether the last focus change came from the keyboard (Tab, an arrow key in a group): the focused control shows the
// 2 px focus ring then; a press with the mouse hides it again (StarDraft SHL-124: the ring only after a key moved the
// focus). The router sets it.
bool& keyboardFocus();
// The focus ring: 2 px of the accent just inside `r`, round as the kit's boxes.
void paintFocusRing(draw::Canvas& c, draw::Rect r, int radius = -1);
// The corners of `r` outside a rounding of `radius` px painted `ground`: a view whose children fill square corners looks
// round when it paints this over them.
void paintRoundMask(draw::Canvas& c, draw::Rect r, int radius, Color ground);

}  // namespace ui::kit
