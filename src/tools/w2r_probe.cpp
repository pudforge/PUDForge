// w2r_probe: reads the running Warcraft II Remastered and prints what PUDForge's campaign rules depend on, so the
// addresses in PUDForgeCore/overrides/w2r_addresses.cpp can be checked again against a new game build (RuneFoundry's
// Probe, its read-only commands; docs/MOD_PROJECTS.md 3.10). A developer tool, not shipped. It never writes: the
// process is opened with read rights only, and its GameProcess refuses every write.
//
//   w2r_probe missions   the objective and target tables in memory beside the executable's own, slot by slot
//   w2r_probe counters   every counter of the catalogue, for every player that has any
//   w2r_probe rule       the mission's state: game state, slot, objective, the victory pointer and what it points at

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "mods/game_memory.h"
#include "mods/hashing.h"
#include "mods/scenario_engine.h"
#include "pudforge/pudforge.h"

#ifdef _MSC_VER
#pragma comment(lib, "psapi.lib")
#endif

namespace mods = pfe::mods;

namespace {

class ReadOnlyProcess : public mods::GameProcess {
public:
    ReadOnlyProcess(HANDLE h, int64_t slide) : h_(h), slide_(slide) {}
    ~ReadOnlyProcess() override { CloseHandle(h_); }
    bool read(uint32_t a, void* out, size_t n) override { return readAbsolute(uint64_t(int64_t(a) + slide_), out, n); }
    bool readAbsolute(uint64_t a, void* out, size_t n) override {
        SIZE_T got = 0;
        return a && ReadProcessMemory(h_, reinterpret_cast<LPCVOID>(static_cast<uintptr_t>(a)), out, n, &got) && got == n;
    }
    bool write(uint32_t, const void*, size_t) override { return false; }
    int64_t slide() const override { return slide_; }
    bool running() override {
        DWORD code = 0;
        return GetExitCodeProcess(h_, &code) && code == STILL_ACTIVE;
    }

private:
    HANDLE h_;
    int64_t slide_;
};

std::unique_ptr<ReadOnlyProcess> openGame(std::wstring& exe) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    DWORD pid = 0;
    for (BOOL more = Process32FirstW(snap, &e); more && !pid; more = Process32NextW(snap, &e))
        if (_wcsicmp(e.szExeFile, L"Warcraft II.exe") == 0) pid = e.th32ProcessID;
    CloseHandle(snap);
    if (!pid) return nullptr;
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!h) return nullptr;
    HMODULE module = nullptr;
    DWORD needed = 0;
    MODULEINFO mi{};
    if (!EnumProcessModules(h, &module, sizeof module, &needed) || !GetModuleInformation(h, module, &mi, sizeof mi)) {
        CloseHandle(h);
        return nullptr;
    }
    wchar_t path[MAX_PATH * 2] = {};
    DWORD n = MAX_PATH * 2;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) exe = path;
    return std::make_unique<ReadOnlyProcess>(h, int64_t(reinterpret_cast<uintptr_t>(mi.lpBaseOfDll)) - 0x00400000);
}

std::string hex(std::optional<uint32_t> v) {
    if (!v) return "(unreadable)";
    char b[16];
    std::snprintf(b, sizeof b, "0x%08X", *v);
    return b;
}

int missions(mods::GameProcess& p, const std::vector<uint8_t>& exe) {
    std::vector<uint16_t> objectives(PF_W2R_EXE_SLOTS), thresholds(PF_W2R_EXE_SLOTS);
    char error[256] = {};
    if (pf_w2r_exe_objectives(exe.data(), exe.size(), objectives.data(), error, sizeof error) != PF_OK ||
        pf_w2r_exe_thresholds(exe.data(), exe.size(), thresholds.data(), error, sizeof error) != PF_OK) {
        std::printf("cannot read the executable's tables: %s\n", error);
        return 1;
    }
    const uint32_t ot = uint32_t(pf_w2r_address("ObjectiveTable")), tt = uint32_t(pf_w2r_address("ThresholdTable"));
    std::printf("slot  mission                          objective (file/memory)   target (file/memory)\n");
    for (int s = 0; s < PF_W2R_EXE_SLOTS; ++s) {
        uint16_t o = 0, t = 0;
        const bool ro = p.read(ot + uint32_t(s) * 2, &o, 2), rt = p.read(tt + uint32_t(s) * 2, &t, 2);
        std::printf("%4d  %-32s 0x%04X / %-8s           0x%04X / %s%s\n", s, mods::slotName(s).c_str(), objectives[size_t(s)],
                    ro ? hex(o).c_str() + 6 : "?", thresholds[size_t(s)], rt ? hex(t).c_str() + 6 : "?",
                    (ro && o != objectives[size_t(s)]) || (rt && t != thresholds[size_t(s)]) ? "   CHANGED" : "");
    }
    return 0;
}

