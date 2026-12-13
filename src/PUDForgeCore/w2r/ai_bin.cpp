#include "ai_bin.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace pf {
namespace w2r {
namespace {

int u16(const uint8_t* p) { return int(p[0]) | (int(p[1]) << 8); }

void put16(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
}

/// Operand bytes for an opcode, or -1 for one the decoder does not know.
int operand_length(uint8_t opcode) {
  switch (opcode) {
    case kAiVar: return 2;
    case kAiGoto: return 2;
    case kAiSleep: return 4;
    case kAiWait: return 1;
    default: return -1;
  }
}

void decode(const std::vector<uint8_t>& raw, AiScript& script, size_t start) {
  size_t p = start;
  while (p < raw.size()) {
    const uint8_t opcode = raw[p];
    const int operands = operand_length(opcode);
    if (operands < 0 || p + 1 + size_t(operands) > raw.size()) {
      // Not something this can read: keep the rest byte for byte.
      AiInstruction kept;
      kept.opcode = opcode;
      kept.operands.assign(raw.begin() + long(p) + 1, raw.end());
      kept.unknown = true;
      script.instructions.push_back(std::move(kept));
      script.trailer_start = int(raw.size());
      return;
    }
    AiInstruction one;
    one.opcode = opcode;
    one.operands.assign(raw.begin() + long(p) + 1, raw.begin() + long(p) + 1 + operands);
    script.instructions.push_back(std::move(one));
    p += 1 + size_t(operands);
    if (opcode == kAiGoto) {
      // The script ends here. What follows is not ours to move.
      script.trailer_start = int(p);
      script.trailer.assign(raw.begin() + long(p), raw.end());
      return;
    }
  }
}

}  // namespace

uint16_t AiInstruction::word() const {
  return operands.size() >= 2 ? uint16_t(u16(operands.data())) : 0;
}

uint32_t AiInstruction::dword() const {
  if (operands.size() < 4) return 0;
  return uint32_t(operands[0]) | (uint32_t(operands[1]) << 8) |
         (uint32_t(operands[2]) << 16) | (uint32_t(operands[3]) << 24);
}

AiInstruction AiInstruction::var(uint8_t variable, uint8_t value) {
  AiInstruction i;
  i.opcode = kAiVar;
  i.operands = {variable, value};
  return i;
}

AiInstruction AiInstruction::go_to(uint16_t offset) {
  AiInstruction i;
  i.opcode = kAiGoto;
  i.operands = {uint8_t(offset), uint8_t(offset >> 8)};
  return i;
}

AiInstruction AiInstruction::sleep(uint32_t ticks) {
  AiInstruction i;
  i.opcode = kAiSleep;
  i.operands = {uint8_t(ticks), uint8_t(ticks >> 8), uint8_t(ticks >> 16), uint8_t(ticks >> 24)};
  return i;
}

AiInstruction AiInstruction::wait(uint8_t condition) {
  AiInstruction i;
  i.opcode = kAiWait;
  i.operands = {condition};
  return i;
}

bool operator==(const AiInstruction& a, const AiInstruction& b) {
  return a.opcode == b.opcode && a.unknown == b.unknown && a.operands == b.operands;
}

std::string AiScript::name() const {
  if (index < 0) return "The shared routine";
  return ai_slot_name(index);
}

int AiScript::code_capacity() const {
  return trailer.empty() ? int(original.size()) : trailer_start;
}

int AiScript::code_length() const {
  int total = kHeaderLength;
  for (const AiInstruction& i : instructions) total += i.length();
  return total;
}

int AiScript::build_item_at(int at) const {
  if (!has_build_list || at < 0 || at >= int(build_list.size())) return -1;
  return build_list[size_t(at)];
}

std::string AiScript::describe_build_limit(int limit) const {
  if (!has_build_list) return "";
  // A list that begins with the terminator builds nothing, and the game reads
  // it that way: the walk at 0x4da300 stops before its first entry. Orc 4 is
  // like this, and "build everything" of an empty list would be a lie.
  if (build_list.empty()) return "This script has no build list, so this does nothing";
  // Not a position but a limit: the game works the list while the entry
  // number is below it (0x4da300), so the true reading is where it stops.
  if (limit <= 0) return "Build nothing from the build list";
  if (limit >= int(build_list.size())) return "Build everything in the build list";
  const uint8_t last = build_list[size_t(limit) - 1];
  return ai_is_known_item(last) ? "Build the list down to " + ai_item_name(last) : "";
}

bool AiBin::looks_like(const uint8_t* data, size_t size) {
  if (!data || size < size_t(kHeaderSize) + 8) return false;
  int used = 0;
  for (int i = 0; i < kScriptCount; i++) {
    const int offset = u16(data + i * 2);
    if (offset == 0) continue;   // an empty slot
    if (offset < kHeaderSize || size_t(offset) >= size) return false;
    used++;
  }
  return used > 0;
}

std::unique_ptr<AiBin> AiBin::parse(const std::vector<uint8_t>& data, std::string* error) {
  if (!looks_like(data.data(), data.size())) {
    if (error) *error = "Not an ai.bin: the first 168 bytes are not 84 valid offsets.";
    return nullptr;
  }
  std::unique_ptr<AiBin> file(new AiBin());
  file->original_ = data;

  int offsets[kScriptCount];
  std::set<int> distinct;
  for (int i = 0; i < kScriptCount; i++) {
    offsets[i] = u16(data.data() + i * 2);
    if (offsets[i] > 0) distinct.insert(offsets[i]);
  }
  // Scripts tile the file from the first offset on; each runs to the next.
  const std::vector<int> sorted(distinct.begin(), distinct.end());
  file->gap_.assign(data.begin() + kHeaderSize, data.begin() + sorted[0]);

  for (int i = 0; i < kScriptCount; i++) {
    AiScript script;
    script.index = i;
    const int start = offsets[i];
    if (start == 0) {
      script.empty = true;
      file->scripts.push_back(std::move(script));
      continue;
    }
    const auto after = std::upper_bound(sorted.begin(), sorted.end(), start);
    const int next = after == sorted.end() ? int(data.size()) : *after;
    if (next - start < AiScript::kHeaderLength) {
      if (error) *error = "Not an ai.bin: script " + std::to_string(i) + " is too short for its header.";
      return nullptr;
    }
    script.offset = start;
    script.original.assign(data.begin() + start, data.begin() + next);
    script.header0 = uint16_t(u16(script.original.data()));
    script.header1 = uint16_t(u16(script.original.data() + 2));
    decode(script.original, script, AiScript::kHeaderLength);

    // A goto that leaves the script's own bytes means the code lives elsewhere.
    if (!script.instructions.empty()) {
      const AiInstruction& last = script.instructions.back();
      if (last.opcode == kAiGoto && !last.unknown) {
        const int destination = last.word();
        if (destination < start || destination >= next) script.jumps_away_to = destination;
      }
    }

    // The game walks the list at 0x4ae160 and 0x4da300: it stops at the first
    // 0xFF and never looks past 64 entries. A fixed window ran off the end into
    // whatever followed, which is where "item $E8" came from.
    if (script.header0 > kHeaderSize && script.header0 < int(data.size())) {
      size_t end = script.header0;
      while (end < data.size() && int(end) - script.header0 < kBuildListMax && data[end] != 0xff) end++;
      script.build_list.assign(data.begin() + script.header0, data.begin() + long(end));
      // Judged on the raw bytes, not the terminated list: Orc 4's list begins
      // with the terminator and is still a list.
      const size_t window = std::min<size_t>(8, data.size() - script.header0);
      int plausible = 0;
      for (size_t k = 0; k < window; k++) plausible += ai_is_plausible_item(data[script.header0 + k]);
      script.has_build_list = plausible >= 6;
    }
    file->scripts.push_back(std::move(script));
  }

  // Slots pointing at the same bytes are the same script; Human and Orc
  // variants of a mission usually are. Editing one changes both.
  std::map<int, std::vector<int>> groups;
  for (const AiScript& s : file->scripts) {
    if (!s.empty) groups[s.offset].push_back(s.index);
  }
  for (const auto& group : groups) {
    if (group.second.size() < 2) continue;
    for (int one : group.second) {
      for (int other : group.second) {
        if (other != one) file->scripts[size_t(one)].shared_with.push_back(other);
      }
    }
  }

  // Where the stubs jump is where the shared code begins; the couple of bytes
  // before it belong to neither the table nor the routine.
  int entry = 0;
  for (const AiScript& s : file->scripts) {
    if (s.jumps_away_to < kHeaderSize || s.jumps_away_to >= sorted[0]) continue;
    entry = entry == 0 ? s.jumps_away_to : std::min(entry, s.jumps_away_to);
  }
  if (entry > 0) {
    std::unique_ptr<AiScript> routine(new AiScript());
    routine->index = -1;
    routine->offset = entry;
    routine->original.assign(data.begin() + entry, data.begin() + sorted[0]);
    decode(routine->original, *routine, 0);
    file->shared_code_start = entry;
    file->shared_routine = std::move(routine);
  }
  return file;
}

bool AiBin::encode_script(const AiScript& script, bool header, bool trailer,
                          std::vector<uint8_t>& out, std::string& error) {
  out.clear();
  if (header) {
    out.resize(4);
    put16(out.data(), script.header0);
    put16(out.data() + 2, script.header1);
  }
  for (const AiInstruction& i : script.instructions) {
    out.push_back(i.opcode);
    out.insert(out.end(), i.operands.begin(), i.operands.end());
  }
  if (!trailer || script.trailer.empty()) return true;

  // Pad up to where the trailer already sits. Appending it after shorter code
  // would move data that other scripts address by absolute offset.
  const size_t target = size_t(script.trailer_start);
  if (out.size() > target) {
    error = "\"" + script.name() + "\" needs " + std::to_string(out.size()) + " bytes of code but only " +
            std::to_string(target) + " are available before the data that follows it.\n\n"
            "That data belongs to other scripts. They are build lists and rate tables the scripts "
            "point at, so it cannot be pushed along. Remove an instruction or two.";
    return false;
  }
  out.resize(target, 0);
  out.insert(out.end(), script.trailer.begin(), script.trailer.end());
  return true;
}

bool AiBin::to_bytes(std::vector<uint8_t>& out, std::string& error) const {
  out = original_;
  std::set<int> written;
  std::vector<uint8_t> encoded;
  for (const AiScript& script : scripts) {
    if (script.empty || !script.modified) continue;
    // Shared slots are one script; write it once.
    if (!written.insert(script.offset).second) continue;
    if (!encode_script(script, true, true, encoded, error)) return false;
    const size_t room = script.original.size();
    if (encoded.size() > room) {
      error = "\"" + script.name() + "\" no longer fits. It has " + std::to_string(room) +
              " bytes to work with and now needs " + std::to_string(encoded.size()) +
              ".\n\nThe scripts sit at fixed positions that the rest of the file points at, so one "
              "cannot grow into another. Remove " + std::to_string((encoded.size() - room + 2) / 3) +
              " or so instructions and try again.";
      return false;
    }
    std::copy(encoded.begin(), encoded.end(), out.begin() + script.offset);
    // What is left over is zeroed rather than holding the old script's tail.
    std::fill(out.begin() + script.offset + long(encoded.size()),
              out.begin() + script.offset + long(room), uint8_t(0));
  }
  if (shared_routine && shared_routine->modified) {
    const AiScript& routine = *shared_routine;
    if (!encode_script(routine, false, true, encoded, error)) return false;
    const size_t room = routine.original.size();
    if (encoded.size() > room) {
      error = "The shared routine no longer fits: " + std::to_string(room) + " bytes available, " +
              std::to_string(encoded.size()) + " needed.";
      return false;
    }
    std::copy(encoded.begin(), encoded.end(), out.begin() + routine.offset);
    std::fill(out.begin() + routine.offset + long(encoded.size()),
              out.begin() + routine.offset + long(room), uint8_t(0));
  }
  return true;
}

std::string AiBin::describe() const {
  int unknown = 0, total = 0, used = 0;
  for (const AiScript& s : scripts) {
    if (!s.empty) used++;
    total += int(s.instructions.size());
    for (const AiInstruction& i : s.instructions) unknown += i.unknown;
  }
  std::string text = std::to_string(used) + " AI scripts, " + std::to_string(total) + " instructions";
  if (used < kScriptCount) text += ", " + std::to_string(kScriptCount - used) + " empty";
  if (unknown > 0) text += " (" + std::to_string(unknown) + " not decoded)";
  return text;
}

}  // namespace w2r
}  // namespace pf
