// The C ABI of w2r_ai.h, w2r_dat.h, w2r_text.h and w2r_exe.h.

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../constants.hpp"
#include "../tbl.hpp"
#include "ai_bin.hpp"
#include "dat.hpp"
#include "exe_tables.hpp"
#include "pudforge/pudforge.h"
#include "strings.hpp"

struct pf_ai_bin {
  std::unique_ptr<pf::w2r::AiBin> file;
  mutable std::string last_error;
};

struct pf_dat {
  std::unique_ptr<pf::w2r::DatTable> table;
  std::string last_error;
};

struct pf_game_strings {
  std::unique_ptr<pf::w2r::GameStrings> strings;
};

namespace {

using pf::w2r::AiBin;
using pf::w2r::AiInstruction;
using pf::w2r::AiScript;

void set(pf_status* status, pf_status value) {
  if (status) *status = value;
}

int copy_out(const std::string& text, char* out, int cap) {
  if (!out || cap <= 0) return int(text.size());
  const int n = std::min(int(text.size()), cap - 1);
  std::memcpy(out, text.data(), size_t(n));
  out[n] = '\0';
  return int(text.size());
}

uint8_t* to_buffer(const std::vector<uint8_t>& bytes, size_t* out_len) {
  uint8_t* buffer = static_cast<uint8_t*>(std::malloc(bytes.empty() ? 1 : bytes.size()));
  if (!buffer) return nullptr;
  if (!bytes.empty()) std::memcpy(buffer, bytes.data(), bytes.size());
  if (out_len) *out_len = bytes.size();
  return buffer;
}

uint8_t* to_buffer(const std::string& text, size_t* out_len) {
  return to_buffer(std::vector<uint8_t>(text.begin(), text.end()), out_len);
}

AiScript* script_of(const pf_ai_bin* bin, int script) {
  if (!bin || !bin->file) return nullptr;
  if (script == PF_AI_SHARED_ROUTINE) return bin->file->shared_routine.get();
  if (script < 0 || script >= AiBin::kScriptCount) return nullptr;
  return &bin->file->scripts[size_t(script)];
}

const AiInstruction* instruction_of(const pf_ai_bin* bin, int script, int index) {
  const AiScript* s = script_of(bin, script);
  if (!s || index < 0 || index >= int(s->instructions.size())) return nullptr;
  return &s->instructions[size_t(index)];
}

void to_c(const AiInstruction& i, pf_ai_instruction* out) {
  out->opcode = i.opcode;
  out->unknown = i.unknown ? 1 : 0;
  out->target = 0;
  out->value = 0;
  out->length = i.length();
  if (i.unknown) return;
  switch (i.opcode) {
    case PF_AI_OP_VAR: out->target = i.operands[0]; out->value = i.operands[1]; break;
    case PF_AI_OP_WAIT: out->target = i.operands[0]; break;
    case PF_AI_OP_GOTO: out->value = i.word(); break;
    case PF_AI_OP_SLEEP: out->value = i.dword(); break;
    default: break;
  }
}

bool from_c(const pf_ai_instruction& in, AiInstruction& out, std::string& error) {
  if (in.unknown) {
    error = "An undecoded instruction cannot be written, only kept.";
    return false;
  }
  return pf::w2r::ai_make_instruction(in.opcode, in.target, in.value, out, error);
}

int fill(const std::vector<uint8_t>& values, uint8_t* out, int cap) {
  for (int i = 0; out && i < cap && i < int(values.size()); i++) out[i] = values[size_t(i)];
  return int(values.size());
}

int fill(const std::vector<AiInstruction>& list, pf_ai_instruction* out, int cap) {
  for (int i = 0; out && i < cap && i < int(list.size()); i++) to_c(list[size_t(i)], &out[i]);
  return int(list.size());
}

pf_status fail(const std::string& why, char* error, int cap) {
  copy_out(why, error, cap);
  return PF_ERR_MALFORMED;
}

}  // namespace

// ------------------------------------------------------------------ ai.bin

pf_ai_bin* pf_ai_bin_open_memory(const uint8_t* bytes, size_t length, pf_status* status) {
  if (!bytes) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  std::unique_ptr<AiBin> file = AiBin::parse(std::vector<uint8_t>(bytes, bytes + length), nullptr);
  if (!file) {
    set(status, PF_ERR_MALFORMED);
    return nullptr;
  }
  pf_ai_bin* bin = new pf_ai_bin();
  bin->file = std::move(file);
  set(status, PF_OK);
  return bin;
}

