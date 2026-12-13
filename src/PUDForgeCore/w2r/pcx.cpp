// ZSoft PCX, 8-bit indexed: manufacturer 10, version 5, RLE, one plane, a
// 768-byte palette behind a 0x0C marker in the last 769 bytes. The game has
// no other shape, and half-decoding an exotic one would be worse than saying
// so.

#include <algorithm>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

// The game's .ppl files hold VGA values, 0-63. Copied straight, every sprite
// came out a quarter as bright — dark enough to look like a broken decode. A
// palette whose brightest channel is 63 is one of those; anything brighter is
// already 8-bit (a PCX carries its palette that way) and is left alone.
bool palette_from_bytes(const uint8_t* data, size_t length, uint8_t rgb[768]) {
  if (!data || length < 768) return false;
  const uint8_t brightest = *std::max_element(data, data + 768);
  for (int i = 0; i < 768; i++) {
    rgb[i] = brightest <= 63 ? uint8_t(data[i] * 255 / 63) : data[i];
  }
  return true;
}

bool looks_like_pcx(const uint8_t* d, size_t n) {
  return d && n > 128 && d[0] == 0x0A && d[2] == 1 && d[3] == 8 && d[65] == 1;
}

bool decode_pcx(const uint8_t* d, size_t n, Pcx& out, std::string& error) {
  if (!d || n < 128) {
    error = "Not a PCX: file is shorter than its 128-byte header.";
    return false;
  }
  if (d[0] != 0x0A) {
    error = "Not a PCX: wrong magic byte.";
    return false;
  }
  if (d[2] != 1) {
    error = "Unsupported PCX: only RLE-encoded files are handled.";
    return false;
  }
  const int bits = d[3], planes = d[65];
  if (bits != 8 || planes != 1) {
    error = "Unsupported PCX: " + std::to_string(bits) + "bpp with " + std::to_string(planes) +
            " plane(s); only 8-bit single-plane is handled.";
    return false;
  }
  auto u16 = [&](size_t at) { return int(d[at]) | (int(d[at + 1]) << 8); };
  const int width = u16(8) - u16(4) + 1;
  const int height = u16(10) - u16(6) + 1;
  const int bytes_per_line = u16(66);
  if (width <= 0 || height <= 0 || bytes_per_line <= 0) {
    error = "Not a PCX: header declares a zero or negative image size.";
    return false;
  }
  if ((long long)width * height > 64LL * 1024 * 1024) {
    error = "PCX declares an implausibly large image.";
    return false;
  }

  size_t pixel_end = n;
  out.has_palette = false;
  if (n >= 769 && d[n - 769] == 0x0C) {
    palette_from_bytes(d + n - 768, 768, out.palette);
    out.has_palette = true;
    pixel_end = n - 769;
  }

  out.width = width;
  out.height = height;
  out.indices.assign(size_t(width) * size_t(height), 0);
  size_t p = 128;
  for (int y = 0; y < height; y++) {
    int x = 0;
    // Rows are padded to bytes_per_line, which can exceed the width; the
    // surplus is dropped.
    while (x < bytes_per_line) {
      if (p >= pixel_end) {
        error = "PCX pixel data ends early, at row " + std::to_string(y) + " of " +
                std::to_string(height) + ".";
        return false;
      }
      const uint8_t b = d[p++];
      int run = 1;
      uint8_t value = b;
      if ((b & 0xC0) == 0xC0) {
        run = b & 0x3F;
        if (p >= pixel_end) {
          error = "PCX run-length byte is missing its value.";
          return false;
        }
        value = d[p++];
      }
      for (int i = 0; i < run && x < bytes_per_line; i++, x++) {
        if (x < width) out.indices[size_t(y) * size_t(width) + size_t(x)] = value;
      }
    }
  }
  return true;
}

std::vector<uint8_t> encode_pcx(int width, int height, const uint8_t* indices,
                                const uint8_t palette[768]) {
  std::vector<uint8_t> out;
  if (width <= 0 || height <= 0 || width > 0xffff || height > 0xffff || !indices) return out;
  // Lines are an even number of bytes, as every PCX the game ships has them.
  const int bytes_per_line = width + (width & 1);
  out.assign(128, 0);
  auto w16 = [&](size_t at, int v) {
    out[at] = uint8_t(v);
    out[at + 1] = uint8_t(v >> 8);
  };
  out[0] = 0x0A;
  out[1] = 5;
  out[2] = 1;
  out[3] = 8;
  w16(8, width - 1);
  w16(10, height - 1);
  w16(12, 72);
  w16(14, 72);
  out[65] = 1;
  w16(66, bytes_per_line);
  w16(68, 1);

  std::vector<uint8_t> line(size_t(bytes_per_line), 0);
  for (int y = 0; y < height; y++) {
    std::copy(indices + size_t(y) * size_t(width), indices + size_t(y + 1) * size_t(width),
              line.begin());
    for (int x = 0; x < bytes_per_line;) {
      const uint8_t value = line[size_t(x)];
      int run = 1;
      while (x + run < bytes_per_line && run < 63 && line[size_t(x + run)] == value) run++;
      // A lone byte below 0xC0 goes as itself; anything else needs a count,
      // or it would read as one.
      if (run > 1 || value >= 0xC0) out.push_back(uint8_t(0xC0 | run));
      out.push_back(value);
      x += run;
    }
  }
  out.push_back(0x0C);
  if (palette) {
    out.insert(out.end(), palette, palette + 768);
  } else {
    for (int i = 0; i < 256; i++) out.insert(out.end(), 3, uint8_t(i));
  }
  return out;
}

}  // namespace w2r
}  // namespace pf
