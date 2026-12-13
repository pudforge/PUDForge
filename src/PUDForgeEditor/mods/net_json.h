#pragma once

// JSON in the exact shape RuneFoundry's files have.
//
// RuneFoundry wrote .w2proj, mod.json, state.json, settings.json and frames.json with .NET's System.Text.Json,
// indented. A file PUDForge writes is the same text RuneFoundry 0.6.5 writes for the same data (tested against files
// 0.6.5 wrote, test/fixtures/mods/), so a diff between the two shows only what changed: CRLF line ends, two spaces,
// "key": value, nothing after the last brace, and the default encoder's escapes (every character outside ASCII,
// and " & ' + < > ` as \u00XX).

#include <string>
#include <string_view>

#include "json.h"

namespace pfe::mods {

std::string netJsonText(const Json& value);
// One string as the encoder escapes it, with its quotes.
std::string netJsonString(std::string_view utf8);

// Reads a whole document (a UTF-8 BOM, as Notepad leaves, is skipped). False with `error` when it is not JSON.
bool parseJson(std::string_view text, Json& out, std::string& error);

inline Json jsonNumber(double n) {
    Json j;
    j.type = Json::Type::Number, j.n = n;
    return j;
}
inline Json jsonString(std::string s) {
    Json j;
    j.type = Json::Type::String, j.s = std::move(s);
    return j;
}
inline Json jsonBool(bool b) {
    Json j;
    j.type = Json::Type::Bool, j.b = b;
    return j;
}
inline Json jsonObject() {
    Json j;
    j.type = Json::Type::Object;
    return j;
}
inline Json jsonArray() {
    Json j;
    j.type = Json::Type::Array;
    return j;
}
inline void jsonAdd(Json& object, std::string key, Json value) { object.fields.push_back({std::move(key), std::move(value)}); }

// Reads that say whether the key held the type asked for, so a reader can follow .NET: a missing key keeps the
// default, a key of the wrong type makes the file unreadable.
enum class Field { Missing, Ok, Null, WrongType };
Field readString(const Json& object, const char* key, std::string& out);
Field readInt(const Json& object, const char* key, long long& out);
Field readBool(const Json& object, const char* key, bool& out);

}  // namespace pfe::mods
