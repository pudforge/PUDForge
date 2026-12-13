#pragma once

// The Units and Upgrades workspaces' table (docs/MOD_PROJECTS.md 3.6; RuneFoundry's DatRow and EditorView.Records;
// StarDraft's DAT-9 to DAT-24, DAT-88): Rez/unitdata.dat or Rez/upgrades.dat as rows a form can show, one per field
// (and per component of a two-part field), edited in a working copy and compared with the game's stock table.
//
// What a row may hold is the core's schema (pf_udta_field_*, pf_ugrd_field_*, a field id meaning the same in a map
// and in a .dat) with its editor hints (overrides/dat_hints.cpp): a cost is shown in gold and stored in tens, so a value
// that is not a multiple is refused rather than rounded (RF test 63); a flag bank moves one bit and keeps the bits it
// does not name (RF test 64); an enum value with no name is kept.
//
// Saving follows RuneFoundry: the game keeps two unit tables (unitdato.dat for Tides of Darkness, swapped in as the
// player moves between the campaigns, 0x004C4A70), so a unit change goes into both, matched by field; and a map keeps
// its own unit table in UDTA, so the project's maps get the change too. Both by the values that changed, never a
// copy of the whole table. And StarDraft's DAT-88: a table that is the game's again leaves no override.
//
// C++17: compiled into pf_tests as well as the editor library.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "mods/mod_project.h"
#include "mods/project_data.h"
#include "pudforge/pudforge.h"

namespace pfe::mods {

inline constexpr const char* kUnitDataPath = "Rez/unitdata.dat";
inline constexpr const char* kUnitDataTwinPath = "Rez/unitdato.dat";
inline constexpr const char* kUpgradeDataPath = "Rez/upgrades.dat";

// The game path of a table kind (PF_DAT_UNITS, PF_DAT_UPGRADES).
const char* datPath(int kind);

enum class DatControl { Number, Toggle, Choice, Flags };

struct DatOption {
    std::string name;    // English, as the core names it
    uint32_t value = 0;  // the choice's number, or the flag's mask
    bool certain = true; // false: the name fits the retail data badly (pf_udta_field_option_certain)
};

struct DatRow {
    int field = 0, component = 0;
    DatControl control = DatControl::Number;
    std::string key;    // the field's name ("goldCost")
    std::string label;  // "Gold Cost", and " (width)" / " (height)" for a two-part field
    std::string help;   // what the field does where its name does not say; empty: nothing
    bool editable = true;  // false: frame numbers, not balance; shown, never written
    int scale = 1;         // shown value = stored value * scale
    int64_t hi = 0;        // the largest shown value the storage holds
    std::vector<DatOption> options;  // Choice, Flags
};

class DatTable {
  public:
    DatTable();
    ~DatTable();
    DatTable(const DatTable&) = delete;
    DatTable& operator=(const DatTable&) = delete;

    // `bytes` is the table to edit (the project's or the game's), `stock` the game's own, for "changed".
    bool open(int kind, const std::string& bytes, const std::string& stock, std::string& error);
    bool isOpen() const { return dat_ != nullptr; }
    int kind() const { return kind_; }

    int records() const { return records_; }
    std::string recordName(int record) const;
    // The record's frame of the game's icon sheet; -1: none.
    int recordIcon(int record) const;
    const std::vector<DatRow>& rows() const { return rows_; }
    // The rows a record has (a field may stop short of the last records).
    bool has(const DatRow& row, int record) const;

    // The value as shown (scale applied).
    int64_t value(const DatRow& row, int record) const;
    uint32_t raw(const DatRow& row, int record) const;
    // False with `error` (English) for a value the row cannot hold: out of range, not a multiple of the scale, a row
    // that is not editable. Nothing changes then.
    bool setValue(const DatRow& row, int record, int64_t shown, std::string& error);
    bool setText(const DatRow& row, int record, const std::string& text, std::string& error);
    // Choice: the option's index, or options.size() for a value with no name.
    int choice(const DatRow& row, int record) const;
    bool setChoice(const DatRow& row, int record, int index, std::string& error);
    // Flags: one bit, the others as they are.
    bool bit(const DatRow& row, int record, int option) const;
    bool setBit(const DatRow& row, int record, int option, bool on, std::string& error);

    // Against the game's own table.
    bool fieldChanged(const DatRow& row, int record) const;
    bool bitChanged(const DatRow& row, int record, int option) const;
    void resetField(const DatRow& row, int record);
    void resetBit(const DatRow& row, int record, int option);
    bool recordChanged(int record) const;
    bool resetRecord(int record);
    int changedRecords() const;
    bool differsFromStock() const;

    // Against the table as it was opened (or last marked saved).
    bool edited() const;
    void revert();
    void markSaved();

    std::string bytes() const;
    std::string openedBytes() const { return opened_; }
    const pf_dat* dat() const { return dat_; }
    const pf_dat* stock() const { return stock_; }

  private:
    void buildRows();
    pf_dat* dat_ = nullptr;
    pf_dat* stock_ = nullptr;
    int kind_ = PF_DAT_UNITS;
    int records_ = 0;
    int iconField_ = -1;
    std::string opened_;
    std::vector<DatRow> rows_;
};

// The table the project would use: its own copy, else the game's. False with `error` when neither reads.
bool loadDatTable(const ModProject& project, const GameFiles& game, int kind, DatTable& out, std::string& error);

// Every game path a save of `kind` may write (the table, the twin unit table, the project's maps), so one undo step
// holds them all.
std::vector<std::string> datSavePaths(const ModProject& project, int kind);

// Writes the table into the project (or drops the override when it is the game's again), and for the unit table the
// changed values into the twin table and the project's maps. `notes`: what else was written, English, one line each.
bool saveDatTable(ModProject& project, const GameFiles& game, const DatTable& table, std::vector<std::string>& notes, std::string& error);

}  // namespace pfe::mods
