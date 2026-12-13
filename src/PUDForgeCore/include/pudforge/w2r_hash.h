/*
 * PUDForge core — SHA-256, the hash every `.w2mod` names its files by.
 *
 * Included by pudforge.h; the conventions there apply.
 */

#ifndef PUDFORGE_W2R_HASH_H
#define PUDFORGE_W2R_HASH_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

/** The 32-byte digest of `bytes`. */
PF_API void pf_sha256(const uint8_t *bytes, size_t length, uint8_t out[32]);
/** The digest as 64 lowercase hex digits and a terminating NUL, RuneFoundry's spelling. */
PF_API void pf_sha256_hex(const uint8_t *bytes, size_t length, char out[65]);

/* A file too large to hold at once is hashed a piece at a time. */
typedef struct pf_sha256_state pf_sha256_state;
PF_API pf_sha256_state *pf_sha256_begin(void);
PF_API void pf_sha256_update(pf_sha256_state *state, const uint8_t *bytes, size_t length);
/** Writes the digest as hex (65 bytes with the NUL) and frees the state. */
PF_API void pf_sha256_end_hex(pf_sha256_state *state, char out[65]);
/** Frees a state without finishing it. */
PF_API void pf_sha256_free(pf_sha256_state *state);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_HASH_H */
