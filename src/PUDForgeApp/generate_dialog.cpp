// File > New Map: one window for every way to make a map (StarDraft's SHL-73 to SHL-75, the "One page for a new map"
// trade-off): Start from Blank (the tileset and the size, asked before the map exists, because changing the tileset
// afterwards repaints every tile) or Generate (layered noise cut into terrain at the shares the sliders ask for). The
// preview is made on every change so it is the map Create gives (a generated preview *is* that map: Create hands it
// over). Create is gray while the choices make no map, and its tooltip and the note under the preview say why. The
// choices stay for the session. File > Generate a Map opens the same window at Generate.

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <utility>
#include <cwctype>
#include <memory>

#include "app_commands.h"
#include "button.h"
#include "check_box.h"
#include "dialog_kit.h"
#include "dropdown.h"
#include "form.h"
#include "label.h"
#include "slider.h"
#include "surprise_map.h"
#include "tab_strip.h"
#include "text.h"
#include "text_field.h"
#include "ui_icons.h"
#include "ui_text.h"

namespace pfapp {
namespace kit = ui::kit;
using draw::Canvas;
using draw::Rect;

namespace {

constexpr int kSizes[] = {32, 64, 96, 128};
// The octave scales run in thousandths of a feature per tile. 5 is one continent filling the map and 400 is gravel;
// the floor is not 0, which is a flat field and makes the map a single rectangle of one terrain.
constexpr int kOctaveLeast = 5, kOctaveMost = 400;
constexpr int kMirrorFlags[] = {PF_MIRROR_NONE, PF_MIRROR_LEFT_RIGHT, PF_MIRROR_TOP_BOTTOM, PF_MIRROR_DIAG_SW_NE, PF_MIRROR_DIAG_NW_SE};
const wchar_t* const kMirrorTips[] = {L"No mirroring", L"Mirror left to right", L"Mirror top to bottom",
                                      L"Mirror diagonally south-west to north-east", L"Mirror diagonally north-west to south-east"};

struct Settings {
    int size = 64, tileset = 0;
    // Water and coast are shares of the whole map; forest and rock are shares of the *land*, so raising the water does
    // not squeeze the land out from under them.
    int water = 26, coast = 11, forest = 35, rock = 14;
    // Broadest first: the land octave decides where the continents are, the two above it roughen what the water meets.
    int land = 30, coastline = 75, detail = 180;
    int clearings = 4, radius = 8;
    int seed = 12345;
    bool mines = true, starts = true;
    int mirrors = PF_MIRROR_NONE;
};

// A slider with what its value means beside it.
class ValueSlider : public draw::View {
public:
    ValueSlider(int lo, int hi, std::function<std::wstring(int)> say) : slider_(lo, hi, lo), say_(std::move(say)) {
        add(slider_, {});
        add(value_, {});
        value_.setTone(kit::LabelTone::Dim);
    }
    void set(int v) {
        slider_.setValue(v);
        value_.setText(say_(slider_.value()));
    }
    std::function<void(int)> onChange;
    void wire() {
        slider_.onChange = [this](int v) {
            value_.setText(say_(v));
            if (onChange) onChange(v);
        };
    }
    void resized() override {
        const int vw = kit::px(130), gap = kit::px(8);
        slider_.setFrame({0, 0, std::max(0, width() - vw - gap), height()});
        value_.setFrame({width() - vw, 0, width(), height()});
    }

private:
    kit::Slider slider_;
    kit::Label value_;
    std::function<std::wstring(int)> say_;
};

// One of the Mirror row's toggles: a box with the axis drawn in it, as the terrain panel draws it.
class MirrorToggle : public draw::View {
public:
    MirrorToggle(int flag, std::wstring tip) : flag_(flag), tip_(std::move(tip)) {}
    std::function<void()> onClick;
    void setOn(bool on) {
        if (on_ != on) on_ = on, invalidate();
    }
    void paint(Canvas& c) override {
        const kit::Theme& t = kit::theme();
        const Rect r{0, 0, width(), height()};
        c.roundBox(r, on_ ? t.accentLine : hot_ ? t.ctlHot : t.ctl, hasFocus() ? t.accent : on_ ? t.accent : t.border, float(kit::px(kit::kRadius)));
        const int m = kit::px(6);
        const Rect in{m, m, width() - m, height() - m};
        const draw::Color ink = on_ ? t.text : t.dim;
        const int cx = (in.left + in.right) / 2, cy = (in.top + in.bottom) / 2;
        switch (flag_) {
            case PF_MIRROR_NONE: c.ellipse({cx - kit::px(2), cy - kit::px(2), cx + kit::px(2), cy + kit::px(2)}, ink, ink); break;
            case PF_MIRROR_LEFT_RIGHT: c.line(cx, in.top, cx, in.bottom, ink, kit::px(2)); break;
            case PF_MIRROR_TOP_BOTTOM: c.line(in.left, cy, in.right, cy, ink, kit::px(2)); break;
            case PF_MIRROR_DIAG_SW_NE: c.line(in.left, in.bottom, in.right, in.top, ink, kit::px(2)); break;
            case PF_MIRROR_DIAG_NW_SE: c.line(in.left, in.top, in.right, in.bottom, ink, kit::px(2)); break;
        }
    }
    bool mouse(const draw::MouseEvent& e) override {
        if (e.kind == draw::MouseKind::Move && !hot_) hot_ = true, invalidate();
        else if (e.kind == draw::MouseKind::Leave) hot_ = false, invalidate();
        else if (e.kind == draw::MouseKind::Down && e.button == 0) {
            if (onClick) onClick();
            return true;
        }
        return e.kind == draw::MouseKind::Move;
    }
    bool key(const draw::KeyEvent& e) override {
        if (!e.down || e.key != draw::Key::Space) return false;
        if (onClick) onClick();
        return true;
    }
    bool focusable() const override { return true; }
    void focusChanged(bool) override { invalidate(); }
    draw::Cursor cursor(draw::Point) override { return draw::Cursor::Hand; }
    std::wstring tip(draw::Point) override { return tip_; }

private:
    int flag_;
    std::wstring tip_;
    bool on_ = false, hot_ = false;
};

// A whole number in a field: only digits, at most `digits` of them.
void numeric(kit::TextField& f, int value, size_t digits) {
    f.setFilter([](wchar_t ch) { return std::iswdigit(ch) != 0; });
    f.setMaxLength(digits);
    f.setText(std::to_wstring(value));
}
int numberIn(const kit::TextField& f, int fallback) {
    try {
        return f.text().empty() ? fallback : std::stoi(f.text());
    } catch (...) {
        return fallback;
    }
}

class Generator {
public:
    explicit Generator(const Settings& s) : s_(s) {
        build();
        regenerate();
    }
    const Settings& settings() const { return s_; }
    // The shared choices from the Blank page: the preview again with them.
    void setShape(int size, int tileset) {
        if (s_.size == size && s_.tileset == tileset) return;
        s_.size = size, s_.tileset = tileset;
        show();
        regenerate();
    }
    // Why Create cannot take this (empty: it can).
    std::wstring problem() const { return preview_ ? std::wstring() : pfe::tr(L"Those settings do not make a map: lower the water or raise the land."); }
    ~Generator() {
        if (preview_) pf_map_free(preview_);
    }
    static int previewSideOf() { return kit::px(14 * kit::kFormRowH); }
    static int leftW() { return kit::px(kLeftW); }
    // The map on screen, handed over.
    pf_map* take() { return std::exchange(preview_, nullptr); }
    bool made() const { return preview_ != nullptr; }
    draw::View& content() { return pane_; }
    int contentW() const { return kit::px(kLeftW + 16) + previewSide(); }
    int contentH() const { return previewSide() + kit::px(28); }

