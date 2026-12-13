#pragma once
// Immersive mode: edits on the map give feedback, so the editor feels like the game the map is for. Painted terrain
// plays a sound by its kind of ground and throws shards of the painted tiles' own pixels; a placed unit thuds and says
// its ready line; a placed building shakes the view a little; a delete puffs. Short and capped, so a long stroke is a
// soft texture rather than a wall of noise.
//
// Off, and hidden: Tools > Options shows it disabled and "Locked" until the 20th click on the About window's logo
// unlocks it (and turns it on). The unlock is kept in the settings.
//
// The edits are found by comparing the map with the copy of the last frame (pfe::EditWatch), so every way of editing is
// heard alike; a map read anew (open, undo, redo) or another tab only takes a new copy. Snapshots and tests play no
// sound (setSoundsSilent).

#include <memory>

#include "app.h"

namespace pfapp {

bool immersiveUnlocked();
bool immersiveOn();
void setImmersiveOn(bool on);
// --immersive (snapshots): unlocked and on for this run, with nothing written.
void forceImmersive();
// --wait (snapshots): every effect on the map `ms` older, as if that time had gone by.
void advanceImmersive(int ms);

// The About window's logo: the program's mark and its name. Its 20th click while Immersive mode is locked unlocks it.
class AboutLogo : public draw::View {
public:
    AboutLogo();
    ~AboutLogo() override;
    void paint(draw::Canvas& c) override;
    bool mouse(const draw::MouseEvent& e) override;
    draw::Cursor cursor(draw::Point) override;
    // The click count and the celebration, without the mouse (a snapshot shows it).
    void click();

private:
    struct State;
    std::unique_ptr<State> s_;
    int timer_ = 0;
    void tick();
};

// The map view's feedback (map_view.cpp holds one).
class EditEffects {
public:
    EditEffects();
    ~EditEffects();
    // Before the frame is drawn: what changed since the last one becomes sounds and particles.
    void look(Document* doc);
    // Where the map is drawn now: the shake's offset in screen pixels (0, 0: still).
    draw::Point shake() const;
    // The particles over the map: map pixel (0, 0) is at (ox, oy) on screen, `scale` screen pixels a map pixel.
    void draw(draw::Canvas& c, float ox, float oy, float scale);
    // Something still moves: the view paints again.
    bool busy() const;
    // Every particle gone and the copy forgotten (another map, the mode turned off).
    void forget();

    struct State;

private:
    std::unique_ptr<State> s_;
};

}  // namespace pfapp
