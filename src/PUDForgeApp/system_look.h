#pragma once
// The system's look, for Automatic in Options > Appearance (StarDraft's SHL-98, SHL-100, RND-73): its accent color
// (Windows: the DWM colorization; macOS: the accent of System Settings; Linux and the BSDs: the desktop portal's
// org.freedesktop.appearance accent-color) and, on Linux, the portal's color scheme (SDL's system theme does not read
// every desktop's portal). Each is "none" where the system has no such setting.

#include <cstdint>

namespace pfapp {

// The system's accent color; false: none (the user set none, or the system has no accent).
bool systemAccentColor(uint8_t& r, uint8_t& g, uint8_t& b);
// The desktop portal's color scheme: 1 dark, 2 light, 0 no preference or no portal (then SDL's system theme counts).
int portalColorScheme();
// Starts listening for the portal's changes (Linux); lookChanged() then says whether one came since the last call.
void watchSystemLook();
bool systemLookChanged();

}  // namespace pfapp
