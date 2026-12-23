#include "immersive.h"

#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "edit_watch.h"
#include "sound.h"
#include "theme.h"
#include "res/app_icon.h"

namespace pfapp {
namespace kit = ui::kit;
using pfe::Ground;

namespace {

constexpr int kUnlockClicks = 20;
constexpr char kOnKey[] = "View/Immersive";
constexpr char kUnlockedKey[] = "View/ImmersiveUnlocked";

// This run's choice, over the settings: a snapshot writes none, and still shows what it turned on.
int gUnlockedNow = -1, gOnNow = -1;
int gLogoClicks = 0;

uint64_t gSkewMs = 0;  // (--wait: the time a snapshot lets go by)
uint64_t nowMs() { return SDL_GetTicks() + gSkewMs; }

std::mt19937& rng() {
    static std::mt19937 r{12345};
    return r;
}
float rand01() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng()); }

// --- sounds -----------------------------------------------------------------------------------------------------------

// Made in code where the game has nothing that fits (it has no footstep on sand or grass, and no puff): noise shaped by
// a one-pole filter and an envelope, short and soft, in the bit-crushed manner of the game's own 22 kHz takes.
enum class Synth { Crunch, Swish, Splash, Poof, Chime };

std::vector<float> synth(Synth kind) {
    constexpr int kRate = 22050;
    std::uniform_real_distribution<float> n(-1.0f, 1.0f);
    std::mt19937& r = rng();
    int ms = 120;
    float smooth = 0.3f, attackMs = 4, level = 0.5f;
    switch (kind) {
    case Synth::Crunch: ms = 110, smooth = 0.35f, attackMs = 2, level = 0.55f; break;
    case Synth::Swish: ms = 150, smooth = 0.6f, attackMs = 50, level = 0.35f; break;
    case Synth::Splash: ms = 260, smooth = 0.25f, attackMs = 6, level = 0.5f; break;
    case Synth::Poof: ms = 220, smooth = 0.06f, attackMs = 8, level = 0.9f; break;
    case Synth::Chime: ms = 420, level = 0.35f; break;
    }
    std::vector<float> out(size_t(kRate * ms / 1000));
    float low = 0;
    for (size_t i = 0; i < out.size(); ++i) {
        const float t = float(i) / kRate * 1000;  // ms
        const float env = std::min(1.0f, t / attackMs) * std::exp(-t / (float(ms) * 0.3f));
        float v = 0;
        if (kind == Synth::Chime) {
            const float s = float(i) / kRate * 6.2831853f;
            v = 0.6f * std::sin(s * 880) + 0.4f * std::sin(s * 1320 * (t > 90 ? 1.0f : 0.75f));
        } else {
            const float x = n(r);
            low += smooth * (x - low);
            v = kind == Synth::Swish ? x - low : low;  // (sand: the hiss above the rumble)
            if (kind == Synth::Crunch && n(r) > 0.97f) v += n(r);  // (grit)
            if (kind == Synth::Splash) v *= 1 + 0.6f * std::sin(t * 0.25f + 2 * std::sin(t * 0.05f));  // (bubbles)
        }
        out[i] = std::round(v * env * level * 31) / 31;
    }
    return out;
}

void playSynth(Synth kind, float gain) {
    if (soundsSilent()) return;
    playSamples(synth(kind), 22050, gain * (0.9f + 0.2f * rand01()));
}

// A sound of the game, a little higher or lower each time; the synthesized one when the archives lack it.
void playGame(const char* path, float gain, int fromMs, int forMs, Synth fallback) {
    if (soundsSilent()) return;
    if (!playGameSound(path, gain, 0.92f + 0.16f * rand01(), fromMs, forMs)) playSynth(fallback, gain);
}

