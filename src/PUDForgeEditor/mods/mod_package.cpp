#include "mods/mod_package.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <fstream>

#include "file_write.h"
#include "mods/path_safety.h"
#include "pudforge/pudforge.h"

namespace fs = std::filesystem;

namespace pfe::mods {
namespace {

constexpr int kAllowPlayers = 16;
constexpr int kAllowArrays = 6;
constexpr int kAllowSize = kAllowArrays * kAllowPlayers * 4;

// A section's payload and length, or (-1, 0). The walk stops at the first header that does not fit, as RuneFoundry's.
std::pair<long long, long long> findChunk(const std::vector<uint8_t>& d, const char* tag) {
    size_t offset = 0;
    while (offset + 8 <= d.size()) {
        const uint32_t raw = uint32_t(d[offset + 4]) | (uint32_t(d[offset + 5]) << 8) | (uint32_t(d[offset + 6]) << 16) | (uint32_t(d[offset + 7]) << 24);
        if (raw > 0x7fffffffu || offset + 8 + raw > d.size()) break;
        if (std::memcmp(d.data() + offset, tag, 4) == 0) return {(long long)(offset + 8), (long long)raw};
        offset += 8 + raw;
    }
    return {-1, 0};
}

void putLe32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = uint8_t(v >> (8 * i));
}

struct ZipDeleter {
    void operator()(pf_zip* z) const { pf_zip_free(z); }
};

}  // namespace

bool readWholeFile(const fs::path& file, std::vector<uint8_t>& out) {
    out.clear();
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    if (size < 0) return false;
    in.seekg(0);
    out.resize(size_t(size));
    if (size && !in.read(reinterpret_cast<char*>(out.data()), size)) return false;
    return true;
}

std::string sha256Hex(const uint8_t* data, size_t length) {
    char hex[65];
    pf_sha256_hex(data, length, hex);
    return hex;
}

bool sha256File(const fs::path& file, std::string& hex) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    pf_sha256_state* state = pf_sha256_begin();
    if (!state) return false;
    std::vector<char> buffer(1 << 20);
    while (in) {
        in.read(buffer.data(), std::streamsize(buffer.size()));
        if (in.gcount() > 0) pf_sha256_update(state, reinterpret_cast<const uint8_t*>(buffer.data()), size_t(in.gcount()));
    }
    if (in.bad()) return pf_sha256_free(state), false;
    char out[65];
    pf_sha256_end_hex(state, out);
    hex = out;
    return true;
}

bool isMapPath(std::string_view relativePath) {
    return relativePath.size() >= 4 && equalsIgnoreCase(relativePath.substr(relativePath.size() - 4), ".pud");
}

// RuneFoundry 0.6.5's open section, every player alike: it read the game's arrays one block off, so this tells the
// game nobody may build anything, every spell is known and every upgrade is being researched (overrides/
// w2r_alow_fanout.cpp). No author means that, so a map carrying exactly it is treated as a map with no section.
bool isRuneFoundryOpenSection(const std::vector<uint8_t>& pud, long long at) {
    const uint32_t rf[kAllowArrays] = {0, 0xFFFFFFFFu, 0x4020, 0xFFFFFFFFu, 0, 0xFFFFFFFFu};
    for (int a = 0; a < kAllowArrays; a++)
        for (int player = 0; player < kAllowPlayers; player++) {
            const uint8_t* p = pud.data() + at + (a * kAllowPlayers + player) * 4;
            if ((uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24) != rf[a]) return false;
        }
    return true;
}

