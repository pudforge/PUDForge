/*
 * PUDForge core — zip archives in memory, for `.w2mod` packages.
 *
 * Included by pudforge.h; the conventions there apply. Bytes in, bytes out:
 * the host reads and writes the files.
 */

#ifndef PUDFORGE_W2R_ZIP_H
#define PUDFORGE_W2R_ZIP_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- reading */

typedef struct pf_zip pf_zip;

/**
 * Open a zip from bytes (copied; the caller's buffer may go). Stored and
 * deflated entries, Zip64 sizes. NULL with PF_ERR_MALFORMED when it is not a
 * zip this reads.
 */
PF_API pf_zip *pf_zip_open_memory(const uint8_t *bytes, size_t length, pf_status *status);
PF_API void pf_zip_free(pf_zip *zip);

PF_API int pf_zip_entry_count(const pf_zip *zip);
/** An entry's name, UTF-8, as stored ("files/Rez/ai.bin"). NULL out of range. */
PF_API const char *pf_zip_entry_name(const pf_zip *zip, int index);
/** Uncompressed size, as the central directory states it. */
PF_API uint64_t pf_zip_entry_size(const pf_zip *zip, int index);
/** The index of the entry named exactly `name` (case counts, as .NET's GetEntry), or -1. */
PF_API int pf_zip_find(const pf_zip *zip, const char *name);

/**
 * One entry's bytes, checked against its size and CRC-32. Free with
 * `pf_buffer_free`. NULL with PF_ERR_MALFORMED when the entry is damaged or
 * uses a method other than stored or deflate; `pf_zip_last_error` says which.
 * A zero-length entry returns a non-NULL buffer and `*out_len` 0.
 */
PF_API uint8_t *pf_zip_read(const pf_zip *zip, int index, size_t *out_len, pf_status *status);
/** Why the last `pf_zip_read` on this archive failed, in English. Never NULL. */
PF_API const char *pf_zip_last_error(const pf_zip *zip);

/* ------------------------------------------------------------- writing */

typedef struct pf_zip_writer pf_zip_writer;

typedef enum pf_zip_method {
  PF_ZIP_SMALLEST = -1, /* deflate, or store when deflate would not shrink it */
  PF_ZIP_STORED = 0,
  PF_ZIP_DEFLATED = 8
} pf_zip_method;

PF_API pf_zip_writer *pf_zip_writer_new(void);
PF_API void pf_zip_writer_free(pf_zip_writer *writer);
/** The date and time every entry carries (local time, as .NET writes it). Default 1980-01-01. */
PF_API void pf_zip_writer_set_time(pf_zip_writer *writer, int year, int month, int day,
                                   int hour, int minute, int second);
/**
 * Add an entry. Names are UTF-8 with forward slashes. PF_ERR_OUT_OF_RANGE when
 * the archive would pass 4 GB or 65,535 entries (no Zip64 is written).
 */
PF_API pf_status pf_zip_writer_add(pf_zip_writer *writer, const char *name, const uint8_t *bytes,
                                   size_t length, pf_zip_method method);
/** The finished archive; free with `pf_buffer_free`. The writer takes no more entries. */
PF_API uint8_t *pf_zip_writer_finish(pf_zip_writer *writer, size_t *out_len);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_ZIP_H */
