#include "theme.h"

#include <algorithm>
#include <cmath>

#include "view.h"

namespace ui::kit {

Theme& theme() {
    static Theme t;
    return t;
}

bool& keyboardFocus() { return draw::keyFocusShown(); }

void paintFocusRing(draw::Canvas& c, draw::Rect r, int radius) {
    c.roundBox(r, draw::kNone, theme().accent, float(radius < 0 ? px(kRadius) : radius), std::max(2, px(2)));
}

void paintRoundMask(draw::Canvas& c, draw::Rect r, int radius, Color ground) {
    radius = std::min({radius, r.width() / 2, r.height() / 2});
    for (int y = 0; y < radius; ++y) {
        // What the row leaves out at each side: whole pixels, then one pixel covered in part (its alpha).
        const double dy = radius - y - 0.5, out = radius - std::sqrt(double(radius) * radius - dy * dy);
        const int whole = int(out);
        const auto part = uint8_t(std::lround((out - whole) * 255));
        for (const int top : {r.top + y, r.bottom - 1 - y}) {
            if (whole > 0) c.fill({r.left, top, r.left + whole, top + 1}, ground), c.fill({r.right - whole, top, r.right, top + 1}, ground);
            if (part) c.fill({r.left + whole, top, r.left + whole + 1, top + 1}, ground, part), c.fill({r.right - whole - 1, top, r.right - whole, top + 1}, ground, part);
        }
    }
}

namespace {

int red(Color c) { return int(c & 255); }
int green(Color c) { return int(c >> 8 & 255); }
int blue(Color c) { return int(c >> 16 & 255); }

struct Oklch {
    double L, C, h;
};

double toLinear(double c) {
    c /= 255;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}
double toSrgb(double c) { return 255 * (c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055); }

Oklch oklch(Color c) {
    const double r = toLinear(red(c)), g = toLinear(green(c)), b = toLinear(blue(c));
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b),
                 s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
                 B = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    double h = std::atan2(B, A) * 180 / 3.14159265358979;
    if (h < 0) h += 360;
    return {L, std::hypot(A, B), h};
}

// The color at L, C, h; the chroma comes down until the color is inside sRGB.
Color color(double L, double C, double h) {
    for (;; C = std::max(0.0, C - 0.002)) {
        const double A = C * std::cos(h * 3.14159265358979 / 180), B = C * std::sin(h * 3.14159265358979 / 180);
        const double l = std::pow(L + 0.3963377774 * A + 0.2158037573 * B, 3), m = std::pow(L - 0.1055613458 * A - 0.0638541728 * B, 3),
                     s = std::pow(L - 0.0894841775 * A - 1.2914855480 * B, 3);
        const double rgb[3] = {toSrgb(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s), toSrgb(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s),
                               toSrgb(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s)};
        bool inside = true;
        for (double v : rgb) inside &= v >= -0.5 && v <= 255.5;
        if (inside || C <= 0) {
            auto ch = [](double v) { return int(std::clamp(std::lround(v), 0L, 255L)); };
            return draw::rgb(ch(rgb[0]), ch(rgb[1]), ch(rgb[2]));
        }
    }
}

constexpr Color kDefaultBlue = draw::rgb(98, 176, 240);

}  // namespace

const AccentChoice kAccents[kAccentCount] = {{L"Blue", -1},  {L"Violet", 295}, {L"Pink", 345}, {L"Red", 22},
                                             {L"Orange", 55}, {L"Yellow", 95},  {L"Green", 145}, {L"Teal", 190}};

Color accentSwatch(int i) {
    i = std::clamp(i, 0, kAccentCount - 1);
    const Oklch b = oklch(kDefaultBlue);
    return i == 0 ? kDefaultBlue : color(b.L, b.C, kAccents[i].hue);
}

Color hueSwatch(double hue) {
    const Oklch b = oklch(kDefaultBlue);
    return color(b.L, b.C, hue);
}

int nearestAccent(Color c, double maxDegrees, double& hue) {
    hue = oklch(c).h;
    int best = -1;
    double bestD = maxDegrees;
    for (int i = 0; i < kAccentCount; ++i) {
        const double h = kAccents[i].hue < 0 ? oklch(kDefaultBlue).h : kAccents[i].hue;
        double d = std::fabs(h - hue);
        d = std::min(d, 360 - d);
        if (d <= bestD) best = i, bestD = d;
    }
    return best;
}