    // Every number the shape is made of, and the tileset; not the size (the one control usually picked on purpose),
    // the two checkboxes or the mirror (what goes on the map and what shape it may be: decisions already made). The
    // ranges are narrower than the controls': a slider dragged to 80% rock is meant, a roll that lands there reads as
    // broken.
    void randomize() {
        uint32_t r = uint32_t(SDL_GetTicks()) ^ 0x9E3779B9u;
        const auto roll = [&r](int least, int most) {
            r = r * 1664525u + 1013904223u;
            return least + int((r >> 8) % uint32_t(most - least + 1));
        };
        s_.water = roll(10, 55);
        s_.coast = roll(4, 20);
        s_.forest = roll(10, 45);
        s_.rock = roll(2, 22);
        s_.land = roll(15, 60);
        s_.coastline = roll(50, 140);
        s_.detail = roll(120, 300);
        s_.clearings = roll(2, 8);
        s_.seed = roll(1, 999999);
        s_.tileset = roll(PF_TILESET_FOREST, PF_TILESET_SWAMP);
        show();
        regenerate();
    }

private:
    static constexpr int kLeftW = 380;
    int previewSide() const { return kit::px(14 * kit::kFormRowH); }

    void build() {
        std::vector<kit::DropdownItem> sizes, sets;
        for (int n : kSizes) sizes.push_back({format(L"%d x %d", n, n)});
        for (int t = 0; t < 4; ++t) sets.push_back({tilesetName(t)});
        size_.setItems(sizes);
        set_.setItems(sets);
        size_.onChange = [this](int i) { s_.size = kSizes[std::clamp(i, 0, 3)], regenerate(); };
        set_.onChange = [this](int i) { s_.tileset = std::clamp(i, 0, 3), regenerate(); };

        auto share = [](const wchar_t* of) { return [of](int v) { return format(L"%d%% %ls", v, of); }; };
        auto across = [](int v) { return format(pfe::tr(L"about %d tiles across"), std::max(1, 1000 / std::max(1, v))); };
        water_ = std::make_unique<ValueSlider>(0, 80, share(pfe::tr(L"of the map")));
        coast_ = std::make_unique<ValueSlider>(0, 80, share(pfe::tr(L"of the map")));
        forest_ = std::make_unique<ValueSlider>(0, 80, share(pfe::tr(L"of the land")));
        rock_ = std::make_unique<ValueSlider>(0, 80, share(pfe::tr(L"of the land")));
        land_ = std::make_unique<ValueSlider>(kOctaveLeast, kOctaveMost, across);
        coastline_ = std::make_unique<ValueSlider>(kOctaveLeast, kOctaveMost, across);
        detail_ = std::make_unique<ValueSlider>(kOctaveLeast, kOctaveMost, across);
        const std::pair<ValueSlider*, int Settings::*> bars[] = {
            {water_.get(), &Settings::water}, {coast_.get(), &Settings::coast},         {forest_.get(), &Settings::forest},
            {rock_.get(), &Settings::rock},   {land_.get(), &Settings::land},           {coastline_.get(), &Settings::coastline},
            {detail_.get(), &Settings::detail}};
        for (auto [bar, field] : bars) {
            bar->wire();
            bar->onChange = [this, field = field](int v) { s_.*field = v, regenerate(); };
        }

        numeric(bases_, s_.clearings, 2);
        numeric(radius_, s_.radius, 2);
        numeric(seed_, s_.seed, 9);
        bases_.onChange = radius_.onChange = [this] {
            s_.clearings = std::clamp(numberIn(bases_, s_.clearings), 0, 16);
            s_.radius = std::clamp(numberIn(radius_, s_.radius), 1, 32);
            regenerate();
        };
        seed_.onChange = [this] { s_.seed = numberIn(seed_, s_.seed), regenerate(); };
        clearFor_.setTone(kit::LabelTone::Dim);
        tilesAround_.setTone(kit::LabelTone::Dim);
        basesRow_.add(bases_, {});
        basesRow_.add(clearFor_, {});
        basesRow_.add(radius_, {});
        basesRow_.add(tilesAround_, {});
        basesRow_.place = [this](Pane& p) {
            const int f = kit::px(44), g = kit::px(8), h = p.height(), lw = kit::px(56);
            bases_.setFrame({0, 0, f, h});
            clearFor_.setFrame({f + g, 0, f + g + lw, h});
            radius_.setFrame({f + g + lw, 0, 2 * f + g + lw, h});
            tilesAround_.setFrame({2 * f + 2 * g + lw, 0, p.width(), h});
        };
        // A different map from the same settings. Deterministic given a seed, so "the one I liked" is reachable again
        // by typing its number.
        another_.onClick = [this] {
            s_.seed = int((uint32_t(s_.seed) * 1103515245u + 12345u) & 0x7fffffffu);
            seed_.setText(std::to_wstring(s_.seed));
            regenerate();
        };
        seedRow_.add(seed_, {});
        seedRow_.add(another_, {});
        seedRow_.place = [this](Pane& p) {
            const int f = kit::px(110), g = kit::px(8);
            seed_.setFrame({0, 0, f, p.height()});
            another_.setFrame({f + g, 0, std::min(p.width(), f + g + kit::px(kit::kButtonMinW)), p.height()});
        };
        mines_.onChange = [this](bool on) { s_.mines = on, regenerate(); };
        starts_.onChange = [this](bool on) { s_.starts = on, regenerate(); };
        for (int i = 0; i < 5; ++i) {
            mirrorButtons_[size_t(i)] = std::make_unique<MirrorToggle>(kMirrorFlags[i], kMirrorTips[i]);
            const int flag = kMirrorFlags[i];
            // The terrain panel's rule (Editor::ToggleMirror): the axes combine, and "none" clears them all.
            mirrorButtons_[size_t(i)]->onClick = [this, flag] {
                s_.mirrors = flag == PF_MIRROR_NONE ? PF_MIRROR_NONE : (s_.mirrors ^ flag);
                show();
                regenerate();
            };
            mirrorRow_.add(*mirrorButtons_[size_t(i)], {});
        }
        mirrorRow_.place = [this](Pane& p) {
            const int b = kit::px(28), g = kit::px(4), top = (p.height() - b) / 2;
            for (int i = 0; i < 5; ++i) mirrorButtons_[size_t(i)]->setFrame({i * (b + g), top, i * (b + g) + b, top + b});
        };

        form_.setLabelWidth(84);
        form_.addRow(pfe::tr(L"Size"), size_);
        form_.addRow(pfe::tr(L"Tileset"), set_);
        form_.addRow(pfe::tr(L"Water"), *water_);
        form_.addRow(pfe::tr(L"Coast"), *coast_);
        form_.addRow(pfe::tr(L"Forest"), *forest_);
        form_.addRow(pfe::tr(L"Rock"), *rock_);
        form_.addRow(pfe::tr(L"Landmass"), *land_);
        form_.addRow(pfe::tr(L"Coastline"), *coastline_);
        form_.addRow(pfe::tr(L"Detail"), *detail_);
        form_.addRow(pfe::tr(L"Bases"), basesRow_);
        form_.addRow(pfe::tr(L"Seed"), seedRow_);
        form_.addRow(L"", mines_);
        form_.addRow(L"", starts_);
        form_.addRow(pfe::tr(L"Mirror"), mirrorRow_);

        note_.setTone(kit::LabelTone::Dim);
        pane_.add(form_, {});
        pane_.add(note_, {});
        pane_.place = [this](Pane& p) {
            const int lw = kit::px(kLeftW), side = previewSide();
            form_.setFrame({0, 0, lw, p.height()});
            previewBox_ = {lw + kit::px(16), 0, lw + kit::px(16) + side, side};
            note_.setFrame({previewBox_.left, side + kit::px(4), previewBox_.right, p.height()});
        };
        pane_.draw = [this](Canvas& c) { paintPreview(c); };
        show();
    }