void pf_ai_bin_free(pf_ai_bin* bin) { delete bin; }

const char* pf_ai_bin_last_error(const pf_ai_bin* bin) { return bin ? bin->last_error.c_str() : ""; }

int pf_ai_bin_length(const pf_ai_bin* bin) { return bin && bin->file ? bin->file->length() : 0; }

int pf_ai_bin_describe(const pf_ai_bin* bin, char* out, int cap) {
  return copy_out(bin && bin->file ? bin->file->describe() : std::string(), out, cap);
}

int pf_ai_bin_has_script(const pf_ai_bin* bin, int script) { return script_of(bin, script) != nullptr; }

int pf_ai_bin_script_empty(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return !s || s->empty;
}

int pf_ai_bin_script_offset(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? s->offset : 0;
}

int pf_ai_bin_script_header(const pf_ai_bin* bin, int script, int which) {
  const AiScript* s = script_of(bin, script);
  if (!s || s->index < 0) return 0;
  return which == 0 ? s->header0 : s->header1;
}

int pf_ai_bin_script_original_length(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? int(s->original.size()) : 0;
}

int pf_ai_bin_script_trailer_start(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? s->trailer_start : 0;
}

int pf_ai_bin_script_trailer_length(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? int(s->trailer.size()) : 0;
}

int pf_ai_bin_script_capacity(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? s->code_capacity() : 0;
}

int pf_ai_bin_script_code_length(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? s->code_length() : 0;
}

int pf_ai_bin_script_jumps_away_to(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? s->jumps_away_to : -1;
}

int pf_ai_bin_script_is_stub(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s && s->is_stub();
}

int pf_ai_bin_script_shared_with(const pf_ai_bin* bin, int script, int* out, int cap) {
  const AiScript* s = script_of(bin, script);
  if (!s) return 0;
  for (int i = 0; out && i < cap && i < int(s->shared_with.size()); i++) out[i] = s->shared_with[size_t(i)];
  return int(s->shared_with.size());
}

int pf_ai_bin_script_modified(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s && s->modified;
}

int pf_ai_bin_script_has_build_list(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s && s->has_build_list;
}

int pf_ai_bin_script_build_list(const pf_ai_bin* bin, int script, uint8_t* out, int cap) {
  const AiScript* s = script_of(bin, script);
  return s ? fill(s->build_list, out, cap) : 0;
}

int pf_ai_bin_script_build_limit_text(const pf_ai_bin* bin, int script, int limit, char* out, int cap) {
  const AiScript* s = script_of(bin, script);
  return copy_out(s ? s->describe_build_limit(limit) : std::string(), out, cap);
}

int pf_ai_bin_instruction_count(const pf_ai_bin* bin, int script) {
  const AiScript* s = script_of(bin, script);
  return s ? int(s->instructions.size()) : 0;
}

pf_status pf_ai_bin_instruction(const pf_ai_bin* bin, int script, int index, pf_ai_instruction* out) {
  const AiInstruction* i = instruction_of(bin, script, index);
  if (!i || !out) return PF_ERR_OUT_OF_RANGE;
  to_c(*i, out);
  return PF_OK;
}

int pf_ai_bin_operands(const pf_ai_bin* bin, int script, int index, uint8_t* out, int cap) {
  const AiInstruction* i = instruction_of(bin, script, index);
  return i ? fill(i->operands, out, cap) : 0;
}

int pf_ai_bin_describe_instruction(const pf_ai_bin* bin, int script, int index, char* out, int cap) {
  const AiInstruction* i = instruction_of(bin, script, index);
  return copy_out(i ? pf::w2r::ai_describe(*i, script_of(bin, script)) : std::string(), out, cap);
}

int pf_ai_bin_advice(const pf_ai_bin* bin, int script, int index, char* out, int cap) {
  const AiInstruction* i = instruction_of(bin, script, index);
  return copy_out(i ? pf::w2r::ai_advice(*script_of(bin, script), *i) : std::string(), out, cap);
}

int pf_ai_bin_caution(const pf_ai_bin* bin, int script, int index, char* out, int cap) {
  const AiInstruction* i = instruction_of(bin, script, index);
  return copy_out(i ? pf::w2r::ai_caution(*script_of(bin, script), *i) : std::string(), out, cap);
}

