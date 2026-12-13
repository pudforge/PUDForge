/*
 * PUDForge core: the Remastered edition's sheets, as a mod rewrites them.
 *
 * Frame tables (TexturePacker JSON) read and written, Art/hd/sprites.json,
 * the portrait sheet's icons, pictures in the sheet's own pixel format, and a
 * sprite's frames as a grid to paint on and import back. Bytes in, bytes out:
 * the files are the host's to read and write. Buffers returned as uint8_t*
 * are freed with pf_buffer_free.
 */

#ifndef PUDFORGE_W2R_ATLAS_H
#define PUDFORGE_W2R_ATLAS_H

#include "pudforge.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct pf_w2r_rect {
  int x, y, w, h;
} pf_w2r_rect;

/** A frame: its rectangle in the sheet, where that sits on its canvas, and the canvas. */
typedef struct pf_w2r_frame {
  pf_w2r_rect rect;
  int offset_x, offset_y;
  int canvas_w, canvas_h;
} pf_w2r_frame;

/* ------------------------------------------------------------ pictures */

/**
 * Pixels in the format the file had: 1 channel grey, 3 RGB, 4 RGBA (straight
 * alpha, red first). A team-colour mask is grey and an act backdrop RGB, and
 * writing either back as RGBA would change what the game is handed.
 */
typedef struct pf_w2r_image pf_w2r_image;

PF_API pf_w2r_image *pf_w2r_image_create(int width, int height, int channels);
PF_API pf_w2r_image *pf_w2r_image_decode_png(const uint8_t *png, size_t length);
/** Width and height from a PNG header, without decoding. 1 when it is one. */
PF_API int pf_w2r_png_measure(const uint8_t *png, size_t length, int *width, int *height);
PF_API uint8_t *pf_w2r_image_encode_png(const pf_w2r_image *image, size_t *out_len);
PF_API void pf_w2r_image_free(pf_w2r_image *image);
PF_API int pf_w2r_image_width(const pf_w2r_image *image);
PF_API int pf_w2r_image_height(const pf_w2r_image *image);
PF_API int pf_w2r_image_channels(const pf_w2r_image *image);
/** Row-major, width * channels bytes a row. Owned by the image. */
PF_API uint8_t *pf_w2r_image_pixels(pf_w2r_image *image);
PF_API pf_w2r_image *pf_w2r_image_convert(const pf_w2r_image *image, int channels);
PF_API pf_w2r_image *pf_w2r_image_scaled(const pf_w2r_image *image, int width, int height);
PF_API pf_w2r_image *pf_w2r_image_cut(const pf_w2r_image *image, pf_w2r_rect area);
/** The same picture with alpha multiplied: the campaign chooser's unlit copy (about 0.4). */
PF_API pf_w2r_image *pf_w2r_image_faded(const pf_w2r_image *image, double alpha);

/**
 * Draw pictures into rectangles of a sheet, each scaled to its rectangle and
 * converted to the sheet's format, in one pass: writing the two halves of a
 * pair as two rewrites kept only the second. Rectangles off the sheet are
 * skipped. The sheet keeps its size.
 */
PF_API void pf_w2r_image_replace_frames(pf_w2r_image *sheet, const pf_w2r_image *const *pictures,
                                        const pf_w2r_rect *frames, int count);
/** Paint rectangles one shade; 0 on a mask is "no team colour". */
PF_API void pf_w2r_image_fill_frames(pf_w2r_image *sheet, uint8_t shade,
                                     const pf_w2r_rect *frames, int count);
/** 1 when two pictures are the same over one rectangle. */
PF_API int pf_w2r_image_same_area(const pf_w2r_image *a, const pf_w2r_image *b, pf_w2r_rect area);
/** 1 when a picture has a frame's proportions, so scaling it will not stretch it. */
PF_API int pf_w2r_image_fits(int image_w, int image_h, int frame_w, int frame_h);

/* --------------------------------------------------------- frame tables */

/** A sheet's frame table. Keys and everything else in the file are kept. */
typedef struct pf_w2r_atlas pf_w2r_atlas;

