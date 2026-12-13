// ai.bin as words: the text form, sentences, templates, advice and the block
// editor's rows.
//
// The bytecode reads as arithmetic ("var $14 = 5") but almost none of it is. A
// script sets the computer's targets and lets the game work toward them, so the
// useful reading is "keep 5 Footmen", not "assign 5 to variable 20".

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

#include "ai_bin.hpp"

namespace pf {
namespace w2r {
namespace {

// Not a constant: the rate depends on game speed and the reports disagree.
// 52 is a community measurement at the faster speed (sleep 27000 timed at
// 518 s); Stratagus uses 30. Tick counts are exact; only durations move.
int g_ticks_per_second = 52;

constexpr uint8_t kLandAttack = 0x09;
constexpr uint8_t kNavalAttack = 0x0A;
constexpr uint8_t kAirAttack = 0x0B;
constexpr uint8_t kStrategy = 0x0C;
constexpr uint8_t kAggression = 0x21;
constexpr uint8_t kBuildLimit = 0x22;
constexpr uint8_t kSizeLand = 0x0D;
constexpr uint8_t kPartiesLand = 0x0E;
constexpr uint8_t kSizeWater = 0x0F;
constexpr uint8_t kPartiesWater = 0x10;
constexpr uint8_t kSizeAir = 0x11;
constexpr uint8_t kPartiesAir = 0x12;

std::string hex2(uint8_t n) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02X", n);
  return buf;
}

std::string grouped(uint32_t n) {
  std::string digits = std::to_string(n), out;
  for (size_t i = 0; i < digits.size(); i++) {
    if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
    out += digits[i];
  }
  return out;
}

std::string party(uint8_t count) { return count == 1 ? "party" : "parties"; }

std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
  return s.substr(a, b - a);
}

std::vector<std::string> words(const std::string& s) {
  std::vector<std::string> out;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && s[i] == ' ') i++;
    size_t j = i;
    while (j < s.size() && s[j] != ' ') j++;
    if (j > i) out.push_back(s.substr(i, j - i));
    i = j;
  }
  return out;
}

bool parse_number(const std::string& raw, const char* what, uint32_t& value, std::string& error) {
  const std::string token = trim(raw);
  if (token.empty()) {
    error = std::string("missing ") + what + ".";
    return false;
  }
  const bool dollar = token[0] == '$';
  const bool hex = dollar || (token.size() >= 2 && token[0] == '0' && (token[1] == 'x' || token[1] == 'X'));
  const std::string digits = dollar ? token.substr(1) : hex ? token.substr(2) : token;
  uint64_t v = 0;
  bool ok = !digits.empty();
  for (char c : digits) {
    int d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else { ok = false; break; }
    v = v * (hex ? 16 : 10) + uint64_t(d);
    if (v > 0xffffffffull) { ok = false; break; }
  }
  if (!ok) {
    error = "'" + token + "' is not a number (" + what + ").";
    return false;
  }
  value = uint32_t(v);
  return true;
}

bool parse_byte(const std::string& token, const char* what, uint8_t& out, std::string& error) {
  uint32_t v = 0;
  if (!parse_number(token, what, v, error)) return false;
  if (v > 0xff) {
    error = std::string(what) + " must be 0-255.";
    return false;
  }
  out = uint8_t(v);
  return true;
}

