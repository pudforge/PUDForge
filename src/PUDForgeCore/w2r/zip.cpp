#include "w2r/zip.hpp"

#include <cstring>
#include <utility>

#include "w2r/deflate.hpp"

namespace pf {
namespace {

constexpr uint32_t kLocalSig = 0x04034b50;
constexpr uint32_t kCentralSig = 0x02014b50;
constexpr uint32_t kEndSig = 0x06054b50;
constexpr uint32_t kEnd64Sig = 0x06064b50;
constexpr uint32_t kEnd64LocatorSig = 0x07064b50;
constexpr uint16_t kUtf8Name = 0x0800;

uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t le32(const uint8_t* p) { return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24); }
uint64_t le64(const uint8_t* p) { return uint64_t(le32(p)) | (uint64_t(le32(p + 4)) << 32); }

void put16(std::vector<uint8_t>& o, uint32_t v) { o.push_back(uint8_t(v)), o.push_back(uint8_t(v >> 8)); }
void put32(std::vector<uint8_t>& o, uint32_t v) { put16(o, v & 0xffff), put16(o, v >> 16); }

}  // namespace

bool ZipReader::open(const uint8_t* bytes, size_t length, std::string& error) {
  entries_.clear();
  if (!bytes || length < 22) return error = "not a zip archive (too short)", false;
  bytes_.assign(bytes, bytes + length);
  const uint8_t* b = bytes_.data();

  // The end record is the last thing in the file, before a comment of at most 64 KB.
  size_t end = SIZE_MAX;
  const size_t lowest = length > 22 + 0xffff ? length - 22 - 0xffff : 0;
  for (size_t at = length - 22 + 1; at-- > lowest;) {
    if (le32(b + at) == kEndSig && at + 22 + le16(b + at + 20) <= length) { end = at; break; }
  }
  if (end == SIZE_MAX) return error = "not a zip archive (no end of central directory)", false;

  uint64_t count = le16(b + end + 10);
  uint64_t dir_size = le32(b + end + 12);
  uint64_t dir_offset = le32(b + end + 16);
  if (count == 0xffff || dir_size == 0xffffffff || dir_offset == 0xffffffff) {
    if (end < 20 || le32(b + end - 20) != kEnd64LocatorSig) return error = "Zip64 archive without its locator", false;
    const uint64_t at = le64(b + end - 20 + 8);
    if (at + 56 > length || le32(b + at) != kEnd64Sig) return error = "Zip64 end record is missing", false;
    count = le64(b + at + 32);
    dir_size = le64(b + at + 40);
    dir_offset = le64(b + at + 48);
  }
  if (dir_offset > length || dir_size > length - dir_offset) return error = "central directory is outside the file", false;

  uint64_t at = dir_offset;
  for (uint64_t i = 0; i < count; i++) {
    if (at + 46 > length || le32(b + at) != kCentralSig) return error = "central directory is damaged", false;
    ZipEntry e;
    e.flags = le16(b + at + 8);
    e.method = le16(b + at + 10);
    e.crc = le32(b + at + 16);
    e.compressed = le32(b + at + 20);
    e.size = le32(b + at + 24);
    const uint16_t name_len = le16(b + at + 28), extra_len = le16(b + at + 30), comment_len = le16(b + at + 32);
    e.local_offset = le32(b + at + 42);
    if (at + 46 + name_len + extra_len + comment_len > length) return error = "central directory is damaged", false;
    // Legacy names are taken as UTF-8 too, as .NET reads them.
    e.name.assign(reinterpret_cast<const char*>(b + at + 46), name_len);
    // Zip64 sizes: only the fields that overflowed are in the extra field, in this order.
    for (uint64_t x = at + 46 + name_len; x + 4 <= at + 46 + name_len + extra_len;) {
      const uint16_t id = le16(b + x), size = le16(b + x + 2);
      uint64_t f = x + 4;
      const uint64_t stop = f + size;
      if (stop > at + 46 + name_len + extra_len) break;
      if (id == 0x0001) {
        if (e.size == 0xffffffff && f + 8 <= stop) e.size = le64(b + f), f += 8;
        if (e.compressed == 0xffffffff && f + 8 <= stop) e.compressed = le64(b + f), f += 8;
        if (e.local_offset == 0xffffffff && f + 8 <= stop) e.local_offset = le64(b + f), f += 8;
      }
      x = stop;
    }
    entries_.push_back(std::move(e));
    at += 46 + name_len + extra_len + comment_len;
  }
  return true;
}

int ZipReader::find(const std::string& name) const {
  for (size_t i = 0; i < entries_.size(); i++)
    if (entries_[i].name == name) return int(i);
  return -1;
}

