// `Rez/ai.bin` as a model that can be edited and written back.
//
// ai_script.cpp's viewer reads through this, so there is one reading of the
// file. Ported from RuneFoundry's AiFile, AiLinker, AiText, AiTables, AiNames,
// AiTemplates and AiAdvice, which were checked against every script the
// Remastered game ships; the game addresses in the comments are theirs.
//
// Layout, derived from the file and cross-checked against WarDraft's compiler
// include:
//
//   0..167    84 uint16 offsets, one per AI slot, in AIEd.ini's $00-$53 order
//   ...       each script: two uint16 pointers, then a bytecode stream
//
//   00 vv nn      var  <variable> = <value>
//   01 llll       goto <offset>         ends the script; the AI loops
//   02 llllllll   sleep <ticks>
//   03 nn         wait <condition>
//
// Anything else is kept byte for byte as an unknown instruction that runs to
// the end of its script, so an unedited file always writes back identical.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace pf {
namespace w2r {

constexpr uint8_t kAiVar = 0x00;
constexpr uint8_t kAiGoto = 0x01;
constexpr uint8_t kAiSleep = 0x02;
constexpr uint8_t kAiWait = 0x03;

struct AiInstruction {
  uint8_t opcode = 0;
  std::vector<uint8_t> operands;
  /// Not an opcode the decoder knows: `operands` hold the rest of the script.
  bool unknown = false;

  int length() const { return 1 + int(operands.size()); }
  uint16_t word() const;
  uint32_t dword() const;

  static AiInstruction var(uint8_t variable, uint8_t value);
  static AiInstruction go_to(uint16_t offset);
  static AiInstruction sleep(uint32_t ticks);
  static AiInstruction wait(uint8_t condition);
};

bool operator==(const AiInstruction& a, const AiInstruction& b);

struct AiScript {
  /// Slot number, or -1 for the shared routine.
  int index = 0;
  /// Where it sits in the file it was read from.
  int offset = 0;
  /// The two uint16 pointers every script begins with: its build list, then
  /// its rate table. Carried through untouched.
  uint16_t header0 = 0;
  uint16_t header1 = 0;
  std::vector<AiInstruction> instructions;
  /// Bytes after the terminating goto. Not padding: build lists and rate
  /// tables live here, and 91 of the file's 95 pointers aim into some
  /// script's trailer, so it stays at its byte position.
  std::vector<uint8_t> trailer;
  /// Where the trailer starts, from the script's own offset.
  int trailer_start = 0;
  std::vector<uint8_t> original;
  /// What header0 points at, read to the first 0xFF and never past 64
  /// entries, which is where the game's own walk at 0x4ae160 stops.
  std::vector<uint8_t> build_list;
  /// False when header0 aims at something that is not a build list: slot $53
  /// has 255 there, which lands in the offset table.
  bool has_build_list = false;
  bool modified = false;
  /// Other slots pointing at these same bytes; editing one edits both.
  std::vector<int> shared_with;
  /// Where the terminating goto lands when that is outside the script, or -1.
  int jumps_away_to = -1;
  /// An unused slot: its offset is zero. Community AI sets leave $53 so.
  bool empty = false;

  static constexpr int kHeaderLength = 4;

  std::string name() const;
  /// Bytes the code may take, header included. A script with a trailer stops
  /// at it: the bytes after are someone's build list, addressed absolutely.
  int code_capacity() const;
  int code_length() const;
  bool is_stub() const { return jumps_away_to >= 0 && instructions.size() <= 1; }
  /// The item at a build-list position, or -1.
  int build_item_at(int index) const;
  /// What a build limit (variable $22) means for this script, or empty.
  std::string describe_build_limit(int limit) const;
};

class AiBin {
 public:
  static constexpr int kScriptCount = 84;
  static constexpr int kHeaderSize = kScriptCount * 2;
  /// The most build-list entries the game looks at (0x4ae160 stops at 64).
  static constexpr int kBuildListMax = 64;
  /// "var n, value" writes byte n of the player's 48-byte AI state with no
  /// bounds check (0x4ca140), so 0x30 and up writes the next player's.
  static constexpr uint8_t kMaxVariable = 0x2f;

  static bool looks_like(const uint8_t* data, size_t size);
  /// Null with a reason when the bytes are not an ai.bin.
  static std::unique_ptr<AiBin> parse(const std::vector<uint8_t>& data, std::string* error);

  std::vector<AiScript> scripts;
  /// The routine the stub scripts jump into: no slot of its own and no
  /// header words. Five scripts share it, so an edit here reaches all five.
  std::unique_ptr<AiScript> shared_routine;
  int shared_code_start = kHeaderSize;

  int length() const { return int(original_.size()); }
  int shared_code_length() const { return int(gap_.size()); }
  const std::vector<uint8_t>& original() const { return original_; }

  /// The file with every script at the offset it already had. A rewritten
  /// script must fit the room it occupied: the file is full of 16-bit pointers
  /// into itself, and moving anything by a byte breaks them silently.
  bool to_bytes(std::vector<uint8_t>& out, std::string& error) const;

  std::string describe() const;

  /// The script as bytes. With `trailer`, padded to where the trailer sits and
  /// followed by it; without, the code at its natural length.
  static bool encode_script(const AiScript& script, bool header, bool trailer,
                            std::vector<uint8_t>& out, std::string& error);