    // The controls from the settings (after a roll).
    void show() {
        size_.setValue(int(std::find(std::begin(kSizes), std::end(kSizes), s_.size) - std::begin(kSizes)));
        set_.setValue(s_.tileset);
        water_->set(s_.water);
        coast_->set(s_.coast);
        forest_->set(s_.forest);
        rock_->set(s_.rock);
        land_->set(s_.land);
        coastline_->set(s_.coastline);
        detail_->set(s_.detail);
        bases_.setText(std::to_wstring(s_.clearings));
        radius_.setText(std::to_wstring(s_.radius));
        seed_.setText(std::to_wstring(s_.seed));
        mines_.setOn(s_.mines);
        starts_.setOn(s_.starts);
        for (int i = 0; i < 5; ++i)
            mirrorButtons_[size_t(i)]->setOn(i == 0 ? s_.mirrors == PF_MIRROR_NONE : (s_.mirrors & kMirrorFlags[i]) != 0);
    }

    // The preview again, with whatever the checkboxes ask for placed on it, so it is the map Create gives.
    void regenerate() {
        if (preview_) pf_map_free(preview_), preview_ = nullptr;
        placedMines_ = placedStarts_ = 0;
        // The weights stay fixed and only the scales move: the weights are what make an octave a *detail* of the one
        // below it rather than a second landmass, and with six knobs nobody could tell which of the two is doing what.
        const pf_noise_layer layers[] = {
            {float(s_.land) / 1000.0f, uint32_t(s_.seed), 1.0f},
            {float(s_.coastline) / 1000.0f, uint32_t(s_.seed) * 2654435761u, 0.30f},
            {float(s_.detail) / 1000.0f, uint32_t(s_.seed) * 40503u + 7u, 0.10f},
        };
        pf_generate_params p{};
        p.width = p.height = s_.size;
        p.tileset = s_.tileset;
        p.water = float(s_.water) / 100.0f;
        p.coast = float(s_.coast) / 100.0f;
        p.forest = float(s_.forest) / 100.0f;
        p.rock = float(s_.rock) / 100.0f;
        p.detail_seed = uint32_t(s_.seed) ^ 0x5bd1u;
        p.detail_scale = 0.10f;
        p.clearings = s_.clearings;
        p.clearing_radius = s_.radius;
        p.mirrors = s_.mirrors;
        pf_status st = PF_OK;
        preview_ = pf_map_generate(&p, layers, 3, &st);
        if (preview_) {
            if (s_.mines) placedMines_ = pf_map_place_gold_mines(preview_, std::max(2, s_.clearings), s_.mirrors);
            if (s_.starts) {
                // A start location belongs to a player, and a player with no slot has nowhere to stand: the clearings'
                // worth of slots go to humans first.
                for (int pl = 0; pl < s_.clearings && pl < 16; ++pl) pf_map_set_owner(preview_, pl, PF_OWNER_HUMAN);
                placedStarts_ = pf_map_place_start_locations(preview_, s_.mirrors);
            }
            const int w = pf_map_width(preview_), h = pf_map_height(preview_);
            bmp_.resize(w, h);
            // No artwork: flat terrain colors, which is all a thumbnail can show and is what makes this quick enough
            // for every step of a slider.
            pf_map_compose_minimap(preview_, nullptr, bmp_.pixels(), size_t(w) * size_t(h));
            for (int i = 0; i < w * h; ++i) bmp_.pixels()[i] |= 0xFF000000u;
            bmp_.opaque = true;
            bmp_.changed();
        }
        sayWhatIsShort();
        if (onMade) onMade(preview_ != nullptr);
        pane_.invalidate();
    }

