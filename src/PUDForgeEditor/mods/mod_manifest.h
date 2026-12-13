#pragma once

// mod.json, the manifest inside every .w2mod (RuneFoundry's ModManifest).
//
// A mod from any earlier release must load: every change to the shape is handled in upgrade(), never by refusing
// what an earlier release wrote. One from a newer release is refused by validate(), with "Update PUDForge", because
// JSON drops the fields a reader does not know and a mod read that way is only partly there. The text written is
// what RuneFoundry 0.6.5 writes, key for key, "TotalSize" included (.NET wrote the computed property because nothing
// told it not to, and RuneFoundry 0.6.x expects to find it), plus "writtenBy".

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "mods/scenario_rules.h"

namespace pfe::mods {

struct ModFileEntry {
    std::string path;    // relative to x86/Data, forward slashes
    std::string sha256;  // lowercase hex of the payload
    long long size = 0;
    bool isNew = false;  // not in a stock install: removing the mod deletes it rather than restoring it
    std::optional<std::string> baseSha256;  // the stock file's hash, when known (a drift warning)
};

struct ModManifest {
    static constexpr int kCurrentSchema = 1;

    int schema = kCurrentSchema;
    std::string id;
    std::string name;
    std::string version = "1.0.0";
    std::string author;
    std::string description;
    std::string website;
    std::string createdUtc;      // as .NET writes a UTC DateTime: "2026-09-23T18:00:38Z", "...:38.123Z"
    std::string builtAgainst;    // a free note on the game the mod was made against
    std::string builtWith;       // the format release that packaged it; empty: 0.6.2 or earlier
    std::string writtenByField;  // "PUDForge 0.1.95"; empty in RuneFoundry's mods
    std::vector<ModFileEntry> files;
    SlotNumbers objectives;      // campaign slot -> the game's objective id (0x0100: destroy every enemy)
    SlotNumbers thresholds;      // campaign slot -> threshold word for a counter objective
    SlotRules scenarios;         // campaign slot -> the author's own rules
    int scenarioVersion = ScenarioRules::kVersion;

    long long totalSize() const;
    // Packaged by a release older than this build's formats.
    bool isFromOlderRelease() const;

    // Every problem a loader must see before it writes a file, all at once so the user fixes them in one pass.
    std::vector<std::string> validate() const { return check(true); }
    // Only what the author controls (identity, paths): the hashes and sizes are the build's to fill in, so checking
    // them before a build fails every time.
    std::vector<std::string> validateMetadata() const { return check(false); }

    std::string toJson() const;

    // Reads a manifest of any release, upgraded. False with `error` when the text is not a manifest.
    static bool fromJson(std::string_view text, ModManifest& out, std::string& error);

    // In place: what older releases got wrong or left out. Each step is harmless on a manifest that never needed it.
    void upgrade();

  private:
    std::vector<std::string> check(bool includePayload) const;
};

// The current UTC time as .NET writes a DateTime of kind Utc: seconds, then up to seven digits of fraction with the
// trailing zeros dropped, then Z.
std::string utcNowStamp();
std::string utcStamp(long long unixSeconds, int tenthsOfMicroseconds);

}  // namespace pfe::mods
