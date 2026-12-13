#include "mods/dat_table.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <set>
#include <tuple>

namespace pfe::mods {
namespace fs = std::filesystem;

namespace {

bool units(int kind) { return kind == PF_DAT_UNITS; }

std::string labelOf(const char* name) {
    if (!name) return "?";
    char out[128] = {};
    if (pf_field_label(name, out, int(sizeof out)) <= 0) return name;
    return out;
}

pf_dat* openDat(const std::string& bytes, int kind) {
    pf_status st = PF_OK;
    return pf_dat_open_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), kind, &st);
}

std::string datBytes(const pf_dat* dat) {
    size_t n = 0;
    uint8_t* b = pf_dat_bytes(dat, &n);
    std::string out(reinterpret_cast<const char*>(b), n);
    if (b) pf_buffer_free(b);
    return out;
}

std::string lastError(const pf_dat* dat) {
    const char* e = pf_dat_last_error(dat);
    return e && *e ? e : "The table cannot hold that value.";
}

using Change = std::tuple<int, int, int>;  // field, record, component

std::vector<pf_dat_change> diff(const pf_dat* a, const pf_dat* b) {
    std::vector<pf_dat_change> out(size_t(std::max(0, pf_dat_diff(a, b, nullptr, 0))));
    if (!out.empty()) out.resize(size_t(pf_dat_diff(a, b, out.data(), int(out.size()))));
    return out;
}

}  // namespace

const char* datPath(int kind) { return units(kind) ? kUnitDataPath : kUpgradeDataPath; }

DatTable::DatTable() = default;

DatTable::~DatTable() {
    if (dat_) pf_dat_free(dat_);
    if (stock_) pf_dat_free(stock_);
}

bool DatTable::open(int kind, const std::string& bytes, const std::string& stock, std::string& error) {
    if (dat_) pf_dat_free(dat_), dat_ = nullptr;
    if (stock_) pf_dat_free(stock_), stock_ = nullptr;
    kind_ = kind;
    dat_ = openDat(bytes, kind);
    if (!dat_) return error = std::string(datPath(kind)) + " is not a table this program reads (" + std::to_string(bytes.size()) + " bytes).", false;
    stock_ = openDat(stock.empty() ? bytes : stock, kind);
    if (!stock_) stock_ = openDat(bytes, kind);
    opened_ = bytes;
    buildRows();
    return true;
}

void DatTable::buildRows() {
    rows_.clear();
    records_ = 0;
    iconField_ = -1;
    const int fields = units(kind_) ? pf_udta_field_count() : pf_ugrd_field_count();
    for (int f = 0; f < fields; ++f) {
        if (!pf_dat_has_field(dat_, f) || pf_dat_records(dat_, f) <= 0) continue;
        records_ = std::max(records_, pf_dat_records(dat_, f));
        const char* name = units(kind_) ? pf_udta_field_name(f) : pf_ugrd_field_name(f);
        if (!units(kind_) && name && std::string(name) == "icon") iconField_ = f;
        const int width = units(kind_) ? pf_udta_field_width(f) : pf_ugrd_field_width(f);
        const int comps = std::max(1, pf_dat_components(dat_, f));
        for (int c = 0; c < comps; ++c) {
            DatRow r;
            r.field = f;
            r.component = c;
            r.key = name ? name : "";
            r.label = labelOf(name);
            if (comps > 1) r.label += c == 0 ? " (width)" : " (height)";
            const char* help = units(kind_) ? pf_udta_field_help(f) : pf_ugrd_field_help(f);
            r.help = help ? help : "";
            r.editable = (units(kind_) ? pf_udta_field_editable(f) : pf_ugrd_field_editable(f)) != 0;
            r.scale = std::max(1, pf_dat_scale(dat_, f));
            r.hi = (width >= 4 ? int64_t(0xFFFFFFFF) : (int64_t(1) << (8 * width)) - 1) * r.scale;
            if (units(kind_)) {
                switch (pf_udta_field_kind(f)) {
                case PF_UDTA_BOOL: r.control = DatControl::Toggle; break;
                case PF_UDTA_ENUM: r.control = DatControl::Choice; break;
                case PF_UDTA_FLAGS: r.control = DatControl::Flags; break;
                default: r.control = DatControl::Number; break;
                }
                for (int o = 0; o < pf_udta_field_option_count(f); ++o) {
                    int v = 0;
                    const char* on = pf_udta_field_option(f, o, &v);
                    r.options.push_back({on ? on : "?", uint32_t(v), pf_udta_field_option_certain(f, o) != 0});
                }
                // A choice the schema names no option for is a number after all.
                if ((r.control == DatControl::Choice || r.control == DatControl::Flags) && r.options.empty()) r.control = DatControl::Number;
            }
            rows_.push_back(std::move(r));
        }
    }
}

