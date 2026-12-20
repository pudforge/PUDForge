// DEFLATE both ways; see deflate.hpp. The encoder came from png.cpp, the
// decoder from png_decode.cpp, unchanged but for losing the zlib wrapper.
//
// Correctness over speed on the decoding side: it walks the Huffman codes a
// bit at a time rather than building the lookup tables a decompressor in a hot
// loop would want.

#include "w2r/deflate.hpp"

#include <cstring>

namespace pf {
namespace {

// ------------------------------------------------------------ checksums

const uint32_t* crc_table() {
  static uint32_t table[256];
  static bool built = false;
  if (!built) {
    for (uint32_t n = 0; n < 256; n++) {
      uint32_t c = n;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      table[n] = c;
    }
    built = true;
  }
  return table;
}

// ------------------------------------------------------------ bit output

/// Least-significant-bit-first bit writer, which is the order DEFLATE uses for
/// everything except Huffman codes — those are written most-significant first,
/// so they get their own call.
struct BitWriter {
  std::vector<uint8_t> out;
  uint32_t bits = 0;
  int count = 0;

  void put(uint32_t value, int width) {
    bits |= (value & ((1u << width) - 1)) << count;
    count += width;
    while (count >= 8) {
      out.push_back(uint8_t(bits & 0xff));
      bits >>= 8;
      count -= 8;
    }
  }

  /// A Huffman code, whose bits travel in the opposite order to everything else.
  void put_code(uint32_t code, int width) {
    for (int i = width - 1; i >= 0; i--) put((code >> i) & 1, 1);
  }

  void flush() {
    if (count > 0) out.push_back(uint8_t(bits & 0xff));
    bits = 0;
    count = 0;
  }
};

// -------------------------------------------------- fixed Huffman tables
//
// RFC 1951 §3.2.6. Literals 0-143 are eight bits, 144-255 are nine, the
// end-of-block and short lengths are seven, and the rest are eight.

void literal_code(int symbol, uint32_t& code, int& width) {
  if (symbol < 144) { code = uint32_t(0x30 + symbol); width = 8; }
  else if (symbol < 256) { code = uint32_t(0x190 + symbol - 144); width = 9; }
  else if (symbol < 280) { code = uint32_t(symbol - 256); width = 7; }
  else { code = uint32_t(0xc0 + symbol - 280); width = 8; }
}

struct Span { int symbol; int extra_bits; int base; };

/// Length codes 257-285, and the distance codes, from RFC 1951 §3.2.5.
const Span kLengths[] = {
    {257, 0, 3},   {258, 0, 4},   {259, 0, 5},   {260, 0, 6},   {261, 0, 7},
    {262, 0, 8},   {263, 0, 9},   {264, 0, 10},  {265, 1, 11},  {266, 1, 13},
    {267, 1, 15},  {268, 1, 17},  {269, 2, 19},  {270, 2, 23},  {271, 2, 27},
    {272, 2, 31},  {273, 3, 35},  {274, 3, 43},  {275, 3, 51},  {276, 3, 59},
    {277, 4, 67},  {278, 4, 83},  {279, 4, 99},  {280, 4, 115}, {281, 5, 131},
    {282, 5, 163}, {283, 5, 195}, {284, 5, 227}, {285, 0, 258},
};
const Span kDistances[] = {
    {0, 0, 1},      {1, 0, 2},      {2, 0, 3},      {3, 0, 4},
    {4, 1, 5},      {5, 1, 7},      {6, 2, 9},      {7, 2, 13},
    {8, 3, 17},     {9, 3, 25},     {10, 4, 33},    {11, 4, 49},
    {12, 5, 65},    {13, 5, 97},    {14, 6, 129},   {15, 6, 193},
    {16, 7, 257},   {17, 7, 385},   {18, 8, 513},   {19, 8, 769},
    {20, 9, 1025},  {21, 9, 1537},  {22, 10, 2049}, {23, 10, 3073},
    {24, 11, 4097}, {25, 11, 6145}, {26, 12, 8193}, {27, 12, 12289},
    {28, 13, 16385}, {29, 13, 24577},
};

template <size_t N>
const Span& span_for(const Span (&table)[N], int value) {
  size_t i = 0;
  while (i + 1 < N && table[i + 1].base <= value) i++;
  return table[i];
}

// ------------------------------------------------------------------ LZ77

constexpr int kWindow = 32768;
constexpr int kMinMatch = 3;
constexpr int kMaxMatch = 258;
constexpr int kHashBits = 15;
constexpr int kHashSize = 1 << kHashBits;
/// How far back to follow one hash chain. The cap is what keeps this linear on
/// long runs of identical pixels, which map renders are full of.
constexpr int kMaxChain = 64;

inline uint32_t hash3(const uint8_t* p) {
  return ((uint32_t(p[0]) << 10) ^ (uint32_t(p[1]) << 5) ^ uint32_t(p[2])) &
         (kHashSize - 1);
}

// ------------------------------------------------------------------ DEFLATE

/// Bits, least-significant first, which is the order DEFLATE packs them in.
struct BitReader {
  const uint8_t* data = nullptr;
  size_t length = 0;
  size_t at = 0;
  uint32_t bits = 0;
  int count = 0;
  bool overrun = false;