PF_API pf_w2r_atlas *pf_w2r_atlas_open(const char *json, size_t length, pf_status *status);
PF_API pf_w2r_atlas *pf_w2r_atlas_clone(const pf_w2r_atlas *atlas);
PF_API void pf_w2r_atlas_free(pf_w2r_atlas *atlas);
PF_API int pf_w2r_atlas_width(const pf_w2r_atlas *atlas);
PF_API int pf_w2r_atlas_height(const pf_w2r_atlas *atlas);
/** Frames in file order. */
PF_API int pf_w2r_atlas_frame_count(const pf_w2r_atlas *atlas);
PF_API const char *pf_w2r_atlas_frame_name(const pf_w2r_atlas *atlas, int index);
PF_API int pf_w2r_atlas_frame_at(const pf_w2r_atlas *atlas, int index, pf_w2r_frame *out);
/** 1 and the frame, or 0 when the sheet has no such frame. */
PF_API int pf_w2r_atlas_find(const pf_w2r_atlas *atlas, const char *name, pf_w2r_frame *out);
/**
 * A sprite's frames in play order, as indices for pf_w2r_atlas_frame_at:
 * `prefix`0, `prefix`1, ... to the first gap, each followed by the extra
 * drawings it carries (rock_0_f0 to rock_0_f4). `suffix` is "_team" on a mask
 * sheet, or NULL. Returns the count; fills at most `cap`.
 */
PF_API int pf_w2r_atlas_sequence(const pf_w2r_atlas *atlas, const char *prefix,
                                 const char *suffix, int *indices, int cap);
/** Write a frame back, adding it when it is new. */
PF_API void pf_w2r_atlas_write_frame(pf_w2r_atlas *atlas, const char *name,
                                     const pf_w2r_frame *frame);
PF_API void pf_w2r_atlas_resize(pf_w2r_atlas *atlas, int width, int height);
/** The table as JSON text, indented as RuneFoundry wrote it. */
PF_API uint8_t *pf_w2r_atlas_json(const pf_w2r_atlas *atlas, size_t *out_len);
/**
 * Frames of `mine` placed differently than in `stock`, as indices into `mine`.
 * Importing always repacks, so this is what says a sprite's art was replaced.
 */
PF_API int pf_w2r_atlas_changed_frames(const pf_w2r_atlas *mine, const pf_w2r_atlas *stock,
                                       int *indices, int cap);

/* ---------------------------------------------------------- sprite index */

#define PF_W2R_SPRITE_INDEX_PATH "Art/hd/sprites.json"

/** Art/hd/sprites.json: which atlas group and frame prefix each classic sprite path draws from. */
typedef struct pf_w2r_sprite_index pf_w2r_sprite_index;

typedef enum pf_w2r_atlas_file {
  PF_W2R_ATLAS_JSON = 0,
  PF_W2R_ATLAS_IMAGE = 1,
  PF_W2R_ATLAS_MASK_JSON = 2,   /* the team-colour sheet; not every group has one */
  PF_W2R_ATLAS_MASK_IMAGE = 3
} pf_w2r_atlas_file;

PF_API pf_w2r_sprite_index *pf_w2r_sprite_index_open(const char *json, size_t length,
                                                     pf_status *status);
PF_API pf_w2r_sprite_index *pf_w2r_sprite_index_clone(const pf_w2r_sprite_index *index);
PF_API void pf_w2r_sprite_index_free(pf_w2r_sprite_index *index);
/** Sprite paths, in ordinal order. */
PF_API int pf_w2r_sprite_index_count(const pf_w2r_sprite_index *index);
PF_API const char *pf_w2r_sprite_index_path(const pf_w2r_sprite_index *index, int i);
/**
 * A sprite's atlas group and prefix ("peon_", underscore and all). Same
 * string convention as `pf_sprite_path`; -1 when the path is not listed.
 */
PF_API int pf_w2r_sprite_index_group(const pf_w2r_sprite_index *index, const char *path,
                                     char *out, int cap);
PF_API int pf_w2r_sprite_index_prefix(const pf_w2r_sprite_index *index, const char *path,
                                      char *out, int cap);
/**
 * Draw `path` with `from`'s art, taken from `stock` (the game's own copy, or
 * NULL for this one) so choosing a sprite's own name always puts it back.
 */
PF_API int pf_w2r_sprite_index_remap(pf_w2r_sprite_index *index, const char *path,
                                     const char *from, const pf_w2r_sprite_index *stock);
PF_API int pf_w2r_sprite_index_restore(pf_w2r_sprite_index *index,
                                       const pf_w2r_sprite_index *stock, const char *path);
/** Paths that differ from `stock`, as indices for pf_w2r_sprite_index_path. */
PF_API int pf_w2r_sprite_index_changed(const pf_w2r_sprite_index *index,
                                       const pf_w2r_sprite_index *stock, int *indices, int cap);
PF_API int pf_w2r_sprite_index_era_count(const pf_w2r_sprite_index *index);
PF_API const char *pf_w2r_sprite_index_era(const pf_w2r_sprite_index *index, int i);
/** One of a group's files in an era, as a path under x86/Data; -1 when there is none. */
PF_API int pf_w2r_sprite_index_file(const pf_w2r_sprite_index *index, const char *era,
                                    const char *group, int which, char *out, int cap);
