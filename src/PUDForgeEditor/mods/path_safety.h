#pragma once

// Paths out of a .w2mod are untrusted: a mod is a zip a stranger on a forum made, and an entry such as
// "../../Windows/x" joined onto the game folder writes wherever it likes. RuneFoundry's PathSafety, kept rule for rule,
// so a mod one program accepts the other accepts too. The rules are Windows' (reserved names, characters, a trailing
// dot or space) on every system, because the game folder a mod lands in is on Windows.

#include <filesystem>
#include <string>
#include <string_view>

namespace pfe::mods {

// The form in a manifest and in zip entry names: forward slashes, no "./", no leading or trailing slash.
std::string normalizePath(std::string_view relativePath);

bool isSafeRelativePath(std::string_view relativePath, std::string& error);

// Joins a vetted path onto a root and checks the joined, normalised result is still under it.
bool resolveUnder(const std::filesystem::path& root, std::string_view relativePath, std::filesystem::path& full, std::string& error);

// A mod id becomes a folder name in the vault: 2 to 64 of a-z 0-9 . _ - starting with a letter or digit, and not a
// device name.
bool isValidModId(std::string_view id);

// An id from a name: "My Mod!" becomes "my-mod". Unlike RuneFoundry, a letter outside ASCII becomes '-' too, so the
// suggestion is always a valid id (RuneFoundry kept "é", which its own id rule then refused).
std::string suggestModId(std::string_view name);

// UTF-8 text as a path, and back, on every system (a game file can have "ü" in its name).
std::filesystem::path u8path(std::string_view utf8);
std::string pathUtf8(const std::filesystem::path& path);

// Case-insensitive comparison for ASCII, which is what the game's paths are compared by (OrdinalIgnoreCase).
bool equalsIgnoreCase(std::string_view a, std::string_view b);
bool lessIgnoreCase(std::string_view a, std::string_view b);

}  // namespace pfe::mods
