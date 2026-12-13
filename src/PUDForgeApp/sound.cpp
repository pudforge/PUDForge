#include "sound.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "app.h"

namespace pfapp {
namespace {

// A clip decoded once. Warcraft II's sounds are plain RIFF WAVE, but not all at one rate, so each keeps its format.
struct Clip {
    SDL_AudioSpec spec{};
    std::vector<Uint8> pcm;  // empty: the archives do not hold it (kept too, so a missing one is not looked for again)
};

struct Player {
    std::string folder;  // the game folder the clips came from
    std::map<std::string, Clip> clips;
    // Never destroyed here: SDL_Quit takes every audio stream down with it, and the player outlives main().
    SDL_AudioStream* stream = nullptr;
    bool warned = false;  // "no audio device" is logged once, though each sound tries again (a headset plugged in)
    // Which line a unit answers with, fresh per click: a footman clicked twice answers twice differently, which is why
    // the game gave him six. Wider than any folder is deep, so the core's modulo does the choosing.
    std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<int> pick{0, 1 << 20};
};

Player& player() {
    static Player p;
    return p;
}

const Clip& clip(Player& p, const std::string& path) {
    if (p.folder != app().data.folder()) p.clips.clear(), p.folder = app().data.folder();
    auto it = p.clips.find(path);
    if (it != p.clips.end()) return it->second;
    Clip c;
    const std::vector<uint8_t> bytes = app().data.readFile(path);
    Uint8* buf = nullptr;
    Uint32 len = 0;
    if (!bytes.empty() && SDL_LoadWAV_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true, &c.spec, &buf, &len)) {
        c.pcm.assign(buf, buf + len);
        SDL_free(buf);
    }
    return p.clips.emplace(path, std::move(c)).first->second;
}

bool gSilent = false;

// Immersive mode's mixer: a few streams bound to one device, all in one format, so a sound is a buffer handed to
// whichever is free. Clips are kept converted to that format, which is also what lets one be cut and faded.
constexpr int kMixRate = 22050;
constexpr int kVoices = 8;
const SDL_AudioSpec kMixSpec{SDL_AUDIO_F32, 1, kMixRate};

struct Mixer {
    std::string folder;
    std::map<std::string, std::vector<float>> clips;  // empty: not in the archives
    SDL_AudioDeviceID device = 0;
    SDL_AudioStream* voices[kVoices] = {};
    bool tried = false;
};

Mixer& mixer() {
    static Mixer m;
    return m;
}

bool openMixer(Mixer& m) {
    if (m.device) return true;
    if (m.tried) return false;  // (no device: not asked again each stroke)
    m.tried = true;
    m.device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    if (!m.device) {
        app().log(L"No audio device: Immersive mode is not heard.", 1);
        return false;
    }
    for (SDL_AudioStream*& v : m.voices) {
        v = SDL_CreateAudioStream(&kMixSpec, nullptr);
        if (v) SDL_BindAudioStream(m.device, v);
    }
    return true;
}

const std::vector<float>& mixClip(Mixer& m, const std::string& path) {
    if (m.folder != app().data.folder()) m.clips.clear(), m.folder = app().data.folder();
    auto it = m.clips.find(path);
    if (it != m.clips.end()) return it->second;
    std::vector<float> out;
    const std::vector<uint8_t> bytes = app().data.readFile(path);
    SDL_AudioSpec spec{};
    Uint8* buf = nullptr;
    Uint32 len = 0;
    if (!bytes.empty() && SDL_LoadWAV_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true, &spec, &buf, &len)) {
        Uint8* conv = nullptr;
        int convLen = 0;
        if (SDL_ConvertAudioSamples(&spec, buf, int(len), &kMixSpec, &conv, &convLen)) {
            out.assign(reinterpret_cast<float*>(conv), reinterpret_cast<float*>(conv) + size_t(convLen) / sizeof(float));
            SDL_free(conv);
        }
        SDL_free(buf);
    }
    return m.clips.emplace(path, std::move(out)).first->second;
}

// The free voice, or the one nearest its end.
void mixPlay(Mixer& m, const float* data, size_t count, float gain, float pitch) {
    if (!count || !openMixer(m)) return;
    SDL_AudioStream* best = nullptr;
    int least = 0;
    for (SDL_AudioStream* v : m.voices) {
        if (!v) continue;
        const int queued = SDL_GetAudioStreamQueued(v);
        if (!best || queued < least) best = v, least = queued;
    }
    if (!best) return;
    SDL_ClearAudioStream(best);
    SDL_SetAudioStreamGain(best, gain * soundVolume());
    SDL_SetAudioStreamFrequencyRatio(best, pitch);
    SDL_PutAudioStreamData(best, data, int(count * sizeof(float)));
}

}  // namespace

