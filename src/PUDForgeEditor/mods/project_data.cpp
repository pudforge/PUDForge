#include "mods/project_data.h"

#include <fstream>
#include <iterator>

#include "mods/path_safety.h"

namespace pfe::mods {
namespace fs = std::filesystem;

bool readFileBytes(const fs::path& file, std::string& bytes) {
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(file, ec)) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}

fs::path GameFiles::stockPath(const std::string& path) const {
    if (gameData.empty()) return {};
    std::error_code ec;
    fs::path p = vault ? vault->stockFile(gameData, path) : gameData / u8path(path);
    return !p.empty() && fs::is_regular_file(p, ec) ? p : fs::path();
}

bool GameFiles::readStock(const std::string& path, std::string& bytes) const { return readFileBytes(stockPath(path), bytes); }

bool readProjectOrStock(const ModProject& project, const GameFiles& game, const std::string& path, std::string& bytes, bool& own) {
    fs::path mine;
    std::string why;
    own = false;
    if (project.resolveContentPath(path, mine, why) && readFileBytes(mine, bytes)) return own = true;
    return game.readStock(path, bytes);
}

bool writeOrDropOverride(ModProject& project, const GameFiles& game, const std::string& path, const std::string& bytes, bool& kept,
                         std::string& error) {
    std::string stock;
    if (game.readStock(path, stock) && stock == bytes) {
        kept = false;
        return !project.hasOverride(path) || project.removeOverride(path, error);
    }
    kept = true;
    return project.writeOverride(path, bytes, error);
}

}  // namespace pfe::mods