    // What was short, not what worked: a map with nowhere for a fourth base says so while there is a slider to move.
    void sayWhatIsShort() {
        if (!preview_) {
            note_.setText(L"Those settings do not make a map.");
            note_.setTone(kit::LabelTone::Warn);
            return;
        }
        const int wantedMines = std::max(2, s_.clearings);
        std::wstring shorts;
        if (s_.mines && placedMines_ < wantedMines) shorts = format(pfe::tr(L"%d of %d mines"), placedMines_, wantedMines);
        if (s_.starts && placedStarts_ < s_.clearings) {
            if (!shorts.empty()) shorts += L", ";
            shorts += format(pfe::tr(L"%d of %d starts"), placedStarts_, s_.clearings);
        }
        note_.setText(shorts.empty() ? format(L"%d x %d", s_.size, s_.size) : format(L"%d x %d: only room for %ls", s_.size, s_.size, shorts.c_str()));
        note_.setTone(shorts.empty() ? kit::LabelTone::Dim : kit::LabelTone::Warn);
    }

    void paintPreview(Canvas& c) {
        const kit::Theme& t = kit::theme();
        const Rect r = previewBox_;
        c.fill(r, t.panel);
        if (preview_ && bmp_.width() > 0) {
            c.nearest(true);
            c.bitmap(bmp_, {0, 0, bmp_.width(), bmp_.height()}, r);
            c.nearest(false);
            // The axes the map view draws: a mirrored preview shows what the mirror did, and this where.
            const draw::Color axis = draw::rgb(74, 209, 255);
            const int cx = (r.left + r.right) / 2, cy = (r.top + r.bottom) / 2;
            if (s_.mirrors & PF_MIRROR_LEFT_RIGHT) c.line(cx, r.top, cx, r.bottom, axis, 1, draw::LineStyle::Dot);
            if (s_.mirrors & PF_MIRROR_TOP_BOTTOM) c.line(r.left, cy, r.right, cy, axis, 1, draw::LineStyle::Dot);
            if (s_.mirrors & PF_MIRROR_DIAG_NW_SE) c.line(r.left, r.top, r.right, r.bottom, axis, 1, draw::LineStyle::Dot);
            if (s_.mirrors & PF_MIRROR_DIAG_SW_NE) c.line(r.right, r.top, r.left, r.bottom, axis, 1, draw::LineStyle::Dot);
        }
        c.frame({r.left - 1, r.top - 1, r.right + 1, r.bottom + 1}, t.border);
    }

public:
    // Create can only take a map that was made.
    std::function<void(bool)> onMade;

private:
    Settings s_;
    pf_map* preview_ = nullptr;
    int placedMines_ = 0, placedStarts_ = 0;
    draw::Bitmap bmp_;
    Rect previewBox_;