void setSoundsSilent(bool silent) { gSilent = silent; }

// One volume for every sound (StarDraft's SHL-88), read at each sound so a change in Options applies to the next one.
float soundVolume() { return float(std::clamp(app().number("Sound/Volume", 100), 0, 100)) / 100.0f; }
void setSoundVolume(int percent) { app().setNumber("Sound/Volume", std::clamp(percent, 0, 100)); }
bool soundsSilent() { return gSilent; }

std::string unitSoundPath(int type, int kind) {
    if (type < 0) return {};
    Player& p = player();
    char path[128] = {};
    if (pf_unit_sound_path(type, kind, p.pick(p.rng), path, int(sizeof(path))) <= 0) return {};
    return path;
}

bool playGameSound(const std::string& path, float gain, float pitch, int fromMs, int forMs) {
    if (gSilent || path.empty() || !app().data.ready()) return false;
    Mixer& m = mixer();
    const std::vector<float>& clip = mixClip(m, path);
    if (clip.empty()) return false;
    const size_t from = std::min(clip.size(), size_t(std::max(fromMs, 0)) * kMixRate / 1000);
    size_t count = clip.size() - from;
    if (forMs > 0 && size_t(forMs) * kMixRate / 1000 < count) {
        count = size_t(forMs) * kMixRate / 1000;
        std::vector<float> cut(clip.begin() + std::ptrdiff_t(from), clip.begin() + std::ptrdiff_t(from + count));
        const size_t fade = std::min(count / 2, size_t(kMixRate / 20));  // 50 ms, so the cut is no click
        for (size_t i = 0; i < fade; ++i) cut[count - 1 - i] *= float(i) / float(fade);
        mixPlay(m, cut.data(), cut.size(), gain, pitch);
        return true;
    }
    mixPlay(m, clip.data() + from, count, gain, pitch);
    return true;
}

void playSamples(const std::vector<float>& mono, int rate, float gain) {
    if (gSilent || mono.empty() || rate <= 0) return;
    mixPlay(mixer(), mono.data(), mono.size(), gain, float(rate) / float(kMixRate));
}

void playUnitSound(int type, int kind) {
    if (gSilent || type < 0 || !app().number("View/UnitSounds", 0) || !app().data.ready()) return;
    Player& p = player();
    char path[128] = {};
    if (pf_unit_sound_path(type, kind, p.pick(p.rng), path, int(sizeof(path))) <= 0) return;  // not heard doing this
    const std::string key(path);  // (a named string: GCC takes a reference returned past a temporary argument for a dangling one)
    const Clip& c = clip(p, key);
    if (c.pcm.empty()) return;
    if (!p.stream) {
        // Opened on the first sound rather than at start: most sessions never play one.
        p.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &c.spec, nullptr, nullptr);
        if (!p.stream) {
            if (!p.warned) app().log(L"No audio device: unit sounds are not heard.", 1);
            p.warned = true;
            return;
        }
        SDL_ResumeAudioStreamDevice(p.stream);
    }
    SDL_ClearAudioStream(p.stream);
    SDL_SetAudioStreamFormat(p.stream, &c.spec, nullptr);
    SDL_SetAudioStreamGain(p.stream, soundVolume());
    SDL_PutAudioStreamData(p.stream, c.pcm.data(), int(c.pcm.size()));
}

namespace {
SDL_AudioStream* gWav = nullptr;  // (never destroyed: see Player)
}

bool playWavBytes(const std::string& bytes) {
    stopWav();
    if (gSilent || bytes.empty()) return false;
    SDL_AudioSpec spec{};
    Uint8* buf = nullptr;
    Uint32 len = 0;
    if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(bytes.data(), bytes.size()), true, &spec, &buf, &len)) return false;
    if (!gWav) {
        gWav = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (gWav) SDL_ResumeAudioStreamDevice(gWav);
    }
    const bool ok = gWav && SDL_SetAudioStreamFormat(gWav, &spec, nullptr) && SDL_SetAudioStreamGain(gWav, soundVolume()) &&
                    SDL_PutAudioStreamData(gWav, buf, int(len));
    SDL_free(buf);
    return ok;
}

void stopWav() {
    if (gWav) SDL_ClearAudioStream(gWav);
}

bool wavPlaying() { return gWav && SDL_GetAudioStreamQueued(gWav) > 0; }

}  // namespace pfapp
