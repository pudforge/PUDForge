/*
 * PUDForge core: the game's text, written back. `Rez/<name>.tbl` string tables
 * (read with pf_strings_open_memory) and the remaster's language files,
 * `Data/Strings/<locale>.json`.
 *
 * Included by pudforge.h; the conventions there apply. Text is UTF-8.
 */

#ifndef PUDFORGE_W2R_TEXT_H
#define PUDFORGE_W2R_TEXT_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * A .tbl from strings, in cp1252 as the game reads it; a character it has no
 * byte for becomes '?'. NULL with PF_ERR_OUT_OF_RANGE past what 16-bit
 * offsets address, with the reason in `error`.
 */
PF_API uint8_t *pf_tbl_write(const char *const *strings, int count, size_t *out_len,
                             pf_status *status, char *error, int cap);

typedef struct pf_game_strings pf_game_strings;

/** NULL with PF_ERR_MALFORMED when the text is not a flat object of strings. */
PF_API pf_game_strings *pf_game_strings_open_memory(const uint8_t *bytes, size_t length,
                                                    pf_status *status);
PF_API void pf_game_strings_free(pf_game_strings *strings);
PF_API int pf_game_strings_count(const pf_game_strings *strings);
/** Keys in the file's order. NULL out of range. */
PF_API const char *pf_game_strings_key(const pf_game_strings *strings, int index);
/** NULL when absent, which is ordinary: not every id has text. Valid until the next change. */
PF_API const char *pf_game_strings_get(const pf_game_strings *strings, const char *key);
/** A new key goes at the end. CR LF and CR become LF: the game draws CR as a missing glyph. */
PF_API void pf_game_strings_set(pf_game_strings *strings, const char *key, const char *value);
PF_API int pf_game_strings_remove(pf_game_strings *strings, const char *key);
/** The file in the shape it was read in, so only edited lines differ. */
PF_API uint8_t *pf_game_strings_bytes(const pf_game_strings *strings, size_t *out_len);

/** The locales the remaster ships: "enUS", "deDE", ... */
PF_API int pf_game_strings_locale_count(void);
PF_API const char *pf_game_strings_locale(int index);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_TEXT_H */