int pf_ai_bin_row_summary(const pf_ai_bin* bin, int script, int index, char* out, int cap) {
  const AiInstruction* i = instruction_of(bin, script, index);
  if (!i) return copy_out(std::string(), out, cap);
  const AiScript* s = script_of(bin, script);
  // Only the closing goto can leave the script.
  const bool away = index == int(s->instructions.size()) - 1 && s->jumps_away_to >= 0;
  return copy_out(pf::w2r::ai_row_summary(*i, s, away), out, cap);
}

pf_status pf_ai_bin_splice(pf_ai_bin* bin, int script, int at, int remove,
                           const pf_ai_instruction* insert, int count) {
  AiScript* s = script_of(bin, script);
  if (!s || s->empty || at < 0 || remove < 0 || count < 0 || (count > 0 && !insert) ||
      at + remove > int(s->instructions.size())) {
    return PF_ERR_INVALID_ARG;
  }
  std::vector<AiInstruction> added;
  for (int k = 0; k < count; k++) {
    AiInstruction one;
    if (!from_c(insert[k], one, bin->last_error)) return PF_ERR_OUT_OF_RANGE;
    added.push_back(std::move(one));
  }
  s->instructions.erase(s->instructions.begin() + at, s->instructions.begin() + at + remove);
  s->instructions.insert(s->instructions.begin() + at, added.begin(), added.end());
  s->modified = true;
  return PF_OK;
}

pf_status pf_ai_bin_set_text(pf_ai_bin* bin, int script, const char* text) {
  AiScript* s = script_of(bin, script);
  if (!s || s->empty || !text) return PF_ERR_INVALID_ARG;
  std::vector<AiInstruction> parsed;
  if (!pf::w2r::ai_from_text(text, parsed, bin->last_error)) return PF_ERR_MALFORMED;
  s->instructions = std::move(parsed);
  s->modified = true;
  return PF_OK;
}

pf_status pf_ai_bin_mark_modified(pf_ai_bin* bin, int script) {
  AiScript* s = script_of(bin, script);
  if (!s || s->empty) return PF_ERR_INVALID_ARG;
  s->modified = true;
  return PF_OK;
}

int pf_ai_bin_script_text(const pf_ai_bin* bin, int script, char* out, int cap) {
  const AiScript* s = script_of(bin, script);
  return copy_out(s ? pf::w2r::ai_to_text(*s) : std::string(), out, cap);
}

uint8_t* pf_ai_bin_write(pf_ai_bin* bin, size_t* out_len, pf_status* status) {
  if (!bin || !bin->file) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  std::vector<uint8_t> bytes;
  if (!bin->file->to_bytes(bytes, bin->last_error)) {
    set(status, PF_ERR_OUT_OF_RANGE);
    return nullptr;
  }
  set(status, PF_OK);
  return to_buffer(bytes, out_len);
}

uint8_t* pf_ai_bin_rebuild(pf_ai_bin* bin, int separate, pf_ai_rebuild_report* report, size_t* out_len,
                           pf_status* status) {
  if (!bin || !bin->file) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  std::vector<uint8_t> bytes;
  pf::w2r::AiRebuildReport r;
  if (!pf::w2r::ai_rebuild(*bin->file, separate != 0, bytes, r, bin->last_error)) {
    set(status, PF_ERR_OUT_OF_RANGE);
    return nullptr;
  }
  if (report) {
    report->old_size = r.old_size;
    report->new_size = r.new_size;
    report->scripts_moved = r.scripts_moved;
    report->slots_separated = r.slots_separated;
    report->pointers_rewritten = r.pointers_rewritten;
  }
  set(status, PF_OK);
  return to_buffer(bytes, out_len);
}

int pf_ai_text_check(const char* text, int capacity, int* bytes, char* problem, int cap) {
  const pf::w2r::AiTextCheck check = pf::w2r::ai_check_text(text ? text : "", capacity);
  if (bytes) *bytes = check.bytes;
  copy_out(check.problem, problem, cap);
  return check.usable() ? 1 : 0;
}

int pf_ai_ticks_per_second(void) { return pf::w2r::ai_ticks_per_second(); }
void pf_ai_set_ticks_per_second(int ticks) { pf::w2r::ai_set_ticks_per_second(ticks); }

int pf_ai_describe_ticks(uint32_t ticks, char* out, int cap) {
  return copy_out(pf::w2r::ai_describe_ticks(ticks), out, cap);
}

