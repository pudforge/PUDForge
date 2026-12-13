// Pixels for the art a mod writes back: PNG in the sheet's own format, and
// the handful of operations RuneFoundry's AtlasImage did with WPF.

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../png.hpp"
#include "w2r_art.hpp"

namespace pf {
namespace w2r {

Image Image::blank(int width, int height, int channels) {
  Image image;
  image.width = std::max(0, width);
  image.height = std::max(0, height);
  image.channels = channels;
  image.px.assign(size_t(image.width) * size_t(image.height) * size_t(channels), 0);
  return image;
}

namespace {

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

bool png_header(const uint8_t* png, size_t length, int& width, int& height, int& colour) {
  static const uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (!png || length < 33 || std::memcmp(png, kSignature, 8) != 0) return false;
  if (std::memcmp(png + 12, "IHDR", 4) != 0) return false;
  width = int(be32(png + 16));
  height = int(be32(png + 20));
  colour = png[25];
  return width > 0 && height > 0;
}

uint8_t luminance(uint8_t r, uint8_t g, uint8_t b) {
  return uint8_t((299 * r + 587 * g + 114 * b + 500) / 1000);
}

}  // namespace

bool measure_png(const uint8_t* png, size_t length, int& width, int& height) {
  int colour = 0;
  return png_header(png, length, width, height, colour);
}

bool decode_image(const uint8_t* png, size_t length, Image& out) {
  int w = 0, h = 0, colour = 0;
  if (!png_header(png, length, w, h, colour)) return false;
  int dw = 0, dh = 0;
  const std::vector<uint32_t> rgba = decode_png(png, length, &dw, &dh);
  if (rgba.empty()) return false;

  const int channels = colour == 0 ? 1 : colour == 2 ? 3 : 4;
  out = Image::blank(dw, dh, channels);
  const size_t n = size_t(dw) * size_t(dh);
  uint8_t* dst = out.px.data();
  for (size_t i = 0; i < n; i++) {
    const uint32_t p = rgba[i];
    if (channels == 1) {
      dst[i] = uint8_t(p);
    } else {
      for (int c = 0; c < channels; c++) dst[i * size_t(channels) + size_t(c)] = uint8_t(p >> (8 * c));
    }
  }
  return true;
}

std::vector<uint8_t> encode_image(const Image& image) {
  std::vector<uint8_t> out;
  if (image.empty() || (image.channels != 1 && image.channels != 3 && image.channels != 4)) {
    return out;
  }
  const size_t stride = image.stride();
  const int bpp = image.channels;
  std::vector<uint8_t> raw(size_t(image.height) * (stride + 1));
  for (int y = 0; y < image.height; y++) {
    uint8_t* row = raw.data() + size_t(y) * (stride + 1);
    const uint8_t* src = image.px.data() + size_t(y) * stride;
    row[0] = 1;   // Sub, as png.cpp does: flat runs become zeros
    for (size_t i = 0; i < stride; i++) {
      row[1 + i] = uint8_t(src[i] - (i >= size_t(bpp) ? src[i - size_t(bpp)] : 0));
    }
  }
  const std::vector<uint8_t> data = zlib_compress(raw.data(), raw.size());

  auto put32 = [](std::vector<uint8_t>& v, uint32_t n) {
    v.push_back(uint8_t(n >> 24));
    v.push_back(uint8_t(n >> 16));
    v.push_back(uint8_t(n >> 8));
    v.push_back(uint8_t(n));
  };
  auto chunk = [&](const char* type, const std::vector<uint8_t>& payload) {
    put32(out, uint32_t(payload.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    put32(out, crc32(out.data() + start, out.size() - start));
  };

  const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  out.insert(out.end(), signature, signature + 8);
  std::vector<uint8_t> ihdr;
  put32(ihdr, uint32_t(image.width));
  put32(ihdr, uint32_t(image.height));
  ihdr.push_back(8);
  ihdr.push_back(image.channels == 1 ? 0 : image.channels == 3 ? 2 : 6);
  ihdr.push_back(0);
  ihdr.push_back(0);
  ihdr.push_back(0);
  chunk("IHDR", ihdr);
  chunk("IDAT", data);
  chunk("IEND", {});
  return out;
}

Image convert_image(const Image& image, int channels) {
  if (image.channels == channels) return image;
  Image out = Image::blank(image.width, image.height, channels);
  const size_t n = size_t(image.width) * size_t(image.height);
  const int from = image.channels;
  for (size_t i = 0; i < n; i++) {
    const uint8_t* s = image.px.data() + i * size_t(from);
    uint8_t r, g, b, a;
    if (from == 1) {
      r = g = b = s[0];
      a = 255;
    } else {
      r = s[0];
      g = s[1];
      b = s[2];
      a = from == 4 ? s[3] : 255;
    }
    uint8_t* d = out.px.data() + i * size_t(channels);
    if (channels == 1) {
      // A clear pixel is no team colour, whatever colour it was left.
      d[0] = uint8_t(luminance(r, g, b) * a / 255);
    } else {
      d[0] = r;
      d[1] = g;
      d[2] = b;
      if (channels == 4) d[3] = a;
    }
  }
  return out;
}

namespace {

/// Weights for resampling one axis: area averaging when shrinking, linear
/// when growing, which is what a picture of any size scaled into a frame
/// needs to come out neither aliased nor blurred.
struct Tap {
  int first = 0;
  std::vector<float> weights;
};

std::vector<Tap> taps(int from, int to) {
  std::vector<Tap> out(static_cast<size_t>(to));
  const double scale = double(from) / double(to);
  for (int i = 0; i < to; i++) {
    Tap& tap = out[size_t(i)];
    if (scale > 1.0) {
      const double lo = i * scale, hi = (i + 1) * scale;
      tap.first = int(std::floor(lo));
      const int last = std::min(from - 1, int(std::ceil(hi)) - 1);
      double total = 0;
      for (int s = tap.first; s <= last; s++) {
        const double w = std::min(hi, double(s + 1)) - std::max(lo, double(s));
        tap.weights.push_back(float(std::max(0.0, w)));
        total += std::max(0.0, w);
      }
      for (float& w : tap.weights) w = float(w / (total > 0 ? total : 1));
    } else {
      const double centre = (i + 0.5) * scale - 0.5;
      int s0 = int(std::floor(centre));
      const double t = centre - s0;
      if (s0 < 0) {
        tap.first = 0;
        tap.weights = {1.0f};
      } else if (s0 >= from - 1) {
        tap.first = from - 1;
        tap.weights = {1.0f};
      } else {
        tap.first = s0;
        tap.weights = {float(1 - t), float(t)};
      }
    }
  }
  return out;
}

}  // namespace

Image scale_image(const Image& image, int width, int height) {
  if (image.width == width && image.height == height) return image;
  if (image.empty() || width <= 0 || height <= 0) return Image::blank(width, height, image.channels);

  const int ch = image.channels;
  const bool alpha = ch == 4;
  // Premultiplied while averaging, or every soft edge darkens against the
  // colour of the transparent pixels beside it.
  std::vector<float> src(size_t(image.width) * size_t(image.height) * size_t(ch));
  for (size_t i = 0; i < size_t(image.width) * size_t(image.height); i++) {
    const uint8_t* p = image.px.data() + i * size_t(ch);
    const float a = alpha ? p[3] / 255.0f : 1.0f;
    for (int c = 0; c < ch; c++) {
      src[i * size_t(ch) + size_t(c)] = (alpha && c < 3) ? p[c] * a : float(p[c]);
    }
  }

  const std::vector<Tap> across = taps(image.width, width);
  const std::vector<Tap> down = taps(image.height, height);

  std::vector<float> mid(size_t(width) * size_t(image.height) * size_t(ch), 0.0f);
  for (int y = 0; y < image.height; y++) {
    for (int x = 0; x < width; x++) {
      const Tap& tap = across[size_t(x)];
      float* d = &mid[(size_t(y) * size_t(width) + size_t(x)) * size_t(ch)];
      for (size_t k = 0; k < tap.weights.size(); k++) {
        const float* s = &src[(size_t(y) * size_t(image.width) + size_t(tap.first) + k) * size_t(ch)];
        for (int c = 0; c < ch; c++) d[c] += s[c] * tap.weights[k];
      }
    }
  }

  Image out = Image::blank(width, height, ch);
  std::vector<float> acc(static_cast<size_t>(ch));
  for (int y = 0; y < height; y++) {
    const Tap& tap = down[size_t(y)];
    for (int x = 0; x < width; x++) {
      std::fill(acc.begin(), acc.end(), 0.0f);
      for (size_t k = 0; k < tap.weights.size(); k++) {
        const float* s = &mid[((size_t(tap.first) + k) * size_t(width) + size_t(x)) * size_t(ch)];
        for (int c = 0; c < ch; c++) acc[size_t(c)] += s[c] * tap.weights[k];
      }
      uint8_t* d = &out.px[(size_t(y) * size_t(width) + size_t(x)) * size_t(ch)];
      const float a = alpha ? acc[3] : 255.0f;
      for (int c = 0; c < ch; c++) {
        float v = acc[size_t(c)];
        if (alpha && c < 3) v = a > 0.0f ? v * 255.0f / a : 0.0f;
        d[c] = uint8_t(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
  return out;
}

Image cut_image(const Image& image, const Rect& area) {
  Image out = Image::blank(area.w, area.h, image.channels);
  draw_image(out, image, area.x, area.y, area.w, area.h, 0, 0);
  return out;
}

void draw_image(Image& to, const Image& from, int sx, int sy, int w, int h, int dx, int dy) {
  if (to.channels != from.channels || sx < 0 || dx < 0) return;
  const int take = std::min(w, std::min(from.width - sx, to.width - dx));
  if (take <= 0) return;
  const size_t bpp = size_t(to.channels);
  for (int row = 0; row < h; row++) {
    const int y = sy + row, ty = dy + row;
    if (y < 0 || y >= from.height || ty < 0 || ty >= to.height) continue;
    std::memcpy(to.px.data() + size_t(ty) * to.stride() + size_t(dx) * bpp,
                from.px.data() + size_t(y) * from.stride() + size_t(sx) * bpp,
                size_t(take) * bpp);
  }
}

Rect content_bounds(const Image& image, int ox, int oy, int w, int h) {
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  const size_t bpp = size_t(image.channels);
  for (int y = 0; y < h; y++) {
    if (oy + y < 0 || oy + y >= image.height) continue;
    const uint8_t* row = image.px.data() + size_t(oy + y) * image.stride();
    for (int x = 0; x < w; x++) {
      if (ox + x < 0 || ox + x >= image.width) continue;
      const uint8_t* p = row + size_t(ox + x) * bpp;
      const bool lit = bpp == 1 ? p[0] != 0 : bpp == 4 ? p[3] != 0 : true;
      if (!lit) continue;
      x0 = std::min(x0, x);
      y0 = std::min(y0, y);
      x1 = std::max(x1, x);
      y1 = std::max(y1, y);
    }
  }
  if (x1 < x0) return Rect{};
  return Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

namespace {

bool inside(const Image& sheet, const Rect& r) {
  return r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 && r.x + r.w <= sheet.width &&
         r.y + r.h <= sheet.height;
}

}  // namespace

void replace_frames(Image& sheet, const std::vector<std::pair<const Image*, Rect>>& parts) {
  for (const auto& part : parts) {
    if (!part.first || !inside(sheet, part.second)) continue;
    const Image fitted =
        convert_image(scale_image(*part.first, part.second.w, part.second.h), sheet.channels);
    draw_image(sheet, fitted, 0, 0, part.second.w, part.second.h, part.second.x, part.second.y);
  }
}

void fill_frames(Image& sheet, uint8_t shade, const std::vector<Rect>& frames) {
  const size_t bpp = size_t(sheet.channels);
  for (const Rect& r : frames) {
    if (!inside(sheet, r)) continue;
    for (int y = r.y; y < r.y + r.h; y++) {
      uint8_t* p = sheet.px.data() + size_t(y) * sheet.stride() + size_t(r.x) * bpp;
      for (int x = 0; x < r.w; x++, p += bpp) {
        for (size_t c = 0; c < bpp; c++) p[c] = (bpp == 4 && c == 3) ? 255 : shade;
      }
    }
  }
}

Image fade_image(const Image& image, double alpha) {
  Image out = convert_image(image, 4);
  // Straight alpha, so only the alpha byte moves; scaling the colour too
  // would darken what is already drawn dark.
  for (size_t i = 3; i < out.px.size(); i += 4) {
    out.px[i] = uint8_t(std::clamp(out.px[i] * alpha, 0.0, 255.0));
  }
  return out;
}

bool image_fits(int image_w, int image_h, int frame_w, int frame_h) {
  if (image_w <= 0 || image_h <= 0 || frame_w <= 0 || frame_h <= 0) return false;
  return std::fabs(double(frame_w) / frame_h - double(image_w) / image_h) < 0.01;
}

bool same_area(const Image& a, const Image& b, const Rect& area) {
  if (a.width != b.width || a.height != b.height) return false;
  if (area.x < 0 || area.y < 0 || area.x + area.w > a.width || area.y + area.h > a.height) {
    return false;
  }
  const Image one = convert_image(cut_image(a, area), 4);
  const Image two = convert_image(cut_image(b, area), 4);
  return one.px == two.px;
}

}  // namespace w2r
}  // namespace pf
