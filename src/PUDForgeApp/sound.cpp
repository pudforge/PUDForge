#include "sound.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>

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

}  // namespace

void playUnitSound(int type, int kind) {
    if (type < 0 || !app().number("View/UnitSounds", 0) || !app().data.ready()) return;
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
    SDL_PutAudioStreamData(p.stream, c.pcm.data(), int(c.pcm.size()));
}

}  // namespace pfapp
