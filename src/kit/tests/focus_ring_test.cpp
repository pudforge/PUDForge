#include <string>

#include "button.h"
#include "dialog.h"
#include "kit_check.h"
#include "theme.h"

using namespace ui;
using namespace ui::kit::test;

static std::string C(draw::Color c) { return RecordingCanvas::c(c); }

// StarDraft's SHL-124: the 2 px accent ring shows on the focused control only after a key moved the focus, and a press
// of the mouse hides it again.
KIT_TEST(focus_ring_only_after_a_key_moved_the_focus) {
    const auto& th = kit::theme();
    draw::View root;
    FakeHost host(root);
    kit::Button a(L"A", kit::Tone::Normal, nullptr), b(L"B", kit::Tone::Normal, nullptr);
    root.add(a, {0, 0, 88, 28}), root.add(b, {100, 0, 188, 28});
    const std::string ring = " " + C(draw::kNone) + " " + C(th.accent) + " 6 2";
    host.click(10, 10);  // the mouse gives A the focus: no ring
    CHECK(a.hasFocus());
    CHECK(!host.paint().drew("roundBox 0,0,88,28" + ring));
    host.press(draw::Key::Tab);  // Tab: B, with the ring
    CHECK(b.hasFocus() && kit::keyboardFocus());
    CHECK(host.paint().drew("roundBox 100,0,188,28" + ring));
    host.click(10, 10);  // a press: the ring goes
    CHECK(!kit::keyboardFocus());
    CHECK(!host.paint().drew("roundBox 0,0,88,28" + ring));
}

// A dialog's button with "&" in its name is pressed by its letter (StarDraft's message box access keys).
KIT_TEST(dialog_access_keys_press_buttons) {
    draw::View root;
    FakeHost host(root);
    kit::Dialog d;
    d.setButtons({{L"&Save", 1, true}, {L"Do&n't save", 2}, {L"Cancel", 0, false, true}});
    root.add(d, {0, 0, 400, 100});
    d.focus();
    CHECK(host.press(static_cast<draw::Key>('N')));
    CHECK(d.closed() && d.result() == 2);
}

// The light theme's text tokens read on its surfaces (WCAG AA: 4.5 to 1), as the dark one's (SHL-I10).
KIT_TEST(theme_text_contrast_in_both_themes) {
    for (bool light : {false, true}) {
        for (int accent = 0; accent < kit::kAccentCount; ++accent) {
            kit::setThemeColors(light, accent);
            const auto& th = kit::theme();
            CHECK(kit::contrast(th.text, th.bg) >= 4.5);
            CHECK(kit::contrast(th.text, th.ctl) >= 4.5);
            CHECK(kit::contrast(th.dim, th.bg) >= 4.5);
            CHECK(kit::contrast(th.accent, th.bg) >= (light ? 4.5 : 3.0));
        }
    }
    kit::setThemeColors(false, 0);  // (the other tests expect the default dark theme)
}
