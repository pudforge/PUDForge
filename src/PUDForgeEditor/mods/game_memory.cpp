#include "mods/game_memory.h"

#include <algorithm>
#include <cctype>
#include <cstring>

#include "pudforge/pudforge.h"

namespace pfe::mods {

// ------------------------------------------------------------------ the buffer process

void BufferProcess::place(uint32_t address, std::vector<uint8_t> bytes, bool absolute) {
    const uint64_t at = absolute ? uint64_t(address) : uint64_t(int64_t(address) + slide_);
    // Inside a region already placed: written into it, so a table can be filled in afterwards.
    auto it = regions_.upper_bound(at);
    if (it != regions_.begin()) {
        --it;
        if (at + bytes.size() <= it->first + it->second.size()) {
            std::copy(bytes.begin(), bytes.end(), it->second.begin() + std::ptrdiff_t(at - it->first));
            return;
        }
    }
    regions_[at] = std::move(bytes);
}

void BufferProcess::putWord(uint32_t address, uint16_t v) { place(address, {uint8_t(v), uint8_t(v >> 8)}); }

void BufferProcess::putDword(uint32_t address, uint32_t v) {
    place(address, {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)});
}

bool BufferProcess::copy(uint64_t at, void* out, size_t size) const {
    // (one region holds the whole read, as one ReadProcessMemory does or fails)
    auto it = regions_.upper_bound(at);
    if (it == regions_.begin()) return false;
    --it;
    if (at + size > it->first + it->second.size()) return false;
    std::memcpy(out, it->second.data() + (at - it->first), size);
    return true;
}

std::vector<uint8_t> BufferProcess::bytesAt(uint32_t address, size_t size) const {
    std::vector<uint8_t> out(size);
    if (!copy(uint64_t(int64_t(address) + slide_), out.data(), size)) out.clear();
    return out;
}

bool BufferProcess::read(uint32_t address, void* out, size_t size) { return !closed && copy(uint64_t(int64_t(address) + slide_), out, size); }

bool BufferProcess::readAbsolute(uint64_t address, void* out, size_t size) { return !closed && address && copy(address, out, size); }

bool BufferProcess::write(uint32_t address, const void* data, size_t size) {
    if (closed || failWrites) return false;
    const uint64_t at = uint64_t(int64_t(address) + slide_);
    auto it = regions_.upper_bound(at);
    if (it == regions_.begin()) return false;
    --it;
    if (at + size > it->first + it->second.size()) return false;
    std::memcpy(it->second.data() + (at - it->first), data, size);
    const auto* b = static_cast<const uint8_t*>(data);
    writes.push_back({address, std::vector<uint8_t>(b, b + size)});
    return true;
}

// ------------------------------------------------------------------ permission

Consent consentFromText(const std::string& value) {
    std::string v;
    for (char ch : value) v += char(std::tolower(static_cast<unsigned char>(ch)));
    return v == "allow" ? Consent::Allow : v == "skip" ? Consent::Skip : Consent::Ask;
}

std::string consentText(Consent consent) { return consent == Consent::Allow ? "allow" : consent == Consent::Skip ? "skip" : ""; }

MemoryPermission memoryPermission(const MemoryWants& wants, const std::string& exeSha256, Consent consent) {
    MemoryPermission p;
    p.wanted = wants.any();
    if (!p.wanted) return p;
    // The build first: an unknown one is refused whatever the answer, and nobody is asked about a risk not taken.
    p.knownBuild = !exeSha256.empty() && pf_w2r_build_known(exeSha256.c_str());
    if (!p.knownBuild) {
        p.why = "PUDForge does not recognize this build of the game, so it does not read or write its memory. The mod's files are "
                "applied; its campaign objectives and rules are not.";
        return p;
    }
    if (consent == Consent::Ask) {
        p.mustAsk = true;
        p.why = "Campaign rules need your permission first.";
        return p;
    }
    if (consent == Consent::Skip) {
        p.why = "You did not allow PUDForge to change the running game, so the mod's campaign objectives and rules are off. Options "
                "> General can ask again.";
        return p;
    }
    p.allowed = true;
    return p;
}

bool MemoryWrites::word(uint32_t address, uint16_t value) {
    if (!allowed_) return ++refused_, false;
    const uint8_t b[2] = {uint8_t(value), uint8_t(value >> 8)};
    return process_.write(address, b, 2);
}

