// Reading a .wav header, and writing silence and padding in the same shape.
//
// Only plain PCM is written, because that is what the game ships — every one
// of its 596 clips is format tag 1 — and a compressed clip in a slot that
// expects PCM is a silence of a less welcome kind.

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "w2r_art.hpp"

namespace pf {
namespace w2r {

namespace {

constexpr int kPcm = 1;

int32_t rd32(const uint8_t* p) {
  return int32_t(uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) |
                 (uint32_t(p[3]) << 24));
}
int rd16(const uint8_t* p) { return int(p[0]) | (int(p[1]) << 8); }
void wr32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
  p[2] = uint8_t(v >> 16);
  p[3] = uint8_t(v >> 24);
}
void wr16(uint8_t* p, int v) {
  p[0] = uint8_t(v);
  p[1] = uint8_t(v >> 8);
}

bool riff(const uint8_t* wav, size_t length) {
  return wav && length >= 12 && !std::memcmp(wav, "RIFF", 4) && !std::memcmp(wav + 8, "WAVE", 4);
}

/// Where the samples are, which describe_wav does not say and everything
/// that reshapes a clip needs.
bool data_chunk(const std::vector<uint8_t>& wav, size_t& offset, size_t& length) {
  if (!riff(wav.data(), wav.size())) return false;
  size_t at = 12;
  while (at + 8 <= wav.size()) {
    const int32_t size = rd32(wav.data() + at + 4);
    if (size < 0) return false;
    const size_t body = at + 8;
    if (!std::memcmp(wav.data() + at, "data", 4)) {
      offset = body;
      length = std::min(size_t(size), wav.size() - body);
      return true;
    }
    at = body + size_t(size) + size_t(size % 2);   // chunks are word-aligned
  }
  return false;
}

/// Zero for signed 16-bit, mid-scale for unsigned 8-bit. Wrong is a click.
uint8_t quiet(const WaveFormat& f) { return f.bits_per_sample == 8 ? 0x80 : 0; }

int block_align(const WaveFormat& f) { return f.channels * f.bits_per_sample / 8; }

}  // namespace

bool describe_wav(const uint8_t* wav, size_t length, long long whole_length, WaveFormat& out) {
  const long long available =
      whole_length < 0 ? (long long)length : std::max((long long)length, whole_length);
  if (!riff(wav, length)) return false;

  int channels = 0, rate = 0, bits = 0;
  long long data = -1;
  size_t at = 12;
  while (at + 8 <= length) {
    const int32_t size = rd32(wav + at + 4);
    if (size < 0) return false;
    const size_t body = at + 8;
    if (!std::memcmp(wav + at, "fmt ", 4) && size >= 16 && body + 16 <= length) {
      if (rd16(wav + body) != kPcm) return false;
      channels = rd16(wav + body + 2);
      rate = rd32(wav + body + 4);
      bits = rd16(wav + body + 14);
    } else if (!std::memcmp(wav + at, "data", 4)) {
      // Trust the file's length over the declared one, which some editors
      // leave long — the file's length, not this buffer's, or a header read
      // on its own showed a six-second fanfare as 0:00.
      data = std::min((long long)size, available - (long long)body);
    }
    at = body + size_t(size) + size_t(size % 2);
  }
  if (channels <= 0 || rate <= 0 || bits <= 0 || data < 0) return false;
  out.channels = channels;
  out.sample_rate = rate;
  out.bits_per_sample = bits;
  out.data_bytes = int(data);
  return true;
}