std::string DatTable::recordName(int record) const {
    const char* n = units(kind_) ? pf_unit_name(record) : pf_upgrade_name(record);
    return n && *n ? n : "#" + std::to_string(record);
}

int DatTable::recordIcon(int record) const {
    if (units(kind_)) return pf_unit_icon(record);
    if (iconField_ < 0 || !dat_) return -1;
    return int(pf_dat_get_raw(dat_, iconField_, record, 0));
}

bool DatTable::has(const DatRow& row, int record) const { return dat_ && record >= 0 && record < pf_dat_records(dat_, row.field); }

int64_t DatTable::value(const DatRow& row, int record) const { return pf_dat_get(dat_, row.field, record, row.component); }

uint32_t DatTable::raw(const DatRow& row, int record) const { return uint32_t(pf_dat_get_raw(dat_, row.field, record, row.component)); }

bool DatTable::setValue(const DatRow& row, int record, int64_t shown, std::string& error) {
    if (!row.editable) return error = row.label + " is not changed here: it numbers frames of the game's art.", false;
    if (!has(row, record)) return error = recordName(record) + " has no " + row.label + ".", false;
    if (shown < 0 || shown > row.hi) return error = row.label + " takes 0 to " + std::to_string(row.hi) + ".", false;
    if (row.scale > 1 && shown % row.scale != 0)
        return error = row.label + " is kept in steps of " + std::to_string(row.scale) + ": " + std::to_string(shown) + " cannot be stored.", false;
    if (pf_dat_set(dat_, row.field, record, row.component, shown) != PF_OK) return error = lastError(dat_), false;
    return true;
}

bool DatTable::setText(const DatRow& row, int record, const std::string& text, std::string& error) {
    std::string t = text;
    t.erase(std::remove_if(t.begin(), t.end(), [](char c) { return c == ' ' || c == ','; }), t.end());
    if (t.empty()) return error = row.label + " needs a number.", false;
    char* end = nullptr;
    errno = 0;
    const long long v = std::strtoll(t.c_str(), &end, 10);
    if (!end || *end || errno) return error = "\"" + text + "\" is not a whole number.", false;
    return setValue(row, record, v, error);
}

int DatTable::choice(const DatRow& row, int record) const {
    const uint32_t v = raw(row, record);
    for (size_t o = 0; o < row.options.size(); ++o)
        if (row.options[o].value == v) return int(o);
    return int(row.options.size());
}

bool DatTable::setChoice(const DatRow& row, int record, int index, std::string& error) {
    if (index < 0 || index >= int(row.options.size())) return true;  // the unnamed value: kept
    if (!row.editable) return error = row.label + " is not changed here.", false;
    if (pf_dat_set_raw(dat_, row.field, record, row.component, row.options[size_t(index)].value) != PF_OK) return error = lastError(dat_), false;
    return true;
}

bool DatTable::bit(const DatRow& row, int record, int option) const {
    if (option < 0 || option >= int(row.options.size())) return false;
    return (raw(row, record) & row.options[size_t(option)].value) != 0;
}

