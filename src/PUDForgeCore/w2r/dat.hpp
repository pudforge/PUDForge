// The game's loose unit and upgrade tables: `Rez/unitdata.dat`, `unitdato.dat`
// and `upgrades.dat`.
//
// They are a map's UDTA and UGRD sections without the leading useDefaultData
// word, so the fields and their numbering are constants.cpp's, and a field id
// means the same thing in a map and in a .dat. Held as the original bytes and
// written through, so whatever nothing models (unnamed flag bits, the frame
// tables) survives, and an unedited table writes back identical.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../constants.hpp"

namespace pf {
namespace w2r {

enum class DatKind { kUnits, kUpgrades };

/// `unitdato.dat`: the pre-expansion table, with no swamp tileset to frame.
constexpr int kUnitDatSize = kUdtaSize - 2;
/// `unitdata.dat`: the remaster's, with a trailing 127-entry swamp frame run.
constexpr int kUnitDatSizeWithSwamp = kUdtaSizeWithSwamp - 2;
constexpr int kUpgradeDatSize = kUgrdSize - 2;

struct DatChange {
  int field = 0;
  int record = 0;
  int component = 0;
  uint32_t mine = 0;
  uint32_t theirs = 0;
};

class DatTable {
 public:
  /// Null with a reason when the length is not one the kind comes in.
  static std::unique_ptr<DatTable> parse(const uint8_t* data, size_t size, DatKind kind,
                                         std::string* error);

  DatKind kind() const { return kind_; }
  bool has_swamp_frames() const { return swamp_; }
  /// Fields are numbered as in UDTA/UGRD. 0, useDefaultData, is never in a .dat.
  int field_count() const { return count_; }
  bool has(int field) const;
  int records(int field) const;
  int per_record(int field) const;
  int width(int field) const;
  uint32_t raw_max(int field) const;
  /// What the value is multiplied by to show it: unit costs are stored in tens.
  int scale(int field) const;

  bool get_raw(int field, int record, int component, uint32_t& out) const;
  /// Refuses what the storage cannot hold rather than truncating, so a 300 hp
  /// unit is never wrapped round to 44.
  bool set_raw(int field, int record, int component, uint32_t value, std::string& error);
  bool get(int field, int record, int component, int64_t& out) const;
  /// A scaled field only addresses multiples of its scale, so 805 gold is
  /// refused rather than rounded: moving the number typed is worse than saying.
  bool set(int field, int record, int component, int64_t value, std::string& error);

  /// Every stored value that differs from `other`, field by field, so it maps
  /// across the two unit table sizes. That is how an edit reaches both tables.
  std::vector<DatChange> diff(const DatTable& other) const;
  /// Copies every field of one record from `from`. Returns values changed.
  int reset_record(int record, const DatTable& from);

  const std::vector<uint8_t>& bytes() const { return bytes_; }

 private:
  int offset(int field, int record, int component) const;

  DatKind kind_ = DatKind::kUnits;
  bool swamp_ = false;
  const UdtaSegment* table_ = nullptr;
  int count_ = 0;
  std::vector<uint8_t> bytes_;
};

}  // namespace w2r
}  // namespace pf