bool ZipReader::read(size_t index, std::vector<uint8_t>& out, std::string& error) const {
  out.clear();
  if (index >= entries_.size()) return error = "no such entry", false;
  const ZipEntry& e = entries_[index];
  const uint8_t* b = bytes_.data();
  const uint64_t length = bytes_.size();
  if (e.flags & 1) return error = "'" + e.name + "' is encrypted", false;
  if (e.local_offset + 30 > length || le32(b + e.local_offset) != kLocalSig) return error = "'" + e.name + "' has no local header", false;
  // The local header's own name and extra lengths, which need not match the central directory's.
  const uint64_t data = e.local_offset + 30 + le16(b + e.local_offset + 26) + le16(b + e.local_offset + 28);
  if (data > length || e.compressed > length - data) return error = "'" + e.name + "' runs past the end of the archive", false;
  if (e.method == 0) {
    if (e.compressed != e.size) return error = "'" + e.name + "' has a stored size that does not match", false;
    out.assign(b + data, b + data + e.compressed);
  } else if (e.method == 8) {
    if (!inflate_raw(b + data, size_t(e.compressed), out, nullptr, size_t(e.size))) return error = "'" + e.name + "' does not decompress", false;
  } else {
    return error = "'" + e.name + "' uses compression method " + std::to_string(e.method) + ", which is not supported", false;
  }
  if (out.size() != e.size) return error = "'" + e.name + "' is not the size the archive says", false;
  if (crc32(out.data(), out.size()) != e.crc) return error = "'" + e.name + "' fails its CRC check", false;
  return true;
}

void ZipWriter::set_time(int year, int month, int day, int hour, int minute, int second) {
  if (year < 1980) year = 1980, month = 1, day = 1, hour = minute = second = 0;
  if (year > 2107) year = 2107;
  dos_date_ = uint16_t(((year - 1980) << 9) | ((month & 15) << 5) | (day & 31));
  dos_time_ = uint16_t(((hour & 31) << 11) | ((minute & 63) << 5) | ((second / 2) & 31));
}

bool ZipWriter::add(const std::string& name, const uint8_t* data, size_t length, Method method, std::string& error) {
  if (finished_) return error = "the archive is already finished", false;
  if (name.empty() || name.size() > 0xffff) return error = "an entry needs a name", false;
  if (entries_.size() >= 0xffff) return error = "too many entries for a zip without Zip64", false;
  ZipEntry e;
  e.name = name;
  e.size = length;
  e.crc = crc32(data, length);
  for (unsigned char c : name)
    if (c >= 0x80) e.flags |= kUtf8Name;

  std::vector<uint8_t> packed;
  e.method = 0;
  if (method != kStored && length) {
    packed = deflate_raw(data, length);
    // .NET deflates everything; stored is only chosen where deflate would grow the file, which both read alike.
    if (method == kDeflated || packed.size() < length) e.method = 8;
  }
  const uint8_t* body = e.method == 8 ? packed.data() : data;
  e.compressed = e.method == 8 ? packed.size() : length;
  e.local_offset = out_.size();
  if (e.size > 0xfffffffe || e.compressed > 0xfffffffe || out_.size() + 30 + name.size() + e.compressed > 0xfffffffe)
    return error = "the mod is too large for a zip without Zip64 (4 GB)", false;

  const uint16_t version = e.method == 8 ? 20 : 10;
  put32(out_, kLocalSig);
  put16(out_, version);
  put16(out_, e.flags);
  put16(out_, e.method);
  put16(out_, dos_time_);
  put16(out_, dos_date_);
  put32(out_, e.crc);
  put32(out_, uint32_t(e.compressed));
  put32(out_, uint32_t(e.size));
  put16(out_, uint16_t(name.size()));
  put16(out_, 0);
  out_.insert(out_.end(), name.begin(), name.end());
  if (e.compressed) out_.insert(out_.end(), body, body + e.compressed);
  entries_.push_back(std::move(e));
  return true;
}

std::vector<uint8_t> ZipWriter::finish() {
  if (finished_) return {};
  finished_ = true;
  const size_t dir_offset = out_.size();
  for (const ZipEntry& e : entries_) {
    const uint16_t version = e.method == 8 ? 20 : 10;
    put32(out_, kCentralSig);
    put16(out_, version);  // made by: MS-DOS host, as .NET on Windows writes
    put16(out_, version);
    put16(out_, e.flags);
    put16(out_, e.method);
    put16(out_, dos_time_);
    put16(out_, dos_date_);
    put32(out_, e.crc);
    put32(out_, uint32_t(e.compressed));
    put32(out_, uint32_t(e.size));
    put16(out_, uint16_t(e.name.size()));
    put16(out_, 0);  // extra
    put16(out_, 0);  // comment
    put16(out_, 0);  // disk
    put16(out_, 0);  // internal attributes
    put32(out_, 0);  // external attributes
    put32(out_, uint32_t(e.local_offset));
    out_.insert(out_.end(), e.name.begin(), e.name.end());
  }
  const size_t dir_size = out_.size() - dir_offset;
  put32(out_, kEndSig);
  put16(out_, 0);
  put16(out_, 0);
  put16(out_, uint16_t(entries_.size()));
  put16(out_, uint16_t(entries_.size()));
  put32(out_, uint32_t(dir_size));
  put32(out_, uint32_t(dir_offset));
  put16(out_, 0);
  return std::move(out_);
}

}  // namespace pf
