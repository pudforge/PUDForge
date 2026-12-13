/*
 * PUDForge core: the Remastered edition's sounds, PCX pictures, and the lists
 * of movies, cues, music and pictures a mod can replace. Bytes in, bytes out;
 * buffers returned as uint8_t* are freed with pf_buffer_free.
 */

#ifndef PUDFORGE_W2R_MEDIA_H
#define PUDFORGE_W2R_MEDIA_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ WAV */

/** Plain PCM, which is all the game ships: mono 22,050 Hz 16-bit but for a handful. */
typedef struct pf_wav_format {
  int channels;
  int sample_rate;
  int bits_per_sample;
  int data_bytes;
} pf_wav_format;

/**
 * Read a .wav header. `whole_length` is the file's true length when only
 * its head was read, or -1; without it a header alone reads as a fraction of
 * a second. 1 on success, 0 when it is not plain PCM.
 */
PF_API int pf_wav_describe(const uint8_t *wav, size_t length, long long whole_length,
                           pf_wav_format *out);
PF_API double pf_wav_duration(const pf_wav_format *format);
/** Silence of a length; NULL `like` is the game's own shape. Never zero samples. */
PF_API uint8_t *pf_wav_silence(double seconds, const pf_wav_format *like, size_t *out_len);
/** Silence in the shape and length of a clip, so a timed slot stays timed. */
PF_API uint8_t *pf_wav_silence_like(const uint8_t *wav, size_t length, size_t *out_len);
/** The clip without its trailing silence. */
PF_API uint8_t *pf_wav_trimmed(const uint8_t *wav, size_t length, size_t *out_len);
/**
 * The clip padded with silence to run `seconds` in all; never cut short.
 * Trims first, so holding a clip twice does not stack the padding. The act
 * title card stays up exactly as long as the act fanfare plays.
 */
PF_API uint8_t *pf_wav_held_for(const uint8_t *wav, size_t length, double seconds,
                                size_t *out_len);
PF_API uint8_t *pf_wav_rebuilt(const pf_wav_format *format, const uint8_t *samples,
                               size_t count, size_t *out_len);

/* ---------------------------------------------------------- PCX, palette */

/** 768 bytes of palette, VGA's 0-63 scaled to 0-255 when that is what it holds. */
PF_API int pf_w2r_palette_from_bytes(const uint8_t *data, size_t length, uint8_t rgb_out[768]);

typedef struct pf_pcx pf_pcx;

PF_API int pf_pcx_looks_like(const uint8_t *data, size_t length);
/** 8-bit single-plane RLE PCX. NULL with a message in `error` on anything else. */
PF_API pf_pcx *pf_pcx_open(const uint8_t *data, size_t length, char *error, int error_cap);
PF_API void pf_pcx_free(pf_pcx *pcx);
PF_API int pf_pcx_width(const pf_pcx *pcx);
PF_API int pf_pcx_height(const pf_pcx *pcx);
PF_API const uint8_t *pf_pcx_indices(const pf_pcx *pcx);
/** The palette trailer, already scaled, or NULL when the file had none. */
PF_API const uint8_t *pf_pcx_palette(const pf_pcx *pcx);
/**
 * Packed RGBA (red in the low byte) through the file's palette, or
 * `fallback_rgb` when it has none, or grey. Opaque: a full-frame PCX has no
 * transparent index. Returns pixels written, or -1 when `capacity` is short.
 */
PF_API int pf_pcx_to_rgba(const pf_pcx *pcx, const uint8_t *fallback_rgb, uint32_t *out,
                          size_t capacity);
PF_API uint8_t *pf_pcx_encode(int width, int height, const uint8_t *indices,
                              const uint8_t palette_rgb[768], size_t *out_len);

/* --------------------------------------------------------- media lists */

/**
 * A list of cues: each a label, a note for under it, and the files behind it
 * (a movie, a sound, or a track's two recordings).
 */
typedef struct pf_w2r_cues pf_w2r_cues;