/**
 * The seasonal twins: rock is forest and swamp, s_rock winter, x_rock the
 * expansion swamp. Replacing one and finding it unchanged on a winter map is
 * the usual first surprise. Indices for pf_w2r_sprite_index_path.
 */
PF_API int pf_w2r_sprite_index_family(const pf_w2r_sprite_index *index, const char *path,
                                      int *indices, int cap);
PF_API uint8_t *pf_w2r_sprite_index_json(const pf_w2r_sprite_index *index, size_t *out_len);
/** "Human / knight" for "art/unit/human/knight.grp". */
PF_API int pf_w2r_sprite_describe(const char *path, char *out, int cap);

/* ----------------------------------------------------------------- icons */

#define PF_W2R_ICON_FACE_JSON "Art/hd/HUD/Portrait-face.json"
#define PF_W2R_ICON_FACE_IMAGE "Art/hd/HUD/Portrait-face.png"
#define PF_W2R_ICON_MASK_JSON "Art/hd/HUD/Portrait-mask.json"
#define PF_W2R_ICON_MASK_IMAGE "Art/hd/HUD/Portrait-mask.png"
#define PF_W2R_ICON_MASK_SUFFIX "_team"

/*
 * The portrait sheet names every icon <tileset>_<id>, the game's own icon
 * number; the mask sheet adds "_team". These take the sheet and that suffix
 * (NULL or "" for the face sheet). A swap is made in all four tilesets.
 */
PF_API int pf_w2r_icon_tileset_count(void);
PF_API const char *pf_w2r_icon_tileset(int i);
PF_API int pf_w2r_icon_ids(const pf_w2r_atlas *atlas, const char *suffix, int *ids, int cap);
PF_API int pf_w2r_icon_rect(const pf_w2r_atlas *atlas, const char *suffix, const char *tileset,
                            int id, pf_w2r_rect *out);
/** Icon `id` draws icon `from`'s art (from `stock`, or this sheet). Frames rewritten. */
PF_API int pf_w2r_icon_remap(pf_w2r_atlas *atlas, const char *suffix, int id, int from,
                             const pf_w2r_atlas *stock);
PF_API int pf_w2r_icon_restore(pf_w2r_atlas *atlas, const char *suffix, const pf_w2r_atlas *stock,
                               int id);
PF_API int pf_w2r_icon_changed(const pf_w2r_atlas *atlas, const char *suffix,
                               const pf_w2r_atlas *stock, int *ids, int cap);
/** The icon a unit type draws; -1 outside the table. */
PF_API int pf_w2r_icon_for_unit(int unit);
PF_API int pf_w2r_icon_unit_count(void);

/* ----------------------------------------------------------- sprite grid */

#define PF_W2R_GRID_FACINGS 5
#define PF_W2R_GRID_MASK_SUFFIX "_team"

/** A row per facing when the count divides by five, else one row. */
PF_API void pf_w2r_grid_shape(int frames, int *columns, int *rows);

typedef struct pf_w2r_grid_info {
  int columns, rows, frames;
  int canvas_w, canvas_h;
} pf_w2r_grid_info;

typedef struct pf_w2r_pack_result {
  int frames;
  int width, height;
  int grew;          /* the sheet had to grow downwards */
} pf_w2r_pack_result;

/**
 * A sprite's frames as a grid, every frame untrimmed on its canvas. Pass
 * `canvas_w`/`canvas_h` 0 to take the canvas from the frames; a mask passes
 * the sprite's. NULL with a message in `error` when it cannot.
 */
PF_API pf_w2r_image *pf_w2r_grid_export(const pf_w2r_image *sheet, const pf_w2r_atlas *atlas,
                                        const char *prefix, const char *suffix, int canvas_w,
                                        int canvas_h, pf_w2r_grid_info *info, char *error,
                                        int error_cap);
/**
 * An edited grid back into the sheet: cells trimmed, frames packed into the
 * room the old ones leave, `atlas` rewritten to match. Returns the new sheet.
 * `grid_name` names the file in the message when the grid changed size.
 */
PF_API pf_w2r_image *pf_w2r_grid_import(pf_w2r_atlas *atlas, const pf_w2r_image *sheet,
                                        const pf_w2r_image *grid, const char *prefix,
                                        const char *suffix, const char *grid_name,
                                        pf_w2r_pack_result *result, char *error, int error_cap);
/** One sprite's stock art back into a sheet it shares, packed afresh. */
PF_API pf_w2r_image *pf_w2r_grid_restore(pf_w2r_atlas *atlas, const pf_w2r_image *sheet,
                                         const pf_w2r_atlas *stock,
                                         const pf_w2r_image *stock_sheet, const char *prefix,
                                         const char *suffix, pf_w2r_pack_result *result,
                                         char *error, int error_cap);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PUDFORGE_W2R_ATLAS_H */