std::vector<uint8_t> ensureAllow(const std::vector<uint8_t>& pud) {
    auto [at, length] = findChunk(pud, "ALOW");
    if (at >= 0 && length == kAllowSize && !isRuneFoundryOpenSection(pud, at)) return pud;

    std::vector<uint8_t> map = pud;
    // A section of the wrong size, which the game ignores, or RuneFoundry's: replaced in its place.
    size_t insertAt = 0;
    if (at >= 0) {
        map.erase(map.begin() + (at - 8), map.begin() + (at + length));
        insertAt = size_t(at - 8);
    } else {
        // Straight after UDTA, where the format keeps it; at the end without one.
        const auto [udta, udtaLength] = findChunk(map, "UDTA");
        insertAt = udta < 0 ? map.size() : size_t(udta + udtaLength);
    }

    // What the game's own fanout seeds a game that is no campaign with: everything allowed, the other blocks as it
    // leaves them.
    uint32_t open[PF_W2R_ALOW_VALUES];
    pf_w2r_campaign_alow(0, 0, 0, 0xFFFFu, open);
    std::vector<uint8_t> chunk(8 + kAllowSize, 0);
    std::memcpy(chunk.data(), "ALOW", 4);
    putLe32(chunk.data() + 4, kAllowSize);
    for (int i = 0; i < PF_W2R_ALOW_VALUES; i++) putLe32(chunk.data() + 8 + i * 4, open[i]);
    map.insert(map.begin() + std::ptrdiff_t(insertAt), chunk.begin(), chunk.end());
    return map;
}