bool DatTable::setBit(const DatRow& row, int record, int option, bool on, std::string& error) {
    if (option < 0 || option >= int(row.options.size())) return false;
    if (!row.editable) return error = row.label + " is not changed here.", false;
    const uint32_t mask = row.options[size_t(option)].value, held = raw(row, record);
    if (pf_dat_set_raw(dat_, row.field, record, row.component, on ? (held | mask) : (held & ~mask)) != PF_OK) return error = lastError(dat_), false;
    return true;
}

bool DatTable::fieldChanged(const DatRow& row, int record) const {
    return has(row, record) && pf_dat_get_raw(dat_, row.field, record, row.component) != pf_dat_get_raw(stock_, row.field, record, row.component);
}

bool DatTable::bitChanged(const DatRow& row, int record, int option) const {
    if (option < 0 || option >= int(row.options.size()) || !has(row, record)) return false;
    const uint32_t mask = row.options[size_t(option)].value;
    return (raw(row, record) & mask) != (uint32_t(pf_dat_get_raw(stock_, row.field, record, row.component)) & mask);
}

void DatTable::resetField(const DatRow& row, int record) {
    if (!has(row, record)) return;
    pf_dat_set_raw(dat_, row.field, record, row.component, uint32_t(pf_dat_get_raw(stock_, row.field, record, row.component)));
}

void DatTable::resetBit(const DatRow& row, int record, int option) {
    if (option < 0 || option >= int(row.options.size()) || !has(row, record)) return;
    const uint32_t mask = row.options[size_t(option)].value, held = raw(row, record);
    const uint32_t want = uint32_t(pf_dat_get_raw(stock_, row.field, record, row.component)) & mask;
    pf_dat_set_raw(dat_, row.field, record, row.component, (held & ~mask) | want);
}

bool DatTable::recordChanged(int record) const {
    for (const DatRow& r : rows_)
        if (fieldChanged(r, record)) return true;
    return false;
}

bool DatTable::resetRecord(int record) {
    if (!dat_ || !stock_) return false;
    return pf_dat_reset_record(dat_, record, stock_) > 0;
}

int DatTable::changedRecords() const {
    int n = 0;
    for (int r = 0; r < records_; ++r) n += recordChanged(r) ? 1 : 0;
    return n;
}

bool DatTable::differsFromStock() const { return dat_ && stock_ && pf_dat_diff(dat_, stock_, nullptr, 0) > 0; }

bool DatTable::edited() const { return dat_ && datBytes(dat_) != opened_; }

void DatTable::revert() {
    if (!dat_) return;
    pf_dat* again = openDat(opened_, kind_);
    if (!again) return;
    pf_dat_free(dat_);
    dat_ = again;
}

void DatTable::markSaved() {
    if (dat_) opened_ = datBytes(dat_);
}

std::string DatTable::bytes() const { return dat_ ? datBytes(dat_) : std::string(); }

// ------------------------------------------------------------------ load and save

bool loadDatTable(const ModProject& project, const GameFiles& game, int kind, DatTable& out, std::string& error) {
    const std::string path = datPath(kind);
    std::string bytes, stock;
    game.readStock(path, stock);
    if (!readProjectOrStock(project, game, path, bytes)) return error = "Neither the project nor the game has " + path + ".", false;
    return out.open(kind, bytes, stock, error);
}