// What a kind of ground sounds like painted, at most one each 75 ms (a long stroke: about a dozen a second).
void groundSound(Ground g, float gain) {
    static std::map<Ground, uint64_t> last;
    const uint64_t now = nowMs();
    if (now - last[g] < 75) return;
    last[g] = now;
    switch (g) {
    case Ground::Water: playGame("gamesfx/ships/shipsink.wav", gain * 0.55f, 40, 360, Synth::Splash); break;  // (the splash it starts with)
    case Ground::Forest: {
        static const char* const kTrees[] = {"gamesfx/misc/tree1.wav", "gamesfx/misc/tree2.wav", "gamesfx/misc/tree3.wav", "gamesfx/misc/tree4.wav"};
        playGame(kTrees[size_t(rand01() * 3.99f)], gain * 0.8f, 0, 0, Synth::Crunch);
        break;
    }
    case Ground::Rock: playGame("gamesfx/misc/punch.wav", gain * 0.5f, 0, 0, Synth::Crunch); break;
    case Ground::Wall: playGame("gamesfx/misc/constrct.wav", gain * 0.6f, 0, 280, Synth::Crunch); break;  // (its first hammer blow)
    case Ground::Coast: playSynth(Synth::Swish, gain); break;
    case Ground::Land: playSynth(Synth::Crunch, gain * 0.7f); break;
    case Ground::None: break;
    }
}

// --- particles --------------------------------------------------------------------------------------------------------

struct TileArt {
    draw::Bitmap bmp;
};

struct Particle {
    float x = 0, y = 0;    // map pixels
    float vx = 0, vy = 0;  // screen pixels a second (an edit looks the same at each zoom)
    float gravity = 0, life = 1, age = 0;
    float size = 1;        // shard: its side in tile pixels; dust: its side in screen pixels
    float grow = 0;        // dust: screen pixels a second
    float angle = 0, spin = 0;
    std::shared_ptr<TileArt> art;  // a shard of this tile's pixels; null: dust
    int sx = 0, sy = 0;            // the shard's place in the tile
    draw::Color color = 0;
};

constexpr size_t kMaxParticles = 400, kMaxShards = 160;
constexpr uint64_t kShakeMs = 160;

void step(std::vector<Particle>& ps, float dt) {
    for (Particle& p : ps) {
        p.age += dt;
        p.vy += p.gravity * dt;
        p.vx *= 1 - 1.5f * dt;
        p.angle += p.spin * dt;
        p.size += p.grow * dt;
    }
    std::erase_if(ps, [](const Particle& p) { return p.age >= p.life; });
}

float fadeOf(const Particle& p) { return std::clamp((p.life - p.age) / (p.life * 0.35f), 0.0f, 1.0f); }

std::set<EditEffects::State*>& liveEffects() {
    static std::set<EditEffects::State*> s;
    return s;
}

}  // namespace

bool immersiveUnlocked() { return gUnlockedNow >= 0 ? gUnlockedNow != 0 : app().number(kUnlockedKey, 0) != 0; }
bool immersiveOn() { return immersiveUnlocked() && (gOnNow >= 0 ? gOnNow != 0 : app().number(kOnKey, 0) != 0); }

void setImmersiveOn(bool on) {
    gOnNow = on;
    app().setNumber(kOnKey, on);
}

void forceImmersive() { gUnlockedNow = 1, gOnNow = 1; }

// ---------------------------------------------------------------------------------------------------------------------
// The map's feedback

struct EditEffects::State {
    pfe::EditWatch watch;
    std::vector<Particle> particles;
    std::map<std::pair<const void*, int>, std::shared_ptr<TileArt>> tiles;  // (art, megatile)
    uint64_t shakeStart = 0, lastFrame = 0, lastVoice = 0, lastThud = 0, lastPuff = 0;
    float shakeAmp = 0, scale = 1;  // (scale: the last frame's, screen pixels a map pixel)
    size_t shards = 0;

    std::shared_ptr<TileArt> tileArt(pf_tileset_art* art, uint16_t tile) {
        if (!art) return nullptr;
        const int mega = pf_tileset_art_megatile_for(art, tile);
        if (mega < 0) return nullptr;
        const auto key = std::make_pair(static_cast<const void*>(art), mega);
        if (auto it = tiles.find(key); it != tiles.end()) return it->second;
        if (tiles.size() > 512) tiles.clear();  // (a long session over every tileset: start over)
        auto t = std::make_shared<TileArt>();
        t->bmp.resize(32, 32);
        if (pf_tileset_art_draw(art, mega, t->bmp.pixels(), 32) != PF_OK) return nullptr;
        t->bmp.opaque = true;
        t->bmp.changed();
        return tiles[key] = t;
    }

