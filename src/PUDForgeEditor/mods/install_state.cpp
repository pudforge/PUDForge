#include "mods/install_state.h"

#include <fstream>
#include <sstream>

#include "mods/mod_manifest.h"
#include "mods/net_json.h"
#include "mods/path_safety.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pfe::mods {
namespace {

bool text(const Json& j, const char* key, std::string& out, std::string& error) {
    switch (readString(j, key, out)) {
    case Field::Null: out.clear(); return true;
    case Field::WrongType: return error = std::string("\"") + key + "\" is not text", false;
    default: return true;
    }
}

bool flag(const Json& j, const char* key, bool& out, std::string& error) {
    switch (readBool(j, key, out)) {
    case Field::Null:
    case Field::WrongType: return error = std::string("\"") + key + "\" is not true or false", false;
    default: return true;
    }
}

template <class List>
auto lookup(List& list, std::string_view key) -> decltype(&list.front().second) {
    for (auto& [k, v] : list)
        if (equalsIgnoreCase(k, key)) return &v;
    return nullptr;
}

template <class T>
void put(std::vector<std::pair<std::string, T>>& list, const std::string& key, T value) {
    if (T* existing = lookup(list, key); existing) *existing = std::move(value);
    else list.emplace_back(key, std::move(value));
}

}  // namespace

InstalledMod* InstallState::find(std::string_view id) {
    for (InstalledMod& m : mods)
        if (equalsIgnoreCase(m.id, id)) return &m;
    return nullptr;
}

const AppliedFile* InstallState::appliedFile(std::string_view path) const {
    return lookup(applied, path);
}

const std::string* InstallState::owner(std::string_view path) const { return lookup(owners, path); }

std::string InstallState::toJson() const {
    Json j = jsonObject();
    jsonAdd(j, "schema", jsonNumber(schema));
    jsonAdd(j, "gameRoot", jsonString(gameRoot));
    Json list = jsonArray();
    for (const InstalledMod& m : mods) {
        Json o = jsonObject();
        jsonAdd(o, "id", jsonString(m.id));
        jsonAdd(o, "name", jsonString(m.name));
        jsonAdd(o, "version", jsonString(m.version));
        jsonAdd(o, "author", jsonString(m.author));
        jsonAdd(o, "description", jsonString(m.description));
        jsonAdd(o, "builtWith", jsonString(m.builtWith));
        jsonAdd(o, "addedUtc", jsonString(m.addedUtc.empty() ? utcNowStamp() : m.addedUtc));
        jsonAdd(o, "enabled", jsonBool(m.enabled));
        Json paths = jsonArray();
        for (const std::string& p : m.providedPaths) paths.items.push_back(jsonString(p));
        jsonAdd(o, "providedPaths", std::move(paths));
        list.items.push_back(std::move(o));
    }
    jsonAdd(j, "mods", std::move(list));
    Json applies = jsonObject();
    for (const auto& [key, a] : applied) {
        Json o = jsonObject();
        jsonAdd(o, "path", jsonString(a.path));
        jsonAdd(o, "moddedSha256", jsonString(a.moddedSha256));
        if (a.originalSha256) jsonAdd(o, "originalSha256", jsonString(*a.originalSha256));
        jsonAdd(o, "hadOriginal", jsonBool(a.hadOriginal));
        jsonAdd(applies, key, std::move(o));
    }
    jsonAdd(j, "applied", std::move(applies));
    Json own = jsonObject();
    for (const auto& [key, id] : owners) jsonAdd(own, key, jsonString(id));
    jsonAdd(j, "owners", std::move(own));
    return netJsonText(j);
}