void setThemeColors(bool light, int accent, double hue) {
    using draw::rgb;
    accent = std::clamp(accent, 0, kAccentCount - 1);
    const bool ownHue = hue >= 0;
    if (ownHue) accent = -1;  // (not the default blue: its fixed values are not used)
    const double h = ownHue ? hue : kAccents[accent].hue < 0 ? oklch(kDefaultBlue).h : kAccents[accent].hue;
    Theme& t = theme();
    t.light = light;
    if (!light) {
        t.backdrop = rgb(18, 19, 22);
        t.bg = rgb(28, 29, 33), t.panel = rgb(29, 30, 35), t.ctl = rgb(43, 45, 51), t.ctlHot = rgb(54, 56, 64), t.ctlDown = rgb(36, 37, 43);
        t.readOnly = rgb(32, 33, 38), t.readOnlyLine = rgb(48, 50, 57);
        t.text = rgb(230, 231, 235), t.dim = rgb(156, 159, 168), t.faint = rgb(98, 101, 110);
        t.border = rgb(54, 56, 64), t.borderHot = rgb(88, 91, 102), t.borderStrong = rgb(108, 111, 122);
        t.rowHot = rgb(44, 46, 53), t.hot = rgb(56, 58, 67);
        t.good = rgb(127, 201, 138), t.goodFill = rgb(28, 49, 34), t.goodLine = rgb(61, 107, 71), t.warn = rgb(224, 164, 88), t.bad = rgb(232, 104, 96);
        t.accent = ownHue ? hueSwatch(hue) : accentSwatch(accent);
        t.accentBright = color(0.807, 0.105, h), t.accentLine = color(0.515, 0.094, h), t.accentFill = t.accentLine;
        t.sel = color(0.296, 0.041, h), t.selHot = color(0.349, 0.052, h), t.onText = color(0.951, 0.017, h);
        t.chip = color(0.282, 0.022, h), t.chipLine = color(0.373, 0.030, h), t.chipDim = rgb(38, 38, 41);
        t.badFill = rgb(64, 32, 32), t.badFillHot = rgb(84, 40, 38);
        t.thumb = rgb(84, 84, 90), t.thumbHot = rgb(120, 120, 128), t.rowLine = rgb(44, 46, 52), t.gripDot = rgb(110, 110, 116);
        t.mutedAccent = rgb(128, 128, 134);
        if (accent == 0)  // the default blue keeps its own values exactly
            t.chip = rgb(34, 42, 52), t.chipLine = rgb(52, 66, 80), t.accentBright = rgb(130, 200, 255), t.accentLine = t.accentFill = rgb(47, 109, 153),
            t.sel = rgb(23, 48, 63), t.selHot = rgb(30, 62, 82), t.onText = rgb(230, 240, 250);
    } else {
        t.backdrop = rgb(224, 226, 231);
        t.bg = rgb(245, 246, 248), t.panel = rgb(250, 250, 252), t.ctl = rgb(255, 255, 255), t.ctlHot = rgb(244, 245, 248), t.ctlDown = rgb(230, 231, 235);
        t.readOnly = rgb(238, 238, 241), t.readOnlyLine = rgb(214, 214, 220);
        t.text = rgb(28, 28, 32), t.dim = rgb(98, 98, 106), t.faint = rgb(158, 158, 166);
        t.border = rgb(208, 208, 214), t.borderHot = rgb(162, 162, 172), t.borderStrong = rgb(128, 128, 138);
        t.rowHot = rgb(228, 229, 234), t.hot = rgb(218, 219, 225);
        t.good = rgb(30, 128, 56), t.goodFill = rgb(224, 243, 228), t.goodLine = rgb(132, 192, 146), t.warn = rgb(158, 90, 8), t.bad = rgb(196, 46, 40);
        // On a light ground the accent is darker (text in it must read on white); every swatch has the same lightness.
        t.accent = color(0.50, 0.15, h), t.accentBright = color(0.43, 0.15, h), t.accentLine = color(0.62, 0.12, h), t.accentFill = t.accent;
        t.sel = color(0.945, 0.03, h), t.selHot = color(0.91, 0.045, h), t.onText = rgb(255, 255, 255);
        t.chip = color(0.955, 0.022, h), t.chipLine = color(0.84, 0.045, h), t.chipDim = rgb(238, 238, 241);
        t.badFill = rgb(253, 234, 232), t.badFillHot = rgb(250, 218, 214);
        t.thumb = rgb(196, 196, 204), t.thumbHot = rgb(150, 150, 160), t.rowLine = rgb(226, 227, 232), t.gripDot = rgb(150, 150, 158);
        t.mutedAccent = rgb(128, 128, 136);
    }
}

double contrast(Color a, Color b) {
    auto lum = [](Color c) { return 0.2126 * toLinear(red(c)) + 0.7152 * toLinear(green(c)) + 0.0722 * toLinear(blue(c)); };
    const double x = lum(a) + 0.05, y = lum(b) + 0.05;
    return x > y ? x / y : y / x;
}

}  // namespace ui::kit
