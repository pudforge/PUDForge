/*
 * PUDForge core: `Rez/ai.bin`, read, edited and written back.
 *
 * Included by pudforge.h; the conventions there apply. Strings out follow
 * `pf_sprite_path`: up to `cap` bytes with the terminator, the full length
 * returned. Buffers out are freed with `pf_buffer_free`.
 *
 * Scripts are addressed by slot, 0 to 83, or PF_AI_SHARED_ROUTINE for the
 * code five stub slots jump into. The older pf_ai_scripts_* viewer is still
 * there; this is the model an editor works on.
 */

#ifndef PUDFORGE_W2R_AI_H
#define PUDFORGE_W2R_AI_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PF_AI_SLOTS 84
#define PF_AI_SHARED_ROUTINE (-1)
/* "var n" writes byte n of the player's 48-byte state unchecked (0x4ca140). */
#define PF_AI_MAX_VARIABLE 0x2F

#define PF_AI_OP_VAR 0x00   /* target = variable, value = 0..255 */
#define PF_AI_OP_GOTO 0x01  /* value = byte offset in the file */
#define PF_AI_OP_SLEEP 0x02 /* value = ticks */
#define PF_AI_OP_WAIT 0x03  /* target = condition */

typedef struct pf_ai_instruction {
  uint8_t opcode;
  /* Not decoded: kept byte for byte, operands through pf_ai_bin_operands. */
  uint8_t unknown;
  uint8_t target;
  uint32_t value;
  int length; /* bytes, opcode included */
} pf_ai_instruction;

typedef struct pf_ai_bin pf_ai_bin;

/** The bytes are copied. NULL with PF_ERR_MALFORMED when they are not an ai.bin. */
PF_API pf_ai_bin *pf_ai_bin_open_memory(const uint8_t *bytes, size_t length, pf_status *status);
PF_API void pf_ai_bin_free(pf_ai_bin *bin);
/** Why the last call that failed on this file did, in English. Never NULL. */
PF_API const char *pf_ai_bin_last_error(const pf_ai_bin *bin);
PF_API int pf_ai_bin_length(const pf_ai_bin *bin);
/** "83 AI scripts, 4210 instructions, 1 empty". */
PF_API int pf_ai_bin_describe(const pf_ai_bin *bin, char *out, int cap);

/* ------------------------------------------------------------- a script */

/** Whether `script` names something: a slot, or the shared routine if the file has one. */
PF_API int pf_ai_bin_has_script(const pf_ai_bin *bin, int script);
/** An unused slot: its offset is zero. */
PF_API int pf_ai_bin_script_empty(const pf_ai_bin *bin, int script);
PF_API int pf_ai_bin_script_offset(const pf_ai_bin *bin, int script);
/** The two words every script opens with: 0 the build list, 1 the rate table. */
PF_API int pf_ai_bin_script_header(const pf_ai_bin *bin, int script, int which);
PF_API int pf_ai_bin_script_original_length(const pf_ai_bin *bin, int script);
/** Where the bytes after the closing goto start, from the script's offset, and how many. */
PF_API int pf_ai_bin_script_trailer_start(const pf_ai_bin *bin, int script);
PF_API int pf_ai_bin_script_trailer_length(const pf_ai_bin *bin, int script);
/** Bytes the code may take in place, header included, and what it takes now. */
PF_API int pf_ai_bin_script_capacity(const pf_ai_bin *bin, int script);
PF_API int pf_ai_bin_script_code_length(const pf_ai_bin *bin, int script);
/** Where the closing goto lands when that is outside the script, or -1. */
PF_API int pf_ai_bin_script_jumps_away_to(const pf_ai_bin *bin, int script);
PF_API int pf_ai_bin_script_is_stub(const pf_ai_bin *bin, int script);
/** Other slots pointing at the same bytes. Returns how many; fills up to `cap`. */
PF_API int pf_ai_bin_script_shared_with(const pf_ai_bin *bin, int script, int *out, int cap);
PF_API int pf_ai_bin_script_modified(const pf_ai_bin *bin, int script);
PF_API int pf_ai_bin_script_has_build_list(const pf_ai_bin *bin, int script);
/** The build list's item codes, up to the first 0xFF. Returns how many. */
PF_API int pf_ai_bin_script_build_list(const pf_ai_bin *bin, int script, uint8_t *out, int cap);
/** What a build limit (variable $22) of `limit` means here; empty when nothing sure. */
PF_API int pf_ai_bin_script_build_limit_text(const pf_ai_bin *bin, int script, int limit,
                                             char *out, int cap);

PF_API int pf_ai_bin_instruction_count(const pf_ai_bin *bin, int script);
PF_API pf_status pf_ai_bin_instruction(const pf_ai_bin *bin, int script, int index,
                                       pf_ai_instruction *out);
/** An instruction's operand bytes as stored. Returns how many. */
PF_API int pf_ai_bin_operands(const pf_ai_bin *bin, int script, int index, uint8_t *out, int cap);
/** The instruction as a sentence, knowing its script's build list. */
PF_API int pf_ai_bin_describe_instruction(const pf_ai_bin *bin, int script, int index,
                                          char *out, int cap);
/** What the file proves wrong about an instruction; empty when nothing. */
PF_API int pf_ai_bin_advice(const pf_ai_bin *bin, int script, int index, char *out, int cap);
/** What only looks wrong, since a map can hand the player a starting army. */
PF_API int pf_ai_bin_caution(const pf_ai_bin *bin, int script, int index, char *out, int cap);
/** The block editor's quiet reading of a row; empty for most. */
PF_API int pf_ai_bin_row_summary(const pf_ai_bin *bin, int script, int index, char *out, int cap);