    // `n` shards of the tile at tile (tx, ty), flying the way its ground moves.
    void shards_(pf_tileset_art* art, int tx, int ty, uint16_t tile, Ground g, int n) {
        std::shared_ptr<TileArt> t = tileArt(art, tile);
        if (!t) return;
        for (int i = 0; i < n && particles.size() < kMaxParticles && shards < kMaxShards; ++i) {
            Particle p;
            p.art = t;
            p.size = float(4 + int(rand01() * 5));  // 4 to 8 of the tile's pixels across
            p.sx = int(rand01() * (32 - p.size)), p.sy = int(rand01() * (32 - p.size));
            p.x = float(tx * 32 + p.sx) + p.size / 2, p.y = float(ty * 32 + p.sy) + p.size / 2;
            const float a = 6.2831853f * rand01();
            float speed = 40 + 70 * rand01(), up = 50 + 80 * rand01();  // (low: a hop, not a fountain)
            p.gravity = 600, p.life = 0.4f + 0.3f * rand01();
            switch (g) {
            case Ground::Water: up *= 1.4f; break;  // (higher)
            case Ground::Forest:
            case Ground::Land: speed *= 0.6f, up *= 0.5f, p.gravity = 200, p.life += 0.25f; break;  // (leaves and turf drift down)
            case Ground::Rock:
            case Ground::Wall: speed *= 1.6f, up *= 0.8f, p.life *= 0.6f; break;  // (chips: fast and short)
            default: break;
            }
            p.vx = std::cos(a) * speed, p.vy = std::sin(a) * speed * 0.5f - up;
            p.angle = 6.2831853f * rand01(), p.spin = (2 + 12 * rand01()) * (rand01() < 0.5f ? -1.0f : 1.0f);
            particles.push_back(std::move(p));
            ++shards;
        }
    }

    // Dust round a point (map pixels): a ring that rises and spreads (a unit's landing), or a cloud (a puff).
    void dust(float x, float y, float radius, int n, bool cloud) {
        for (int i = 0; i < n && particles.size() < kMaxParticles; ++i) {
            Particle p;
            const float a = 6.2831853f * (float(i) + rand01() * 0.6f) / float(n);
            p.x = x + std::cos(a) * radius * (cloud ? rand01() : 1.0f), p.y = y + std::sin(a) * radius * 0.5f * (cloud ? rand01() : 1.0f);
            const float speed = cloud ? 15 + 25 * rand01() : 35 + 30 * rand01();
            p.vx = std::cos(a) * speed, p.vy = std::sin(a) * speed * 0.4f - (cloud ? 25 + 20 * rand01() : 8);
            p.gravity = cloud ? -10 : 40;
            p.life = cloud ? 0.55f + 0.3f * rand01() : 0.35f + 0.15f * rand01();
            p.size = cloud ? 5 + 4 * rand01() : 3 + 2 * rand01();
            p.grow = cloud ? 14 : 6;
            const int shade = cloud ? 150 + int(rand01() * 50) : 130 + int(rand01() * 40);
            p.color = cloud ? draw::rgb(shade, shade, shade) : draw::rgb(shade, shade - 14, shade - 34);  // (smoke grey; earth brown)
            particles.push_back(std::move(p));
        }
    }
};

EditEffects::EditEffects() : s_(std::make_unique<State>()) { liveEffects().insert(s_.get()); }
EditEffects::~EditEffects() { liveEffects().erase(s_.get()); }

void EditEffects::forget() {
    s_->watch.forget();
    s_->particles.clear();
    s_->shards = 0;
    s_->shakeStart = 0, s_->shakeAmp = 0;
}