  int take(int want) {
    while (count < want) {
      if (at >= length) { overrun = true; return 0; }
      bits |= uint32_t(data[at++]) << count;
      count += 8;
    }
    const int value = int(bits & ((1u << want) - 1));
    bits >>= want;
    count -= want;
    return value;
  }

  void align() { bits = 0; count = 0; }
};

/// A canonical Huffman code, held as the counts per length and the symbols in
/// code order — which is all decoding needs and all the format states.
struct Huffman {
  static constexpr int kMaxBits = 15;
  int count[kMaxBits + 1] = {};
  std::vector<int> symbol;

  /// @param lengths code length per symbol, zero where the symbol is unused
  bool build(const std::vector<int>& lengths) {
    for (int i = 0; i <= kMaxBits; i++) count[i] = 0;
    for (int len : lengths) {
      if (len < 0 || len > kMaxBits) return false;
      count[len]++;
    }
    // All-zero is legal for the distance tree of a block that never uses one.
    if (count[0] == int(lengths.size())) { symbol.clear(); return true; }

    // Every code must be used exactly once: a tree with room left over, or one
    // that overruns, is a stream we should refuse rather than guess at.
    int left = 1;
    for (int len = 1; len <= kMaxBits; len++) {
      left <<= 1;
      left -= count[len];
      if (left < 0) return false;
    }

    int offsets[kMaxBits + 2] = {};
    for (int len = 1; len <= kMaxBits; len++) offsets[len + 1] = offsets[len] + count[len];
    symbol.assign(lengths.size(), 0);
    for (size_t s = 0; s < lengths.size(); s++) {
      if (lengths[s]) symbol[size_t(offsets[lengths[s]]++)] = int(s);
    }
    return true;
  }