/** Intro, act fanfare, act 2 to 4 cinematics, finale, for "human", "orc", "xhuman", "xorc". */
PF_API pf_w2r_cues *pf_w2r_cues_campaign(const char *campaign);
/** What belongs to the game rather than a campaign: the startup movie. */
PF_API pf_w2r_cues *pf_w2r_cues_global(void);
/** The nineteen tracks; fourteen ship twice (remastered and Adlib). */
PF_API pf_w2r_cues *pf_w2r_cues_music(void);
PF_API void pf_w2r_cues_free(pf_w2r_cues *cues);
PF_API int pf_w2r_cues_count(const pf_w2r_cues *cues);
PF_API const char *pf_w2r_cue_label(const pf_w2r_cues *cues, int i);
PF_API const char *pf_w2r_cue_note(const pf_w2r_cues *cues, int i);
PF_API int pf_w2r_cue_file_count(const pf_w2r_cues *cues, int i);
PF_API const char *pf_w2r_cue_file_label(const pf_w2r_cues *cues, int i, int file);
PF_API const char *pf_w2r_cue_file_path(const pf_w2r_cues *cues, int i, int file);
PF_API int pf_w2r_cue_file_is_audio(const pf_w2r_cues *cues, int i, int file);
/** Half a minute: past what anyone sits through, though the game would hold longer. */
PF_API double pf_w2r_longest_act_hold(void);

/**
 * Replaceable pictures: a frame in a sheet (frame and atlas set), or a whole
 * file (frame and atlas empty) replaced at the size and format it ships.
 */
typedef struct pf_w2r_pictures pf_w2r_pictures;

/** The chooser picture and its pointed-at twin, then per act: map card, title card, briefing splash. */
PF_API pf_w2r_pictures *pf_w2r_pictures_campaign(const char *campaign);
/** Loading screen, menu, victory and defeat: the game's, not a campaign's. */
PF_API pf_w2r_pictures *pf_w2r_pictures_game(void);
PF_API void pf_w2r_pictures_free(pf_w2r_pictures *pictures);
PF_API int pf_w2r_pictures_count(const pf_w2r_pictures *pictures);
PF_API const char *pf_w2r_picture_label(const pf_w2r_pictures *pictures, int i);
PF_API const char *pf_w2r_picture_image(const pf_w2r_pictures *pictures, int i);
PF_API const char *pf_w2r_picture_frame(const pf_w2r_pictures *pictures, int i);
PF_API const char *pf_w2r_picture_atlas(const pf_w2r_pictures *pictures, int i);

/* --------------------------------------------------------- sound library */

/**
 * Which file the game plays for a sound name. The unit tables name files,
 * not paths, and the game ships duplicates, so the rule is stated: the first
 * of Gamesfx, Sfx, Sound; then the shallowest path; then by path, reported
 * as ambiguous. Built from the host's listing of .wav paths under x86/Data.
 */
typedef struct pf_w2r_sound_library pf_w2r_sound_library;

PF_API pf_w2r_sound_library *pf_w2r_sound_library_create(const char *const *paths, int count);
PF_API void pf_w2r_sound_library_free(pf_w2r_sound_library *library);
PF_API int pf_w2r_sound_library_size(const pf_w2r_sound_library *library);
/** The game path for a name (case ignored); -1 when the game has none. */
PF_API int pf_w2r_sound_library_find(const pf_w2r_sound_library *library, const char *file,
                                     char *out, int cap);
PF_API int pf_w2r_sound_collision_count(const pf_w2r_sound_library *library);
PF_API const char *pf_w2r_sound_collision_file(const pf_w2r_sound_library *library, int i);
PF_API const char *pf_w2r_sound_collision_chosen(const pf_w2r_sound_library *library, int i);
PF_API int pf_w2r_sound_collision_ignored_count(const pf_w2r_sound_library *library, int i);
PF_API const char *pf_w2r_sound_collision_ignored(const pf_w2r_sound_library *library, int i,
                                                  int j);
PF_API int pf_w2r_sound_collision_ambiguous(const pf_w2r_sound_library *library, int i);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_MEDIA_H */