    Pane pane_;
    kit::Form form_;
    kit::Label note_;
    kit::Dropdown size_, set_;
    std::unique_ptr<ValueSlider> water_, coast_, forest_, rock_, land_, coastline_, detail_;
    Pane basesRow_, seedRow_, mirrorRow_;
    kit::TextField bases_, radius_, seed_;
    kit::Label clearFor_{L"clear for"}, tilesAround_{L"tiles around"};
    kit::Button another_{L"Another", kit::Tone::Normal, nullptr};
    kit::CheckBox mines_{L"Place gold mines", true}, starts_{L"Place start locations", true};
    std::array<std::unique_ptr<MirrorToggle>, 5> mirrorButtons_;
};

// The Blank page: the tileset, the size and the blank map's picture.
class BlankPage {
public:
    BlankPage(int size, int tileset) {
        std::vector<kit::DropdownItem> sets, sizes;
        for (int t = 0; t < 4; ++t) sets.push_back({tilesetName(t)});
        for (int n : kSizes) sizes.push_back({format(pfe::tr(L"%d x %d tiles"), n, n)});
        set_.setItems(sets);
        size_.setItems(sizes);
        set_.setValue(std::clamp(tileset, 0, 3));
        size_.setValue(int(std::find(std::begin(kSizes), std::end(kSizes), size) - std::begin(kSizes)));
        if (size_.value() < 0 || size_.value() > 3) size_.setValue(1);
        set_.onChange = size_.onChange = [this](int) { preview(); };
        form_.setLabelWidth(84);
        form_.addRow(pfe::tr(L"Tileset"), set_);
        form_.addRow(pfe::tr(L"Size"), size_);
        note_.setTone(kit::LabelTone::Dim);
        note_.setText(pfe::tr(L"Every tile the tileset's plain ground; no units."));
        pane_.add(form_, {});
        pane_.add(note_, {});
        pane_.place = [this](Pane& p) {
            const int lw = Generator::leftW(), side = Generator::previewSideOf();
            form_.setFrame({0, 0, lw, p.height()});
            box_ = {lw + kit::px(16), 0, lw + kit::px(16) + side, side};
            note_.setFrame({box_.left, side + kit::px(4), box_.right, p.height()});
        };
        pane_.draw = [this](Canvas& c) {
            const kit::Theme& t = kit::theme();
            c.fill(box_, t.panel);
            if (bmp_.width() > 0) {
                c.nearest(true);
                c.bitmap(bmp_, {0, 0, bmp_.width(), bmp_.height()}, box_);
                c.nearest(false);
            }
            c.frame({box_.left - 1, box_.top - 1, box_.right + 1, box_.bottom + 1}, t.border);
        };
        preview();
    }
    draw::View& content() { return pane_; }
    int size() const { return kSizes[std::clamp(size_.value(), 0, 3)]; }
    int tileset() const { return std::clamp(set_.value(), 0, 3); }
    void setShape(int size, int tileset) {
        set_.setValue(std::clamp(tileset, 0, 3));
        const int at = int(std::find(std::begin(kSizes), std::end(kSizes), size) - std::begin(kSizes));
        if (at >= 0 && at < 4) size_.setValue(at);
        preview();
    }

private:
    void preview() {
        pf_status st = PF_OK;
        if (pf_map* m = pf_map_create(size(), size(), tileset(), &st)) {
            const int w = pf_map_width(m), h = pf_map_height(m);
            bmp_.resize(w, h);
            pf_map_compose_minimap(m, nullptr, bmp_.pixels(), size_t(w) * size_t(h));
            for (int i = 0; i < w * h; ++i) bmp_.pixels()[i] |= 0xFF000000u;
            bmp_.opaque = true;
            bmp_.changed();
            pf_map_free(m);
        }
        pane_.invalidate();
    }

