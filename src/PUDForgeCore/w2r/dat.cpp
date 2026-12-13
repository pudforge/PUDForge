#include "dat.hpp"

namespace pf {
namespace w2r {

std::unique_ptr<DatTable> DatTable::parse(const uint8_t* data, size_t size, DatKind kind,
                                          std::string* error) {
  std::unique_ptr<DatTable> table(new DatTable());
  table->kind_ = kind;
  if (kind == DatKind::kUnits) {
    if (size != size_t(kUnitDatSize) && size != size_t(kUnitDatSizeWithSwamp)) {
      if (error) {
        *error = "Not a unit table: expected " + std::to_string(kUnitDatSize) + " or " +
                 std::to_string(kUnitDatSizeWithSwamp) + " bytes, got " + std::to_string(size) + ".";
      }
      return nullptr;
    }
    table->swamp_ = size == size_t(kUnitDatSizeWithSwamp);
    table->table_ = kUdtaSegments;
    // swampFrames is the last segment, so the short table simply stops before it.
    table->count_ = table->swamp_ ? kUdtaSegmentCount : kUdtaSegmentCount - 1;
  } else {
    if (size != size_t(kUpgradeDatSize)) {
      if (error) {
        *error = "Not an upgrade table: expected " + std::to_string(kUpgradeDatSize) + " bytes, got " +
                 std::to_string(size) + ".";
      }
      return nullptr;
    }
    table->table_ = kUgrdSegments;
    table->count_ = kUgrdSegmentCount;
  }
  table->bytes_.assign(data, data + size);
  return table;
}

bool DatTable::has(int field) const { return field >= 1 && field < count_; }

int DatTable::records(int field) const {
  if (!has(field)) return 0;
  return table_[field].elements / table_[field].components;
}

int DatTable::per_record(int field) const { return has(field) ? table_[field].components : 0; }

int DatTable::width(int field) const { return has(field) ? table_[field].width : 0; }

uint32_t DatTable::raw_max(int field) const {
  switch (width(field)) {
    case 1: return 0xffu;
    case 2: return 0xffffu;
    case 4: return 0xffffffffu;
    default: return 0;
  }
}

int DatTable::scale(int field) const {
  return kind_ == DatKind::kUnits ? udta_field_scale(field) : 1;
}

int DatTable::offset(int field, int record, int component) const {
  if (!has(field) || record < 0 || record >= records(field) || component < 0 ||
      component >= per_record(field)) {
    return -1;
  }
  // The file has no useDefaultData word, so every offset is two short.
  return segment_offset(table_, count_, field) - 2 + (record * per_record(field) + component) * width(field);
}

bool DatTable::get_raw(int field, int record, int component, uint32_t& out) const {
  const int at = offset(field, record, component);
  if (at < 0) return false;
  const uint8_t* p = bytes_.data() + at;
  out = 0;
  for (int i = width(field) - 1; i >= 0; i--) out = (out << 8) | p[i];
  return true;
}

bool DatTable::set_raw(int field, int record, int component, uint32_t value, std::string& error) {
  const int at = offset(field, record, component);
  if (at < 0) {
    error = "No such field, record or component in this table.";
    return false;
  }
  if (value > raw_max(field)) {
    error = std::string("Field '") + table_[field].name + "' stores " + std::to_string(width(field)) +
            " byte(s); its maximum is " + std::to_string(raw_max(field)) + ".";
    return false;
  }
  for (int i = 0; i < width(field); i++) bytes_[size_t(at + i)] = uint8_t(value >> (8 * i));
  return true;
}

bool DatTable::get(int field, int record, int component, int64_t& out) const {
  uint32_t raw = 0;
  if (!get_raw(field, record, component, raw)) return false;
  out = int64_t(raw) * scale(field);
  return true;
}

bool DatTable::set(int field, int record, int component, int64_t value, std::string& error) {
  if (!has(field)) {
    error = "No such field in this table.";
    return false;
  }
  const std::string name = table_[field].name;
  const int step = scale(field);
  if (value < 0) {
    error = "Field '" + name + "' cannot be negative.";
    return false;
  }
  if (step != 1 && value % step != 0) {
    error = "Field '" + name + "' is stored in steps of " + std::to_string(step) + ".";
    return false;
  }
  const int64_t top = int64_t(raw_max(field)) * step;
  if (value > top) {
    error = "Field '" + name + "' tops out at " + std::to_string(top) + ".";
    return false;
  }
  return set_raw(field, record, component, uint32_t(value / step), error);
}

std::vector<DatChange> DatTable::diff(const DatTable& other) const {
  std::vector<DatChange> out;
  if (other.kind_ != kind_) return out;
  for (int field = 1; field < count_; field++) {
    if (!other.has(field)) continue;
    for (int record = 0; record < records(field); record++) {
      for (int component = 0; component < per_record(field); component++) {
        uint32_t mine = 0, theirs = 0;
        get_raw(field, record, component, mine);
        other.get_raw(field, record, component, theirs);
        if (mine != theirs) out.push_back({field, record, component, mine, theirs});
      }
    }
  }
  return out;
}

int DatTable::reset_record(int record, const DatTable& from) {
  if (from.kind_ != kind_) return 0;
  int changed = 0;
  std::string ignored;
  for (int field = 1; field < count_; field++) {
    if (!from.has(field) || record >= records(field)) continue;
    for (int component = 0; component < per_record(field); component++) {
      uint32_t mine = 0, was = 0;
      get_raw(field, record, component, mine);
      if (!from.get_raw(field, record, component, was) || mine == was) continue;
      set_raw(field, record, component, was, ignored);
      changed++;
    }
  }
  return changed;
}

}  // namespace w2r
}  // namespace pf
