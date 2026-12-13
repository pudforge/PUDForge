// SHA-256 (FIPS 180-4), portable.
//
// A .w2mod names every file by its SHA-256 and the install checks it before a
// byte reaches the game folder, so the hash has to be the same on every system
// and cannot be the Windows-only bcrypt the updater used.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace pf {

class Sha256 {
 public:
  Sha256();
  void update(const uint8_t* data, size_t length);
  /// Ends the hash; the object is spent afterwards.
  void finish(uint8_t out[32]);

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buffer_[64];
  size_t used_ = 0;
  uint64_t total_ = 0;
};

/// Lowercase hex, which is how every RuneFoundry file writes a hash.
std::string sha256_hex(const uint8_t* data, size_t length);
std::string hex_lower(const uint8_t* bytes, size_t length);

}  // namespace pf
