// Cilpa (alpha): describes the parameters and presets to the interface as JSON.
#pragma once
#include "CilpaEngine.h"
#include "Version.h"
#include <string>

namespace cilpa {
inline std::string describeJson() {
    std::string s = "{\"version\":\"" CILPA_VERSION "\",\"params\":["; char b[256];
    for (int i = 0; i < kNumParams; ++i) {
        const ParamDef& d = kParams[i];
        snprintf(b, sizeof b, "%s{\"key\":\"%s\",\"name\":\"%s\",\"min\":%g,\"max\":%g,\"def\":%g,\"unit\":%d,\"log\":%d,\"choices\":[",
                 i ? "," : "", d.key, d.name, d.min, d.max, d.def, int(d.unit), int(d.log));
        s += b;
        for (int c = 0; d.choices && d.choices[c]; ++c) { s += c ? ",\"" : "\""; s += d.choices[c]; s += "\""; }
        s += "]}";
    }
    s += "],\"presets\":[";
    for (int i = 0; i < kNumPresets; ++i) {
        snprintf(b, sizeof b, "%s{\"group\":%d,\"title\":\"%s\",\"line\":\"%s\"}", i ? "," : "", int(kPresets[i].group), kPresets[i].title, kPresets[i].line);
        s += b;
    }
    s += "],\"groups\":["; for (int i = 0; i < kNumGroups; ++i) { s += i ? ",\"" : "\""; s += kGroupNames[i]; s += "\""; }
    // pictures: each recorded tape as 480 peaks, each calculator tone as 64 steps
    s += "],\"peaks\":[[]";
    for (int k = 1; k < kNumSources; ++k) {
        const float* d = Sources::get().data(k, 0); const int w = kSrcLen / 480;
        for (int i = 0; i < 480; ++i) { float m = 0; for (int j = 0; j < w; ++j) m = std::max(m, std::fabs(d[i * w + j])); snprintf(b, sizeof b, "%s%.3f", i ? "," : ",[", m); s += b; }
        s += "]";
    }
    s += "],\"tones\":[";
    for (int k = 0; k < 10; ++k) {
        for (int i = 0; i < 64; ++i) { snprintf(b, sizeof b, "%s%.2f", i ? "," : (k ? ",[" : "["), Waves::step(k, i)); s += b; }
        s += "]";
    }
    return s + "]}";
}
} // namespace cilpa