 private:
  std::vector<uint8_t> original_;
  std::vector<uint8_t> gap_;
};

// ---------------------------------------------------------------- linker

struct AiRebuildReport {
  int old_size = 0;
  int new_size = 0;
  int scripts_moved = 0;
  int slots_separated = 0;
  int pointers_rewritten = 0;
  std::string summary() const;
};

/// Lays the file out afresh so scripts can change size, then fixes up every
/// pointer: what "Make room" does. `separate` gives each aliased slot its own
/// copy of the code. The output is re-read and checked before it is returned.
bool ai_rebuild(const AiBin& file, bool separate, std::vector<uint8_t>& out,
                AiRebuildReport& report, std::string& error);

// ------------------------------------------------------------------ text

/// Game ticks per second, used only to show a sleep as a duration and to turn
/// a wave's delay into ticks. A setting, not a fact: 52 is a community
/// measurement at the faster speed (sleep 27000 timed at 518 s).
int ai_ticks_per_second();
void ai_set_ticks_per_second(int ticks);
std::string ai_describe_ticks(uint32_t ticks);

/// One script as the editor's text: each line carries its reading as a
/// trailing comment, which the assembler ignores.
std::string ai_to_text(const AiScript& script);
/// The text back into instructions. False with "Line N: ..." on the first
/// line it cannot read, rather than half a script.
bool ai_from_text(const std::string& text, std::vector<AiInstruction>& out, std::string& error);

struct AiTextCheck {
  std::vector<AiInstruction> instructions;
  int bytes = 0;
  /// Empty when usable.
  std::string problem;
  bool usable() const { return problem.empty() && !instructions.empty(); }
};
/// Whether pasted text could be used in a slot with `capacity` bytes of code.
AiTextCheck ai_check_text(const std::string& text, int capacity);

/// An instruction as a sentence. `script` (may be null) lets a build limit
/// say where the building stops.
std::string ai_describe(const AiInstruction& instruction, const AiScript* script);
std::string ai_describe_var(uint8_t variable, uint8_t value, const AiScript* script);
bool ai_is_unit_count_variable(uint8_t variable);

// ---------------------------------------------------------------- tables

/// The 84 slot names, from WarDraft's AIEd.ini.
const char* ai_slot_name(int index);
/// WarDraft's identifier for a variable (aidefs.inc), or null.
const char* ai_variable_identifier(uint8_t number);
/// A variable as someone deciding what a script should do reads it.
std::string ai_variable_name(uint8_t number);
bool ai_is_build_item(uint8_t number);
/// Why a setting matters, where its name is not enough; null otherwise.
const char* ai_variable_note(uint8_t number);
/// A wait condition, short ("a Keep / Stronghold"), and AIEd.ini's long form.
std::string ai_wait_short(uint8_t condition);
std::string ai_wait_name(uint8_t condition);
/// A build-list item code, named.
std::string ai_item_name(uint8_t code);
bool ai_is_known_item(uint8_t code);
bool ai_is_plausible_item(uint8_t code);
/// The labelled variables, in number order, and the named waits.
const std::vector<uint8_t>& ai_variables_ordered();
const std::vector<uint8_t>& ai_waits_ordered();

// ------------------------------------------------------------- templates

/// The setup block 78 of the 84 shipped scripts open with, in their order.
std::vector<AiInstruction> ai_standard_setup();
bool ai_is_setup_variable(uint8_t variable);
int ai_setup_variable_count();

enum class AiDomain { kLand, kNaval, kAir };
/// The unit-count variables each kind of attack is made of.
std::vector<uint8_t> ai_units_for(AiDomain domain);

struct AiAttackPart {
  AiDomain domain = AiDomain::kLand;
  uint8_t party_size = 3;
  /// (unit variable, count); a count of zero is left out, since zero tells
  /// the computer to stop making that unit.
  std::vector<std::pair<uint8_t, uint8_t>> builds;
};
/// One wave in the shape the game's 480 use: one sleep, then per part the
/// builds, the party size and its multiplier, the wait and the launch.
std::vector<AiInstruction> ai_attack_wave(const std::vector<AiAttackPart>& parts,
                                          int delay_seconds);

// ---------------------------------------------------------------- advice

/// What the file itself proves wrong, whatever the map. Empty when nothing.
std::string ai_advice(const AiScript& script, const AiInstruction& instruction);
/// What only looks wrong: a map can hand its player a starting army.
std::string ai_caution(const AiScript& script, const AiInstruction& instruction);

// ------------------------------------------------------------------ rows

/// What a row of the block editor does, phrased as an action rather than as
/// the byte it writes: queueing, unit targets and launching are all var.
enum class AiAction {
  kQueueBuilding,
  kBuildUnits,
  kAttackParty,
  kLaunchAttack,
  kRearmAttack,
  kWait,
  kSleep,
  kGoTo,
  kSetVariable,
  kOther,
};
constexpr int kAiActionCount = 9;   ///< offered actions; kOther is never offered
const char* ai_action_label(AiAction action);
AiAction ai_action_of(const AiInstruction& instruction);
/// The row rewritten as another action, with a sensible starting value.
AiInstruction ai_with_action(const AiInstruction& instruction, AiAction action);
/// The subjects an action offers in its second dropdown.
std::vector<uint8_t> ai_subjects_for(AiAction action);
/// A row from its parts, or false with why it cannot be written.
bool ai_make_instruction(uint8_t opcode, uint8_t target, uint32_t value,
                         AiInstruction& out, std::string& error);
/// The extra reading a row shows after its controls; empty for the rows
/// whose controls already say everything.
std::string ai_row_summary(const AiInstruction& instruction, const AiScript* script,
                           bool jumps_away);

}  // namespace w2r
}  // namespace pf
