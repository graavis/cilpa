// Cilpa (alpha): numbers to text and back, always with a decimal point, whatever language the music app uses.
// Older macOS versions lack std::to_chars and std::from_chars for fractions, so there the C library does it.
#pragma once
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef __APPLE__
#include <xlocale.h>
#endif

namespace cilpa {

// Six digits are plenty for the window. Returns the end of what was written.
inline char* writeNumber(char* b, char* e, double v) {
#ifdef __APPLE__
    return b + snprintf_l(b, size_t(e - b), nullptr, "%.6g", v);
#else
    return std::to_chars(b, e, v, std::chars_format::general, 6).ptr;
#endif
}

// As few digits as give exactly the same value back.
inline std::string exactNumber(float v) {
    char b[32];
#ifdef __APPLE__
    for (int digits = 6;; ++digits) { snprintf_l(b, sizeof b, nullptr, "%.*g", digits, double(v)); if (digits == 9 || strtof_l(b, nullptr, nullptr) == v) return b; }
#else
    return std::string(b, std::to_chars(b, b + sizeof b, v).ptr);
#endif
}

// Reads a number that ends at "end", which must point at a closing zero. Returns where it stopped, or null if there was no number.
inline const char* readNumber(const char* s, const char* end, float& v) {
#ifdef __APPLE__
    char* at; const float x = strtof_l(s, &at, nullptr); if (at == s || at > end) return nullptr; v = x; return at;
#else
    auto r = std::from_chars(s, end, v); return r.ec == std::errc() ? r.ptr : nullptr;
#endif
}
inline const char* readNumber(const char* s, const char* end, double& v) {
#ifdef __APPLE__
    char* at; const double x = strtod_l(s, &at, nullptr); if (at == s || at > end) return nullptr; v = x; return at;
#else
    auto r = std::from_chars(s, end, v); return r.ec == std::errc() ? r.ptr : nullptr;
#endif
}

} // namespace cilpa
