#include "mods/scenario_rules.h"

#include <cstdlib>

#include "mods/net_json.h"

namespace pfe::mods {
namespace {

bool intField(const Json& j, const char* key, int& out, std::string& error) {
    long long v = 0;
    switch (readInt(j, key, v)) {
    case Field::Missing: return true;
    case Field::Ok:
        if (v < -2147483648LL || v > 2147483647LL) break;
        out = int(v);
        return true;
    default: break;
    }
    return error = std::string("\"") + key + "\" is not a whole number", false;
}

bool boolField(const Json& j, const char* key, bool& out, std::string& error) {
    switch (readBool(j, key, out)) {
    case Field::Missing:
    case Field::Ok: return true;
    default: return error = std::string("\"") + key + "\" is not true or false", false;
    }
}

bool conditionFromJson(const Json& j, Condition& c, std::string& error) {
    if (j.type != Json::Type::Object) return error = "a condition is not an object", false;
    c = Condition{};
    if (!intField(j, "Kind", c.kind, error)) return false;
    long long player = 0;
    switch (readInt(j, "Player", player)) {
    case Field::Ok:
        if (player < -2147483648LL || player > 2147483647LL) return error = "\"Player\" is out of range", false;
        c.player = int(player);
        break;
    case Field::WrongType: return error = "\"Player\" is not a whole number", false;
    default: break;
    }
    std::string counter;
    switch (readString(j, "Counter", counter)) {
    case Field::Ok: c.counter = counter; break;
    case Field::WrongType: return error = "\"Counter\" is not text", false;
    default: break;
    }
    return intField(j, "Op", c.op, error) && intField(j, "Count", c.count, error) && intField(j, "Heroes", c.heroes, error) &&
           boolField(j, "FinishedOnly", c.finishedOnly, error) && boolField(j, "Invert", c.invert, error) && boolField(j, "Latch", c.latch, error);
}

bool setFromJson(const Json* j, ConditionSet& s, std::string& error) {
    s = ConditionSet{};
    if (!j || j->type == Json::Type::Null) return true;  // (.NET left it null; an empty set is what every reader meant)
    if (j->type != Json::Type::Object) return error = "a condition set is not an object", false;
    if (!intField(*j, "Match", s.match, error)) return false;
    if (const Json* list = j->get("Conditions"); list && list->type != Json::Type::Null) {
        if (list->type != Json::Type::Array) return error = "\"Conditions\" is not a list", false;
        for (const Json& item : list->items) {
            Condition c;
            if (!conditionFromJson(item, c, error)) return false;
            s.conditions.push_back(std::move(c));
        }
    }
    if (const Json* list = j->get("Groups"); list && list->type != Json::Type::Null) {
        if (list->type != Json::Type::Array) return error = "\"Groups\" is not a list", false;
        s.hasGroups = true;
        for (const Json& item : list->items) {
            ConditionSet g;
            if (!setFromJson(&item, g, error)) return false;
            s.groups.push_back(std::move(g));
        }
    }
    return true;
}

Json conditionToJson(const Condition& c) {
    Json j = jsonObject();
    jsonAdd(j, "Kind", jsonNumber(c.kind));
    if (c.player) jsonAdd(j, "Player", jsonNumber(*c.player));
    if (c.counter) jsonAdd(j, "Counter", jsonString(*c.counter));
    jsonAdd(j, "Op", jsonNumber(c.op));
    jsonAdd(j, "Count", jsonNumber(c.count));
    jsonAdd(j, "Heroes", jsonNumber(c.heroes));
    jsonAdd(j, "FinishedOnly", jsonBool(c.finishedOnly));
    jsonAdd(j, "Invert", jsonBool(c.invert));
    jsonAdd(j, "Latch", jsonBool(c.latch));
    return j;
}

Json setToJson(const ConditionSet& s) {
    Json j = jsonObject();
    jsonAdd(j, "Match", jsonNumber(s.match));
    Json list = jsonArray();
    for (const Condition& c : s.conditions) list.items.push_back(conditionToJson(c));
    jsonAdd(j, "Conditions", std::move(list));
    if (s.hasGroups || !s.groups.empty()) {
        Json groups = jsonArray();
        for (const ConditionSet& g : s.groups) groups.items.push_back(setToJson(g));
        jsonAdd(j, "Groups", std::move(groups));
    }
    return j;
}

// A slot key: .NET reads an int key from its digits, an optional sign and surrounding nothing else.
bool slotKey(const std::string& key, int& slot) {
    if (key.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(key.c_str(), &end, 10);
    if (*end || key[0] == ' ' || key[0] == '+' || v < -2147483647L - 1 || v > 2147483647L) return false;
    slot = int(v);
    return true;
}

}  // namespace

bool Condition::operator==(const Condition& o) const {
    return kind == o.kind && player == o.player && counter == o.counter && op == o.op && count == o.count && heroes == o.heroes &&
           finishedOnly == o.finishedOnly && invert == o.invert && latch == o.latch;
}

bool ConditionSet::isEmpty() const {
    if (!conditions.empty()) return false;
    for (const ConditionSet& g : groups)
        if (!g.isEmpty()) return false;
    return true;
}

bool ConditionSet::operator==(const ConditionSet& o) const { return match == o.match && conditions == o.conditions && groups == o.groups; }

Json rulesToJson(const ScenarioRules& rules) {
    Json j = jsonObject();
    jsonAdd(j, "Victory", setToJson(rules.victory));
    jsonAdd(j, "Defeat", setToJson(rules.defeat));
    return j;
}

bool rulesFromJson(const Json& json, ScenarioRules& out, std::string& error) {
    out = ScenarioRules{};
    if (json.type != Json::Type::Object) return error = "scenario rules are not an object", false;
    return setFromJson(json.get("Victory"), out.victory, error) && setFromJson(json.get("Defeat"), out.defeat, error);
}

bool slotRulesFromJson(const Json& json, SlotRules& out, std::string& error) {
    out.clear();
    if (json.type == Json::Type::Null) return true;
    if (json.type != Json::Type::Object) return error = "\"scenarios\" is not an object", false;
    for (const auto& [key, value] : json.fields) {
        int slot = 0;
        if (!slotKey(key, slot)) return error = "\"" + key + "\" is not a slot number", false;
        ScenarioRules rules;
        if (value.type != Json::Type::Null && !rulesFromJson(value, rules, error)) return error = "slot " + key + ": " + error, false;
        setSlot(out, slot, std::move(rules));
    }
    return true;
}

bool slotNumbersFromJson(const Json& json, SlotNumbers& out, std::string& error) {
    out.clear();
    if (json.type == Json::Type::Null) return true;
    if (json.type != Json::Type::Object) return error = "a slot table is not an object", false;
    for (const auto& [key, value] : json.fields) {
        int slot = 0;
        if (!slotKey(key, slot)) return error = "\"" + key + "\" is not a slot number", false;
        if (value.type != Json::Type::Number || value.n != double(static_cast<long long>(value.n)) || value.n < -2147483648.0 || value.n > 2147483647.0)
            return error = "slot " + key + " does not hold a whole number", false;
        setSlot(out, slot, int(value.n));
    }
    return true;
}

Json slotRulesToJson(const SlotRules& rules) {
    Json j = jsonObject();
    for (const auto& [slot, r] : rules) jsonAdd(j, std::to_string(slot), rulesToJson(r));
    return j;
}

Json slotNumbersToJson(const SlotNumbers& numbers) {
    Json j = jsonObject();
    for (const auto& [slot, n] : numbers) jsonAdd(j, std::to_string(slot), jsonNumber(n));
    return j;
}

const ScenarioRules* findSlot(const SlotRules& rules, int slot) {
    for (const auto& [s, r] : rules)
        if (s == slot) return &r;
    return nullptr;
}

std::optional<int> findSlot(const SlotNumbers& numbers, int slot) {
    for (const auto& [s, n] : numbers)
        if (s == slot) return n;
    return std::nullopt;
}

}  // namespace pfe::mods
