// Zip archives from and to memory: the container of a .w2mod.
//
// A .w2mod is an ordinary zip ("renaming one to .zip and poking around by hand
// is a supported thing to do", RuneFoundry's ModPackage), written by .NET's
// ZipArchive in every mod made so far. The reader takes what .NET writes and
// what other tools write (stored and deflated entries, UTF-8 or legacy names,
// Zip64 sizes); the writer writes what .NET reads, entry for entry in the shape
// RuneFoundry's packages have: version 2.0, no extra fields, bit 11 for a name
// that is not ASCII.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace pf {

struct ZipEntry {
  std::string name;          // UTF-8
  uint16_t flags = 0;
  uint16_t method = 0;       // 0 stored, 8 deflated
  uint32_t crc = 0;
  uint64_t compressed = 0;
  uint64_t size = 0;
  uint64_t local_offset = 0;
};

class ZipReader {
 public:
  /// Takes its own copy of the bytes. False, with `error` set, when they are
  /// not a zip this can read.
  bool open(const uint8_t* bytes, size_t length, std::string& error);
  const std::vector<ZipEntry>& entries() const { return entries_; }
  /// The entry named exactly so (case and all, as .NET's GetEntry), or -1.
  int find(const std::string& name) const;
  /// An entry's bytes, checked against its size and CRC-32.
  bool read(size_t index, std::vector<uint8_t>& out, std::string& error) const;

 private:
  std::vector<uint8_t> bytes_;
  std::vector<ZipEntry> entries_;
};

class ZipWriter {
 public:
  enum Method { kStored = 0, kDeflated = 8, kSmallest = -1 };
  /// The time every entry carries, as the DOS date and time fields hold it.
  void set_time(int year, int month, int day, int hour, int minute, int second);
  /// False when the archive would need Zip64 (an entry or the whole past 4 GB).
  bool add(const std::string& name, const uint8_t* data, size_t length, Method method, std::string& error);
  /// The finished archive. The writer can take no more entries afterwards.
  std::vector<uint8_t> finish();

 private:
  std::vector<uint8_t> out_;
  std::vector<ZipEntry> entries_;
  uint16_t dos_time_ = 0;
  uint16_t dos_date_ = (0 << 9) | (1 << 5) | 1;  // 1980-01-01, the earliest a zip can say
  bool finished_ = false;
};

}  // namespace pf