void EditEffects::look(Document* doc) {
    State& s = *s_;
    if (!immersiveOn() || !doc || !doc->ed) return forget();
    Editor& ed = *doc->ed;
    // (A stroke is heard as it goes: each frame's part of it.)
    const pfe::EditChanges c = s.watch.look(doc, doc->map, ed.revision(), ed.load_mark());
    if (c.empty()) return;
    const uint64_t now = nowMs();
    pf_tileset_art* art = app().art();

    if (!c.tiles.empty()) {
        // Spread over the tiles, fewer from each when there are many: about 60 tiles throw.
        const size_t every = std::max<size_t>(1, c.tiles.size() / 60);
        const int per = c.tiles.size() <= 24 ? 2 : 1;
        for (size_t i = size_t(rand01() * float(every)); i < c.tiles.size(); i += every) {
            const pfe::EditChanges::Tile& t = c.tiles[i];
            s.shards_(art, t.x, t.y, t.tile, t.ground, per);
        }
        // Louder for more tiles, never loud.
        const float gain = std::clamp(0.45f + 0.1f * std::log2(float(c.tiles.size())), 0.45f, 0.9f);
        groundSound(c.ground, gain);
        // A very large edit (a big brush, a fill): the view rumbles a little, at most each 0.25 s.
        if (c.tiles.size() >= 80 && now - s.shakeStart >= 250) s.shakeStart = now, s.shakeAmp = std::clamp(std::sqrt(float(c.tiles.size())) / 18, 0.5f, 1.2f);
    }

    int placed = 0, buildings = 0, voiced = -1;
    for (const pf_unit& u : c.placed) {
        if (++placed > 16) break;  // (a paste of a hundred: the first sixteen show it)
        int w = 1, h = 1;
        pf_map_unit_footprint(doc->map, u.type, &w, &h);
        const bool building = pf_unit_category(u.type) == PF_CATEGORY_BUILDING;
        buildings += building;
        s.dust(float(u.x * 32) + w * 16.0f, float((u.y + h) * 32) - 4, w * 14.0f, building ? 14 : 8, false);
        if (voiced < 0) voiced = u.type;
    }
    if (placed) {
        if (now - s.lastThud >= 60) playGame("gamesfx/misc/thunk.wav", buildings ? 0.8f : 0.6f, 0, 0, Synth::Crunch), s.lastThud = now;
        if (buildings) s.shakeStart = now, s.shakeAmp = 1;
        // The first unit's ready line, once in 0.6 s (a row says it once). With View > Unit Sounds on, the view has
        // already said it.
        if (voiced >= 0 && now - s.lastVoice >= 600 && !app().number("View/UnitSounds", 0)) {
            if (!soundsSilent()) playGameSound(unitSoundPath(voiced, PF_SOUND_READY), 0.8f);
            s.lastVoice = now;
        }
    }
    int puffs = 0;
    for (const pf_unit& u : c.removed) {
        if (++puffs > 16) break;
        int w = 1, h = 1;
        pf_map_unit_footprint(doc->map, u.type, &w, &h);
        s.dust(float(u.x * 32) + w * 16.0f, float(u.y * 32) + h * 16.0f, std::max(w, h) * 10.0f, 6 + 3 * std::min(w * h, 4), true);
    }
    if (puffs && now - s.lastPuff >= 80) playSynth(Synth::Poof, 0.7f), s.lastPuff = now;
}

draw::Point EditEffects::shake() const {
    const State& s = *s_;
    const uint64_t gone = nowMs() - s.shakeStart;
    if (!s.shakeStart || gone >= kShakeMs) return {};
    const float k = 1 - float(gone) / kShakeMs, amp = 2.5f * s.shakeAmp * k * std::max(1.0f, kit::px(100) / 100.0f);
    return {int(std::lround(amp * 0.4f * std::cos(float(gone) * 0.17f))), int(std::lround(amp * std::sin(float(gone) * 0.21f)))};
}

bool EditEffects::busy() const { return !s_->particles.empty() || (s_->shakeStart && nowMs() - s_->shakeStart < kShakeMs); }

