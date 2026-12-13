#include "mods/rf_settings.h"

#include <fstream>
#include <sstream>

#include "mods/net_json.h"

namespace fs = std::filesystem;

namespace pfe::mods {

bool RfSettings::fromJson(std::string_view text, RfSettings& out) {
    out = RfSettings{};
    Json j;
    std::string error;
    if (!parseJson(text, j, error) || j.type != Json::Type::Object) return false;
    // .NET refused the whole file for one field of the wrong type, and RuneFoundry then used the defaults.
    RfSettings read;
    const std::pair<const char*, std::string*> strings[] = {{"gameRoot", &read.gameRoot},       {"lastProject", &read.lastProject},
                                                            {"campaignLocale", &read.campaignLocale}, {"mapEditor", &read.mapEditor},
                                                            {"theme", &read.theme},             {"campaignRulesConsent", &read.campaignRulesConsent}};
    for (const auto& [key, field] : strings) {
        const Field f = readString(j, key, *field);
        if (f == Field::WrongType) return false;
        if (f == Field::Null) field->clear();
    }
    const std::pair<const char*, int*> numbers[] = {
        {"launchMethod", &read.launchMethod}, {"ticksPerSecond", &read.ticksPerSecond}, {"lastAiScript", &read.lastAiScript}};
    for (const auto& [key, field] : numbers) {
        long long v = *field;
        const Field f = readInt(j, key, v);
        if (f == Field::WrongType || f == Field::Null || v < -2147483648LL || v > 2147483647LL) return false;
        *field = int(v);
    }
    if (const Json* list = j.get("recentProjects"); list && list->type != Json::Type::Null) {
        if (list->type != Json::Type::Array) return false;
        for (const Json& item : list->items) {
            if (item.type != Json::Type::String) return false;
            read.recentProjects.push_back(item.s);
        }
    }
    out = std::move(read);
    return true;
}

fs::path findRfSettings(const fs::path& appData) {
    std::error_code ec;
    for (const char* folder : {"RuneFoundry", "RuneFoundryStudio"}) {
        const fs::path file = appData / folder / "settings.json";
        if (fs::is_regular_file(file, ec)) return file;
    }
    return {};
}

bool loadRfSettings(const fs::path& appData, RfSettings& out) {
    out = RfSettings{};
    const fs::path file = findRfSettings(appData);
    if (file.empty()) return false;
    std::ifstream in(file, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    return in && RfSettings::fromJson(buffer.str(), out);
}

}  // namespace pfe::mods
