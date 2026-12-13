#pragma once

// What a second PUDForge sends to the one that is open (StarDraft's SHL-126, apps/common/instance.h): the maps it was
// started with, one absolute path a line, after a first line that says what the text is. Window-free (tests:
// Tests/test_shell.cpp); the pipe and the socket are PUDForgeApp/single_instance.cpp's.

#include <string>
#include <vector>

namespace pfe {

// The text for these files. No files: a text that only brings the open window to the front.
std::string instanceText(const std::vector<std::string>& files);
// The files of a text; false when it is not one of instanceText's (another program wrote to the pipe).
bool readInstanceText(const std::string& text, std::vector<std::string>& files);

}  // namespace pfe