const char* pf_ai_slot_name(int slot) { return pf::w2r::ai_slot_name(slot); }

const char* pf_ai_variable_identifier(int variable) {
  return variable < 0 || variable > 0xff ? nullptr : pf::w2r::ai_variable_identifier(uint8_t(variable));
}

int pf_ai_variable_name(int variable, char* out, int cap) {
  if (variable < 0 || variable > 0xff) return copy_out(std::string(), out, cap);
  return copy_out(pf::w2r::ai_variable_name(uint8_t(variable)), out, cap);
}

const char* pf_ai_variable_note(int variable) {
  return variable < 0 || variable > 0xff ? nullptr : pf::w2r::ai_variable_note(uint8_t(variable));
}

int pf_ai_is_build_item(int variable) {
  return variable >= 0 && variable <= 0xff && pf::w2r::ai_is_build_item(uint8_t(variable));
}

int pf_ai_variables(uint8_t* out, int cap) { return fill(pf::w2r::ai_variables_ordered(), out, cap); }

int pf_ai_wait_short(int condition, char* out, int cap) {
  if (condition < 0 || condition > 0xff) return copy_out(std::string(), out, cap);
  return copy_out(pf::w2r::ai_wait_short(uint8_t(condition)), out, cap);
}

int pf_ai_wait_name(int condition, char* out, int cap) {
  if (condition < 0 || condition > 0xff) return copy_out(std::string(), out, cap);
  return copy_out(pf::w2r::ai_wait_name(uint8_t(condition)), out, cap);
}

int pf_ai_waits(uint8_t* out, int cap) { return fill(pf::w2r::ai_waits_ordered(), out, cap); }

int pf_ai_item_name(int code, char* out, int cap) {
  if (code < 0 || code > 0xff) return copy_out(std::string(), out, cap);
  return copy_out(pf::w2r::ai_item_name(uint8_t(code)), out, cap);
}

int pf_ai_action_of(const pf_ai_instruction* instruction) {
  if (!instruction || instruction->unknown) return PF_AI_OTHER;
  // Only the target and whether the value is zero decide it, so a row being
  // edited with an out-of-range value still has its action.
  switch (instruction->opcode) {
    case PF_AI_OP_VAR:
      return int(pf::w2r::ai_action_of(AiInstruction::var(instruction->target, instruction->value ? 1 : 0)));
    case PF_AI_OP_WAIT: return PF_AI_WAIT;
    case PF_AI_OP_SLEEP: return PF_AI_SLEEP;
    case PF_AI_OP_GOTO: return PF_AI_GOTO;
    default: return PF_AI_OTHER;
  }
}

const char* pf_ai_action_label(int action) {
  if (action < 0 || action >= pf::w2r::kAiActionCount) return nullptr;
  return pf::w2r::ai_action_label(pf::w2r::AiAction(action));
}

void pf_ai_with_action(const pf_ai_instruction* in, int action, pf_ai_instruction* out) {
  if (!in || !out) return;
  if (action < 0 || action >= pf::w2r::kAiActionCount || pf_ai_action_of(in) == action) {
    *out = *in;
    return;
  }
  // From a goto (what kGoTo makes anyway): a bare instruction is a var with no operands, which ai_action_of overran.
  to_c(pf::w2r::ai_with_action(AiInstruction::go_to(0), pf::w2r::AiAction(action)), out);
  // A goto keeps where it was aimed; there is nothing better to start from.
  if (action == PF_AI_GOTO && in->opcode == PF_AI_OP_GOTO) out->value = in->value;
}

int pf_ai_action_subjects(int action, uint8_t* out, int cap) {
  if (action < 0 || action > PF_AI_OTHER) return 0;
  return fill(pf::w2r::ai_subjects_for(pf::w2r::AiAction(action)), out, cap);
}

pf_status pf_ai_make_instruction(int opcode, int target, uint32_t value, pf_ai_instruction* out,
                                 char* error, int cap) {
  if (opcode < 0 || opcode > 0xff || target < 0 || target > 0xff || !out) return PF_ERR_INVALID_ARG;
  AiInstruction i;
  std::string why;
  if (!pf::w2r::ai_make_instruction(uint8_t(opcode), uint8_t(target), value, i, why)) {
    copy_out(why, error, cap);
    return PF_ERR_OUT_OF_RANGE;
  }
  to_c(i, out);
  return PF_OK;
}