bool readAllow(const std::vector<uint8_t>& pud, uint32_t arrays[PF_W2R_ALOW_VALUES]) {
    const auto [at, length] = findChunk(pud, "ALOW");
    if (at < 0 || length != kAllowSize) return false;
    for (int i = 0; i < PF_W2R_ALOW_VALUES; i++) {
        const uint8_t* p = pud.data() + at + i * 4;
        arrays[i] = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    return true;
}

std::vector<uint8_t> writeAllow(const std::vector<uint8_t>& pud, const uint32_t arrays[PF_W2R_ALOW_VALUES]) {
    std::vector<uint8_t> map = pud;
    auto [at, length] = findChunk(map, "ALOW");
    if (at >= 0 && length == kAllowSize) {
        for (int i = 0; i < PF_W2R_ALOW_VALUES; i++) putLe32(map.data() + at + i * 4, arrays[i]);
        return map;
    }
    if (at >= 0) map = removeAllow(map);
    const auto [udta, udtaLength] = findChunk(map, "UDTA");
    const size_t insertAt = udta < 0 ? map.size() : size_t(udta + udtaLength);
    std::vector<uint8_t> chunk(8 + kAllowSize, 0);
    std::memcpy(chunk.data(), "ALOW", 4);
    putLe32(chunk.data() + 4, kAllowSize);
    for (int i = 0; i < PF_W2R_ALOW_VALUES; i++) putLe32(chunk.data() + 8 + i * 4, arrays[i]);
    map.insert(map.begin() + std::ptrdiff_t(insertAt), chunk.begin(), chunk.end());
    return map;
}

std::vector<uint8_t> removeAllow(const std::vector<uint8_t>& pud) {
    const auto [at, length] = findChunk(pud, "ALOW");
    if (at < 0) return pud;
    std::vector<uint8_t> map = pud;
    map.erase(map.begin() + (at - 8), map.begin() + (at + length));
    return map;
}

std::vector<int> humanPlayers(const std::vector<uint8_t>& pud) {
    std::vector<int> out;
    const auto [at, length] = findChunk(pud, "OWNR");
    for (long long i = 0; at >= 0 && i < length && i < 16; i++)
        if (pud[size_t(at + i)] == PF_OWNER_HUMAN) out.push_back(int(i));
    return out;
}

bool ModPackage::open(const fs::path& file, ModPackage& out, std::string& error) {
    std::vector<uint8_t> bytes;
    if (!readWholeFile(file, bytes)) return error = "Cannot read " + pathUtf8(file) + ".", false;
    if (!openMemory(bytes.data(), bytes.size(), out, error)) return false;
    out.sourcePath = file;
    return true;
}

bool ModPackage::openMemory(const uint8_t* bytes, size_t length, ModPackage& out, std::string& error) {
    out = ModPackage{};
    pf_status status = PF_OK;
    std::shared_ptr<pf_zip> zip(pf_zip_open_memory(bytes, length, &status), ZipDeleter{});
    if (!zip) return error = "Not a valid mod package: it is not a zip file.", false;
    const int index = pf_zip_find(zip.get(), kManifestEntry);
    if (index < 0) return error = "Not a valid mod package: mod.json is missing.", false;
    size_t size = 0;
    uint8_t* json = pf_zip_read(zip.get(), index, &size, &status);
    if (!json) return error = std::string("Not a valid mod package: ") + pf_zip_last_error(zip.get()), false;
    const std::string text(reinterpret_cast<const char*>(json), size);
    pf_buffer_free(json);
    if (!ModManifest::fromJson(text, out.manifest, error)) return false;
    const std::vector<std::string> problems = out.manifest.validate();
    if (!problems.empty()) {
        error = "Mod package is invalid:";
        for (const std::string& p : problems) error += "\n  - " + p;
        return false;
    }
    out.zip_ = std::move(zip);
    return true;
}

int ModPackage::entryIndex(const std::string& name) const { return zip_ ? pf_zip_find(zip_.get(), name.c_str()) : -1; }

bool ModPackage::hasPreview() const { return entryIndex(kPreviewEntry) >= 0; }

bool ModPackage::readPreview(std::vector<uint8_t>& out) const {
    out.clear();
    const int index = entryIndex(kPreviewEntry);
    if (index < 0) return false;
    size_t size = 0;
    uint8_t* bytes = pf_zip_read(zip_.get(), index, &size, nullptr);
    if (!bytes) return false;
    out.assign(bytes, bytes + size);
    pf_buffer_free(bytes);
    return true;
}

bool ModPackage::extractFile(const ModFileEntry& file, const fs::path& destination, std::string& error) const {
    const int index = entryIndex(kFilePrefix + normalizePath(file.path));
    if (index < 0) return error = "Package is missing payload for '" + file.path + "'.", false;
    const uint64_t length = pf_zip_entry_size(zip_.get(), index);
    if (length > uint64_t(kMaxEntrySize)) return error = "Payload '" + file.path + "' is implausibly large (" + std::to_string(length) + " bytes).", false;
    size_t size = 0;
    uint8_t* bytes = pf_zip_read(zip_.get(), index, &size, nullptr);
    if (!bytes) return error = "Payload '" + file.path + "' failed its integrity check. The package is corrupt or was tampered with.", false;
    const std::string payload(reinterpret_cast<const char*>(bytes), size);
    pf_buffer_free(bytes);
    if (!equalsIgnoreCase(sha256Hex(reinterpret_cast<const uint8_t*>(payload.data()), payload.size()), file.sha256))
        return error = "Payload '" + file.path + "' failed its integrity check. The package is corrupt or was tampered with.", false;
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    return writeFile(destination, payload, error);
}

std::vector<std::string> ModPackage::verifyPayload() const {
    std::vector<std::string> problems;
    for (const ModFileEntry& f : manifest.files) {
        const int index = entryIndex(kFilePrefix + normalizePath(f.path));
        if (index < 0) {
            problems.push_back("Missing payload for '" + f.path + "'.");
            continue;
        }
        const uint64_t length = pf_zip_entry_size(zip_.get(), index);
        if (length != uint64_t(f.size)) {
            problems.push_back("'" + f.path + "' is " + std::to_string(length) + " bytes, manifest says " + std::to_string(f.size) + ".");
            continue;
        }
        size_t size = 0;
        uint8_t* bytes = pf_zip_read(zip_.get(), index, &size, nullptr);
        const bool same = bytes && equalsIgnoreCase(sha256Hex(bytes, size), f.sha256);
        pf_buffer_free(bytes);
        if (!same) problems.push_back("'" + f.path + "' does not match its manifest hash.");
    }
    return problems;
}

bool writeModPackage(const fs::path& destination, ModManifest& manifest, const std::vector<std::pair<std::string, fs::path>>& files,
                     const std::vector<uint8_t>* preview, std::string& error, const std::function<void(const std::string&)>& progress,
                     const std::string& release) {
    std::unique_ptr<pf_zip_writer, void (*)(pf_zip_writer*)> zip(pf_zip_writer_new(), pf_zip_writer_free);
    if (!zip) return error = "Out of memory.", false;
    // The entries' time is local, as .NET writes it.
    const std::time_t now = std::time(nullptr);
    if (const std::tm* local = std::localtime(&now))
        pf_zip_writer_set_time(zip.get(), local->tm_year + 1900, local->tm_mon + 1, local->tm_mday, local->tm_hour, local->tm_min, local->tm_sec);

    std::vector<std::pair<std::string, fs::path>> sorted = files;
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return lessIgnoreCase(a.first, b.first); });

    std::vector<ModFileEntry> entries;
    for (const auto& [key, source] : sorted) {
        const std::string relativePath = normalizePath(key);
        std::string why;
        if (!isSafeRelativePath(relativePath, why)) return error = "Refusing to package unsafe path '" + key + "': " + why, false;
        if (progress) progress(relativePath);
        std::vector<uint8_t> payload;
        std::error_code ec;
        if (!fs::is_regular_file(source, ec) || !readWholeFile(source, payload)) return error = "Source file for '" + relativePath + "' is missing.", false;
        if (payload.size() > size_t(ModPackage::kMaxEntrySize)) return error = "'" + relativePath + "' is larger than a mod may carry (2 GB).", false;
        if (isMapPath(relativePath)) payload = ensureAllow(payload);
        const std::string name = ModPackage::kFilePrefix + relativePath;
        if (pf_zip_writer_add(zip.get(), name.c_str(), payload.data(), payload.size(), PF_ZIP_SMALLEST) != PF_OK)
            return error = "The mod is too large for a zip file (4 GB).", false;

        const ModFileEntry* existing = nullptr;
        for (const ModFileEntry& f : manifest.files)
            if (equalsIgnoreCase(normalizePath(f.path), relativePath)) existing = &f;
        ModFileEntry entry;
        entry.path = relativePath;
        // Of what was written, not what was read: a hash of the source would fail on install for every map.
        entry.sha256 = sha256Hex(payload.data(), payload.size());
        entry.size = (long long)payload.size();
        entry.isNew = existing && existing->isNew;
        // A "stock" hash equal to the payload's was read from a game folder that already held this mod.
        if (existing && existing->baseSha256 && !equalsIgnoreCase(*existing->baseSha256, entry.sha256)) entry.baseSha256 = existing->baseSha256;
        entries.push_back(std::move(entry));
    }

    manifest.files = std::move(entries);
    manifest.schema = ModManifest::kCurrentSchema;
    manifest.builtWith = release;
    manifest.writtenByField = writtenBy();
    const std::vector<std::string> problems = manifest.validate();
    if (!problems.empty()) {
        error = "Cannot package this mod:";
        for (const std::string& p : problems) error += "\n  - " + p;
        return false;
    }
    const std::string json = manifest.toJson();
    pf_zip_writer_add(zip.get(), ModPackage::kManifestEntry, reinterpret_cast<const uint8_t*>(json.data()), json.size(), PF_ZIP_SMALLEST);
    if (preview && !preview->empty()) pf_zip_writer_add(zip.get(), ModPackage::kPreviewEntry, preview->data(), preview->size(), PF_ZIP_SMALLEST);

    size_t length = 0;
    uint8_t* archive = pf_zip_writer_finish(zip.get(), &length);
    if (!archive) return error = "Out of memory.", false;
    const bool written = writeFile(destination, std::string_view(reinterpret_cast<const char*>(archive), length), error);
    pf_buffer_free(archive);
    return written;
}

