// The C ABI over w2r/w2r_art.hpp: w2r_atlas.h, w2r_media.h, w2r_campaign.h.

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"
#include "pudforge/w2r_atlas.h"
#include "pudforge/w2r_campaign.h"
#include "pudforge/w2r_media.h"
#include "w2r/w2r_art.hpp"

using namespace pf::w2r;

struct pf_w2r_image {
  Image image;
};
struct pf_w2r_atlas {
  std::unique_ptr<SpriteAtlas> atlas;
};
struct pf_w2r_sprite_index {
  std::unique_ptr<SpriteIndex> index;
};
struct pf_pcx {
  Pcx pcx;
};
struct pf_w2r_cues {
  std::vector<MediaCue> cues;
};
struct pf_w2r_pictures {
  std::vector<Picture> pictures;
};
struct pf_w2r_sound_library {
  SoundLibrary library;
};

namespace {

int copy_out(const std::string& s, char* out, int cap) {
  if (!out || cap <= 0) return int(s.size());
  const int n = int(s.size()) < cap - 1 ? int(s.size()) : cap - 1;
  std::memcpy(out, s.data(), size_t(n));
  out[n] = '\0';
  return int(s.size());
}

uint8_t* to_buffer(const void* data, size_t size, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (size == 0) return nullptr;
  auto* out = static_cast<uint8_t*>(std::malloc(size));
  if (!out) return nullptr;
  std::memcpy(out, data, size);
  if (out_len) *out_len = size;
  return out;
}

uint8_t* to_buffer(const std::vector<uint8_t>& v, size_t* out_len) {
  return to_buffer(v.data(), v.size(), out_len);
}

uint8_t* to_buffer(const std::string& s, size_t* out_len) {
  return to_buffer(s.data(), s.size(), out_len);
}

int fill_ints(const std::vector<int>& values, int* out, int cap) {
  if (out) {
    for (int i = 0; i < cap && size_t(i) < values.size(); i++) out[i] = values[size_t(i)];
  }
  return int(values.size());
}

std::string str(const char* s) { return s ? s : ""; }

Rect rect_of(const pf_w2r_rect& r) { return Rect{r.x, r.y, r.w, r.h}; }
pf_w2r_rect rect_to(const Rect& r) { return pf_w2r_rect{r.x, r.y, r.w, r.h}; }

void frame_to(const AtlasFrame& f, pf_w2r_frame* out) {
  if (!out) return;
  out->rect = rect_to(f.rect);
  out->offset_x = f.offset_x;
  out->offset_y = f.offset_y;
  out->canvas_w = f.canvas_w;
  out->canvas_h = f.canvas_h;
}

pf_w2r_image* wrap(Image image) {
  if (image.empty()) return nullptr;
  auto* out = new (std::nothrow) pf_w2r_image();
  if (out) out->image = std::move(image);
  return out;
}

void set_error(const std::string& message, char* error, int cap) { copy_out(message, error, cap); }

std::vector<std::string> path_indices_to(const std::vector<std::string>& all,
                                         const std::vector<std::string>& wanted,
                                         std::vector<int>& out) {
  out.clear();
  for (const std::string& w : wanted) {
    for (size_t i = 0; i < all.size(); i++) {
      if (all[i] == w) {
        out.push_back(int(i));
        break;
      }
    }
  }
  return wanted;
}

const Campaign* campaign_at(int i) {
  return i >= 0 && size_t(i) < campaigns().size() ? &campaigns()[size_t(i)] : nullptr;
}

}  // namespace

namespace {

WaveFormat format_of(const pf_wav_format& f) {
  WaveFormat w;
  w.channels = f.channels;
  w.sample_rate = f.sample_rate;
  w.bits_per_sample = f.bits_per_sample;
  w.data_bytes = f.data_bytes;
  return w;
}

std::vector<uint8_t> bytes_of(const uint8_t* data, size_t length) {
  return data ? std::vector<uint8_t>(data, data + length) : std::vector<uint8_t>();
}

}  // namespace

extern "C" {

// ------------------------------------------------------------- pictures

pf_w2r_image* pf_w2r_image_create(int width, int height, int channels) {
  if (width <= 0 || height <= 0 || (channels != 1 && channels != 3 && channels != 4)) {
    return nullptr;
  }
  return wrap(Image::blank(width, height, channels));
}

pf_w2r_image* pf_w2r_image_decode_png(const uint8_t* png, size_t length) {
  Image image;
  if (!decode_image(png, length, image)) return nullptr;
  return wrap(std::move(image));
}

int pf_w2r_png_measure(const uint8_t* png, size_t length, int* width, int* height) {
  int w = 0, h = 0;
  const bool ok = measure_png(png, length, w, h);
  if (width) *width = ok ? w : 0;
  if (height) *height = ok ? h : 0;
  return ok ? 1 : 0;
}

uint8_t* pf_w2r_image_encode_png(const pf_w2r_image* image, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!image) return nullptr;
  return to_buffer(encode_image(image->image), out_len);
}