bool parse_hex_bytes(const std::string& text, std::vector<uint8_t>& out) {
  if (text.size() % 2) return false;
  for (size_t i = 0; i < text.size(); i += 2) {
    unsigned v = 0;
    for (int k = 0; k < 2; k++) {
      const char c = text[i + size_t(k)];
      unsigned d;
      if (c >= '0' && c <= '9') d = unsigned(c - '0');
      else if (c >= 'a' && c <= 'f') d = unsigned(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') d = unsigned(c - 'A' + 10);
      else return false;
      v = v * 16 + d;
    }
    out.push_back(uint8_t(v));
  }
  return true;
}

bool argument(const std::vector<std::string>& parts, std::string& out, std::string& error) {
  if (parts.size() > 1) {
    out = parts[1];
    return true;
  }
  error = parts[0] + " needs a value.";
  return false;
}

bool parse_line(const std::string& line, AiInstruction& out, std::string& error) {
  const size_t equals = line.find('=');
  const std::string head = trim(equals == std::string::npos ? line : line.substr(0, equals));
  const std::string tail = equals == std::string::npos ? "" : trim(line.substr(equals + 1));
  const std::vector<std::string> parts = words(head);
  if (parts.empty()) {
    error = "'' is not an AI instruction.";
    return false;
  }
  const std::string keyword = lower(parts[0]);
  out = AiInstruction();

  if (keyword == "raw") {
    if (parts.size() < 2) {
      error = "raw needs an opcode byte.";
      return false;
    }
    std::vector<uint8_t> opcode;
    if (parts[1].size() > 2 || !parse_hex_bytes(parts[1].size() == 1 ? "0" + parts[1] : parts[1], opcode)) {
      error = "'" + parts[1] + "' is not an opcode byte.";
      return false;
    }
    out.opcode = opcode[0];
    if (parts.size() > 2 && !parse_hex_bytes(parts[2], out.operands)) {
      error = "'" + parts[2] + "' is not hex bytes.";
      return false;
    }
    out.unknown = true;
    return true;
  }
  if (keyword == "var") {
    if (parts.size() < 2) {
      error = "var needs a variable.";
      return false;
    }
    uint8_t number = 0;
    bool named = false;
    for (int n = 0; n < 256 && !named; n++) {
      const char* id = ai_variable_identifier(uint8_t(n));
      if (id && lower(id) == lower(parts[1])) {
        number = uint8_t(n);
        named = true;
      }
    }
    if (!named && !parse_byte(parts[1], "variable", number, error)) return false;
    // Past the end of the state this writes into the next player's, and the
    // game does not check. Refusing beats a mod that quietly breaks another
    // computer.
    if (number > AiBin::kMaxVariable) {
      error = "$" + hex2(number) + " is past the end of a computer's own settings ($" +
              hex2(AiBin::kMaxVariable) + "). Writing it would change another player's.";
      return false;
    }
    uint8_t value = 0;
    if (!parse_byte(tail, "value", value, error)) return false;
    out = AiInstruction::var(number, value);
    return true;
  }
  if (keyword == "goto") {
    std::string token;
    uint32_t v = 0;
    if (!argument(parts, token, error) || !parse_number(token, "destination", v, error)) return false;
    if (v > 0xffff) {
      error = "destination must be 0-65535.";
      return false;
    }
    out = AiInstruction::go_to(uint16_t(v));
    return true;
  }
  if (keyword == "sleep") {
    std::string token;
    uint32_t v = 0;
    if (!argument(parts, token, error) || !parse_number(token, "ticks", v, error)) return false;
    out = AiInstruction::sleep(v);
    return true;
  }
  if (keyword == "wait") {
    std::string token;
    uint8_t v = 0;
    if (!argument(parts, token, error) || !parse_byte(token, "condition", v, error)) return false;
    out = AiInstruction::wait(v);
    return true;
  }
  error = "'" + parts[0] + "' is not an AI instruction.";
  return false;
}

}  // namespace

int ai_ticks_per_second() { return g_ticks_per_second; }

void ai_set_ticks_per_second(int ticks) {
  if (ticks > 0) g_ticks_per_second = ticks;
}

std::string ai_describe_ticks(uint32_t ticks) {
  const double seconds = ticks / double(g_ticks_per_second);
  char buf[48];
  if (seconds < 60) {
    std::snprintf(buf, sizeof(buf), "%.1f", seconds);
    std::string text = buf;
    if (text.size() > 2 && text.compare(text.size() - 2, 2, ".0") == 0) text.resize(text.size() - 2);
    return text + " s";
  }
  int minutes = int(seconds / 60);
  int rest = int(std::nearbyint(seconds - minutes * 60.0));
  if (rest == 60) {
    minutes++;
    rest = 0;
  }
  return rest == 0 ? std::to_string(minutes) + " min"
                   : std::to_string(minutes) + " min " + std::to_string(rest) + " s";
}

bool ai_is_unit_count_variable(uint8_t variable) { return variable >= 0x13 && variable <= 0x20; }

