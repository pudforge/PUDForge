/*
 * PUDForge core: what is known about `x86/Warcraft II.exe`. Its campaign
 * tables, read from the file's bytes; whether a build is the one those were
 * established against; and the addresses a running game is read at.
 *
 * Included by pudforge.h; the conventions there apply. The host reads the
 * executable and passes the bytes in. The game checks its own image, so the
 * file is never written back; the setter is for a copy.
 */

#ifndef PUDFORGE_W2R_EXE_H
#define PUDFORGE_W2R_EXE_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PF_W2R_EXE_SLOTS 52 /* 14 Human, 14 Orc interleaved, then 12 and 12 */
#define PF_W2R_DESTROY_ALL 0x0100
#define PF_W2R_DELIVER 0x0200
#define PF_W2R_HERO_REQUIRED 0x1000
#define PF_W2R_TECH_EVERYTHING 0xFFFFFFFFu

/** Whether a SHA-256, as hex in either case, is a build whose addresses are known. */
PF_API int pf_w2r_build_known(const char *sha256_hex);

/**
 * The 52 objective ids. PF_ERR_MALFORMED with the reason in `error` when the
 * bytes there are not objective ids: the wrong build, or not the executable.
 */
PF_API pf_status pf_w2r_exe_objectives(const uint8_t *image, size_t length, uint16_t *out,
                                       char *error, int cap);
/** Rewrites one slot of a copy, in place, behind the same check. */
PF_API pf_status pf_w2r_exe_set_objective(uint8_t *image, size_t length, int slot, uint16_t id,
                                          char *error, int cap);
/** The delivery thresholds beside them: low byte a count, bit 12 Heroes only. */
PF_API pf_status pf_w2r_exe_thresholds(const uint8_t *image, size_t length, uint16_t *out,
                                       char *error, int cap);

#define PF_W2R_TECH_UNITS 0
#define PF_W2R_TECH_UPGRADES 1
#define PF_W2R_TECH_SPELLS 2
/**
 * What each mission allows: a mask per slot. Units fill ALOW block 0, spells
 * block 2, upgrades block 4, and the bits are those blocks' bits
 * (overrides/w2r_alow_fanout.cpp).
 */
PF_API pf_status pf_w2r_exe_tech(const uint8_t *image, size_t length, int table, uint32_t *out,
                                 char *error, int cap);

#define PF_W2R_ALOW_VALUES 96 /* six blocks of 16 players, as pf_map_allow numbers them */
/** The ALOW block a PF_W2R_TECH_* table fills, or -1. */
PF_API int pf_w2r_tech_alow_block(int table);
/**
 * The ALOW section the game's own fanout leaves for a mission with these
 * masks, block by block, each 16 players; the players whose bit is set in
 * `open_players` may build, research and cast everything. Every player open is
 * what the game seeds any game that is no campaign with.
 */
PF_API void pf_w2r_campaign_alow(uint32_t units, uint32_t upgrades, uint32_t spells,
                                 uint32_t open_players, uint32_t *out);
/** Whether a section opens all three masks for each player in `players` (none: 0). */
PF_API int pf_w2r_alow_opens_everything(const uint32_t *arrays, uint32_t players);

PF_API uint16_t pf_w2r_threshold(int count, int heroes);
PF_API int pf_w2r_threshold_count(uint16_t threshold);
PF_API int pf_w2r_threshold_heroes(uint16_t threshold);
/** An even number of Heroes leaves bit 12 clear, so the bonus is never granted. */
PF_API int pf_w2r_hero_count_works(int heroes);

typedef struct pf_w2r_objective_rule {
  int id;
  const char *label;    /* how the mission is won */
  const char *lose;     /* the defeat it adds to the universal one, or NULL */
  const char *also;     /* what it changes about the map first, or NULL */
  const char *needs;    /* what the map must hold for it to work, or NULL */
} pf_w2r_objective_rule;

PF_API int pf_w2r_objective_rule_count(void);
PF_API pf_status pf_w2r_objective_rule_at(int index, pf_w2r_objective_rule *out);
/** The rule an id selects, aliases followed; PF_ERR_OUT_OF_RANGE when not decoded. */
PF_API pf_status pf_w2r_objective_rule_for(int id, pf_w2r_objective_rule *out);
/** The label, or "Objective N, not yet decoded". */
PF_API int pf_w2r_objective_describe(int id, char *out, int cap);
/** The defeat every rule checks first. */
PF_API const char *pf_w2r_universal_lose(void);

/** Runtime addresses, virtual from base 0x00400000; only for a known build. */
PF_API int pf_w2r_address_count(void);
PF_API const char *pf_w2r_address_name(int index);
PF_API uint32_t pf_w2r_address_value(int index);
/** By name ("ObjectiveState"); -1 when there is none. */
PF_API int64_t pf_w2r_address(const char *name);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_EXE_H */