void pf_w2r_image_free(pf_w2r_image* image) { delete image; }
int pf_w2r_image_width(const pf_w2r_image* image) { return image ? image->image.width : 0; }
int pf_w2r_image_height(const pf_w2r_image* image) { return image ? image->image.height : 0; }
int pf_w2r_image_channels(const pf_w2r_image* image) { return image ? image->image.channels : 0; }
uint8_t* pf_w2r_image_pixels(pf_w2r_image* image) {
  return image ? image->image.px.data() : nullptr;
}

pf_w2r_image* pf_w2r_image_convert(const pf_w2r_image* image, int channels) {
  if (!image || (channels != 1 && channels != 3 && channels != 4)) return nullptr;
  return wrap(convert_image(image->image, channels));
}

pf_w2r_image* pf_w2r_image_scaled(const pf_w2r_image* image, int width, int height) {
  if (!image || width <= 0 || height <= 0) return nullptr;
  return wrap(scale_image(image->image, width, height));
}

pf_w2r_image* pf_w2r_image_cut(const pf_w2r_image* image, pf_w2r_rect area) {
  if (!image || area.w <= 0 || area.h <= 0) return nullptr;
  return wrap(cut_image(image->image, rect_of(area)));
}

pf_w2r_image* pf_w2r_image_faded(const pf_w2r_image* image, double alpha) {
  return image ? wrap(fade_image(image->image, alpha)) : nullptr;
}

void pf_w2r_image_replace_frames(pf_w2r_image* sheet, const pf_w2r_image* const* pictures,
                                 const pf_w2r_rect* frames, int count) {
  if (!sheet || !pictures || !frames) return;
  std::vector<std::pair<const Image*, Rect>> parts;
  for (int i = 0; i < count; i++) {
    if (pictures[i]) parts.emplace_back(&pictures[i]->image, rect_of(frames[i]));
  }
  replace_frames(sheet->image, parts);
}

void pf_w2r_image_fill_frames(pf_w2r_image* sheet, uint8_t shade, const pf_w2r_rect* frames,
                              int count) {
  if (!sheet || !frames) return;
  std::vector<Rect> rects;
  for (int i = 0; i < count; i++) rects.push_back(rect_of(frames[i]));
  fill_frames(sheet->image, shade, rects);
}

int pf_w2r_image_same_area(const pf_w2r_image* a, const pf_w2r_image* b, pf_w2r_rect area) {
  return a && b && same_area(a->image, b->image, rect_of(area)) ? 1 : 0;
}

int pf_w2r_image_fits(int image_w, int image_h, int frame_w, int frame_h) {
  return image_fits(image_w, image_h, frame_w, frame_h) ? 1 : 0;
}

// --------------------------------------------------------- frame tables

pf_w2r_atlas* pf_w2r_atlas_open(const char* json, size_t length, pf_status* status) {
  if (status) *status = PF_OK;
  if (!json) {
    if (status) *status = PF_ERR_INVALID_ARG;
    return nullptr;
  }
  std::unique_ptr<SpriteAtlas> atlas = SpriteAtlas::parse(json, length, nullptr);
  if (!atlas) {
    if (status) *status = PF_ERR_MALFORMED;
    return nullptr;
  }
  auto* out = new (std::nothrow) pf_w2r_atlas();
  if (!out) {
    if (status) *status = PF_ERR_OUT_OF_MEMORY;
    return nullptr;
  }
  out->atlas = std::move(atlas);
  return out;
}

pf_w2r_atlas* pf_w2r_atlas_clone(const pf_w2r_atlas* atlas) {
  if (!atlas) return nullptr;
  auto* out = new (std::nothrow) pf_w2r_atlas();
  if (out) out->atlas = atlas->atlas->clone();
  return out;
}

void pf_w2r_atlas_free(pf_w2r_atlas* atlas) { delete atlas; }
int pf_w2r_atlas_width(const pf_w2r_atlas* atlas) { return atlas ? atlas->atlas->width() : 0; }
int pf_w2r_atlas_height(const pf_w2r_atlas* atlas) { return atlas ? atlas->atlas->height() : 0; }

int pf_w2r_atlas_frame_count(const pf_w2r_atlas* atlas) {
  return atlas ? int(atlas->atlas->frame_count()) : 0;
}

const char* pf_w2r_atlas_frame_name(const pf_w2r_atlas* atlas, int index) {
  if (!atlas || index < 0 || size_t(index) >= atlas->atlas->frame_count()) return nullptr;
  return atlas->atlas->frame_name(size_t(index)).c_str();
}