std::string ai_describe_var(uint8_t variable, uint8_t value, const AiScript* script) {
  const std::string v = std::to_string(value);
  switch (variable) {
    case kLandAttack: return value == 0 ? "Rearm the land attack trigger" : "Launch the land attack";
    case kNavalAttack: return value == 0 ? "Rearm the naval attack trigger" : "Launch the naval attack";
    case kAirAttack: return value == 0 ? "Rearm the air attack trigger" : "Launch the air attack";
    case kStrategy: return value == 0 ? "Strategy off" : "Strategy on";
    case kAggression:
      if (value == 0x00) return "Play less aggressively";
      if (value == 0xff) return "Play more aggressively";
      return "Set aggressiveness to " + v;
    case kBuildLimit: {
      // A limit, not a position: the computer works the list while the entry
      // number is below it, so naming where it stops is the true reading, and
      // only a caller that knows the script's list can name it.
      if (script) {
        const std::string limit = script->describe_build_limit(value);
        if (!limit.empty()) return limit;
      }
      return value == 0 ? "Build nothing from the build list" : "Build further down the build list";
    }
    case kSizeLand: return "Land attack parties of " + v;
    case kSizeWater: return "Naval attack parties of " + v;
    case kSizeAir: return "Air attack parties of " + v;
    case kPartiesLand: return "Form " + v + " land attack " + party(value);
    case kPartiesWater: return "Form " + v + " naval attack " + party(value);
    case kPartiesAir: return "Form " + v + " air attack " + party(value);
    default: break;
  }
  // "Build up to", not "keep": every header zeroes all the unit variables and
  // one script ramps peasants 1, 9, 15, 19, 25, which as cumulative training
  // would pass the unit cap. Zero clears a standing request.
  if (ai_is_unit_count_variable(variable)) {
    return value == 0 ? "Stop building " + ai_variable_name(variable)
                      : "Build and ensure there's always " + v + " " + ai_variable_name(variable) + " in the army";
  }
  if (ai_is_build_item(variable)) {
    return value == 0 ? "Stop building " + ai_variable_name(variable)
                      : "Build and ensure there's always " + v + " " + ai_variable_name(variable);
  }
  return "Set " + ai_variable_name(variable) + " to " + v;
}

std::string ai_describe(const AiInstruction& i, const AiScript* script) {
  if (i.unknown) return "Unrecognised instruction (" + hex2(i.opcode) + ")";
  switch (i.opcode) {
    case kAiVar: return ai_describe_var(i.operands[0], i.operands[1], script);
    case kAiWait: return "Wait until " + ai_wait_short(i.operands[0]);
    case kAiSleep:
      return "Pause for ~" + ai_describe_ticks(i.dword()) + " (" + grouped(i.dword()) + " ticks)";
    case kAiGoto: return "Jump to byte " + std::to_string(i.word()) + ". The script loops here";
    default: return "Opcode " + hex2(i.opcode);
  }
}

std::string ai_to_text(const AiScript& script) {
  std::vector<std::pair<std::string, std::string>> lines;
  for (const AiInstruction& i : script.instructions) {
    std::string code;
    if (i.unknown) {
      code = "raw " + hex2(i.opcode) + " ";
      for (uint8_t b : i.operands) code += hex2(b);
    } else {
      switch (i.opcode) {
        case kAiVar: {
          const char* id = ai_variable_identifier(i.operands[0]);
          code = "var " + (id ? std::string(id) : "$" + hex2(i.operands[0])) + " = " +
                 std::to_string(i.operands[1]);
          break;
        }
        case kAiGoto: code = "goto " + std::to_string(i.word()); break;
        case kAiSleep: code = "sleep " + std::to_string(i.dword()); break;
        case kAiWait: code = "wait " + std::to_string(i.operands[0]); break;
        default: code = "raw " + hex2(i.opcode); break;
      }
    }
    lines.emplace_back(code, ai_describe(i, &script));
  }
  // One comment column, so the readings run down the right as a paragraph.
  size_t column = 0;
  for (const auto& line : lines) column = std::max(column, line.first.size() + 2);
  std::string text;
  for (const auto& line : lines) {
    std::string code = line.first;
    code.resize(column, ' ');
    text += code + "; " + line.second + "\n";
  }
  return text;
}