  /// One symbol, or -1 when the bits do not name one.
  int decode(BitReader& in) const {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= kMaxBits; len++) {
      code |= in.take(1);
      if (in.overrun) return -1;
      const int n = count[len];
      if (code - first < n) return symbol[size_t(index + (code - first))];
      index += n;
      first = (first + n) << 1;
      code <<= 1;
    }
    return -1;
  }
};

// Length and distance tables, straight from the format's own.
const int kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                          31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                           2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const int kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,  25,
                           33,   49,   65,   97,   129,  193,   257,   385,   513, 769,
                           1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
const int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                            6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflate_block(BitReader& in, const Huffman& lit, const Huffman& dist,
                   std::vector<uint8_t>& out, size_t limit) {
  for (;;) {
    if (out.size() > limit) return false;
    const int symbol = lit.decode(in);
    if (symbol < 0) return false;
    if (symbol < 256) {
      out.push_back(uint8_t(symbol));
      continue;
    }
    if (symbol == 256) return true;             // end of block
    const int len_index = symbol - 257;
    if (len_index >= 29) return false;
    const int length = kLenBase[len_index] + in.take(kLenExtra[len_index]);
    const int dist_symbol = dist.decode(in);
    if (dist_symbol < 0 || dist_symbol >= 30) return false;
    const size_t distance =
        size_t(kDistBase[dist_symbol]) + size_t(in.take(kDistExtra[dist_symbol]));
    if (in.overrun || distance == 0 || distance > out.size()) return false;
    // Byte at a time on purpose: the copy may overlap itself, which is how
    // DEFLATE writes a run.
    const size_t from = out.size() - distance;
    for (int i = 0; i < length; i++) out.push_back(out[from + size_t(i)]);
  }
}

bool fixed_trees(Huffman& lit, Huffman& dist) {
  std::vector<int> lengths(288);
  for (int i = 0; i < 144; i++) lengths[size_t(i)] = 8;
  for (int i = 144; i < 256; i++) lengths[size_t(i)] = 9;
  for (int i = 256; i < 280; i++) lengths[size_t(i)] = 7;
  for (int i = 280; i < 288; i++) lengths[size_t(i)] = 8;
  if (!lit.build(lengths)) return false;
  return dist.build(std::vector<int>(30, 5));
}

bool dynamic_trees(BitReader& in, Huffman& lit, Huffman& dist) {
  const int nlen = in.take(5) + 257;
  const int ndist = in.take(5) + 1;
  const int ncode = in.take(4) + 4;
  if (in.overrun || nlen > 288 || ndist > 30) return false;

  // The order the lengths of the code-length alphabet arrive in, which is the
  // format's and not a sorted one.
  static const int kOrder[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                 11, 4,  12, 3, 13, 2, 14, 1, 15};
  std::vector<int> code_lengths(19, 0);
  for (int i = 0; i < ncode; i++) code_lengths[size_t(kOrder[i])] = in.take(3);
  if (in.overrun) return false;
  Huffman code_tree;
  if (!code_tree.build(code_lengths)) return false;

  std::vector<int> lengths;
  lengths.reserve(size_t(nlen + ndist));
  while (int(lengths.size()) < nlen + ndist) {
    const int symbol = code_tree.decode(in);
    if (symbol < 0) return false;
    if (symbol < 16) {
      lengths.push_back(symbol);
    } else if (symbol == 16) {
      if (lengths.empty()) return false;
      const int previous = lengths.back();
      for (int n = 3 + in.take(2); n > 0; n--) lengths.push_back(previous);
    } else if (symbol == 17) {
      for (int n = 3 + in.take(3); n > 0; n--) lengths.push_back(0);
    } else {
      for (int n = 11 + in.take(7); n > 0; n--) lengths.push_back(0);
    }
    if (in.overrun) return false;
  }
  if (int(lengths.size()) != nlen + ndist) return false;

  const std::vector<int> lit_lengths(lengths.begin(), lengths.begin() + nlen);
  const std::vector<int> dist_lengths(lengths.begin() + nlen, lengths.end());
  if (!lit.build(lit_lengths)) return false;
  return dist.build(dist_lengths);
}

}  // namespace

uint32_t crc32(const uint8_t* data, size_t length, uint32_t seed) {
  const uint32_t* table = crc_table();
  uint32_t c = seed ^ 0xffffffffu;
  for (size_t i = 0; i < length; i++) c = table[(c ^ data[i]) & 0xff] ^ (c >> 8);
  return c ^ 0xffffffffu;
}

uint32_t adler32(const uint8_t* data, size_t length) {
  uint32_t a = 1, b = 0;
  for (size_t i = 0; i < length; i++) {
    a = (a + data[i]) % 65521;
    b = (b + a) % 65521;
  }
  return (b << 16) | a;
}