int pf_ai_standard_setup(pf_ai_instruction* out, int cap) {
  return fill(pf::w2r::ai_standard_setup(), out, cap);
}

int pf_ai_units_for(int domain, uint8_t* out, int cap) {
  if (domain < PF_AI_LAND || domain > PF_AI_AIR) return 0;
  return fill(pf::w2r::ai_units_for(pf::w2r::AiDomain(domain)), out, cap);
}

int pf_ai_attack_wave(const pf_ai_wave_part* parts, int count, int delay_seconds, pf_ai_instruction* out,
                      int cap) {
  if (count < 0 || (count > 0 && !parts)) return 0;
  std::vector<pf::w2r::AiAttackPart> list;
  for (int k = 0; k < count; k++) {
    pf::w2r::AiAttackPart part;
    const int domain = parts[k].domain;
    part.domain = domain == PF_AI_NAVAL ? pf::w2r::AiDomain::kNaval
                  : domain == PF_AI_AIR ? pf::w2r::AiDomain::kAir
                                        : pf::w2r::AiDomain::kLand;
    part.party_size = parts[k].party_size;
    const int builds = std::min(std::max(parts[k].build_count, 0), 16);
    for (int b = 0; b < builds; b++) part.builds.emplace_back(parts[k].build_unit[b], parts[k].build_amount[b]);
    list.push_back(std::move(part));
  }
  return fill(pf::w2r::ai_attack_wave(list, delay_seconds), out, cap);
}

// --------------------------------------------------------------------- .dat

pf_dat* pf_dat_open_memory(const uint8_t* bytes, size_t length, int kind, pf_status* status) {
  if (!bytes || (kind != PF_DAT_UNITS && kind != PF_DAT_UPGRADES)) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  auto table = pf::w2r::DatTable::parse(
      bytes, length, kind == PF_DAT_UNITS ? pf::w2r::DatKind::kUnits : pf::w2r::DatKind::kUpgrades, nullptr);
  if (!table) {
    set(status, PF_ERR_MALFORMED);
    return nullptr;
  }
  pf_dat* dat = new pf_dat();
  dat->table = std::move(table);
  set(status, PF_OK);
  return dat;
}

void pf_dat_free(pf_dat* dat) { delete dat; }
const char* pf_dat_last_error(const pf_dat* dat) { return dat ? dat->last_error.c_str() : ""; }

int pf_dat_kind(const pf_dat* dat) {
  return dat && dat->table->kind() == pf::w2r::DatKind::kUpgrades ? PF_DAT_UPGRADES : PF_DAT_UNITS;
}

int pf_dat_has_swamp_frames(const pf_dat* dat) { return dat && dat->table->has_swamp_frames(); }
int pf_dat_has_field(const pf_dat* dat, int field) { return dat && dat->table->has(field); }
int pf_dat_records(const pf_dat* dat, int field) { return dat ? dat->table->records(field) : 0; }
int pf_dat_components(const pf_dat* dat, int field) { return dat ? dat->table->per_record(field) : 0; }
int pf_dat_scale(const pf_dat* dat, int field) { return dat ? dat->table->scale(field) : 1; }

int64_t pf_dat_get_raw(const pf_dat* dat, int field, int record, int component) {
  uint32_t v = 0;
  return dat && dat->table->get_raw(field, record, component, v) ? int64_t(v) : -1;
}

pf_status pf_dat_set_raw(pf_dat* dat, int field, int record, int component, uint32_t value) {
  if (!dat) return PF_ERR_INVALID_ARG;
  return dat->table->set_raw(field, record, component, value, dat->last_error) ? PF_OK : PF_ERR_OUT_OF_RANGE;
}

int64_t pf_dat_get(const pf_dat* dat, int field, int record, int component) {
  int64_t v = 0;
  return dat && dat->table->get(field, record, component, v) ? v : -1;
}

pf_status pf_dat_set(pf_dat* dat, int field, int record, int component, int64_t value) {
  if (!dat) return PF_ERR_INVALID_ARG;
  return dat->table->set(field, record, component, value, dat->last_error) ? PF_OK : PF_ERR_OUT_OF_RANGE;
}