int counters(mods::GameProcess& p) {
    mods::LiveSnapshot live(p);
    for (const mods::Counter& c : mods::counterCatalog()) {
        std::string line;
        for (int player = 0; player < 16; ++player) {
            const auto v = live.counter(c.total, player);
            if (v && *v) line += "  P" + std::to_string(player + 1) + "=" + std::to_string(*v);
            if (!v) line += "  P" + std::to_string(player + 1) + "=?";
        }
        std::printf("%-12s %-60s%s\n", c.name.c_str(), c.label.c_str(), line.c_str());
    }
    for (const mods::Counter& r : mods::resourceCatalog()) {
        const auto v = live.resource(r.total, 0);
        std::printf("%-12s player 1: %s\n", r.name.c_str(), v ? std::to_string(*v).c_str() : "?");
    }
    return 0;
}

int rule(mods::GameProcess& p) {
    mods::LiveSnapshot live(p);
    const mods::GameAddresses& a = mods::gameAddresses();
    const auto w16 = [](std::optional<uint16_t> v) { return v ? std::to_string(*v) : std::string("?"); };
    std::printf("game state      %s (3: a mission is played)\n", w16(live.gameState()).c_str());
    std::printf("mission slot    %s (%s)\n", w16(live.missionSlot()).c_str(), live.missionSlot() ? mods::slotName(*live.missionSlot()).c_str() : "?");
    std::printf("campaign        %s, custom game %s, resolved %s\n", live.isCampaign() ? (*live.isCampaign() ? "yes" : "no") : "?",
                live.isCustomGame() ? (*live.isCustomGame() ? "yes" : "no") : "?", live.isResolved() ? (*live.isResolved() ? "yes" : "no") : "?");
    std::printf("objective       %s (inert: %u)\n", w16(live.objectiveState()).c_str(), unsigned(a.inertObjective));
    const auto v = live.victoryFunction();
    const char* what = !v ? "" : *v == a.inertTerminal ? " (the inert check)" : *v == a.winTerminal ? " (WIN)" : *v == a.loseTerminal ? " (LOSE)"
                     : *v >= a.conditionsLow && *v < a.conditionsHigh ? " (a condition function)" : " (outside the condition functions)";
    std::printf("victory pointer %s%s\n", hex(v).c_str(), what);
    std::printf("map loaded      %s\n", live.mapLoaded() ? (*live.mapLoaded() ? "yes" : "no") : "?");
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    const std::wstring cmd = argc > 1 ? argv[1] : L"";
    if (cmd != L"missions" && cmd != L"counters" && cmd != L"rule") {
        std::printf("usage: w2r_probe missions | counters | rule\n");
        return 2;
    }
    std::wstring exe;
    auto p = openGame(exe);
    if (!p) {
        std::printf("Warcraft II.exe is not running, or cannot be read\n");
        return 1;
    }
    std::ifstream in(exe, std::ios::binary);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto hashes = mods::sha256Files({std::filesystem::path(exe)});
    const std::string sha = hashes.empty() ? std::string() : hashes.begin()->second;
    std::printf("build %s: %s\n\n", sha.c_str(), pf_w2r_build_known(sha.c_str()) ? "known" : "NOT KNOWN: the addresses may be wrong");
    if (cmd == L"missions") return missions(*p, bytes);
    if (cmd == L"counters") return counters(*p);
    return rule(*p);
}
