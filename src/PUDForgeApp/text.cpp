#include "text.h"

#include <cstdarg>
#include <cwchar>
#include <vector>

namespace pfapp {

std::wstring format(const wchar_t* fmt, ...) {
    std::vector<wchar_t> buf(256);
    for (;;) {
        va_list ap;
        va_start(ap, fmt);
        const int n = std::vswprintf(buf.data(), buf.size(), fmt, ap);
        va_end(ap);
        if (n >= 0 && size_t(n) < buf.size()) return std::wstring(buf.data(), size_t(n));
        if (buf.size() > 65536) return fmt;
        buf.resize(buf.size() * 4);
    }
}

std::wstring plural(int n, const wchar_t* one, const wchar_t* many) { return format(L"%d %ls", n, n == 1 ? one : many); }

}  // namespace pfapp
