#pragma once
// The game's own voices, played over an edit: a Knight placed says "Your command?".
//
// Not information (the status bar already said what landed) but the editor sounding like the game the map is for, so
// it is off unless asked for (View/UnitSounds) and nothing depends on it happening. The core names the file
// (pf_unit_sound_path); this reads it out of the archives and hands it to SDL.

#include <string>
#include <vector>

namespace pfapp {

// Plays what `type` is heard doing (kind: pf_sound_kind). A new line cuts off the one still sounding: placing a row of
// footmen should sound like the last one placed, not like a queue of every one of them.
void playUnitSound(int type, int kind);

// Immersive mode's sounds (immersive.cpp): short ones over an edit, several at once (each plays to its end beside the
// others), apart from the voice above.
// A file out of the archives from `fromMs`, for at most `forMs` (0: to its end; a cut one fades out), at `gain` and
// `pitch` (1: as recorded). False when the archives do not hold it.
bool playGameSound(const std::string& path, float gain, float pitch = 1, int fromMs = 0, int forMs = 0);
// Samples made in code: mono, -1 to 1, at `rate`.
void playSamples(const std::vector<float>& mono, int rate, float gain);
// The archive path of what `type` is heard doing (kind: pf_sound_kind), one of its lines at random; empty: nothing.
std::string unitSoundPath(int type, int kind);
// The volume of every sound, 0 to 1 (the setting Sound/Volume, 0 to 100 %; Options > Sounds).
float soundVolume();
void setSoundVolume(int percent);
// A whole WAV file's bytes (a mod's music or sound cue, Media's Play), on a stream of its own that the next one or
// stopWav cuts off. False: not a WAV SDL reads, or no audio device.
bool playWavBytes(const std::string& bytes);
void stopWav();
bool wavPlaying();
// Snapshots and tests play nothing.
void setSoundsSilent(bool silent);
bool soundsSilent();

}  // namespace pfapp