bool MemoryWrites::dword(uint32_t address, uint32_t value) {
    if (!allowed_) return ++refused_, false;
    const uint8_t b[4] = {uint8_t(value), uint8_t(value >> 8), uint8_t(value >> 16), uint8_t(value >> 24)};
    return process_.write(address, b, 4);
}

bool MemoryWrites::codePointer(uint32_t address, uint32_t target) { return dword(address, uint32_t(int64_t(target) + process_.slide())); }

ScenarioEngine::Write engineWrite(MemoryWrites& writes) {
    return [&writes](uint32_t address, uint32_t value) { writes.codePointer(address, value); };
}

ScenarioEngine::Poke enginePoke(MemoryWrites& writes) {
    return [&writes](uint32_t address, uint16_t value) { writes.word(address, value); };
}

// ------------------------------------------------------------------ reading

std::optional<uint8_t> LiveSnapshot::byte(uint32_t a) const {
    uint8_t v = 0;
    if (!p_.read(a, &v, 1)) return std::nullopt;
    return v;
}

std::optional<uint16_t> LiveSnapshot::word(uint32_t a) const {
    uint8_t b[2];
    if (!p_.read(a, b, 2)) return std::nullopt;
    return uint16_t(b[0] | b[1] << 8);
}

std::optional<uint32_t> LiveSnapshot::dword(uint32_t a) const {
    uint8_t b[4];
    if (!p_.read(a, b, 4)) return std::nullopt;
    return uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
}

std::optional<uint16_t> LiveSnapshot::gameState() const { return word(gameAddresses().gameState); }
std::optional<uint16_t> LiveSnapshot::missionSlot() const { return word(gameAddresses().missionSlot); }
std::optional<uint8_t> LiveSnapshot::localPlayer() const { return byte(gameAddresses().localPlayer); }
std::optional<uint16_t> LiveSnapshot::objectiveState() const { return word(gameAddresses().objectiveState); }

std::optional<bool> LiveSnapshot::isCampaign() const {
    const auto mode = byte(gameAddresses().gameMode);
    if (!mode) return std::nullopt;
    return *mode == 1;
}

std::optional<bool> LiveSnapshot::isCustomGame() const {
    const auto custom = byte(gameAddresses().customGame);
    if (!custom) return std::nullopt;
    return *custom != 0;
}

std::optional<bool> LiveSnapshot::isResolved() const {
    const auto flags = dword(gameAddresses().flags);
    if (!flags) return std::nullopt;
    return (*flags & gameAddresses().resolvedBit) != 0;
}

std::optional<uint32_t> LiveSnapshot::victoryFunction() const {
    // A code pointer in memory is the slide higher than the address in the file; everything above speaks in file
    // addresses, the ones the notes record.
    const auto v = dword(gameAddresses().victoryFunction);
    if (!v) return std::nullopt;
    return uint32_t(int64_t(*v) - p_.slide());
}

std::optional<uint16_t> LiveSnapshot::counter(uint32_t array, int player) const {
    if (player < 0 || player >= gameAddresses().playerCount) return std::nullopt;
    return word(array + uint32_t(player) * 2);
}

std::optional<uint32_t> LiveSnapshot::resource(uint32_t array, int player) const {
    if (player < 0 || player >= gameAddresses().playerCount) return std::nullopt;
    return dword(array + uint32_t(player) * 4);
}

std::optional<bool> LiveSnapshot::mapLoaded() const {
    const GameAddresses& a = gameAddresses();
    bool any = false;
    for (int p = 0; p < a.playerCount; p++) {
        const auto units = counter(a.unitsAlive, p), buildings = counter(a.buildingsAlive, p);
        if (!units || !buildings) return std::nullopt;
        any |= *units > 0 || *buildings > 0;
    }
    return any;
}

