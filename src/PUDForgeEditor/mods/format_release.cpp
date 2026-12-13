#include "mods/format_release.h"

#include <array>

#include "version.h"

namespace pfe::mods {
namespace {

using Release = std::array<long long, 3>;

// .NET's Version.TryParse on what is left before '-', '+' or ' ': two to four dot-separated numbers; the revision is
// dropped and a missing build is 0.
Release parse(std::string_view text) {
    size_t a = 0, b = text.size();
    auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; };
    while (a < b && space(text[a])) ++a;
    while (b > a && space(text[b - 1])) --b;
    std::string_view core = text.substr(a, b - a);
    const size_t cut = core.find_first_of("-+ ");
    if (cut != std::string_view::npos) core = core.substr(0, cut);

    long long parts[4] = {0, 0, -1, -1};
    int count = 0;
    size_t at = 0;
    while (true) {
        const size_t dot = core.find('.', at);
        const std::string_view piece = core.substr(at, dot == std::string_view::npos ? std::string_view::npos : dot - at);
        if (piece.empty() || count == 4) return {0, 0, 0};
        long long value = 0;
        for (char c : piece) {
            if (c < '0' || c > '9') return {0, 0, 0};
            value = value * 10 + (c - '0');
            if (value > 2147483647) return {0, 0, 0};
        }
        parts[count++] = value;
        if (dot == std::string_view::npos) break;
        at = dot + 1;
    }
    if (count < 2) return {0, 0, 0};
    return {parts[0], parts[1], parts[2] < 0 ? 0 : parts[2]};
}

}  // namespace

int compareRelease(std::string_view a, std::string_view b) {
    const Release x = parse(a), y = parse(b);
    return x < y ? -1 : x > y ? 1 : 0;
}

std::string writtenBy() { return std::string("PUDForge ") + PF_APP_VERSION_STR; }

}  // namespace pfe::mods