/* --------------------------------------------------------------- editing */

/**
 * Remove `remove` instructions at `at` and insert `count` in their place.
 * Undecoded instructions cannot be inserted, only kept. Marks the script modified.
 */
PF_API pf_status pf_ai_bin_splice(pf_ai_bin *bin, int script, int at, int remove,
                                  const pf_ai_instruction *insert, int count);
/** Replace the whole script with assembled text; PF_ERR_MALFORMED with the line in last_error. */
PF_API pf_status pf_ai_bin_set_text(pf_ai_bin *bin, int script, const char *text);
PF_API pf_status pf_ai_bin_mark_modified(pf_ai_bin *bin, int script);

/** The script as editor text, each line with its reading as a comment. */
PF_API int pf_ai_bin_script_text(const pf_ai_bin *bin, int script, char *out, int cap);

/**
 * The file with every script where it was. NULL with PF_ERR_OUT_OF_RANGE when
 * an edited script no longer fits its room; last_error says by how much.
 */
PF_API uint8_t *pf_ai_bin_write(pf_ai_bin *bin, size_t *out_len, pf_status *status);

typedef struct pf_ai_rebuild_report {
  int old_size;
  int new_size;
  int scripts_moved;
  int slots_separated;
  int pointers_rewritten;
} pf_ai_rebuild_report;

/**
 * "Make room": lay the file out afresh so scripts can change size, fix up
 * every pointer, and read the result back before returning it. `separate`
 * gives each slot that shares code its own copy. NULL with a reason in
 * last_error when a pointer cannot be followed; nothing is half-written.
 */
PF_API uint8_t *pf_ai_bin_rebuild(pf_ai_bin *bin, int separate, pf_ai_rebuild_report *report,
                                  size_t *out_len, pf_status *status);

/* ----------------------------------------------------------- free-standing */

/**
 * Whether pasted text fits a slot holding `capacity` bytes of code (header
 * excluded). 1 when usable; otherwise 0 with the problem in `problem`.
 */
PF_API int pf_ai_text_check(const char *text, int capacity, int *bytes, char *problem, int cap);

PF_API int pf_ai_ticks_per_second(void);
/** A setting, not a fact: the rate depends on game speed. Default 52. */
PF_API void pf_ai_set_ticks_per_second(int ticks);
/** "2 min 47 s". */
PF_API int pf_ai_describe_ticks(uint32_t ticks, char *out, int cap);

PF_API const char *pf_ai_slot_name(int slot);
/** WarDraft's identifier ("size_land"), what the text form uses; NULL for none. */
PF_API const char *pf_ai_variable_identifier(int variable);
/** "Land party size", or a build item's name above the labelled range. */
PF_API int pf_ai_variable_name(int variable, char *out, int cap);
PF_API const char *pf_ai_variable_note(int variable);
PF_API int pf_ai_is_build_item(int variable);
/** The labelled variables in number order. Returns how many. */
PF_API int pf_ai_variables(uint8_t *out, int cap);
/** "a Keep / Stronghold", and AIEd.ini's longer "wait until you have ...". */
PF_API int pf_ai_wait_short(int condition, char *out, int cap);
PF_API int pf_ai_wait_name(int condition, char *out, int cap);
PF_API int pf_ai_waits(uint8_t *out, int cap);
PF_API int pf_ai_item_name(int code, char *out, int cap);

/* --------------------------------------------------------------- rows */

typedef enum pf_ai_action {
  PF_AI_QUEUE_BUILDING = 0,
  PF_AI_BUILD_UNITS = 1,
  PF_AI_ATTACK_PARTY = 2,
  PF_AI_LAUNCH_ATTACK = 3,
  PF_AI_REARM_ATTACK = 4,
  PF_AI_WAIT = 5,
  PF_AI_SLEEP = 6,
  PF_AI_GOTO = 7,
  PF_AI_SET_VARIABLE = 8,
  PF_AI_OTHER = 9 /* undecoded; never offered */
} pf_ai_action;

PF_API int pf_ai_action_of(const pf_ai_instruction *instruction);
PF_API const char *pf_ai_action_label(int action);
/** The row rewritten as another action, with a starting value. */
PF_API void pf_ai_with_action(const pf_ai_instruction *in, int action, pf_ai_instruction *out);
/** What an action's second dropdown offers. Returns how many. */
PF_API int pf_ai_action_subjects(int action, uint8_t *out, int cap);
/** A row from its parts, or PF_ERR_OUT_OF_RANGE with why in `error`. */
PF_API pf_status pf_ai_make_instruction(int opcode, int target, uint32_t value,
                                        pf_ai_instruction *out, char *error, int cap);

/* --------------------------------------------------------------- templates */

/** The 26-variable block 78 of the 84 shipped scripts open with. Returns how many. */
PF_API int pf_ai_standard_setup(pf_ai_instruction *out, int cap);

#define PF_AI_LAND 0
#define PF_AI_NAVAL 1
#define PF_AI_AIR 2

typedef struct pf_ai_wave_part {
  int domain;
  uint8_t party_size;
  int build_count;
  uint8_t build_unit[16];  /* unit-count variables, $13-$20 */
  uint8_t build_amount[16];
} pf_ai_wave_part;

/** A domain's unit-count variables, in the game's order. Returns how many. */
PF_API int pf_ai_units_for(int domain, uint8_t *out, int cap);
/** One attack wave in the shape the game's own 480 use. Returns how many. */
PF_API int pf_ai_attack_wave(const pf_ai_wave_part *parts, int count, int delay_seconds,
                             pf_ai_instruction *out, int cap);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_AI_H */
