// Rebuilding ai.bin so a script can change size: "Make room".
//
// AiBin::to_bytes keeps every script where it was, which is safe and is also a
// ceiling: a script cannot grow by a byte. This lays the file out afresh, as a
// linker does, and fixes up every pointer. It is tractable because the pointer
// set is small and enumerable; the shipped file has exactly three kinds:
//
//   84   slot offsets in the table at 0..167
//   162  header words, two per script, aiming at its build list and rate table
//   80   goto operands
//
// and because of one measured fact: no goto crosses a script. All 75 in-script
// gotos target their own script and the other 5 the shared routine at 170, so
// moving a script means rewriting only its own jumps.
//
// The data the header words point at is pooled (58 of the 162 land inside slot
// $53's extent, the rest in other scripts' trailers) and nothing marks where
// one list ends. So this never owns that data: each region moves as an opaque
// block and the pointers are mapped through, which needs no boundaries.

#include <algorithm>
#include <cstdio>
#include <map>

#include "ai_bin.hpp"

namespace pf {
namespace w2r {
namespace {

/// Offsets are 16-bit, so this is the hard ceiling on the whole file.
constexpr int kMaxSize = 0xffff;

void put16(uint8_t* p, int v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
}

/// One span of the file, in emission order: a block of bytes that moves as a
/// unit, or a script's code, which may also change length.
struct Chunk {
  std::string name;
  int old_start = 0;
  int old_length = 0;
  int new_start = 0;
  std::vector<uint8_t> bytes;
  /// The script this chunk is the code of, if it is code.
  const AiScript* script = nullptr;
  /// A second copy of an aliased script's code. It has no old address of its
  /// own, so it takes no part in mapping; it is only ever a destination.
  bool copy = false;

