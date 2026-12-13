// The C ABI of w2r_zip.h and w2r_hash.h.

#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "pudforge/pudforge.h"
#include "w2r/sha256.hpp"
#include "w2r/zip.hpp"

struct pf_zip {
  pf::ZipReader reader;
  mutable std::string last_error;  // (a read's failure is the archive's to report, const or not)
};

struct pf_zip_writer {
  pf::ZipWriter writer;
};

struct pf_sha256_state {
  pf::Sha256 sha;
};

namespace {

void set(pf_status* status, pf_status value) {
  if (status) *status = value;
}

/// Buffers cross the ABI from malloc, so `pf_buffer_free` frees them all alike.
uint8_t* to_buffer(const std::vector<uint8_t>& bytes, size_t* out_len) {
  uint8_t* buffer = static_cast<uint8_t*>(std::malloc(bytes.empty() ? 1 : bytes.size()));
  if (!buffer) return nullptr;
  if (!bytes.empty()) std::memcpy(buffer, bytes.data(), bytes.size());
  if (out_len) *out_len = bytes.size();
  return buffer;
}

}  // namespace

extern "C" {

pf_zip* pf_zip_open_memory(const uint8_t* bytes, size_t length, pf_status* status) {
  pf_zip* zip = new (std::nothrow) pf_zip();
  if (!zip) return set(status, PF_ERR_OUT_OF_MEMORY), nullptr;
  if (!zip->reader.open(bytes, length, zip->last_error)) {
    delete zip;
    return set(status, bytes ? PF_ERR_MALFORMED : PF_ERR_INVALID_ARG), nullptr;
  }
  set(status, PF_OK);
  return zip;
}

void pf_zip_free(pf_zip* zip) { delete zip; }

int pf_zip_entry_count(const pf_zip* zip) { return zip ? int(zip->reader.entries().size()) : 0; }

const char* pf_zip_entry_name(const pf_zip* zip, int index) {
  if (!zip || index < 0 || size_t(index) >= zip->reader.entries().size()) return nullptr;
  return zip->reader.entries()[size_t(index)].name.c_str();
}

uint64_t pf_zip_entry_size(const pf_zip* zip, int index) {
  if (!zip || index < 0 || size_t(index) >= zip->reader.entries().size()) return 0;
  return zip->reader.entries()[size_t(index)].size;
}

int pf_zip_find(const pf_zip* zip, const char* name) { return zip && name ? zip->reader.find(name) : -1; }

uint8_t* pf_zip_read(const pf_zip* zip, int index, size_t* out_len, pf_status* status) {
  if (out_len) *out_len = 0;
  if (!zip || index < 0) return set(status, PF_ERR_INVALID_ARG), nullptr;
  std::vector<uint8_t> bytes;
  if (!zip->reader.read(size_t(index), bytes, zip->last_error)) return set(status, PF_ERR_MALFORMED), nullptr;
  uint8_t* buffer = to_buffer(bytes, out_len);
  set(status, buffer ? PF_OK : PF_ERR_OUT_OF_MEMORY);
  return buffer;
}

const char* pf_zip_last_error(const pf_zip* zip) { return zip ? zip->last_error.c_str() : ""; }

pf_zip_writer* pf_zip_writer_new(void) { return new (std::nothrow) pf_zip_writer(); }
void pf_zip_writer_free(pf_zip_writer* writer) { delete writer; }

void pf_zip_writer_set_time(pf_zip_writer* writer, int year, int month, int day, int hour, int minute, int second) {
  if (writer) writer->writer.set_time(year, month, day, hour, minute, second);
}

pf_status pf_zip_writer_add(pf_zip_writer* writer, const char* name, const uint8_t* bytes, size_t length,
                            pf_zip_method method) {
  if (!writer || !name || (!bytes && length)) return PF_ERR_INVALID_ARG;
  std::string error;
  const auto m = method == PF_ZIP_STORED ? pf::ZipWriter::kStored
                 : method == PF_ZIP_DEFLATED ? pf::ZipWriter::kDeflated
                                             : pf::ZipWriter::kSmallest;
  return writer->writer.add(name, bytes, length, m, error) ? PF_OK : PF_ERR_OUT_OF_RANGE;
}

uint8_t* pf_zip_writer_finish(pf_zip_writer* writer, size_t* out_len) {
  if (out_len) *out_len = 0;
  if (!writer) return nullptr;
  return to_buffer(writer->writer.finish(), out_len);
}

void pf_sha256(const uint8_t* bytes, size_t length, uint8_t out[32]) {
  pf::Sha256 sha;
  sha.update(bytes, length);
  sha.finish(out);
}

void pf_sha256_hex(const uint8_t* bytes, size_t length, char out[65]) {
  const std::string hex = pf::sha256_hex(bytes, length);
  std::memcpy(out, hex.c_str(), 65);
}

pf_sha256_state* pf_sha256_begin(void) { return new (std::nothrow) pf_sha256_state(); }

void pf_sha256_update(pf_sha256_state* state, const uint8_t* bytes, size_t length) {
  if (state) state->sha.update(bytes, length);
}

void pf_sha256_end_hex(pf_sha256_state* state, char out[65]) {
  if (!state) return;
  uint8_t digest[32];
  state->sha.finish(digest);
  const std::string hex = pf::hex_lower(digest, 32);
  std::memcpy(out, hex.c_str(), 65);
  delete state;
}

void pf_sha256_free(pf_sha256_state* state) { delete state; }

}  // extern "C"