int pf_w2r_atlas_frame_at(const pf_w2r_atlas* atlas, int index, pf_w2r_frame* out) {
  AtlasFrame f;
  if (!atlas || index < 0 || !atlas->atlas->frame_at(size_t(index), f)) return 0;
  frame_to(f, out);
  return 1;
}

int pf_w2r_atlas_find(const pf_w2r_atlas* atlas, const char* name, pf_w2r_frame* out) {
  AtlasFrame f;
  if (!atlas || !name || !atlas->atlas->frame(name, f)) return 0;
  frame_to(f, out);
  return 1;
}

int pf_w2r_atlas_sequence(const pf_w2r_atlas* atlas, const char* prefix, const char* suffix,
                          int* indices, int cap) {
  if (!atlas || !prefix) return 0;
  const std::vector<AtlasFrame> frames = atlas->atlas->sequence(prefix, str(suffix));
  std::vector<int> found;
  for (const AtlasFrame& f : frames) {
    for (size_t i = 0; i < atlas->atlas->frame_count(); i++) {
      if (atlas->atlas->frame_name(i) == f.name) {
        found.push_back(int(i));
        break;
      }
    }
  }
  return fill_ints(found, indices, cap);
}

void pf_w2r_atlas_write_frame(pf_w2r_atlas* atlas, const char* name, const pf_w2r_frame* frame) {
  if (!atlas || !name || !frame) return;
  AtlasFrame f;
  f.name = name;
  f.rect = rect_of(frame->rect);
  f.offset_x = frame->offset_x;
  f.offset_y = frame->offset_y;
  f.canvas_w = frame->canvas_w;
  f.canvas_h = frame->canvas_h;
  atlas->atlas->write(f);
}

void pf_w2r_atlas_resize(pf_w2r_atlas* atlas, int width, int height) {
  if (atlas) atlas->atlas->resize(width, height);
}

uint8_t* pf_w2r_atlas_json(const pf_w2r_atlas* atlas, size_t* out_len) {
  if (out_len) *out_len = 0;
  return atlas ? to_buffer(atlas->atlas->to_json(), out_len) : nullptr;
}

int pf_w2r_atlas_changed_frames(const pf_w2r_atlas* mine, const pf_w2r_atlas* stock, int* indices,
                                int cap) {
  if (!mine || !stock) return 0;
  std::vector<std::string> all;
  for (size_t i = 0; i < mine->atlas->frame_count(); i++) all.push_back(mine->atlas->frame_name(i));
  std::vector<int> found;
  path_indices_to(all, changed_frames(*mine->atlas, *stock->atlas), found);
  return fill_ints(found, indices, cap);
}

// ---------------------------------------------------------- sprite index

pf_w2r_sprite_index* pf_w2r_sprite_index_open(const char* json, size_t length, pf_status* status) {
  if (status) *status = PF_OK;
  if (!json) {
    if (status) *status = PF_ERR_INVALID_ARG;
    return nullptr;
  }
  std::unique_ptr<SpriteIndex> index = SpriteIndex::parse(json, length, nullptr);
  if (!index) {
    if (status) *status = PF_ERR_MALFORMED;
    return nullptr;
  }
  auto* out = new (std::nothrow) pf_w2r_sprite_index();
  if (!out) {
    if (status) *status = PF_ERR_OUT_OF_MEMORY;
    return nullptr;
  }
  out->index = std::move(index);
  return out;
}

pf_w2r_sprite_index* pf_w2r_sprite_index_clone(const pf_w2r_sprite_index* index) {
  if (!index) return nullptr;
  auto* out = new (std::nothrow) pf_w2r_sprite_index();
  if (out) out->index = index->index->clone();
  return out;
}

void pf_w2r_sprite_index_free(pf_w2r_sprite_index* index) { delete index; }

int pf_w2r_sprite_index_count(const pf_w2r_sprite_index* index) {
  return index ? int(index->index->paths().size()) : 0;
}

const char* pf_w2r_sprite_index_path(const pf_w2r_sprite_index* index, int i) {
  if (!index || i < 0 || size_t(i) >= index->index->paths().size()) return nullptr;
  return index->index->paths()[size_t(i)].c_str();
}

int pf_w2r_sprite_index_group(const pf_w2r_sprite_index* index, const char* path, char* out,
                              int cap) {
  SpriteSource s;
  if (!index || !path || !index->index->source(path, s)) return -1;
  return copy_out(s.atlas, out, cap);
}

int pf_w2r_sprite_index_prefix(const pf_w2r_sprite_index* index, const char* path, char* out,
                               int cap) {
  SpriteSource s;
  if (!index || !path || !index->index->source(path, s)) return -1;
  return copy_out(s.prefix, out, cap);
}

int pf_w2r_sprite_index_remap(pf_w2r_sprite_index* index, const char* path, const char* from,
                              const pf_w2r_sprite_index* stock) {
  if (!index || !path || !from) return 0;
  return index->index->remap(path, from, stock ? stock->index.get() : nullptr) ? 1 : 0;
}

