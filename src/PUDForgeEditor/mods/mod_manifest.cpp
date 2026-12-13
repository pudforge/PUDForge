#include "mods/mod_manifest.h"

#include <chrono>
#include <cstdio>

#include "mods/format_release.h"
#include "mods/net_json.h"
#include "mods/path_safety.h"

namespace pfe::mods {
namespace {

// A string property: missing keeps the default, null reads as empty (.NET left null, which every use treated as "").
bool stringField(const Json& j, const char* key, std::string& out, std::string& error) {
    switch (readString(j, key, out)) {
    case Field::Null: out.clear(); return true;
    case Field::WrongType: return error = std::string("\"") + key + "\" is not text", false;
    default: return true;
    }
}

bool longField(const Json& j, const char* key, long long& out, std::string& error) {
    switch (readInt(j, key, out)) {
    case Field::Null:
    case Field::WrongType: return error = std::string("\"") + key + "\" is not a whole number", false;
    default: return true;
    }
}

bool intField(const Json& j, const char* key, int& out, std::string& error) {
    long long v = out;
    if (!longField(j, key, v, error)) return false;
    if (v < -2147483648LL || v > 2147483647LL) return error = std::string("\"") + key + "\" is out of range", false;
    out = int(v);
    return true;
}

bool entryFromJson(const Json& j, ModFileEntry& e, std::string& error) {
    if (j.type != Json::Type::Object) return error = "a file entry is not an object", false;
    if (!stringField(j, "path", e.path, error) || !stringField(j, "sha256", e.sha256, error) || !longField(j, "size", e.size, error)) return false;
    switch (readBool(j, "isNew", e.isNew)) {
    case Field::Null:
    case Field::WrongType: return error = "\"isNew\" is not true or false", false;
    default: break;
    }
    std::string base;
    switch (readString(j, "baseSha256", base)) {
    case Field::Ok: e.baseSha256 = base; break;
    case Field::WrongType: return error = "\"baseSha256\" is not text", false;
    default: break;
    }
    return true;
}

bool sameHash(const std::string& a, const std::string& b) { return equalsIgnoreCase(a, b); }

}  // namespace

std::string utcStamp(long long unixSeconds, int ticks) {
    // Days to a civil date (Howard Hinnant's algorithm), so no time zone or C library quirk is involved.
    long long days = unixSeconds / 86400, secs = unixSeconds % 86400;
    if (secs < 0) secs += 86400, --days;
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const long long doe = days - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long d = doy - (153 * mp + 2) / 5 + 1;
    const long long m = mp < 10 ? mp + 3 : mp - 9;
    const long long y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char b[48];
    std::snprintf(b, sizeof b, "%04lld-%02lld-%02lldT%02lld:%02lld:%02lld", y, m, d, secs / 3600, secs / 60 % 60, secs % 60);
    std::string out = b;
    if (ticks > 0) {
        char f[16];
        std::snprintf(f, sizeof f, ".%07d", ticks);
        std::string fraction = f;
        while (fraction.back() == '0') fraction.pop_back();
        out += fraction;
    }
    return out + "Z";
}

std::string utcNowStamp() {
    using namespace std::chrono;
    const auto now = duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
    long long seconds = now / 1000000, micros = now % 1000000;
    if (micros < 0) micros += 1000000, --seconds;
    return utcStamp(seconds, int(micros * 10));
}

long long ModManifest::totalSize() const {
    long long total = 0;
    for (const ModFileEntry& f : files) total += f.size;
    return total;
}

bool ModManifest::isFromOlderRelease() const { return compareRelease(builtWith, kModFormatRelease) < 0; }

void ModManifest::upgrade() {
    // Before 0.6.3 the editor took a file's stock hash from the game folder, which holds the mod's own copy once
    // "Save and test" applied it. Such a hash equals the payload's and describes nothing stock; left in, the loader
    // warns that every file "differs from the copy this mod was built against".
    for (ModFileEntry& f : files)
        if (f.baseSha256 && sameHash(*f.baseSha256, f.sha256)) f.baseSha256.reset();
}

std::vector<std::string> ModManifest::check(bool includePayload) const {
    std::vector<std::string> problems;
    if (schema > kCurrentSchema)
        problems.push_back("Package uses manifest schema " + std::to_string(schema) + "; this build understands up to " +
                           std::to_string(kCurrentSchema) + ". Update PUDForge.");
    // A newer release may have added fields this one would skip, so the mod would be only partly applied.
    if (isNewerThanFormat(builtWith))
        problems.push_back("This mod was made with a newer release of the mod format (" + builtWith + "), and this PUDForge reads up to " +
                           kModFormatRelease + ". Update PUDForge to play it.");
    if (!isValidModId(id))
        problems.push_back("Mod id '" + id + "' is invalid. Use 2-64 characters of lowercase letters, digits, dot, dash or underscore.");
    if (name.find_first_not_of(" \t\r\n\v\f") == std::string::npos) problems.push_back("Mod name is required.");
    // A mod is not only files: rules live in this manifest, so one that only sets a victory condition installs too.
    if (files.empty() && scenarios.empty() && objectives.empty() && thresholds.empty())
        problems.push_back("Mod contains no files and no campaign rules.");

    std::vector<std::string> seen;
    for (const ModFileEntry& f : files) {
        std::string why;
        if (!isSafeRelativePath(f.path, why)) {
            problems.push_back("Unsafe path '" + f.path + "': " + why);
            continue;
        }
        const std::string normalized = normalizePath(f.path);
        bool duplicate = false;
        for (const std::string& s : seen) duplicate = duplicate || equalsIgnoreCase(s, normalized);
        if (duplicate) problems.push_back("Duplicate entry for '" + normalized + "'.");
        else seen.push_back(normalized);
        if (!includePayload) continue;
        if (f.sha256.size() != 64) problems.push_back("Entry '" + normalized + "' has a malformed SHA-256.");
        if (f.size < 0) problems.push_back("Entry '" + normalized + "' has a negative size.");
    }
    return problems;
}

std::string ModManifest::toJson() const {
    Json j = jsonObject();
    jsonAdd(j, "schema", jsonNumber(schema));
    jsonAdd(j, "id", jsonString(id));
    jsonAdd(j, "name", jsonString(name));
    jsonAdd(j, "version", jsonString(version));
    jsonAdd(j, "author", jsonString(author));
    jsonAdd(j, "description", jsonString(description));
    jsonAdd(j, "website", jsonString(website));
    jsonAdd(j, "createdUtc", jsonString(createdUtc.empty() ? utcNowStamp() : createdUtc));
    jsonAdd(j, "builtAgainst", jsonString(builtAgainst));
    jsonAdd(j, "builtWith", jsonString(builtWith));
    if (!writtenByField.empty()) jsonAdd(j, "writtenBy", jsonString(writtenByField));
    Json list = jsonArray();
    for (const ModFileEntry& f : files) {
        Json e = jsonObject();
        jsonAdd(e, "path", jsonString(f.path));
        jsonAdd(e, "sha256", jsonString(f.sha256));
        jsonAdd(e, "size", jsonNumber(double(f.size)));
        jsonAdd(e, "isNew", jsonBool(f.isNew));
        if (f.baseSha256) jsonAdd(e, "baseSha256", jsonString(*f.baseSha256));
        list.items.push_back(std::move(e));
    }
    jsonAdd(j, "files", std::move(list));
    jsonAdd(j, "objectives", slotNumbersToJson(objectives));
    jsonAdd(j, "thresholds", slotNumbersToJson(thresholds));
    jsonAdd(j, "scenarios", slotRulesToJson(scenarios));
    jsonAdd(j, "scenarioVersion", jsonNumber(scenarioVersion));
    jsonAdd(j, "TotalSize", jsonNumber(double(totalSize())));
    return netJsonText(j);
}

bool ModManifest::fromJson(std::string_view text, ModManifest& out, std::string& error) {
    out = ModManifest{};
    Json j;
    if (!parseJson(text, j, error)) return error = "mod.json is malformed: " + error, false;
    if (j.type != Json::Type::Object) return error = "mod.json is empty or malformed.", false;
    std::string why;
    auto fail = [&] { return error = "mod.json is malformed: " + why, false; };
    if (!intField(j, "schema", out.schema, why)) return fail();
    const std::pair<const char*, std::string*> strings[] = {
        {"id", &out.id},           {"name", &out.name},         {"version", &out.version},           {"author", &out.author},
        {"description", &out.description}, {"website", &out.website}, {"createdUtc", &out.createdUtc}, {"builtAgainst", &out.builtAgainst},
        {"builtWith", &out.builtWith}, {"writtenBy", &out.writtenByField}};
    for (const auto& [key, field] : strings)
        if (!stringField(j, key, *field, why)) return fail();
    if (out.createdUtc.empty()) out.createdUtc = utcNowStamp();  // (.NET's default for a missing date: when it was read)
    if (const Json* list = j.get("files"); list && list->type != Json::Type::Null) {
        if (list->type != Json::Type::Array) return why = "\"files\" is not a list", fail();
        for (const Json& item : list->items) {
            ModFileEntry e;
            if (!entryFromJson(item, e, why)) return fail();
            out.files.push_back(std::move(e));
        }
    }
    if (const Json* v = j.get("objectives"); v && !slotNumbersFromJson(*v, out.objectives, why)) return fail();
    if (const Json* v = j.get("thresholds"); v && !slotNumbersFromJson(*v, out.thresholds, why)) return fail();
    if (const Json* v = j.get("scenarios"); v && !slotRulesFromJson(*v, out.scenarios, why)) return fail();
    if (!intField(j, "scenarioVersion", out.scenarioVersion, why)) return fail();
    out.upgrade();
    return true;
}

}  // namespace pfe::mods
