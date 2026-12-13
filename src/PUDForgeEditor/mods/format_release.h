#pragma once

// The release of the Mod Project formats, apart from the program's own version (docs/MOD_PROJECTS.md 3.4).
//
// RuneFoundry stamped its files with its own release ("0.6.5-alpha"); PUDForge's version is 0.1.x, so comparing a
// file's stamp with that would call every RuneFoundry file newer and refuse it. The stamp PUDForge writes continues
// RuneFoundry's numbering instead, and the comparison is RuneFoundry's AppVersion.Compare.

#include <string>
#include <string_view>

namespace pfe::mods {

// The release of the Mod Project formats this build writes. It continues RuneFoundry's
// numbering (RuneFoundry 0.6.5-alpha was the last) and moves only when a format changes.
constexpr const char* kModFormatRelease = "0.7.0";

// The release number only: "0.6.2-alpha" and "0.6.2" are one release (a pre-release tag never changed a format), and
// a stamp that does not parse is 0.0.0, so a mangled one reads as old, which is the case that is always accepted.
int compareRelease(std::string_view a, std::string_view b);

// A file from a release newer than this build's formats, which must be refused rather than half read.
inline bool isNewerThanFormat(std::string_view stamp) { return compareRelease(stamp, kModFormatRelease) > 0; }

// "PUDForge 0.1.95": the "writtenBy" field beside a stamp. Says which program wrote a file; nothing decides by it.
std::string writtenBy();

}  // namespace pfe::mods