  bool resized() const { return !copy && int(bytes.size()) != old_length; }
  int delta() const { return new_start - old_start; }
};

std::string describe(const AiInstruction& i) {
  char buf[64];
  if (i.operands.empty()) {
    std::snprintf(buf, sizeof(buf), "opcode %02X", i.opcode);
  } else {
    std::snprintf(buf, sizeof(buf), "opcode %02X with %d operand byte(s)", i.opcode, int(i.operands.size()));
  }
  return buf;
}

std::vector<uint8_t> slice(const std::vector<uint8_t>& data, int from, int to) {
  return std::vector<uint8_t>(data.begin() + from, data.begin() + to);
}

/// Follows an address through the move. Anything outside every span, past
/// the end or never a pointer, passes through: changing it would be a guess.
int map_address(const std::vector<Chunk>& chunks, int value, bool& moved, std::string& problem) {
  moved = false;
  problem.clear();
  for (const Chunk& chunk : chunks) {
    if (chunk.copy) continue;
    if (value < chunk.old_start || value >= chunk.old_start + chunk.old_length) continue;
    // A span whose length changed can only be aimed at by its first byte:
    // anything further in was an offset into content that changed shape.
    if (chunk.resized() && value != chunk.old_start) {
      problem = "is inside \"" + chunk.name + "\", which changed size";
      return value;
    }
    moved = chunk.delta() != 0;
    return value + chunk.delta();
  }
  return value;
}

bool plan(const AiBin& file, bool separate, std::vector<Chunk>& chunks,
          std::vector<int>& slot_chunks, int& separated, std::string& error) {
  slot_chunks.assign(AiBin::kScriptCount, -1);
  separated = 0;

  Chunk table;
  table.name = "offset table";
  table.old_length = AiBin::kHeaderSize;
  table.bytes.assign(AiBin::kHeaderSize, 0);   // filled in by the relink
  chunks.push_back(std::move(table));

  int first_script = file.length();
  for (const AiScript& s : file.scripts) {
    if (!s.empty) first_script = std::min(first_script, s.offset);
  }

  // Between the table and the shared routine sit a couple of bytes that belong
  // to neither. Verbatim, and they never move, but they are still a span.
  const int shared_start = file.shared_routine ? file.shared_routine->offset : first_script;
  if (shared_start > AiBin::kHeaderSize) {
    Chunk pre;
    pre.name = "pre-shared";
    pre.old_start = AiBin::kHeaderSize;
    pre.old_length = shared_start - AiBin::kHeaderSize;
    pre.bytes = slice(file.original(), AiBin::kHeaderSize, shared_start);
    chunks.push_back(std::move(pre));
  }

  if (file.shared_routine) {
    // Split like any script: its code can grow, and what follows the goto is
    // data that other things address, so it moves as a block of its own.
    const AiScript& routine = *file.shared_routine;
    Chunk code;
    code.name = "shared routine";
    code.old_start = routine.offset;
    code.old_length = routine.trailer.empty() ? int(routine.original.size()) : routine.trailer_start;
    AiBin::encode_script(routine, false, false, code.bytes, error);
    code.script = &routine;
    chunks.push_back(std::move(code));
    if (!routine.trailer.empty()) {
      Chunk trailer;
      trailer.name = "shared routine trailer";
      trailer.old_start = routine.offset + routine.trailer_start;
      trailer.old_length = int(routine.trailer.size());
      trailer.bytes = routine.trailer;
      chunks.push_back(std::move(trailer));
    }
  }

  // Scripts in file order. Slots naming one offset are one script; the extra
  // slots get a copy of the code only if asked, since the trailer cannot be
  // duplicated: other scripts point into it by absolute address.
  std::map<int, std::vector<const AiScript*>> groups;
  for (const AiScript& s : file.scripts) {
    if (!s.empty) groups[s.offset].push_back(&s);   // index order within a group
  }
  for (const auto& group : groups) {
    const std::vector<const AiScript*>& slots = group.second;
    // Aliased slots are separate objects parsed from the same bytes, so an
    // edit lands on one of them. Keeping them together means choosing, and
    // choosing between two different edits would be guessing.
    std::vector<const AiScript*> edited;
    for (const AiScript* s : slots) {
      if (s->modified) edited.push_back(s);
    }
    if (!separate && edited.size() > 1) {
      std::string names;
      for (size_t i = 0; i < edited.size(); i++) {
        if (i) names += " and ";
        names += "\"" + edited[i]->name() + "\"";
      }
      error = names + " are the same script and have both been edited. Turn on separating "
                      "shared slots, or undo one of them.";
      return false;
    }
    const AiScript* script = separate || edited.empty() ? slots[0] : edited[0];
    const int code_length = script->trailer.empty() ? int(script->original.size()) : script->trailer_start;

    Chunk code;
    code.name = script->name() + " code";
    code.old_start = script->offset;
    code.old_length = code_length;
    AiBin::encode_script(*script, true, false, code.bytes, error);
    code.script = script;
    const int code_at = int(chunks.size());
    chunks.push_back(std::move(code));
    for (const AiScript* slot : slots) slot_chunks[size_t(slot->index)] = code_at;

    if (!script->trailer.empty()) {
      Chunk trailer;
      trailer.name = script->name() + " trailer";
      trailer.old_start = script->offset + script->trailer_start;
      trailer.old_length = int(script->trailer.size());
      trailer.bytes = script->trailer;
      chunks.push_back(std::move(trailer));
    }

    if (!separate || slots.size() == 1) continue;
    // Each separated slot is emitted from its own parsed script, which is what
    // keeps an edit to one from being overwritten by the copy the others hold.
    for (size_t k = 1; k < slots.size(); k++) {
      Chunk twin;
      twin.name = slots[k]->name() + " code (separated copy)";
      twin.old_start = script->offset;
      twin.old_length = code_length;
      AiBin::encode_script(*slots[k], true, false, twin.bytes, error);
      twin.script = slots[k];
      twin.copy = true;
      slot_chunks[size_t(slots[k]->index)] = int(chunks.size());
      chunks.push_back(std::move(twin));
      separated++;
    }
  }
  return true;
}

bool patch_header(std::vector<Chunk>& chunks, Chunk& chunk, const AiScript& script, int at,
                  uint16_t value, bool build_list, AiRebuildReport& report, std::string& error) {
  // Slot $53 is not a script: its first word is 255, which lands in the
  // offset table, and its second is past the end. Those are not pointers, and
  // resolving them would be inventing a meaning. Carried through.
  int pointer = value;
  bool moved = false;
  std::string problem;
  if (!build_list || script.has_build_list) pointer = map_address(chunks, value, moved, problem);
  if (!problem.empty()) {
    error = "\"" + script.name() + "\" points at byte " + std::to_string(value) + " for its " +
            (build_list ? "build list" : "rate table") + ", which " + problem +
            ". The rebuild was abandoned and nothing was written.";
    return false;
  }
  if (moved) report.pointers_rewritten++;
  put16(chunk.bytes.data() + at, pointer);
  return true;
}

/// Where a goto should aim now. Its own script first, against the code as it
/// stands in memory rather than on disk: the editor renumbers rows as they
/// are added and removed, so a jump refers to the layout in front of the user.
bool map_goto(std::vector<Chunk>& chunks, const Chunk& chunk, const AiScript& script, int value,
              AiRebuildReport& report, int& mapped, std::string& error) {
  if (value >= script.offset && value < script.offset + int(chunk.bytes.size())) {
    report.pointers_rewritten++;
    mapped = value - script.offset + chunk.new_start;
    return true;
  }
  bool moved = false;
  std::string problem;
  mapped = map_address(chunks, value, moved, problem);
  if (!problem.empty()) {
    error = "\"" + script.name() + "\" jumps to byte " + std::to_string(value) + ", which " + problem +
            ". The rebuild was abandoned and nothing was written.";
    return false;
  }
  if (moved) report.pointers_rewritten++;
  return true;
}

bool relink(std::vector<Chunk>& chunks, const std::vector<int>& slot_chunks,
            AiRebuildReport& report, std::string& error) {
  Chunk& table = chunks[0];
  for (int i = 0; i < AiBin::kScriptCount; i++) {
    const int at = slot_chunks[size_t(i)];
    put16(table.bytes.data() + i * 2, at < 0 ? 0 : chunks[size_t(at)].new_start);
    if (at >= 0) report.pointers_rewritten++;
  }
  for (Chunk& chunk : chunks) {
    if (!chunk.script) continue;
    const AiScript& script = *chunk.script;
    const bool has_header = script.index >= 0;
    if (has_header) {
      if (!patch_header(chunks, chunk, script, 0, script.header0, true, report, error)) return false;
      if (!patch_header(chunks, chunk, script, 2, script.header1, false, report, error)) return false;
    }
    // Goto operands, found by walking the instructions the bytes came from.
    int at = has_header ? 4 : 0;
    for (const AiInstruction& i : script.instructions) {
      if (i.opcode == kAiGoto && !i.unknown) {
        int mapped = 0;
        if (!map_goto(chunks, chunk, script, i.word(), report, mapped, error)) return false;
        put16(chunk.bytes.data() + at + 1, mapped);
      }
      at += i.length();
    }
  }
  return true;
}

/// Reads the result back before anyone may keep it. A linker that gets a
/// fixup wrong makes a file that looks fine and plays wrong.
bool verify(const std::vector<uint8_t>& output, const std::vector<Chunk>& chunks,
            const std::vector<int>& slot_chunks, std::string& error) {
  std::string why;
  std::unique_ptr<AiBin> back = AiBin::parse(output, &why);
  if (!back) {
    error = "The rebuilt file could not be read back: " + why + "\n\nNothing was written.";
    return false;
  }
  for (int i = 0; i < AiBin::kScriptCount; i++) {
    const AiScript& now = back->scripts[size_t(i)];
    const int at = slot_chunks[size_t(i)];
    if (at < 0) {
      if (!now.empty) {
        error = "Slot " + std::to_string(i) + " should be empty but is not.";
        return false;
      }
      continue;
    }
    const Chunk& chunk = chunks[size_t(at)];
    if (now.offset != chunk.new_start) {
      error = "Slot " + std::to_string(i) + " was written pointing at " + std::to_string(now.offset) +
              ", not " + std::to_string(chunk.new_start) + ".";
      return false;
    }
    const std::vector<AiInstruction>& wanted = chunk.script->instructions;
    if (now.instructions.size() != wanted.size()) {
      error = "\"" + now.name() + "\" read back with " + std::to_string(now.instructions.size()) +
              " instructions, not the " + std::to_string(wanted.size()) + " it was built from.";
      return false;
    }
    // Counting is not enough: the right number of instructions with the wrong
    // bytes in them is the failure that reaches the game looking healthy.
    for (size_t k = 0; k < wanted.size(); k++) {
      const AiInstruction& was = wanted[k];
      const AiInstruction& is = now.instructions[k];
      if (is.opcode == was.opcode && is.operands == was.operands) continue;
      // A goto's operand is meant to change; its target is checked below.
      if (was.opcode == kAiGoto && is.opcode == was.opcode) continue;
      error = "\"" + now.name() + "\" instruction " + std::to_string(k) + " read back as " + describe(is) +
              ", not the " + describe(was) + " it was built from. Nothing was written.";
      return false;
    }
  }
  for (const AiScript& script : back->scripts) {
    for (const AiInstruction& i : script.instructions) {
      if (i.opcode != kAiGoto || i.unknown) continue;
      // Only that it lands inside the file. An instruction-boundary check was
      // tried and does not hold: ai.bin carries one instruction the decoder
      // cannot size, so the walk drifts after it and the game's own file
      // reports as corrupt.
      const int target = i.word();
      if (target < AiBin::kHeaderSize || target >= int(output.size())) {
        error = "\"" + script.name() + "\" would jump to byte " + std::to_string(target) +
                ", which is outside the " + std::to_string(output.size()) + "-byte file. Nothing was written.";
        return false;
      }
    }
  }
  return true;
}

}  // namespace

std::string AiRebuildReport::summary() const {
  std::string text = std::to_string(old_size) + " \xe2\x86\x92 " + std::to_string(new_size) + " bytes, " +
                     std::to_string(scripts_moved) + " script(s) moved, " +
                     std::to_string(pointers_rewritten) + " pointer(s) rewritten";
  if (slots_separated > 0) text += ", " + std::to_string(slots_separated) + " shared slot(s) separated";
  return text;
}

bool ai_rebuild(const AiBin& file, bool separate, std::vector<uint8_t>& out,
                AiRebuildReport& report, std::string& error) {
  std::vector<Chunk> chunks;
  std::vector<int> slot_chunks;
  int separated = 0;
  error.clear();
  if (!plan(file, separate, chunks, slot_chunks, separated, error)) return false;
  if (!error.empty()) return false;

  int at = 0;
  for (Chunk& chunk : chunks) {
    chunk.new_start = at;
    at += int(chunk.bytes.size());
  }
  if (at > kMaxSize) {
    error = "The rebuilt file would be " + std::to_string(at) + " bytes. Offsets in this format are "
            "16-bit, so " + std::to_string(kMaxSize) + " is the most it can hold. Remove some instructions.";
    return false;
  }

  report = AiRebuildReport();
  report.old_size = file.length();
  report.new_size = at;
  report.slots_separated = separated;
  for (const Chunk& chunk : chunks) {
    if (chunk.script && !chunk.copy && chunk.new_start != chunk.old_start) report.scripts_moved++;
  }
  if (!relink(chunks, slot_chunks, report, error)) return false;

  std::vector<uint8_t> output(size_t(at), 0);
  for (const Chunk& chunk : chunks) {
    std::copy(chunk.bytes.begin(), chunk.bytes.end(), output.begin() + chunk.new_start);
  }
  if (!verify(output, chunks, slot_chunks, error)) return false;
  out = std::move(output);
  return true;
}

}  // namespace w2r
}  // namespace pf