bool ai_from_text(const std::string& text, std::vector<AiInstruction>& out, std::string& error) {
  out.clear();
  size_t start = 0;
  int number = 0;
  while (start <= text.size()) {
    size_t end = text.find('\n', start);
    if (end == std::string::npos) end = text.size();
    std::string line = text.substr(start, end - start);
    number++;
    start = end + 1;
    const size_t comment = line.find(';');
    if (comment != std::string::npos) line.resize(comment);
    line = trim(line);
    if (line.empty()) {
      if (end == text.size()) break;
      continue;
    }
    AiInstruction one;
    std::string why;
    if (!parse_line(line, one, why)) {
      error = "Line " + std::to_string(number) + ": " + why;
      return false;
    }
    out.push_back(std::move(one));
    if (end == text.size()) break;
  }
  return true;
}

AiTextCheck ai_check_text(const std::string& text, int capacity) {
  AiTextCheck check;
  if (trim(text).empty()) {
    check.problem = "Paste a script to replace this one.";
    return check;
  }
  std::vector<AiInstruction> instructions;
  if (!ai_from_text(text, instructions, check.problem)) return check;
  if (instructions.empty()) {
    check.problem = "That has no instructions in it.";
    return check;
  }
  int bytes = 0;
  for (const AiInstruction& i : instructions) bytes += i.length();
  check.bytes = bytes;
  if (bytes > capacity) {
    check.problem = "That script needs " + std::to_string(bytes) + " bytes and this slot holds " +
                    std::to_string(capacity) + ". Take out " + std::to_string((bytes - capacity + 2) / 3) +
                    " instructions or so, or paste it into a roomier slot.";
    return check;
  }
  check.instructions = std::move(instructions);
  return check;
}

// ------------------------------------------------------------- templates

namespace {

// 78 of the 84 shipped scripts open with these 26 variables in this order.
// It differs from WarDraft's template, which leaves out items and tankers.
struct SetupEntry {
  uint8_t first, second;
};
const SetupEntry kSetup[] = {
    {0x22, 0}, {0x09, 0}, {0x0A, 0}, {0x0B, 0}, {0x0C, 1}, {0x21, 0},
    {0x0D, 0}, {0x0E, 1}, {0x0F, 0}, {0x10, 1}, {0x11, 0}, {0x12, 1},
    {0x14, 0}, {0x15, 0}, {0x17, 0}, {0x16, 0},
    {0x19, 0}, {0x1B, 0}, {0x1A, 0}, {0x1C, 0},
    {0x1D, 0}, {0x1F, 0}, {0x1E, 0}, {0x20, 0},
    {0x13, 1}, {0x18, 0},
};

}  // namespace

std::vector<AiInstruction> ai_standard_setup() {
  std::vector<AiInstruction> out;
  for (const auto& entry : kSetup) out.push_back(AiInstruction::var(entry.first, entry.second));
  return out;
}

bool ai_is_setup_variable(uint8_t variable) {
  for (const auto& entry : kSetup) {
    if (entry.first == variable) return true;
  }
  return false;
}

int ai_setup_variable_count() { return int(sizeof(kSetup) / sizeof(kSetup[0])); }

std::vector<uint8_t> ai_units_for(AiDomain domain) {
  switch (domain) {
    case AiDomain::kNaval: return {0x19, 0x1B, 0x1C, 0x1A};
    case AiDomain::kAir: return {0x1E, 0x20};
    default: return {0x14, 0x15, 0x17, 0x16, 0x1D};
  }
}

std::vector<AiInstruction> ai_attack_wave(const std::vector<AiAttackPart>& parts, int delay_seconds) {
  // Taken from the 480 waves in ai.bin: sleep, party size, wait, launch is the
  // commonest single shape (112 waves), and 322 of 480 wait right before
  // launching. 22000 ticks and parties of three are typical, to be edited.
  const uint32_t ticks = delay_seconds > 0 ? uint32_t(delay_seconds * g_ticks_per_second) : 22000u;
  std::vector<AiInstruction> wave = {AiInstruction::sleep(ticks)};
  for (const AiAttackPart& part : parts) {
    uint8_t size = 0x0D, partner = 0x0E, trigger = 0x09, condition = 0x04;
    if (part.domain == AiDomain::kNaval) {
      size = 0x0F; partner = 0x10; trigger = 0x0A; condition = 0x05;
    } else if (part.domain == AiDomain::kAir) {
      size = 0x11; partner = 0x12; trigger = 0x0B; condition = 0x06;
    }
    // Zero is left out: it tells the computer to stop making that unit, a
    // different instruction from not mentioning it.
    for (const auto& build : part.builds) {
      if (build.second > 0) wave.push_back(AiInstruction::var(build.first, build.second));
    }
    // The wait multiplies the size by its partner (0x4ca240: imul ecx, eax),
    // so setting the size alone leaves a party of 3 meaning 3, 6 or nothing.
    wave.push_back(AiInstruction::var(size, part.party_size));
    wave.push_back(AiInstruction::var(partner, 1));
    wave.push_back(AiInstruction::wait(condition));
    wave.push_back(AiInstruction::var(trigger, 1));
  }
  return wave;
}