void EditEffects::draw(draw::Canvas& c, float ox, float oy, float scale) {
    State& s = *s_;
    const uint64_t now = nowMs();
    const float dt = s.lastFrame ? std::clamp(float(now - s.lastFrame) / 1000.0f, 0.0f, 0.05f) : 0.0f;
    s.lastFrame = now, s.scale = scale;
    step(s.particles, dt);
    for (Particle& p : s.particles) {
        p.x += p.vx * dt / scale, p.y += p.vy * dt / scale;  // (screen speeds: the same at each zoom)
    }
    s.shards = size_t(std::count_if(s.particles.begin(), s.particles.end(), [](const Particle& p) { return p.art != nullptr; }));
    for (const Particle& p : s.particles) {
        const float fade = fadeOf(p);
        const float x = ox + p.x * scale, y = oy + p.y * scale;
        if (p.art) {
            // The tile's pixels, at least one screen pixel each, turned, shrinking as they fade.
            const float side = p.size * std::max(scale, 1.0f) * (0.6f + 0.4f * fade) / 2;
            const float ca = std::cos(p.angle) * side, sa = std::sin(p.angle) * side;
            const draw::Canvas::PointF pts[4] = {{x - ca + sa, y - sa - ca}, {x + ca + sa, y + sa - ca}, {x + ca - sa, y + sa + ca}, {x - ca - sa, y - sa + ca}};
            const float u0 = float(p.sx) / 32, v0 = float(p.sy) / 32, u1 = (float(p.sx) + p.size) / 32, v1 = (float(p.sy) + p.size) / 32;
            const draw::Canvas::PointF uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
            c.bitmapQuad(p.art->bmp, pts, uv, uint8_t(255 * std::min(1.0f, fade * 1.5f)));
        } else {
            const float h = p.size * std::max(1.0f, kit::px(100) / 100.0f) / 2;
            c.fill({int(x - h), int(y - h), int(x + h), int(y + h)}, p.color, uint8_t(120 * fade));
        }
    }
}

void advanceImmersive(int ms) {
    for (int t = 0; t < ms; t += 16)
        for (EditEffects::State* s : liveEffects()) {
            step(s->particles, 0.016f);
            for (Particle& p : s->particles) p.x += p.vx * 0.016f / s->scale, p.y += p.vy * 0.016f / s->scale;
        }
    gSkewMs += uint64_t(std::max(ms, 0));
    for (EditEffects::State* s : liveEffects()) s->lastFrame = nowMs();
}

// ---------------------------------------------------------------------------------------------------------------------
// The About window's logo

struct AboutLogo::State {
    uint64_t popStart = 0, unlockedAt = 0, last = 0;
    std::vector<Particle> bits;
};

namespace {
constexpr uint64_t kPopMs = 420, kMessageMs = 2000;

draw::Rect logoBox(const draw::View& v) {
    const int side = std::min(v.height(), kit::px(48));
    return {0, (v.height() - side) / 2, side, (v.height() - side) / 2 + side};
}

// The app icon, the pixel-art scroll: of its two pictures the one that a whole-number enlargement makes the largest
// in `side` pixels (the 32 px one on a tie), as tools/make_app_icon.py picks them for the icon files.
draw::Bitmap& appIcon(int side) {
    static draw::Bitmap small = [] {
        draw::Bitmap b(16, 16);
        std::copy(std::begin(kAppIcon16), std::end(kAppIcon16), b.pixels());
        return b;
    }();
    static draw::Bitmap large = [] {
        draw::Bitmap b(32, 32);
        std::copy(std::begin(kAppIcon32), std::end(kAppIcon32), b.pixels());
        return b;
    }();
    return (side / 16) * 16 > std::max(side / 32, 1) * 32 ? small : large;
}

// The icon's place in `box`: a whole-number enlargement, centered on the box's bottom edge.
int appIconSide(int side) {
    const draw::Bitmap& b = appIcon(side);
    return b.width() * std::max(1, side / b.width());
}
}  // namespace

AboutLogo::AboutLogo() : s_(std::make_unique<State>()) {}
AboutLogo::~AboutLogo() {
    if (timer_ && host()) host()->cancelTimer(timer_);
}

draw::Cursor AboutLogo::cursor(draw::Point) { return draw::Cursor::Arrow; }

bool AboutLogo::mouse(const draw::MouseEvent& e) {
    if (e.kind != draw::MouseKind::Down || e.button != 0) return false;
    const draw::Rect r = logoBox(*this);
    if (e.pt.x < r.left || e.pt.x >= r.right + kit::px(150) || e.pt.y < r.top || e.pt.y >= r.bottom) return false;
    click();
    return true;
}