bool buildModPackage(const ModProject& project, const fs::path& destination, const fs::path* gameRoot, const Vault* vault, ModManifest& built,
                     std::string& error, const std::function<void(const std::string&)>& progress, const std::string& release) {
    const std::vector<std::string> overrides = project.enumerateOverrides();
    // A mod is not only files: a project whose whole content is one victory condition is worth packaging.
    if (overrides.empty() && project.scenarios.empty() && project.objectives.empty() && project.thresholds.empty())
        return error = "This project has nothing to package. Replace a file, or set a campaign rule.", false;

    std::vector<std::pair<std::string, fs::path>> files;
    for (const std::string& relativePath : overrides) {
        fs::path full;
        if (!project.resolveContentPath(relativePath, full, error)) return false;
        files.emplace_back(relativePath, full);
    }
    std::vector<uint8_t> preview;
    if (project.previewImage.find_first_not_of(" \t\r\n") != std::string::npos) {
        std::error_code ec;
        const fs::path cover = (project.projectDirectory() / u8path(project.previewImage)).lexically_normal();
        if (fs::is_regular_file(cover, ec)) readWholeFile(cover, preview);
    }
    built = project.buildManifest(gameRoot, vault);
    return writeModPackage(destination, built, files, &preview, error, progress, release);
}

}  // namespace pfe::mods