int pf_w2r_sprite_index_restore(pf_w2r_sprite_index* index, const pf_w2r_sprite_index* stock,
                                const char* path) {
  if (!index || !stock || !path) return 0;
  return index->index->restore_from(*stock->index, path) ? 1 : 0;
}

int pf_w2r_sprite_index_changed(const pf_w2r_sprite_index* index, const pf_w2r_sprite_index* stock,
                                int* indices, int cap) {
  if (!index || !stock) return 0;
  std::vector<int> found;
  path_indices_to(index->index->paths(), index->index->changed_from(*stock->index), found);
  return fill_ints(found, indices, cap);
}

int pf_w2r_sprite_index_era_count(const pf_w2r_sprite_index* index) {
  return index ? int(index->index->eras().size()) : 0;
}

const char* pf_w2r_sprite_index_era(const pf_w2r_sprite_index* index, int i) {
  // The keys live in the document, so their storage outlives this call.
  if (!index || i < 0) return nullptr;
  static thread_local std::string held;
  const std::vector<std::string> eras = index->index->eras();
  if (size_t(i) >= eras.size()) return nullptr;
  held = eras[size_t(i)];
  return held.c_str();
}

int pf_w2r_sprite_index_file(const pf_w2r_sprite_index* index, const char* era, const char* group,
                             int which, char* out, int cap) {
  if (!index || !era || !group) return -1;
  std::string json, image;
  const bool mask = which == PF_W2R_ATLAS_MASK_JSON || which == PF_W2R_ATLAS_MASK_IMAGE;
  const bool ok = mask ? index->index->mask_atlas(era, group, json, image)
                       : index->index->atlas(era, group, json, image);
  if (!ok) return -1;
  const bool is_json = which == PF_W2R_ATLAS_JSON || which == PF_W2R_ATLAS_MASK_JSON;
  return copy_out(is_json ? json : image, out, cap);
}

int pf_w2r_sprite_index_family(const pf_w2r_sprite_index* index, const char* path, int* indices,
                               int cap) {
  if (!index || !path) return 0;
  std::vector<int> found;
  path_indices_to(index->index->paths(), index->index->family(path), found);
  return fill_ints(found, indices, cap);
}

uint8_t* pf_w2r_sprite_index_json(const pf_w2r_sprite_index* index, size_t* out_len) {
  if (out_len) *out_len = 0;
  return index ? to_buffer(index->index->to_json(), out_len) : nullptr;
}

int pf_w2r_sprite_describe(const char* path, char* out, int cap) {
  return copy_out(SpriteIndex::describe(str(path)), out, cap);
}

// ----------------------------------------------------------------- icons

int pf_w2r_icon_tileset_count(void) { return 4; }

const char* pf_w2r_icon_tileset(int i) { return i >= 0 && i < 4 ? kIconTilesets[i] : nullptr; }

int pf_w2r_icon_ids(const pf_w2r_atlas* atlas, const char* suffix, int* ids, int cap) {
  return atlas ? fill_ints(icon_ids(*atlas->atlas, str(suffix)), ids, cap) : 0;
}

int pf_w2r_icon_rect(const pf_w2r_atlas* atlas, const char* suffix, const char* tileset, int id,
                     pf_w2r_rect* out) {
  Rect r;
  if (!atlas || !tileset || !icon_rect(*atlas->atlas, str(suffix), tileset, id, r)) return 0;
  if (out) *out = rect_to(r);
  return 1;
}

int pf_w2r_icon_remap(pf_w2r_atlas* atlas, const char* suffix, int id, int from,
                      const pf_w2r_atlas* stock) {
  if (!atlas) return 0;
  return icon_remap(*atlas->atlas, str(suffix), id, from, stock ? stock->atlas.get() : nullptr);
}

int pf_w2r_icon_restore(pf_w2r_atlas* atlas, const char* suffix, const pf_w2r_atlas* stock,
                        int id) {
  return atlas && stock ? icon_restore(*atlas->atlas, str(suffix), *stock->atlas, id) : 0;
}

int pf_w2r_icon_changed(const pf_w2r_atlas* atlas, const char* suffix, const pf_w2r_atlas* stock,
                        int* ids, int cap) {
  if (!atlas || !stock) return 0;
  return fill_ints(icon_changed(*atlas->atlas, str(suffix), *stock->atlas), ids, cap);
}

int pf_w2r_icon_for_unit(int unit) { return icon_for_unit(unit); }
int pf_w2r_icon_unit_count(void) { return icon_unit_count(); }

// ----------------------------------------------------------- sprite grid

void pf_w2r_grid_shape(int frames, int* columns, int* rows) {
  int c = 0, r = 0;
  grid_shape(frames, c, r);
  if (columns) *columns = c;
  if (rows) *rows = r;
}

