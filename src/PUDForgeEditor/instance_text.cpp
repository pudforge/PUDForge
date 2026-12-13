#include "instance_text.h"

namespace pfe {

namespace {
// (the first line: a text from something else that found the pipe opens nothing)
const char kHead[] = "PUDForge open 1";
}  // namespace

std::string instanceText(const std::vector<std::string>& files) {
    std::string t = std::string(kHead) + "\n";
    for (const std::string& f : files)
        if (!f.empty() && f.find('\n') == std::string::npos) t += f + "\n";
    return t;
}

bool readInstanceText(const std::string& text, std::vector<std::string>& files) {
    files.clear();
    const size_t first = text.find('\n');
    std::string head = text.substr(0, first);
    if (!head.empty() && head.back() == '\r') head.pop_back();
    if (head != kHead) return false;
    if (first == std::string::npos) return true;
    for (size_t a = first + 1, b; a < text.size(); a = b + 1) {
        b = text.find('\n', a);
        if (b == std::string::npos) b = text.size();
        std::string line = text.substr(a, b - a);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty()) files.push_back(line);
    }
    return true;
}

}  // namespace pfe