std::vector<uint8_t> deflate_raw(const uint8_t* data, size_t length) {
  BitWriter w;
  w.out.reserve(length / 2 + 64);
  w.put(1, 1);   // final block
  w.put(1, 2);   // fixed Huffman codes

  std::vector<int> head(kHashSize, -1);
  std::vector<int> prev(length + 1, -1);

  size_t pos = 0;
  while (pos < length) {
    int best_len = 0, best_dist = 0;
    if (pos + kMinMatch <= length) {
      const uint32_t h = hash3(data + pos);
      int candidate = head[h];
      int chain = kMaxChain;
      const size_t limit = pos > kWindow ? pos - kWindow : 0;
      while (candidate >= 0 && size_t(candidate) >= limit && chain-- > 0) {
        const size_t max_here =
            (length - pos) < kMaxMatch ? (length - pos) : size_t(kMaxMatch);
        size_t n = 0;
        while (n < max_here && data[size_t(candidate) + n] == data[pos + n]) n++;
        if (int(n) > best_len) {
          best_len = int(n);
          best_dist = int(pos - size_t(candidate));
          if (best_len >= kMaxMatch) break;
        }
        candidate = prev[size_t(candidate)];
      }
      prev[pos] = head[h];
      head[h] = int(pos);
    }

    if (best_len >= kMinMatch) {
      const Span& len = span_for(kLengths, best_len);
      uint32_t code = 0;
      int width = 0;
      literal_code(len.symbol, code, width);
      w.put_code(code, width);
      if (len.extra_bits) w.put(uint32_t(best_len - len.base), len.extra_bits);

      const Span& dist = span_for(kDistances, best_dist);
      w.put_code(uint32_t(dist.symbol), 5);   // distance codes are 5-bit fixed
      if (dist.extra_bits) w.put(uint32_t(best_dist - dist.base), dist.extra_bits);

      // Every position inside the match still has to enter the hash chains, or
      // later matches lose the anchors they would have found.
      for (int i = 1; i < best_len; i++) {
        const size_t at = pos + size_t(i);
        if (at + kMinMatch > length) break;
        const uint32_t h2 = hash3(data + at);
        prev[at] = head[h2];
        head[h2] = int(at);
      }
      pos += size_t(best_len);
    } else {
      uint32_t code = 0;
      int width = 0;
      literal_code(int(data[pos]), code, width);
      w.put_code(code, width);
      pos++;
    }
  }

  uint32_t end_code = 0;
  int end_width = 0;
  literal_code(256, end_code, end_width);   // end of block
  w.put_code(end_code, end_width);
  w.flush();

  return w.out;
}

bool inflate_raw(const uint8_t* data, size_t length, std::vector<uint8_t>& out,
                 size_t* consumed, size_t size_hint, size_t limit) {
  if (consumed) *consumed = 0;
  if (!data) return false;
  if (size_hint) out.reserve(out.size() + size_hint);
  BitReader in;
  in.data = data;
  in.length = length;

  for (;;) {
    const int last = in.take(1);
    const int kind = in.take(2);
    if (in.overrun) return false;
    if (kind == 0) {
      in.align();
      if (in.at + 4 > in.length) return false;
      const uint32_t len = uint32_t(in.data[in.at]) | (uint32_t(in.data[in.at + 1]) << 8);
      in.at += 4;                                    // length, then its complement
      if (in.at + len > in.length || out.size() + len > limit) return false;
      out.insert(out.end(), in.data + in.at, in.data + in.at + len);
      in.at += len;
    } else if (kind == 1 || kind == 2) {
      Huffman lit, dist;
      const bool built = kind == 1 ? fixed_trees(lit, dist) : dynamic_trees(in, lit, dist);
      if (!built || !inflate_block(in, lit, dist, out, limit)) return false;
    } else {
      return false;
    }
    if (last) break;
  }
  if (consumed) *consumed = in.at;
  return true;
}

}  // namespace pf