pf_w2r_image* pf_w2r_grid_export(const pf_w2r_image* sheet, const pf_w2r_atlas* atlas,
                                 const char* prefix, const char* suffix, int canvas_w,
                                 int canvas_h, pf_w2r_grid_info* info, char* error,
                                 int error_cap) {
  if (!sheet || !atlas || !prefix) return nullptr;
  GridExport out;
  std::string message;
  if (!export_grid(sheet->image, *atlas->atlas, prefix, str(suffix), canvas_w, canvas_h, out,
                   message)) {
    set_error(message, error, error_cap);
    return nullptr;
  }
  if (info) {
    info->columns = out.columns;
    info->rows = out.rows;
    info->frames = out.frames;
    info->canvas_w = out.canvas_w;
    info->canvas_h = out.canvas_h;
  }
  return wrap(std::move(out.grid));
}

namespace {

pf_w2r_image* packed(bool ok, PackResult& out, const std::string& message,
                     pf_w2r_pack_result* result, char* error, int error_cap) {
  if (!ok) {
    set_error(message, error, error_cap);
    return nullptr;
  }
  if (result) {
    result->frames = out.frames;
    result->width = out.width;
    result->height = out.height;
    result->grew = out.grew ? 1 : 0;
  }
  return wrap(std::move(out.sheet));
}

}  // namespace

pf_w2r_image* pf_w2r_grid_import(pf_w2r_atlas* atlas, const pf_w2r_image* sheet,
                                 const pf_w2r_image* grid, const char* prefix, const char* suffix,
                                 const char* grid_name, pf_w2r_pack_result* result, char* error,
                                 int error_cap) {
  if (!atlas || !sheet || !grid || !prefix) return nullptr;
  PackResult out;
  std::string message;
  const bool ok = import_grid(*atlas->atlas, sheet->image, grid->image, prefix, str(suffix),
                              grid_name ? grid_name : "The grid", out, message);
  return packed(ok, out, message, result, error, error_cap);
}

pf_w2r_image* pf_w2r_grid_restore(pf_w2r_atlas* atlas, const pf_w2r_image* sheet,
                                  const pf_w2r_atlas* stock, const pf_w2r_image* stock_sheet,
                                  const char* prefix, const char* suffix,
                                  pf_w2r_pack_result* result, char* error, int error_cap) {
  if (!atlas || !sheet || !stock || !stock_sheet || !prefix) return nullptr;
  PackResult out;
  std::string message;
  const bool ok = restore_sprite(*atlas->atlas, sheet->image, *stock->atlas, stock_sheet->image,
                                 prefix, str(suffix), out, message);
  return packed(ok, out, message, result, error, error_cap);
}

// ------------------------------------------------------------------- WAV


int pf_wav_describe(const uint8_t* wav, size_t length, long long whole_length,
                    pf_wav_format* out) {
  WaveFormat f;
  if (!describe_wav(wav, length, whole_length, f)) return 0;
  if (out) *out = pf_wav_format{f.channels, f.sample_rate, f.bits_per_sample, f.data_bytes};
  return 1;
}

double pf_wav_duration(const pf_wav_format* format) {
  return format ? format_of(*format).duration() : 0.0;
}

uint8_t* pf_wav_silence(double seconds, const pf_wav_format* like, size_t* out_len) {
  if (like) {
    const WaveFormat f = format_of(*like);
    if (f.channels <= 0 || f.sample_rate <= 0 || f.bits_per_sample < 8) {
      if (out_len) *out_len = 0;
      return nullptr;
    }
    return to_buffer(wav_silence(seconds, &f), out_len);
  }
  return to_buffer(wav_silence(seconds, nullptr), out_len);
}

uint8_t* pf_wav_silence_like(const uint8_t* wav, size_t length, size_t* out_len) {
  return to_buffer(wav_silence_like(bytes_of(wav, length)), out_len);
}

uint8_t* pf_wav_trimmed(const uint8_t* wav, size_t length, size_t* out_len) {
  return to_buffer(wav_trimmed(bytes_of(wav, length)), out_len);
}

uint8_t* pf_wav_held_for(const uint8_t* wav, size_t length, double seconds, size_t* out_len) {
  return to_buffer(wav_held_for(bytes_of(wav, length), seconds), out_len);
}

uint8_t* pf_wav_rebuilt(const pf_wav_format* format, const uint8_t* samples, size_t count,
                        size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!format || (!samples && count)) return nullptr;
  return to_buffer(wav_rebuilt(format_of(*format), samples, count), out_len);
}

// ---------------------------------------------------------- PCX, palette

int pf_w2r_palette_from_bytes(const uint8_t* data, size_t length, uint8_t rgb_out[768]) {
  return rgb_out && palette_from_bytes(data, length, rgb_out) ? 1 : 0;
}

