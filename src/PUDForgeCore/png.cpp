#include "png.hpp"

#include <cstring>

namespace pf {

std::vector<uint8_t> zlib_compress(const uint8_t* data, size_t length) {
  std::vector<uint8_t> out;
  out.reserve(length / 2 + 64);
  out.push_back(0x78);   // CM = deflate, CINFO = 32K window
  out.push_back(0x01);   // FCHECK, no preset dictionary, fastest
  const std::vector<uint8_t> stream = deflate_raw(data, length);
  out.insert(out.end(), stream.begin(), stream.end());
  const uint32_t sum = adler32(data, length);
  out.push_back(uint8_t(sum >> 24));
  out.push_back(uint8_t(sum >> 16));
  out.push_back(uint8_t(sum >> 8));
  out.push_back(uint8_t(sum));
  return out;
}

std::vector<uint8_t> encode_png(const uint32_t* rgba, int width, int height) {
  std::vector<uint8_t> out;
  if (!rgba || width <= 0 || height <= 0) return out;

  // Filter type 1 (Sub) on every row: map renders are wide runs of one colour,
  // so subtracting the pixel to the left turns most of a row into zeros before
  // the compressor sees it.
  const size_t stride = size_t(width) * 4;
  std::vector<uint8_t> raw(size_t(height) * (stride + 1));
  for (int y = 0; y < height; y++) {
    uint8_t* row = raw.data() + size_t(y) * (stride + 1);
    row[0] = 1;
    const uint32_t* src = rgba + size_t(y) * size_t(width);
    for (int x = 0; x < width; x++) {
      for (int c = 0; c < 4; c++) {
        const uint8_t here = uint8_t((src[x] >> (8 * c)) & 0xff);
        // Sub subtracts the *unfiltered* pixel to the left, so read it from the
        // source rather than from the row already written.
        const uint8_t left = x > 0 ? uint8_t((src[x - 1] >> (8 * c)) & 0xff) : 0;
        row[1 + size_t(x) * 4 + size_t(c)] = uint8_t(here - left);
      }
    }
  }

  const std::vector<uint8_t> data = zlib_compress(raw.data(), raw.size());

  auto be32 = [](std::vector<uint8_t>& v, uint32_t n) {
    v.push_back(uint8_t(n >> 24));
    v.push_back(uint8_t(n >> 16));
    v.push_back(uint8_t(n >> 8));
    v.push_back(uint8_t(n));
  };
  auto chunk = [&](const char* type, const std::vector<uint8_t>& payload) {
    be32(out, uint32_t(payload.size()));
    const size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    be32(out, crc32(out.data() + start, out.size() - start));
  };

  const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  out.insert(out.end(), signature, signature + 8);

  std::vector<uint8_t> ihdr;
  be32(ihdr, uint32_t(width));
  be32(ihdr, uint32_t(height));
  ihdr.push_back(8);   // bit depth
  ihdr.push_back(6);   // colour type: truecolour with alpha
  ihdr.push_back(0);   // deflate
  ihdr.push_back(0);   // adaptive filtering
  ihdr.push_back(0);   // no interlace
  chunk("IHDR", ihdr);
  chunk("IDAT", data);
  chunk("IEND", {});
  return out;
}

}  // namespace pf
