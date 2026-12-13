#include "theme.h"

#include "kit_check.h"

using namespace ui;
using namespace ui::kit::test;

// SHL-100: the system's accent (Automatic) is the nearest of the eight when its hue is near one, else its own hue at
// the accents' lightness.
KIT_TEST(theme_system_accent) {
    double hue = -1;
    CHECK(kit::nearestAccent(kit::accentSwatch(6), 15, hue) == 6);  // a swatch finds itself
    CHECK(hue >= 0 && hue < 360);
    // A hue far from every accent: none near it, and its own swatch is drawn.
    const draw::Color odd = kit::hueSwatch(120);
    CHECK(kit::nearestAccent(odd, 15, hue) == -1);
    kit::setThemeColors(false, 0, 120);
    CHECK(kit::theme().accent == odd);
    kit::setThemeColors(false, 0);
    CHECK(kit::theme().accent == kit::accentSwatch(0));
}