int pf_pcx_looks_like(const uint8_t* data, size_t length) {
  return looks_like_pcx(data, length) ? 1 : 0;
}

pf_pcx* pf_pcx_open(const uint8_t* data, size_t length, char* error, int error_cap) {
  auto* out = new (std::nothrow) pf_pcx();
  if (!out) return nullptr;
  std::string message;
  if (!decode_pcx(data, length, out->pcx, message)) {
    set_error(message, error, error_cap);
    delete out;
    return nullptr;
  }
  return out;
}

void pf_pcx_free(pf_pcx* pcx) { delete pcx; }
int pf_pcx_width(const pf_pcx* pcx) { return pcx ? pcx->pcx.width : 0; }
int pf_pcx_height(const pf_pcx* pcx) { return pcx ? pcx->pcx.height : 0; }
const uint8_t* pf_pcx_indices(const pf_pcx* pcx) { return pcx ? pcx->pcx.indices.data() : nullptr; }
const uint8_t* pf_pcx_palette(const pf_pcx* pcx) {
  return pcx && pcx->pcx.has_palette ? pcx->pcx.palette : nullptr;
}

int pf_pcx_to_rgba(const pf_pcx* pcx, const uint8_t* fallback_rgb, uint32_t* out,
                   size_t capacity) {
  if (!pcx || !out) return -1;
  const size_t n = pcx->pcx.indices.size();
  if (capacity < n) return -1;
  const uint8_t* palette = pcx->pcx.has_palette ? pcx->pcx.palette : fallback_rgb;
  for (size_t i = 0; i < n; i++) {
    const int k = pcx->pcx.indices[i];
    const uint32_t r = palette ? palette[k * 3] : uint32_t(k);
    const uint32_t g = palette ? palette[k * 3 + 1] : uint32_t(k);
    const uint32_t b = palette ? palette[k * 3 + 2] : uint32_t(k);
    out[i] = r | (g << 8) | (b << 16) | 0xff000000u;
  }
  return int(n);
}

uint8_t* pf_pcx_encode(int width, int height, const uint8_t* indices,
                       const uint8_t palette_rgb[768], size_t* out_len) {
  return to_buffer(encode_pcx(width, height, indices, palette_rgb), out_len);
}

// ----------------------------------------------------------- media lists

namespace {

pf_w2r_cues* cues_of(std::vector<MediaCue> cues) {
  auto* out = new (std::nothrow) pf_w2r_cues();
  if (out) out->cues = std::move(cues);
  return out;
}

const MediaCue* cue_at(const pf_w2r_cues* cues, int i) {
  return cues && i >= 0 && size_t(i) < cues->cues.size() ? &cues->cues[size_t(i)] : nullptr;
}

const MediaFile* cue_file(const pf_w2r_cues* cues, int i, int file) {
  const MediaCue* cue = cue_at(cues, i);
  return cue && file >= 0 && size_t(file) < cue->files.size() ? &cue->files[size_t(file)] : nullptr;
}

const Picture* picture_at(const pf_w2r_pictures* p, int i) {
  return p && i >= 0 && size_t(i) < p->pictures.size() ? &p->pictures[size_t(i)] : nullptr;
}

}  // namespace

pf_w2r_cues* pf_w2r_cues_campaign(const char* campaign) {
  if (!campaign || !find_campaign(campaign)) return nullptr;
  return cues_of(campaign_cues(campaign));
}

pf_w2r_cues* pf_w2r_cues_global(void) { return cues_of(global_cues()); }
pf_w2r_cues* pf_w2r_cues_music(void) { return cues_of(music_cues()); }
void pf_w2r_cues_free(pf_w2r_cues* cues) { delete cues; }
int pf_w2r_cues_count(const pf_w2r_cues* cues) { return cues ? int(cues->cues.size()) : 0; }

const char* pf_w2r_cue_label(const pf_w2r_cues* cues, int i) {
  const MediaCue* c = cue_at(cues, i);
  return c ? c->label.c_str() : nullptr;
}

const char* pf_w2r_cue_note(const pf_w2r_cues* cues, int i) {
  const MediaCue* c = cue_at(cues, i);
  return c ? c->note.c_str() : nullptr;
}

int pf_w2r_cue_file_count(const pf_w2r_cues* cues, int i) {
  const MediaCue* c = cue_at(cues, i);
  return c ? int(c->files.size()) : 0;
}

const char* pf_w2r_cue_file_label(const pf_w2r_cues* cues, int i, int file) {
  const MediaFile* f = cue_file(cues, i, file);
  return f ? f->label.c_str() : nullptr;
}

const char* pf_w2r_cue_file_path(const pf_w2r_cues* cues, int i, int file) {
  const MediaFile* f = cue_file(cues, i, file);
  return f ? f->path.c_str() : nullptr;
}