void AboutLogo::click() {
    if (immersiveUnlocked()) return;  // (only while it is locked)
    if (++gLogoClicks < kUnlockClicks) return;
    gUnlockedNow = 1;
    app().setNumber(kUnlockedKey, 1);
    setImmersiveOn(true);
    const uint64_t now = nowMs();
    s_->popStart = s_->unlockedAt = now, s_->last = now;
    // Bits of the logo fly out.
    const draw::Rect box = logoBox(*this);
    const draw::Bitmap& icon = appIcon(box.width());
    for (int i = 0; i < 28; ++i) {
        Particle p;
        const float a = 6.2831853f * rand01();
        const float speed = 90 + 160 * rand01();
        p.x = float(box.left + box.right) / 2 + std::cos(a) * box.width() * 0.3f, p.y = float(box.top + box.bottom) / 2 + std::sin(a) * box.height() * 0.3f;
        p.vx = std::cos(a) * speed, p.vy = std::sin(a) * speed * 0.6f - 80;
        p.gravity = 380, p.life = 0.7f + 0.4f * rand01(), p.size = float(kit::px(3 + int(rand01() * 3)));
        p.angle = 0;
        p.color = kit::theme().accentBright;
        if (i % 2) {  // (half its own colors, half the accent's sparks)
            const uint32_t px = icon.pixels()[size_t(int(rand01() * float(icon.height() - 1))) * size_t(icon.width()) +
                                              size_t(int(rand01() * float(icon.width() - 1)))];
            if (px >> 24) p.color = draw::rgb(int(px & 255), int(px >> 8 & 255), int(px >> 16 & 255));
        }
        s_->bits.push_back(p);
    }
    if (!soundsSilent() && !playGameSound("sfx/rank.wav", 0.8f)) playSynth(Synth::Chime, 0.8f);
    tick();
}

void AboutLogo::tick() {
    timer_ = 0;
    invalidate();
    const uint64_t now = nowMs();
    if (now - s_->unlockedAt < kMessageMs + 50 && host()) timer_ = host()->timer(16, [this] { tick(); });
}

void AboutLogo::paint(draw::Canvas& c) {
    const kit::Theme& t = kit::theme();
    const uint64_t now = nowMs();
    const float dt = s_->last ? std::clamp(float(now - s_->last) / 1000.0f, 0.0f, 0.05f) : 0.0f;
    s_->last = now;
    // The squash: flatter and wider, then a spring back up that settles (about its feet).
    float a = 0;
    if (s_->popStart && now - s_->popStart < kPopMs) {
        const float ms = float(now - s_->popStart);
        a = 0.38f * std::exp(-ms / 95.0f) * std::cos(ms * 6.2831853f / 210.0f);
    }
    const draw::Rect box = logoBox(*this);
    const int side = appIconSide(box.width()), pad = (box.height() - side) / 2;
    const int w = int(float(side) * (1 + a * 0.6f)), h = int(float(side) * (1 - a));
    const draw::Rect icon{box.left + (box.width() - w) / 2, box.bottom - pad - h, box.left + (box.width() - w) / 2 + w, box.bottom - pad};
    draw::Bitmap& art = appIcon(box.width());
    c.nearest(true);  // (pixel art: this canvas filters a bitmap whatever `smooth` says)
    c.bitmap(art, {0, 0, art.width(), art.height()}, icon, false);
    c.nearest(false);
    const draw::Font before = c.setFont(c.font({draw::Face::Ui, kit::px(22), true}));
    const draw::Rect title{box.right + kit::px(10), 0, width(), height()};
    c.text(title, L"PUDForge", t.text, draw::kLeft | draw::kMiddle);
    const int titleW = c.measure(L"PUDForge");
    c.setFont(before);
    if (s_->unlockedAt && now - s_->unlockedAt < kMessageMs)
        c.text({title.left + titleW + kit::px(16), 0, width(), height()}, L"Immersive mode unlocked", t.good, draw::kLeft | draw::kMiddle);
    step(s_->bits, dt);
    for (Particle& p : s_->bits) {
        p.x += p.vx * dt, p.y += p.vy * dt;
        const float hs = p.size / 2;
        c.fill({int(p.x - hs), int(p.y - hs), int(p.x + hs), int(p.y + hs)}, p.color, uint8_t(255 * fadeOf(p)));
    }
}

}  // namespace pfapp