int pf_dat_diff(const pf_dat* dat, const pf_dat* other, pf_dat_change* out, int cap) {
  if (!dat || !other) return 0;
  const std::vector<pf::w2r::DatChange> changes = dat->table->diff(*other->table);
  for (int i = 0; out && i < cap && i < int(changes.size()); i++) {
    const pf::w2r::DatChange& c = changes[size_t(i)];
    out[i] = {c.field, c.record, c.component, c.mine, c.theirs};
  }
  return int(changes.size());
}

int pf_dat_reset_record(pf_dat* dat, int record, const pf_dat* from) {
  return dat && from ? dat->table->reset_record(record, *from->table) : 0;
}

uint8_t* pf_dat_bytes(const pf_dat* dat, size_t* out_len) {
  return dat ? to_buffer(dat->table->bytes(), out_len) : nullptr;
}

int pf_udta_field_scale(int field) { return pf::udta_field_scale(field); }
int pf_udta_field_editable(int field) { return pf::udta_field_editable(field); }
const char* pf_udta_field_help(int field) { return pf::udta_field_help(field); }

int pf_udta_field_option_certain(int field, int index) {
  int count = 0;
  const pf::UdtaOption* options = pf::udta_field_options(field, &count);
  if (!options || index < 0 || index >= count) return 1;
  return pf::udta_option_certain(field, options[index].value);
}

int pf_ugrd_field_editable(int field) { return pf::ugrd_field_editable(field); }
const char* pf_ugrd_field_help(int field) { return pf::ugrd_field_help(field); }

// --------------------------------------------------------------------- text

uint8_t* pf_tbl_write(const char* const* strings, int count, size_t* out_len, pf_status* status, char* error,
                      int cap) {
  if (count < 0 || (count > 0 && !strings)) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  std::vector<std::string> list;
  for (int i = 0; i < count; i++) list.emplace_back(strings[i] ? strings[i] : "");
  std::vector<uint8_t> bytes;
  std::string why;
  if (!pf::tbl_write(list, bytes, why)) {
    copy_out(why, error, cap);
    set(status, PF_ERR_OUT_OF_RANGE);
    return nullptr;
  }
  set(status, PF_OK);
  return to_buffer(bytes, out_len);
}

pf_game_strings* pf_game_strings_open_memory(const uint8_t* bytes, size_t length, pf_status* status) {
  if (!bytes) {
    set(status, PF_ERR_INVALID_ARG);
    return nullptr;
  }
  auto parsed = pf::w2r::GameStrings::parse(bytes, length, nullptr);
  if (!parsed) {
    set(status, PF_ERR_MALFORMED);
    return nullptr;
  }
  pf_game_strings* strings = new pf_game_strings();
  strings->strings = std::move(parsed);
  set(status, PF_OK);
  return strings;
}

void pf_game_strings_free(pf_game_strings* strings) { delete strings; }
int pf_game_strings_count(const pf_game_strings* strings) { return strings ? strings->strings->count() : 0; }

const char* pf_game_strings_key(const pf_game_strings* strings, int index) {
  if (!strings || index < 0 || index >= strings->strings->count()) return nullptr;
  return strings->strings->key(index).c_str();
}

const char* pf_game_strings_get(const pf_game_strings* strings, const char* key) {
  if (!strings || !key) return nullptr;
  const std::string* value = strings->strings->get(key);
  return value ? value->c_str() : nullptr;
}

void pf_game_strings_set(pf_game_strings* strings, const char* key, const char* value) {
  if (strings && key) strings->strings->set(key, value ? value : "");
}

int pf_game_strings_remove(pf_game_strings* strings, const char* key) {
  return strings && key && strings->strings->remove(key);
}

uint8_t* pf_game_strings_bytes(const pf_game_strings* strings, size_t* out_len) {
  return strings ? to_buffer(strings->strings->to_json(), out_len) : nullptr;
}

int pf_game_strings_locale_count(void) { return pf::w2r::GameStrings::kKnownLocaleCount; }

const char* pf_game_strings_locale(int index) {
  if (index < 0 || index >= pf::w2r::GameStrings::kKnownLocaleCount) return nullptr;
  return pf::w2r::GameStrings::kKnownLocales[index];
}

// ---------------------------------------------------------------------- exe

int pf_w2r_build_known(const char* sha256_hex) { return pf::w2r::w2r_build_known(sha256_hex); }

pf_status pf_w2r_exe_objectives(const uint8_t* image, size_t length, uint16_t* out, char* error, int cap) {
  if (!image || !out) return PF_ERR_INVALID_ARG;
  std::vector<uint16_t> ids;
  std::string why;
  if (!pf::w2r::exe_objectives(image, length, ids, why)) return fail(why, error, cap);
  std::copy(ids.begin(), ids.end(), out);
  return PF_OK;
}