int pf_w2r_cue_file_is_audio(const pf_w2r_cues* cues, int i, int file) {
  const MediaFile* f = cue_file(cues, i, file);
  return f && f->audio() ? 1 : 0;
}

double pf_w2r_longest_act_hold(void) { return kLongestActHold; }

pf_w2r_pictures* pf_w2r_pictures_campaign(const char* campaign) {
  if (!campaign || !find_campaign(campaign)) return nullptr;
  auto* out = new (std::nothrow) pf_w2r_pictures();
  if (out) out->pictures = campaign_pictures(campaign);
  return out;
}

pf_w2r_pictures* pf_w2r_pictures_game(void) {
  auto* out = new (std::nothrow) pf_w2r_pictures();
  if (out) out->pictures = game_pictures();
  return out;
}

void pf_w2r_pictures_free(pf_w2r_pictures* pictures) { delete pictures; }

int pf_w2r_pictures_count(const pf_w2r_pictures* pictures) {
  return pictures ? int(pictures->pictures.size()) : 0;
}

const char* pf_w2r_picture_label(const pf_w2r_pictures* p, int i) {
  const Picture* x = picture_at(p, i);
  return x ? x->label.c_str() : nullptr;
}

const char* pf_w2r_picture_image(const pf_w2r_pictures* p, int i) {
  const Picture* x = picture_at(p, i);
  return x ? x->image.c_str() : nullptr;
}

const char* pf_w2r_picture_frame(const pf_w2r_pictures* p, int i) {
  const Picture* x = picture_at(p, i);
  return x ? x->frame.c_str() : nullptr;
}

const char* pf_w2r_picture_atlas(const pf_w2r_pictures* p, int i) {
  const Picture* x = picture_at(p, i);
  return x ? x->atlas.c_str() : nullptr;
}

// --------------------------------------------------------- sound library

pf_w2r_sound_library* pf_w2r_sound_library_create(const char* const* paths, int count) {
  std::vector<std::string> list;
  for (int i = 0; paths && i < count; i++) {
    if (paths[i]) list.emplace_back(paths[i]);
  }
  return new (std::nothrow) pf_w2r_sound_library{SoundLibrary(list)};
}

void pf_w2r_sound_library_free(pf_w2r_sound_library* library) { delete library; }

int pf_w2r_sound_library_size(const pf_w2r_sound_library* library) {
  return library ? int(library->library.count()) : 0;
}

int pf_w2r_sound_library_find(const pf_w2r_sound_library* library, const char* file, char* out,
                              int cap) {
  if (!library || !file) return -1;
  const std::string path = library->library.find(file);
  return path.empty() ? -1 : copy_out(path, out, cap);
}

namespace {

const SoundCollision* collision_at(const pf_w2r_sound_library* library, int i) {
  if (!library || i < 0 || size_t(i) >= library->library.collisions().size()) return nullptr;
  return &library->library.collisions()[size_t(i)];
}

}  // namespace

int pf_w2r_sound_collision_count(const pf_w2r_sound_library* library) {
  return library ? int(library->library.collisions().size()) : 0;
}

const char* pf_w2r_sound_collision_file(const pf_w2r_sound_library* library, int i) {
  const SoundCollision* c = collision_at(library, i);
  return c ? c->file.c_str() : nullptr;
}

const char* pf_w2r_sound_collision_chosen(const pf_w2r_sound_library* library, int i) {
  const SoundCollision* c = collision_at(library, i);
  return c ? c->chosen.c_str() : nullptr;
}

int pf_w2r_sound_collision_ignored_count(const pf_w2r_sound_library* library, int i) {
  const SoundCollision* c = collision_at(library, i);
  return c ? int(c->ignored.size()) : 0;
}

const char* pf_w2r_sound_collision_ignored(const pf_w2r_sound_library* library, int i, int j) {
  const SoundCollision* c = collision_at(library, i);
  return c && j >= 0 && size_t(j) < c->ignored.size() ? c->ignored[size_t(j)].c_str() : nullptr;
}

int pf_w2r_sound_collision_ambiguous(const pf_w2r_sound_library* library, int i) {
  const SoundCollision* c = collision_at(library, i);
  return c && c->ambiguous ? 1 : 0;
}

// -------------------------------------------------------------- campaigns

int pf_w2r_campaign_count(void) { return int(campaigns().size()); }

int pf_w2r_campaign_find(const char* id) {
  for (size_t i = 0; id && i < campaigns().size(); i++) {
    if (std::strcmp(campaigns()[i].id, id) == 0) return int(i);
  }
  return -1;
}