std::vector<uint8_t> wav_silence(double seconds, const WaveFormat* like) {
  const WaveFormat format = like ? *like : WaveFormat{};
  if (seconds < 0) seconds = 0;
  const int align = std::max(1, block_align(format));
  long long bytes = (long long)std::nearbyint(seconds * format.bytes_per_second());
  // Never a partial sample, and never a data chunk of nothing: a zero-length
  // clip is not reliably the same thing to a player as a quiet one.
  bytes = std::max<long long>(align, bytes / align * align);

  std::vector<uint8_t> wav(44 + size_t(bytes), 0);
  uint8_t* p = wav.data();
  std::memcpy(p, "RIFF", 4);
  wr32(p + 4, uint32_t(36 + bytes));
  std::memcpy(p + 8, "WAVEfmt ", 8);
  wr32(p + 16, 16);
  wr16(p + 20, kPcm);
  wr16(p + 22, format.channels);
  wr32(p + 24, uint32_t(format.sample_rate));
  wr32(p + 28, uint32_t(format.bytes_per_second()));
  wr16(p + 32, align);
  wr16(p + 34, format.bits_per_sample);
  std::memcpy(p + 36, "data", 4);
  wr32(p + 40, uint32_t(bytes));
  if (format.bits_per_sample == 8) std::memset(p + 44, 0x80, size_t(bytes));
  return wav;
}

std::vector<uint8_t> wav_rebuilt(const WaveFormat& format, const uint8_t* samples, size_t count) {
  WaveFormat shape = format;
  shape.data_bytes = 0;
  std::vector<uint8_t> head = wav_silence(0, &shape);
  const size_t align = size_t(std::max(1, block_align(format)));
  const size_t bytes = count / align * align;
  std::vector<uint8_t> built(44 + bytes);
  std::memcpy(built.data(), head.data(), 44);
  if (bytes) std::memcpy(built.data() + 44, samples, bytes);
  wr32(built.data() + 4, uint32_t(36 + bytes));
  wr32(built.data() + 40, uint32_t(bytes));
  return built;
}

// Trimming first is what lets a clip be lengthened again and again without
// compounding: held to eight seconds and then to five gives the same file as
// the original held to five.
std::vector<uint8_t> wav_trimmed(const std::vector<uint8_t>& wav) {
  WaveFormat format;
  size_t offset = 0, length = 0;
  if (!describe_wav(wav.data(), wav.size(), -1, format) || !data_chunk(wav, offset, length)) {
    return wav;
  }
  const size_t step = size_t(format.bits_per_sample / 8);
  if (step == 0) return wav;
  // A hair either side of silence, since a recording's tail is rarely dead
  // flat; both are well under anything audible.
  constexpr int kTolerance8 = 2;
  constexpr int kTolerance16 = 64;
  size_t end = length;
  while (end >= step) {
    const uint8_t* at = wav.data() + offset + end - step;
    const bool loud = step == 1 ? std::abs(int(at[0]) - 0x80) > kTolerance8
                                : std::abs(int(int16_t(rd16(at)))) > kTolerance16;
    if (loud) break;
    end -= step;
  }
  return wav_rebuilt(format, wav.data() + offset, end);
}

// The game holds an act's title card until every channel falls silent, so the
// fanfare's length is how long the card stays. A clip is never cut short:
// cutting into a phrase needs the author's own recording, not a guess.
std::vector<uint8_t> wav_held_for(const std::vector<uint8_t>& wav, double seconds) {
  const std::vector<uint8_t> trimmed = wav_trimmed(wav);
  WaveFormat format;
  size_t offset = 0, length = 0;
  if (!describe_wav(trimmed.data(), trimmed.size(), -1, format) ||
      !data_chunk(trimmed, offset, length)) {
    return wav;
  }
  const long long align = std::max(1, block_align(format));
  long long wanted = (long long)std::nearbyint(seconds * format.bytes_per_second());
  wanted = std::max(align, wanted / align * align);
  if (wanted <= (long long)length) return trimmed;

  std::vector<uint8_t> samples(size_t(wanted), quiet(format));
  std::memcpy(samples.data(), trimmed.data() + offset, length);
  return wav_rebuilt(format, samples.data(), samples.size());
}

// Length matched rather than chosen: a briefing page is held while its
// recording plays, and half a second of quiet there flicks past unread.
std::vector<uint8_t> wav_silence_like(const std::vector<uint8_t>& original) {
  WaveFormat format;
  if (!describe_wav(original.data(), original.size(), -1, format)) return wav_silence(1.0, nullptr);
  return wav_silence(format.duration(), &format);
}

}  // namespace w2r
}  // namespace pf
