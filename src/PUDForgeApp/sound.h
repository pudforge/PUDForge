#pragma once
// The game's own voices, played over an edit: a Knight placed says "Your command?".
//
// Not information (the status bar already said what landed) but the editor sounding like the game the map is for, so
// it is off unless asked for (View/UnitSounds) and nothing depends on it happening. The core names the file
// (pf_unit_sound_path); this reads it out of the archives and hands it to SDL.

namespace pfapp {

// Plays what `type` is heard doing (kind: pf_sound_kind). A new line cuts off the one still sounding: placing a row of
// footmen should sound like the last one placed, not like a queue of every one of them.
void playUnitSound(int type, int kind);

}  // namespace pfapp