const char* pf_w2r_campaign_id(int c) { return campaign_at(c) ? campaign_at(c)->id : nullptr; }
const char* pf_w2r_campaign_title(int c) { return campaign_at(c) ? campaign_at(c)->title : nullptr; }
const char* pf_w2r_campaign_collection(int c) {
  return campaign_at(c) ? campaign_at(c)->collection : nullptr;
}
const char* pf_w2r_campaign_key_prefix(int c) {
  return campaign_at(c) ? campaign_at(c)->key_prefix : nullptr;
}
int pf_w2r_campaign_mission_count(int c) { return campaign_at(c) ? campaign_at(c)->mission_count : 0; }
int pf_w2r_campaign_max_pages(int c) { return campaign_at(c) ? campaign_at(c)->max_pages : 0; }

int pf_w2r_mission_map_path(int c, int mission, char* out, int cap) {
  return campaign_at(c) ? copy_out(mission_map_path(*campaign_at(c), mission), out, cap) : -1;
}

int pf_w2r_mission_speech_path(int c, int mission, int page, char* out, int cap) {
  return campaign_at(c) ? copy_out(mission_speech_path(*campaign_at(c), mission, page), out, cap)
                        : -1;
}

int pf_w2r_mission_exe_slot(int c, int mission) {
  return campaign_at(c) ? mission_exe_slot(*campaign_at(c), mission) : -1;
}

int pf_w2r_mission_key(int c, int mission, int which, char* out, int cap) {
  const Campaign* camp = campaign_at(c);
  if (!camp) return -1;
  switch (which) {
    case PF_W2R_KEY_NAME: return copy_out(mission_name_key(*camp, mission), out, cap);
    case PF_W2R_KEY_OBJECTIVES: return copy_out(mission_objectives_key(*camp, mission), out, cap);
    case PF_W2R_KEY_SUMMARY: return copy_out(mission_summary_key(*camp, mission), out, cap);
    default: return -1;
  }
}

int pf_w2r_mission_page_key(int c, int mission, int page, char* out, int cap) {
  return campaign_at(c) ? copy_out(mission_page_key(*campaign_at(c), mission, page), out, cap) : -1;
}

int pf_w2r_mission_pages(int c, int mission, pf_w2r_has_key has_key, void* context, int* pages,
                         int cap) {
  if (!campaign_at(c)) return 0;
  return fill_ints(mission_pages(*campaign_at(c), mission, has_key, context), pages, cap);
}

int pf_w2r_epilogue_pages(int c, pf_w2r_has_key has_key, void* context) {
  return campaign_at(c) ? epilogue_pages(*campaign_at(c), has_key, context) : 0;
}

int pf_w2r_epilogue_key(int c, int page, char* out, int cap) {
  return campaign_at(c) ? copy_out(epilogue_key(*campaign_at(c), page), out, cap) : -1;
}

int pf_w2r_epilogue_speech_path(int c, int page, char* out, int cap) {
  return campaign_at(c) ? copy_out(epilogue_speech_path(*campaign_at(c), page), out, cap) : -1;
}

int pf_w2r_act_of(const char* campaign, int mission) { return act_of(str(campaign), mission); }

int pf_w2r_missions_in_act(const char* campaign, int act, int* missions, int cap) {
  return fill_ints(missions_in_act(str(campaign), act), missions, cap);
}

int pf_w2r_act_range(const char* campaign, int act, char* out, int cap) {
  return copy_out(act_range(str(campaign), act), out, cap);
}

int pf_w2r_act_title_key(const char* campaign, int act, char* out, int cap) {
  return copy_out(act_title_key(str(campaign), act), out, cap);
}

// ----------------------------------------------------------------- sounds

int pf_w2r_unit_sound_count(int unit) { return int(unit_sounds(unit).size()); }

const char* pf_w2r_unit_sound_file(int unit, int i) {
  const std::vector<UnitSound> s = unit_sounds(unit);
  return i >= 0 && size_t(i) < s.size() ? s[size_t(i)].file : nullptr;
}

int pf_w2r_unit_sound_kind(int unit, int i) {
  const std::vector<UnitSound> s = unit_sounds(unit);
  return i >= 0 && size_t(i) < s.size() ? int(s[size_t(i)].kind) : -1;
}

int pf_w2r_unit_sound_known(int unit) { return unit_sound_known(unit) ? 1 : 0; }

const char* pf_w2r_unit_voice(int unit) {
  const Voice* v = voice_of(unit);
  return v ? v->name : nullptr;
}

const char* pf_w2r_unit_voice_folder(int unit) {
  const Voice* v = voice_of(unit);
  return v ? v->folder : nullptr;
}

const char* pf_w2r_building_sound_file(int unit) {
  const BuildingSound* s = building_sound(unit);
  return s ? s->file : nullptr;
}

int pf_w2r_building_sound_id(int unit) {
  const BuildingSound* s = building_sound(unit);
  return s ? s->sound_id : -1;
}

const char* pf_w2r_building_sound_label(int unit) {
  const BuildingSound* s = building_sound(unit);
  return s ? s->label : nullptr;
}

}  // extern "C"
