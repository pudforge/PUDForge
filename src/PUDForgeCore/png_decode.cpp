// The other half of png.cpp: reading one back.
//
// The encoder has been here since the first release because any client has to
// be able to write out what it rendered. Reading was never needed until the
// Remastered artwork, which ships as PNG atlases rather than the .grp files
// the Battle.net edition keeps in its archives — so a client that wants that
// artwork needs a decoder, and putting it here rather than in the Windows
// client is what stops it being written once per platform.
//
// The inflate itself is in w2r/deflate.cpp, shared with the .w2mod zip.

#include "png.hpp"

#include <cstring>

namespace pf {
namespace {

// ------------------------------------------------------------------- PNG

uint32_t be32(const uint8_t* p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

int paeth(int a, int b, int c) {
  const int p = a + b - c;
  const int pa = p > a ? p - a : a - p;
  const int pb = p > b ? p - b : b - p;
  const int pc = p > c ? p - c : c - p;
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

/// Undo the per-row filter, in place, over rows of `stride` bytes each
/// preceded by their filter byte. `bpp` is bytes per pixel, which is what the
/// Sub and Paeth filters step back by.
bool unfilter(std::vector<uint8_t>& raw, int width, int height, int bpp) {
  const size_t stride = size_t(width) * size_t(bpp);
  if (raw.size() < (stride + 1) * size_t(height)) return false;
  std::vector<uint8_t> out(stride * size_t(height));
  const uint8_t* in = raw.data();
  for (int y = 0; y < height; y++) {
    const int filter = *in++;
    uint8_t* row = out.data() + stride * size_t(y);
    const uint8_t* prior = y ? out.data() + stride * size_t(y - 1) : nullptr;
    for (size_t x = 0; x < stride; x++) {
      const int left = x >= size_t(bpp) ? row[x - size_t(bpp)] : 0;
      const int up = prior ? prior[x] : 0;
      const int upleft = (prior && x >= size_t(bpp)) ? prior[x - size_t(bpp)] : 0;
      int value = in[x];
      switch (filter) {
        case 0: break;
        case 1: value += left; break;
        case 2: value += up; break;
        case 3: value += (left + up) / 2; break;
        case 4: value += paeth(left, up, upleft); break;
        default: return false;
      }
      row[x] = uint8_t(value);
    }
    in += stride;
  }
  raw.swap(out);
  return true;
}

}  // namespace

std::vector<uint8_t> zlib_decompress(const uint8_t* data, size_t length) {
  std::vector<uint8_t> out;
  if (!data || length < 2) return out;
  // The zlib wrapper: compression method 8, and a header that checks out as a
  // multiple of 31. A preset dictionary is not something a PNG carries.
  if ((data[0] & 0x0f) != 8) return out;
  if (((uint32_t(data[0]) << 8) | data[1]) % 31 != 0) return out;
  if (data[1] & 0x20) return out;
  if (!inflate_raw(data + 2, length - 2, out)) return {};
  return out;
}

std::vector<uint32_t> decode_png(const uint8_t* bytes, size_t length, int* width,
                                 int* height) {
  if (width) *width = 0;
  if (height) *height = 0;
  static const uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (!bytes || length < 8 + 25 || std::memcmp(bytes, kSignature, 8) != 0) return {};

  int w = 0, h = 0, depth = 0, colour = 0;
  bool seen_header = false;
  std::vector<uint8_t> idat;
  std::vector<uint8_t> palette;      // RGB triples
  std::vector<uint8_t> alpha;        // tRNS for a palette

  size_t at = 8;
  while (at + 8 <= length) {
    const uint32_t size = be32(bytes + at);
    const char* kind = reinterpret_cast<const char*>(bytes + at + 4);
    const uint8_t* body = bytes + at + 8;
    if (size > length || at + 12 + size > length) return {};

    if (!std::memcmp(kind, "IHDR", 4)) {
      if (size < 13) return {};
      w = int(be32(body));
      h = int(be32(body + 4));
      depth = body[8];
      colour = body[9];
      // Interlaced files are a second pass structure the atlases never use,
      // so they are refused rather than half-supported.
      if (body[12] != 0) return {};
      if (w <= 0 || h <= 0 || depth != 8) return {};
      if (colour != 0 && colour != 2 && colour != 3 && colour != 4 && colour != 6) return {};
      seen_header = true;
    } else if (!std::memcmp(kind, "PLTE", 4)) {
      palette.assign(body, body + size);
    } else if (!std::memcmp(kind, "tRNS", 4)) {
      alpha.assign(body, body + size);
    } else if (!std::memcmp(kind, "IDAT", 4)) {
      idat.insert(idat.end(), body, body + size);
    } else if (!std::memcmp(kind, "IEND", 4)) {
      break;
    }
    at += 12 + size;                               // length, type, body, CRC
  }
  if (!seen_header || idat.empty()) return {};

  static const int kChannels[7] = {1, 0, 3, 1, 2, 0, 4};
  const int channels = kChannels[colour];
  std::vector<uint8_t> raw = zlib_decompress(idat.data(), idat.size());
  if (raw.empty() || !unfilter(raw, w, h, channels)) return {};

  std::vector<uint32_t> out(size_t(w) * size_t(h), 0);
  for (int y = 0; y < h; y++) {
    const uint8_t* row = raw.data() + size_t(y) * size_t(w) * size_t(channels);
    for (int x = 0; x < w; x++) {
      const uint8_t* p = row + size_t(x) * size_t(channels);
      uint8_t r = 0, g = 0, b = 0, a = 255;
      switch (colour) {
        case 0: r = g = b = p[0]; break;                       // grey
        case 2: r = p[0]; g = p[1]; b = p[2]; break;           // RGB
        case 4: r = g = b = p[0]; a = p[1]; break;             // grey + alpha
        case 6: r = p[0]; g = p[1]; b = p[2]; a = p[3]; break; // RGBA
        case 3: {                                              // palette
          const size_t index = size_t(p[0]) * 3;
          if (index + 2 >= palette.size()) return {};
          r = palette[index];
          g = palette[index + 1];
          b = palette[index + 2];
          a = p[0] < alpha.size() ? alpha[p[0]] : 255;
          break;
        }
        default: return {};
      }
      // The same packing encode_png reads: red in the low byte.
      out[size_t(y) * size_t(w) + size_t(x)] =
          uint32_t(r) | (uint32_t(g) << 8) | (uint32_t(b) << 16) | (uint32_t(a) << 24);
    }
  }
  if (width) *width = w;
  if (height) *height = h;
  return out;
}

}  // namespace pf
