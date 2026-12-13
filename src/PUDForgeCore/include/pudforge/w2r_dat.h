/*
 * PUDForge core: the loose unit and upgrade tables, `Rez/unitdata.dat`,
 * `unitdato.dat` and `upgrades.dat`.
 *
 * Included by pudforge.h; the conventions there apply. These are a map's UDTA
 * and UGRD without the leading useDefaultData word, so fields are numbered and
 * described by the pf_udta_field_* and pf_ugrd_field_* functions, and a field
 * id means the same thing in a map and in a .dat.
 */

#ifndef PUDFORGE_W2R_DAT_H
#define PUDFORGE_W2R_DAT_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PF_DAT_UNITS 0    /* 5948 bytes with swamp frames, 5694 without */
#define PF_DAT_UPGRADES 1 /* 780 bytes */

typedef struct pf_dat pf_dat;

/** The bytes are copied. NULL with PF_ERR_MALFORMED when the length is not the kind's. */
PF_API pf_dat *pf_dat_open_memory(const uint8_t *bytes, size_t length, int kind, pf_status *status);
PF_API void pf_dat_free(pf_dat *dat);
/** Why the last failed set did, in English. Never NULL. */
PF_API const char *pf_dat_last_error(const pf_dat *dat);
PF_API int pf_dat_kind(const pf_dat *dat);
/** unitdata.dat rather than unitdato.dat. */
PF_API int pf_dat_has_swamp_frames(const pf_dat *dat);

PF_API int pf_dat_has_field(const pf_dat *dat, int field);
PF_API int pf_dat_records(const pf_dat *dat, int field);
PF_API int pf_dat_components(const pf_dat *dat, int field);
/** Stored value to shown value: unit costs are stored in tens. */
PF_API int pf_dat_scale(const pf_dat *dat, int field);

/** The stored value, or -1 out of range. */
PF_API int64_t pf_dat_get_raw(const pf_dat *dat, int field, int record, int component);
/** PF_ERR_OUT_OF_RANGE, never truncation, for what the storage cannot hold. */
PF_API pf_status pf_dat_set_raw(pf_dat *dat, int field, int record, int component, uint32_t value);
/** The value as shown, scale applied; -1 out of range. */
PF_API int64_t pf_dat_get(const pf_dat *dat, int field, int record, int component);
/** Refuses a value that is not a multiple of the scale rather than rounding it. */
PF_API pf_status pf_dat_set(pf_dat *dat, int field, int record, int component, int64_t value);

typedef struct pf_dat_change {
  int field;
  int record;
  int component;
  uint32_t mine;
  uint32_t theirs;
} pf_dat_change;

/**
 * Every stored value of `dat` that differs from `other`, by field, so it maps
 * across the two unit table sizes. Returns how many; fills up to `cap`.
 */
PF_API int pf_dat_diff(const pf_dat *dat, const pf_dat *other, pf_dat_change *out, int cap);
/** Copy one record from `from`, every field. Returns how many values changed. */
PF_API int pf_dat_reset_record(pf_dat *dat, int record, const pf_dat *from);
/** The table's bytes; identical to what came in when nothing was set. */
PF_API uint8_t *pf_dat_bytes(const pf_dat *dat, size_t *out_len);

/* An editor's hints for the shared fields (overrides/dat_hints.cpp). */
PF_API int pf_udta_field_scale(int field);
/** 0 for the art tables: frame numbers, not balance. */
PF_API int pf_udta_field_editable(int field);
/** What the field does where its name does not say; NULL otherwise. */
PF_API const char *pf_udta_field_help(int field);
/** 0 for an option whose name fits the retail data badly (four flag bits). */
PF_API int pf_udta_field_option_certain(int field, int index);
/** 0 for flags: one bit per research, the slot in the player's researched mask. */
PF_API int pf_ugrd_field_editable(int field);
PF_API const char *pf_ugrd_field_help(int field);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_DAT_H */