namespace {

std::vector<std::string> projectMaps(const ModProject& project) {
    std::vector<std::string> out;
    for (const std::string& p : project.enumerateOverrides()) {
        if (p.size() < 4) continue;
        std::string ext = p.substr(p.size() - 4);
        for (char& c : ext) c = char(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
        if (ext == ".pud") out.push_back(p);
    }
    return out;
}

std::string fileName(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

}  // namespace

std::vector<std::string> datSavePaths(const ModProject& project, int kind) {
    std::vector<std::string> out{datPath(kind)};
    if (!units(kind)) return out;
    out.push_back(kUnitDataTwinPath);
    for (const std::string& m : projectMaps(project)) out.push_back(m);
    return out;
}

bool saveDatTable(ModProject& project, const GameFiles& game, const DatTable& table, std::vector<std::string>& notes, std::string& error) {
    if (!table.isOpen()) return error = "The table did not read.", false;
    const int kind = table.kind();
    bool kept = false;
    if (!writeOrDropOverride(project, game, datPath(kind), table.bytes(), kept, error)) return false;
    if (!units(kind)) return true;

    // What the twin table and the maps take: every value this mod changes, and every value this save changed (a value
    // put back to the game's must reach them too, or they keep the old change).
    std::set<Change> changes;
    pf_dat* opened = openDat(table.openedBytes(), kind);
    for (const pf_dat* other : {table.stock(), static_cast<const pf_dat*>(opened)})
        if (other)
            for (const pf_dat_change& c : diff(table.dat(), other)) changes.insert({c.field, c.record, c.component});
    if (opened) pf_dat_free(opened);
    if (changes.empty()) return true;

    // The twin: Tides of Darkness's own copy of the unit table. Matched by field: the two files differ in layout.
    std::string twinBytes, twinStock;
    if (readProjectOrStock(project, game, kUnitDataTwinPath, twinBytes)) {
        game.readStock(kUnitDataTwinPath, twinStock);
        if (pf_dat* twin = openDat(twinBytes, PF_DAT_UNITS)) {
            int applied = 0;
            for (const auto& [f, r, c] : changes) {
                if (!pf_dat_has_field(twin, f) || r >= pf_dat_records(twin, f)) continue;
                const uint32_t v = uint32_t(pf_dat_get_raw(table.dat(), f, r, c));
                if (uint32_t(pf_dat_get_raw(twin, f, r, c)) == v) continue;
                if (pf_dat_set_raw(twin, f, r, c, v) == PF_OK) ++applied;
            }
            if (applied > 0) {
                bool twinKept = false;
                if (!writeOrDropOverride(project, game, kUnitDataTwinPath, datBytes(twin), twinKept, error)) {
                    pf_dat_free(twin);
                    return false;
                }
                notes.push_back(std::string("Also changed ") + kUnitDataTwinPath + ", the unit table of Tides of Darkness");
            }
            pf_dat_free(twin);
        }
    }

    // The project's maps: a map with UDTA uses its own table, not the .dat.
    std::vector<std::string> wrote;
    for (const std::string& m : projectMaps(project)) {
        fs::path file;
        std::string why, bytes;
        if (!project.resolveContentPath(m, file, why) || !readFileBytes(file, bytes)) continue;
        pf_status st = PF_OK;
        pf_map* map = pf_map_open(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &st);
        if (!map) continue;
        int applied = 0;
        if (pf_map_has_unit_data(map))
            for (const auto& [f, r, c] : changes) {
                if (r >= pf_udta_field_units(f)) continue;
                const int64_t v = pf_dat_get_raw(table.dat(), f, r, c);
                if (pf_map_unit_field(map, f, r, c) == v) continue;
                if (pf_map_set_unit_field(map, f, r, c, v) == PF_OK) ++applied;
            }
        if (applied > 0) {
            size_t n = 0;
            uint8_t* saved = pf_map_save(map, &n, &st);
            if (saved) {
                const bool ok = project.writeOverride(m, std::string(reinterpret_cast<const char*>(saved), n), error);
                pf_buffer_free(saved);
                if (!ok) {
                    pf_map_free(map);
                    return false;
                }
                wrote.push_back(fileName(m));
            }
        }
        pf_map_free(map);
    }
    if (!wrote.empty()) {
        std::string list;
        for (const std::string& w : wrote) list += (list.empty() ? "" : ", ") + w;
        notes.push_back("Also changed the unit table of " + std::to_string(wrote.size()) + (wrote.size() == 1 ? " map: " : " maps: ") + list);
    }
    return true;
}

}  // namespace pfe::mods
