// DEFLATE both ways, and the two checksums its containers carry.
//
// Moved out of png.cpp and png_decode.cpp when the .w2mod zip needed the same
// streams without the zlib wrapper; PNG keeps calling these. Self-contained
// for the core's usual reason: no third-party dependencies.

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace pf {

uint32_t crc32(const uint8_t* data, size_t length, uint32_t seed = 0);
uint32_t adler32(const uint8_t* data, size_t length);

/// A raw DEFLATE stream (no zlib or gzip header): fixed Huffman codes over a
/// greedy LZ77 search. Every decoder accepts it, .NET's ZipArchive included.
std::vector<uint8_t> deflate_raw(const uint8_t* data, size_t length);

/// Decodes a raw DEFLATE stream, stored, fixed and dynamic blocks alike.
/// False when the stream does not decode; `out` then holds what came before
/// the fault. `consumed`, when given, is how many input bytes the stream used.
/// `size_hint` only reserves memory. Past `limit` bytes of output it stops and
/// gives false: a stream that a stranger made can unpack to anything.
bool inflate_raw(const uint8_t* data, size_t length, std::vector<uint8_t>& out,
                 size_t* consumed = nullptr, size_t size_hint = 0, size_t limit = SIZE_MAX);

}  // namespace pf