// ---------------------------------------------------------------- advice
//
// Split in two on purpose. Advice is what the file itself proves wrong, and it
// is silent on every script the game ships. Caution is what only looks wrong:
// a map can hand its player a starting army or a finished Keep. Either matters
// because a wait does not fall through: on a false condition the interpreter
// steps back one instruction and sleeps a tick (0x4ca2d0), forever.

std::string ai_advice(const AiScript&, const AiInstruction& i) {
  if (i.unknown || i.opcode != kAiVar) return "";
  const uint8_t number = i.operands[0];
  // 0x4ca140 writes byte n of this player's 48-byte state with no bounds check.
  if (number <= AiBin::kMaxVariable) return "";
  return "$" + hex2(number) + " is past the end of this computer's own settings, so this "
         "writes into another player's. Use $09 to $2F.";
}

std::string ai_caution(const AiScript& script, const AiInstruction& i) {
  if (i.unknown || i.opcode != kAiWait) return "";
  const uint8_t condition = i.operands[0];
  if (condition == 0x01 || condition == 0x02) {
    const uint8_t wanted = condition == 0x01 ? 0x98 : 0x99;
    const char* what = condition == 0x01 ? "a Keep / Stronghold" : "a Castle / Fortress";
    if (script.has_build_list &&
        std::find(script.build_list.begin(), script.build_list.end(), wanted) == script.build_list.end()) {
      return std::string("Waits for ") + what + ", which the build list never upgrades to. It only "
             "ends if the map starts this player with one.";
    }
  }
  if (condition >= 0x04 && condition <= 0x06) {
    static const std::vector<uint8_t> kUnits[3] = {
        {0x14, 0x15, 0x16, 0x17, 0x1D, 0x1F}, {0x18, 0x19, 0x1A, 0x1B, 0x1C}, {0x1E, 0x20}};
    static const uint8_t kSize[3] = {0x0D, 0x0F, 0x11};
    static const char* const kWhere[3] = {"land", "sea", "air"};
    const int d = condition - 0x04;
    bool asks = false, builds = false;
    for (const AiInstruction& other : script.instructions) {
      if (other.unknown || other.opcode != kAiVar) continue;
      if (other.operands[0] == kSize[d] && other.operands[1] > 0) asks = true;
      const auto& units = kUnits[d];
      if (std::find(units.begin(), units.end(), other.operands[0]) != units.end() && other.operands[1] > 0) {
        builds = true;
      }
    }
    if (asks && !builds) {
      return std::string("Waits for a ") + kWhere[d] + " party, but the script never asks for " + kWhere[d] +
             " units. It only ends if the map starts this player with some.";
    }
  }
  return "";
}

// ------------------------------------------------------------------ rows

const char* ai_action_label(AiAction action) {
  switch (action) {
    case AiAction::kQueueBuilding: return "Queue building";
    case AiAction::kBuildUnits: return "Build units";
    case AiAction::kAttackParty: return "Set attack party";
    case AiAction::kLaunchAttack: return "Launch attack";
    case AiAction::kRearmAttack: return "Rearm attack";
    case AiAction::kWait: return "Wait for";
    case AiAction::kSleep: return "Sleep";
    case AiAction::kGoTo: return "Go to";
    case AiAction::kSetVariable: return "Set variable";
    default: return nullptr;
  }
}