pf_status pf_w2r_exe_set_objective(uint8_t* image, size_t length, int slot, uint16_t id, char* error, int cap) {
  if (!image) return PF_ERR_INVALID_ARG;
  if (slot < 0 || slot >= PF_W2R_EXE_SLOTS) return PF_ERR_OUT_OF_RANGE;
  std::vector<uint8_t> copy(image, image + length);
  std::string why;
  if (!pf::w2r::exe_set_objective(copy, slot, id, why)) return fail(why, error, cap);
  std::copy(copy.begin(), copy.end(), image);
  return PF_OK;
}

pf_status pf_w2r_exe_thresholds(const uint8_t* image, size_t length, uint16_t* out, char* error, int cap) {
  if (!image || !out) return PF_ERR_INVALID_ARG;
  std::vector<uint16_t> values;
  std::string why;
  if (!pf::w2r::exe_thresholds(image, length, values, why)) return fail(why, error, cap);
  std::copy(values.begin(), values.end(), out);
  return PF_OK;
}

pf_status pf_w2r_exe_tech(const uint8_t* image, size_t length, int table, uint32_t* out, char* error, int cap) {
  if (!image || !out || table < PF_W2R_TECH_UNITS || table > PF_W2R_TECH_SPELLS) return PF_ERR_INVALID_ARG;
  std::vector<uint32_t> values;
  std::string why;
  if (!pf::w2r::exe_tech(image, length, pf::w2r::TechTable(table), values, why)) return fail(why, error, cap);
  std::copy(values.begin(), values.end(), out);
  return PF_OK;
}

int pf_w2r_tech_alow_block(int table) {
  return table >= PF_W2R_TECH_UNITS && table <= PF_W2R_TECH_SPELLS ? pf::w2r::kTechAlowBlock[table] : -1;
}

void pf_w2r_campaign_alow(uint32_t units, uint32_t upgrades, uint32_t spells, uint32_t open_players, uint32_t* out) {
  if (out) pf::w2r::campaign_alow(units, upgrades, spells, open_players, out);
}

int pf_w2r_alow_opens_everything(const uint32_t* arrays, uint32_t players) {
  return pf::w2r::alow_opens_everything(arrays, players) ? 1 : 0;
}

uint16_t pf_w2r_threshold(int count, int heroes) { return pf::w2r::objective_threshold(count, heroes); }
int pf_w2r_threshold_count(uint16_t threshold) { return pf::w2r::threshold_count(threshold); }
int pf_w2r_threshold_heroes(uint16_t threshold) { return pf::w2r::threshold_heroes(threshold); }
int pf_w2r_hero_count_works(int heroes) { return pf::w2r::hero_count_works(heroes); }

namespace {

pf_status rule_out(const pf::w2r::ObjectiveRule* rule, pf_w2r_objective_rule* out) {
  if (!rule || !out) return PF_ERR_OUT_OF_RANGE;
  *out = {rule->id, rule->label, rule->lose, rule->also, rule->needs};
  return PF_OK;
}

}  // namespace

int pf_w2r_objective_rule_count(void) { return pf::w2r::objective_rule_count(); }

pf_status pf_w2r_objective_rule_at(int index, pf_w2r_objective_rule* out) {
  return rule_out(pf::w2r::objective_rule(index), out);
}

pf_status pf_w2r_objective_rule_for(int id, pf_w2r_objective_rule* out) {
  return rule_out(pf::w2r::objective_rule_for(id), out);
}

int pf_w2r_objective_describe(int id, char* out, int cap) {
  return copy_out(pf::w2r::objective_describe(id), out, cap);
}

const char* pf_w2r_universal_lose(void) { return pf::w2r::kUniversalLose; }

int pf_w2r_address_count(void) { return pf::w2r::w2r_address_count(); }

const char* pf_w2r_address_name(int index) {
  const pf::w2r::W2rAddress* a = pf::w2r::w2r_address(index);
  return a ? a->name : nullptr;
}

uint32_t pf_w2r_address_value(int index) {
  const pf::w2r::W2rAddress* a = pf::w2r::w2r_address(index);
  return a ? a->value : 0;
}

int64_t pf_w2r_address(const char* name) { return pf::w2r::w2r_address_named(name); }