bool InstallState::fromJson(std::string_view source, InstallState& out, std::string& error) {
    out = InstallState{};
    Json j;
    if (!parseJson(source, j, error)) return false;
    if (j.type == Json::Type::Null) return true;
    if (j.type != Json::Type::Object) return error = "the state is not an object", false;
    long long schema = out.schema;
    if (readInt(j, "schema", schema) == Field::WrongType) return error = "\"schema\" is not a whole number", false;
    out.schema = int(schema);
    if (!text(j, "gameRoot", out.gameRoot, error)) return false;
    if (const Json* list = j.get("mods"); list && list->type != Json::Type::Null) {
        if (list->type != Json::Type::Array) return error = "\"mods\" is not a list", false;
        for (const Json& item : list->items) {
            if (item.type != Json::Type::Object) return error = "a mod is not an object", false;
            InstalledMod m;
            const std::pair<const char*, std::string*> strings[] = {{"id", &m.id},           {"name", &m.name},         {"version", &m.version},
                                                                    {"author", &m.author},   {"description", &m.description},
                                                                    {"builtWith", &m.builtWith}, {"addedUtc", &m.addedUtc}};
            for (const auto& [key, field] : strings)
                if (!text(item, key, *field, error)) return false;
            if (!flag(item, "enabled", m.enabled, error)) return false;
            if (const Json* paths = item.get("providedPaths"); paths && paths->type != Json::Type::Null) {
                if (paths->type != Json::Type::Array) return error = "\"providedPaths\" is not a list", false;
                for (const Json& p : paths->items) {
                    if (p.type != Json::Type::String) return error = "a provided path is not text", false;
                    m.providedPaths.push_back(p.s);
                }
            }
            out.mods.push_back(std::move(m));
        }
    }
    if (const Json* map = j.get("applied"); map && map->type != Json::Type::Null) {
        if (map->type != Json::Type::Object) return error = "\"applied\" is not an object", false;
        for (const auto& [key, item] : map->fields) {
            if (item.type != Json::Type::Object) return error = "an applied file is not an object", false;
            AppliedFile a;
            if (!text(item, "path", a.path, error) || !text(item, "moddedSha256", a.moddedSha256, error) || !flag(item, "hadOriginal", a.hadOriginal, error))
                return false;
            std::string original;
            switch (readString(item, "originalSha256", original)) {
            case Field::Ok: a.originalSha256 = original; break;
            case Field::WrongType: return error = "\"originalSha256\" is not text", false;
            default: break;
            }
            put(out.applied, key, std::move(a));
        }
    }
    if (const Json* map = j.get("owners"); map && map->type != Json::Type::Null) {
        if (map->type != Json::Type::Object) return error = "\"owners\" is not an object", false;
        for (const auto& [key, item] : map->fields) {
            if (item.type != Json::Type::String) return error = "an owner is not text", false;
            put(out.owners, key, item.s);
        }
    }
    return true;
}

bool InstallState::load(const std::filesystem::path& file, InstallState& out, std::string& error) {
    out = InstallState{};
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return true;
    std::ifstream in(file, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    std::string why;
    if (!in || !fromJson(buffer.str(), out, why)) {
        error = "The mod state file is unreadable (" + (why.empty() ? std::string("cannot read it") : why) +
                "). Originals are still in the vault; you can repair it by hand, or delete " + pathUtf8(file) + " after restoring.";
        return false;
    }
    return true;
}

bool InstallState::save(const std::filesystem::path& file, std::string& error) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path temp = file;
    temp += ".tmp";
    const std::string text = toJson();
    auto fail = [&](const std::string& why) {
        // (a temp file left behind would read later as a saved state)
        std::error_code ignored;
        fs::remove(temp, ignored);
        error = "Could not save the mod state to " + pathUtf8(file) + ": " + why +
                "\n\nThis usually means the file was written while running as administrator and now belongs to one. Applying a mod "
                "repairs it.";
        return false;
    };
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), std::streamsize(text.size()));
        out.close();
        if (!out) return fail("cannot write " + pathUtf8(temp));
    }
#ifdef _WIN32
    // Replaced, not moved onto: a move leaves a new file owned by whoever wrote it, and the elevated helper writes this
    // file too, so a state.json belonging to Administrators is one the program could never save again. ReplaceFile
    // keeps the old file's security and its identity (RuneFoundry's File.Replace).
    if (fs::exists(file, ec)) {
        for (int tries = 0;; ++tries) {
            if (ReplaceFileW(file.c_str(), temp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr,
                             nullptr))
                return true;
            const DWORD why = GetLastError();
            // (a virus scanner that has the file open for a moment: a few tries)
            if ((why != ERROR_SHARING_VIOLATION && why != ERROR_UNABLE_TO_REMOVE_REPLACED && why != ERROR_LOCK_VIOLATION) || tries == 9)
                return fail(std::error_code(int(why), std::system_category()).message());
            Sleep(50);
        }
    }
#endif
    fs::rename(temp, file, ec);
    if (ec) return fail(ec.message());
    return true;
}

}  // namespace pfe::mods