std::optional<int> LiveSnapshot::unitsOfTypes(const std::vector<uint8_t>& types, std::optional<int> player) const {
    const GameAddresses& a = gameAddresses();
    if (types.empty()) return 0;
    const auto base = dword(a.unitArray), count = dword(a.unitCount);
    if (!base || !count) return std::nullopt;
    if (*base == 0 || *count == 0) return 0;
    if (*count > a.maxUnits) return std::nullopt;
    // The whole array in one read, then the walk in our own memory. The lists, not the array: a freed slot keeps
    // its bytes until reused, so a hero dead an hour ago would still read as alive; the game unlinks the dead from
    // the lists, which is why its own hero rules walk them.
    const size_t span = size_t(*count) * a.unitStride;
    std::vector<uint8_t> records(span);
    if (!p_.readAbsolute(*base, records.data(), span)) return std::nullopt;
    int alive = 0;
    for (int owner = 0; owner < a.playerCount; owner++) {
        if (player && owner != *player) continue;
        auto next = dword(a.unitListHeads + uint32_t(owner) * 4);
        if (!next) return std::nullopt;
        uint32_t hops = 0;
        while (*next != 0 && hops++ < *count) {
            const int64_t offset = int64_t(*next) - int64_t(*base);
            if (offset < 0 || offset + a.unitStride > int64_t(span) || offset % a.unitStride != 0) break;  // not ours: stop, do not guess
            const uint8_t* r = records.data() + offset;
            if (std::find(types.begin(), types.end(), r[a.unitTypeOffset]) != types.end() && r[a.unitOwnerOffset] == owner &&
                (r[a.unitStateOffset] & a.unitDyingMask) == 0)
                alive++;
            const uint8_t* n = r + a.unitNextOffset;
            next = uint32_t(n[0]) | uint32_t(n[1]) << 8 | uint32_t(n[2]) << 16 | uint32_t(n[3]) << 24;
        }
    }
    return alive;
}

// ------------------------------------------------------------------ the campaign tables

namespace {

bool writeTable(MemoryWrites& writes, GameProcess& process, const char* what, uint32_t address, const std::vector<uint16_t>& onDisk,
                const std::map<int, int>& wanted, TablesResult& result) {
    if (wanted.empty()) return true;
    std::vector<uint8_t> memory(onDisk.size() * 2);
    if (!process.read(address, memory.data(), memory.size())) {
        result.message = std::string("Could not read the game's ") + what + " table.";
        return false;
    }
    for (size_t i = 0; i < onDisk.size(); i++)
        if (uint16_t(memory[i * 2] | memory[i * 2 + 1] << 8) != onDisk[i]) {
            result.message = std::string("The game's ") + what + " table does not match its own file, so it was left alone.";
            return false;
        }
    for (const auto& [slot, value] : wanted) {
        if (slot < 0 || slot >= int(onDisk.size()) || onDisk[size_t(slot)] == uint16_t(value)) continue;
        const uint32_t at = address + uint32_t(slot) * 2;
        if (!writes.word(at, uint16_t(value))) {
            result.message = std::string("Could not set the ") + what + " for slot " + std::to_string(slot) + ".";
            return false;
        }
        uint8_t back[2] = {0, 0};
        if (!process.read(at, back, 2) || uint16_t(back[0] | back[1] << 8) != uint16_t(value)) {
            result.message = std::string("The ") + what + " for slot " + std::to_string(slot) + " did not stick.";
            return false;
        }
        result.changed++;
    }
    return true;
}

}  // namespace

TablesResult applyCampaignTables(MemoryWrites& writes, GameProcess& process, const std::vector<uint8_t>& exe, const MemoryWants& wants) {
    TablesResult result;
    if (wants.objectives.empty() && wants.thresholds.empty()) return result.applied = true, result;
    if (!writes.allowed()) {
        result.message = "PUDForge is not allowed to change the running game.";
        return result;
    }
    std::vector<uint16_t> objectives(PF_W2R_EXE_SLOTS), thresholds(PF_W2R_EXE_SLOTS);
    char error[256] = {};
    if (pf_w2r_exe_objectives(exe.data(), exe.size(), objectives.data(), error, sizeof error) != PF_OK ||
        pf_w2r_exe_thresholds(exe.data(), exe.size(), thresholds.data(), error, sizeof error) != PF_OK) {
        result.message = std::string("Could not read the game's campaign tables: ") + error;
        return result;
    }
    const uint32_t objectiveTable = uint32_t(pf_w2r_address("ObjectiveTable")), thresholdTable = uint32_t(pf_w2r_address("ThresholdTable"));
    if (!writeTable(writes, process, "victory condition", objectiveTable, objectives, wants.objectives, result)) return result;
    if (!writeTable(writes, process, "target", thresholdTable, thresholds, wants.thresholds, result)) return result;
    result.applied = true;
    if (result.changed) result.message = "Set " + std::to_string(result.changed) + (result.changed == 1 ? " campaign value" : " campaign values") + " for this session.";
    return result;
}

}  // namespace pfe::mods