    Pane pane_;
    kit::Form form_;
    kit::Dropdown set_, size_;
    kit::Label note_;
    draw::Bitmap bmp_;
    Rect box_;
};

// The window's choices for the rest of the session (SHL-73): the page, the blank map's and the generator's.
struct NewMapChoices {
    bool known = false;
    bool generate = false;
    int size = 64, tileset = PF_TILESET_FOREST;
    Settings gen;
};
NewMapChoices& choices() {
    static NewMapChoices c;
    return c;
}

// Generated before any artwork was attached, the generator chose from all sixteen variations of every group and most of
// the map came out as blank megatiles: re-chosen against what the tileset can draw. Let go of the artwork again, because
// the map only borrows it and a change of the game's folder frees it.
void fitToArtwork(pf_map* made) {
    if (pf_tileset_art* art = app().data.tileset(pf_map_tileset(made))) {
        pf_map_set_tileset_art(made, art);
        pf_map_refit(made);
        pf_map_set_tileset_art(made, nullptr);
    }
}

void surprise() {
    // (a snapshot's picture is the same each time)
    static uint32_t rolls = 0;
    const pfe::SurpriseMap s = pfe::surpriseMap(++rolls + (app().settingsOff ? 0u : uint32_t(SDL_GetPerformanceCounter())));
    if (!s.map) return app().status(pfe::tr(L"Did not find a map this time: try again"), 1);
    fitToArtwork(s.map);
    const int size = pf_map_width(s.map), set = pf_map_tileset(s.map);
    app().adoptMap(s.map, {}, s.name);
    // Untouched, it gives its tab to the next one: rolling until one appeals leaves one tab, not ten.
    if (Document* d = app().doc()) d->blank = true;
    app().status(format(pfe::tr(L"Made %ls: %d players, %d x %d, %ls"), widen(s.name).c_str(), s.players, size, size, tilesetName(set)));
}

void addCommands() { defineCommand("file.surprise", "S&urprise map", "File", {"Ctrl+Alt+G"}, surprise, [] { return true; }); }
MoreCommands reg(addCommands);

void showNewMapAt(bool generate) {
    NewMapChoices& was = choices();
    if (!was.known) {
        // The first time: the open map's tileset, as a second map is usually for the same campaign.
        was.known = true;
        was.tileset = was.gen.tileset = app().doc() ? pf_map_tileset(app().doc()->map) : PF_TILESET_FOREST;
    }
    BlankPage blank(was.size, was.tileset);
    Generator gen(was.gen);
    enum { kCancel = 0, kCreate = 1, kRandomize = 2 };
    kit::Dialog d;

    // Start from: the two pages, one shown under the choice.
    Pane root;
    kit::TabStrip from(kit::TabLook::Segmented);
    from.movable = false;
    from.setTabs({{pfe::tr(L"Blank"), int(UiIcon::New), false, false, pfe::tr(L"A map of one terrain, to paint yourself")},
                  {pfe::tr(L"Generate"), int(UiIcon::Generate), false, false, pfe::tr(L"Land, water, gold and start locations made for you")}});
    kit::Label fromLabel(pfe::tr(L"Start from"));
    fromLabel.setTone(kit::LabelTone::Dim);
    root.add(fromLabel, {});
    root.add(from, {});
    root.add(blank.content(), {});
    root.add(gen.content(), {});
    const int headH = kit::px(kit::kButtonH + 16);
    root.place = [&](Pane& p) {
        const int lw = kit::px(84);
        fromLabel.setFrame({0, 0, lw, kit::px(kit::kButtonH)});
        from.setFrame({lw, 0, lw + kit::px(240), kit::px(kit::kButtonH)});
        blank.content().setFrame({0, headH, p.width(), p.height()});
        gen.content().setFrame({0, headH, p.width(), p.height()});
    };
    bool onGenerate = generate;
    auto showPage = [&](bool g) {
        // The shared choices go across: the tileset and the size are one choice, whichever page made it.
        if (g && !onGenerate) gen.setShape(blank.size(), blank.tileset());
        if (!g && onGenerate) blank.setShape(gen.settings().size, gen.settings().tileset);
        onGenerate = g;
        from.select(g ? 1 : 0);
        blank.content().setVisible(!g);
        gen.content().setVisible(g);
        const std::wstring why = g ? gen.problem() : std::wstring();
        d.setEnabledFor(kCreate, why.empty());
        d.setTipFor(kCreate, why);
        d.setEnabledFor(kRandomize, g);
        d.setTipFor(kRandomize, g ? pfe::tr(L"New numbers for every setting but the size") : pfe::tr(L"Generate only"));
    };
    from.onSelect = [&](int i) { showPage(i == 1); };
    d.setContent(root);
    // At the left, away from Create: it throws the whole sheet away and rolls it again, which is the one button here
    // nobody wants to press by aiming at Create.
    d.setButtons({{pfe::tr(L"Randomize"), kRandomize, false, false, true, 0, true}, {pfe::tr(L"Create"), kCreate, true}, {pfe::tr(L"Cancel"), kCancel, false, true}});
    d.stepped = [&](int r) {
        if (r == kRandomize && onGenerate) gen.randomize();
    };
    gen.onMade = [&](bool) {
        if (!onGenerate) return;
        const std::wstring why = gen.problem();
        d.setEnabledFor(kCreate, why.empty());
        d.setTipFor(kCreate, why);
    };
    onGenerate = !generate;  // (so showPage takes the page as a change, and the choices go across once)
    blank.content().setVisible(false), gen.content().setVisible(false);
    showPage(generate);
    const int result = runDialog(d, L"New map", gen.contentW(), headH + gen.contentH());
    was.generate = onGenerate;
    was.gen = gen.settings();
    was.size = onGenerate ? gen.settings().size : blank.size();
    was.tileset = onGenerate ? gen.settings().tileset : blank.tileset();
    if (result != kCreate) return;
    if (!onGenerate) {
        app().newMap(blank.size(), blank.size(), blank.tileset());
        return;
    }
    pf_map* made = gen.take();
    if (!made) return;
    fitToArtwork(made);
    app().adoptMap(made, {}, {});
    app().status(pfe::tr(L"Generated the map"));
}

}  // namespace

void showNewMap() { showNewMapAt(choices().generate); }
void showGenerate() { showNewMapAt(true); }

}  // namespace pfapp