AiAction ai_action_of(const AiInstruction& i) {
  if (i.unknown) return AiAction::kOther;
  switch (i.opcode) {
    case kAiWait: return AiAction::kWait;
    case kAiSleep: return AiAction::kSleep;
    case kAiGoto: return AiAction::kGoTo;
    case kAiVar: {
      const uint8_t target = i.operands[0];
      if (target == 0x22) return AiAction::kQueueBuilding;
      if (target >= 0x13 && target <= 0x20) return AiAction::kBuildUnits;
      if (target >= 0x0D && target <= 0x12) return AiAction::kAttackParty;
      // Same variable, different act: 1 launches, 0 rearms the trigger.
      if (target >= 0x09 && target <= 0x0B) {
        return i.operands[1] == 0 ? AiAction::kRearmAttack : AiAction::kLaunchAttack;
      }
      return AiAction::kSetVariable;
    }
    default: return AiAction::kOther;
  }
}

std::vector<uint8_t> ai_subjects_for(AiAction action) {
  std::vector<uint8_t> out;
  switch (action) {
    case AiAction::kBuildUnits:
      for (uint8_t n : ai_variables_ordered()) if (n >= 0x13 && n <= 0x20) out.push_back(n);
      break;
    case AiAction::kAttackParty:
      for (uint8_t n : ai_variables_ordered()) if (n >= 0x0D && n <= 0x12) out.push_back(n);
      break;
    case AiAction::kLaunchAttack:
    case AiAction::kRearmAttack: out = {0x09, 0x0A, 0x0B}; break;
    case AiAction::kWait: out = ai_waits_ordered(); break;
    case AiAction::kSetVariable: out = ai_variables_ordered(); break;
    default: break;
  }
  return out;
}

AiInstruction ai_with_action(const AiInstruction& i, AiAction action) {
  if (action == ai_action_of(i)) return i;
  switch (action) {
    case AiAction::kQueueBuilding: return AiInstruction::var(0x22, 0);
    case AiAction::kBuildUnits: return AiInstruction::var(0x13, 1);
    case AiAction::kAttackParty: return AiInstruction::var(0x0D, 1);
    case AiAction::kLaunchAttack: return AiInstruction::var(0x09, 1);
    case AiAction::kRearmAttack: return AiInstruction::var(0x09, 0);
    case AiAction::kSetVariable: return AiInstruction::var(0x0C, 1);
    case AiAction::kWait: return AiInstruction::wait(ai_waits_ordered().front());
    case AiAction::kSleep: return AiInstruction::sleep(500);
    // The destination is whatever the row held; the editor aims it.
    case AiAction::kGoTo: return AiInstruction::go_to(0);
    default: return i;
  }
}

bool ai_make_instruction(uint8_t opcode, uint8_t target, uint32_t value, AiInstruction& out,
                         std::string& error) {
  switch (opcode) {
    case kAiVar:
      if (target > AiBin::kMaxVariable) {
        error = "$" + hex2(target) + " writes into another player's settings. Use $09 to $2F.";
        return false;
      }
      if (value > 0xff) {
        error = "value must be 0-255";
        return false;
      }
      out = AiInstruction::var(target, uint8_t(value));
      return true;
    case kAiWait: out = AiInstruction::wait(target); return true;
    case kAiGoto:
      if (value > 0xffff) {
        error = "goto must be 0-65535";
        return false;
      }
      out = AiInstruction::go_to(uint16_t(value));
      return true;
    case kAiSleep: out = AiInstruction::sleep(value); return true;
    default:
      error = "Opcode " + hex2(opcode) + " cannot be written.";
      return false;
  }
}

std::string ai_row_summary(const AiInstruction& i, const AiScript* script, bool jumps_away) {
  // Quiet for most rows: once action and subject are dropdowns, "Build units /
  // Footmen / 6" needs no sentence. What is left is what controls cannot show.
  if (i.unknown) return "Unrecognised instruction (" + hex2(i.opcode) + "), kept as-is";
  switch (ai_action_of(i)) {
    case AiAction::kSleep: return "\xe2\x89\x88 " + ai_describe_ticks(i.dword());
    // A loop repeats what the value box shows; a jump out of the script does not.
    case AiAction::kGoTo: return jumps_away ? "jumps to shared code at " + std::to_string(i.word()) : "";
    case AiAction::kSetVariable: return ai_describe(i, script);
    case AiAction::kQueueBuilding:
      return script && script->has_build_list ? "" : "this script's build list is not readable";
    default: return "";
  }
}

}  // namespace w2r
}  // namespace pf
