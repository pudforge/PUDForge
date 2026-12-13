#pragma once

// The running game's memory, window-free (RuneFoundry's GameMemory, LiveSnapshot, RunningGame and
// CampaignRulesConsent): what may be read and written, and the reading and writing over an abstract process, so it is
// tested against a buffer and never against a game (Tests/test_scenario.cpp). PUDForgeApp/mods/game_process_win.cpp
// is the one real process, on Windows. docs/MOD_PROJECTS.md 3.10.
//
// Two locks on every write, both required, neither implied by the other:
// - the exact build: the SHA-256 of x86/Warcraft II.exe is one the core's address table was checked against
//   (pf_w2r_build_known). Comparing memory with the file cannot stand in for it: a moved table reads the same wrong
//   place on both sides and agrees.
// - consent: the player said Allow to PUDForge's own question. RuneFoundry's answer is never taken (rf_settings_import).
// Only a MemoryWrites made by allowMemoryWrites with both writes; every write the watcher makes goes through one.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "mods/scenario_engine.h"

namespace pfe::mods {

// ------------------------------------------------------------------ the process

// A running game, at the executable's own addresses: an implementation adds the slide between where the image was
// linked (0x00400000) and where it loaded.
class GameProcess {
public:
    virtual ~GameProcess() = default;
    // Bytes at an address of the executable; false when the read fails (never read as zero).
    virtual bool read(uint32_t address, void* out, size_t size) = 0;
    // Bytes at an address the game handed out (a heap pointer): no slide.
    virtual bool readAbsolute(uint64_t address, void* out, size_t size) = 0;
    // Writes, with a handle opened for the moment. Only MemoryWrites calls it.
    virtual bool write(uint32_t address, const void* data, size_t size) = 0;
    virtual int64_t slide() const = 0;
    virtual bool running() = 0;
};

// A process made of byte ranges, for tests: reads outside them fail, writes are recorded.
class BufferProcess : public GameProcess {
public:
    explicit BufferProcess(int64_t slide = 0) : slide_(slide) {}
    // Bytes at an executable address (`absolute`: at a heap address).
    void place(uint32_t address, std::vector<uint8_t> bytes, bool absolute = false);
    void putWord(uint32_t address, uint16_t v);
    void putDword(uint32_t address, uint32_t v);
    std::vector<uint8_t> bytesAt(uint32_t address, size_t size) const;  // empty when not all mapped
    bool closed = false;
    bool failWrites = false;
    struct Write {
        uint32_t address;
        std::vector<uint8_t> bytes;
    };
    std::vector<Write> writes;

    bool read(uint32_t address, void* out, size_t size) override;
    bool readAbsolute(uint64_t address, void* out, size_t size) override;
    bool write(uint32_t address, const void* data, size_t size) override;
    int64_t slide() const override { return slide_; }
    bool running() override { return !closed; }

private:
    bool copy(uint64_t at, void* out, size_t size) const;
    std::map<uint64_t, std::vector<uint8_t>> regions_;  // by absolute start
    int64_t slide_;
};

// ------------------------------------------------------------------ may it be written

enum class Consent { Ask, Allow, Skip };
// PUDForge's own setting; "allow", "skip", or empty: ask. RuneFoundry's campaignRulesConsent is not this.
constexpr const char* kConsentSetting = "Mods/CampaignRulesConsent";
Consent consentFromText(const std::string& value);
std::string consentText(Consent consent);  // "allow", "skip", ""

// What a mod wants written: the campaign tables at launch, and the watcher's pointer for its own rules.
struct MemoryWants {
    std::map<int, int> objectives, thresholds;
    std::map<int, ScenarioRules> rules;
    bool any() const { return !objectives.empty() || !thresholds.empty() || !rules.empty(); }
};

// The decision, with the reason when the answer is no (English).
struct MemoryPermission {
    bool wanted = false;   // the mod has anything for the running game
    bool knownBuild = false;
    bool mustAsk = false;  // the consent was never given: ask, then decide again
    bool allowed = false;  // both locks open
    std::string why;
};
MemoryPermission memoryPermission(const MemoryWants& wants, const std::string& exeSha256, Consent consent);

// The only way to write: made from a permission that allows, else every write is refused (and counted).
class MemoryWrites {
public:
    MemoryWrites(GameProcess& process, const MemoryPermission& permission) : process_(process), allowed_(permission.allowed) {}
    bool allowed() const { return allowed_; }
    bool word(uint32_t address, uint16_t value);
    bool dword(uint32_t address, uint32_t value);
    // A pointer to the game's own code, given as its address in the executable.
    bool codePointer(uint32_t address, uint32_t target);
    int refused() const { return refused_; }

private:
    GameProcess& process_;
    bool allowed_;
    int refused_ = 0;
};

// ------------------------------------------------------------------ reading

// The engine's snapshot of a live game: every value read when asked; empty when the read fails.
class LiveSnapshot : public GameSnapshot {
public:
    explicit LiveSnapshot(GameProcess& process) : p_(process) {}
    std::optional<uint16_t> gameState() const override;
    std::optional<uint16_t> missionSlot() const override;
    std::optional<bool> isCampaign() const override;
    std::optional<bool> isCustomGame() const override;
    std::optional<uint8_t> localPlayer() const override;
    std::optional<bool> isResolved() const override;
    std::optional<uint16_t> objectiveState() const override;
    std::optional<uint32_t> victoryFunction() const override;
    std::optional<uint16_t> counter(uint32_t array, int player) const override;
    std::optional<uint32_t> resource(uint32_t array, int player) const override;
    std::optional<bool> mapLoaded() const override;
    std::optional<int> unitsOfTypes(const std::vector<uint8_t>& types, std::optional<int> player) const override;

private:
    std::optional<uint8_t> byte(uint32_t a) const;
    std::optional<uint16_t> word(uint32_t a) const;
    std::optional<uint32_t> dword(uint32_t a) const;
    GameProcess& p_;
};

// ------------------------------------------------------------------ the campaign tables at launch

struct TablesResult {
    bool applied = false;  // nothing wrong (also when nothing needed writing)
    int changed = 0;       // slots written
    std::string message;   // English
};
// One 2-byte write per slot whose wanted value differs from the file's, into the 52-entry objective and threshold
// tables of the loaded image (the game copies them out when a mission loads, so before one does). Each table is
// compared whole with the executable's own bytes first; a table that differs is left alone, since it is not the
// table or something else has changed it. Each write is read back.
TablesResult applyCampaignTables(MemoryWrites& writes, GameProcess& process, const std::vector<uint8_t>& exe, const MemoryWants& wants);

// The watcher's writes for the engine: the pointer and the word, through the gate.
ScenarioEngine::Write engineWrite(MemoryWrites& writes);
ScenarioEngine::Poke enginePoke(MemoryWrites& writes);

}  // namespace pfe::mods
