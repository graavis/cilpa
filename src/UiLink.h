// Cilpa (alpha): the words the VST3 plug-in and the page exchange. Shared by the Windows and Linux windows.
#pragma once
#include "CilpaJson.h"
#include "WebWindow.h"
#include <charconv>
#include <cmath>

namespace cilpa {

inline std::string initScript() { PlainNumbers plain; return "cilpa.init(" + describeJson() + ");0"; }

inline std::string updateScript(UiHost& host) {
    UiState q; host.uiState(q);
    std::string j = "cilpa.update({\"p\":["; char b[32];
    auto num = [&](double v, bool comma) {
        if (!(v == v) || std::fabs(v) > 1e9) v = 0;
        if (comma) j += ','; j.append(b, std::to_chars(b, b + sizeof b, v, std::chars_format::general, 6).ptr);
    };
    auto quoted = [&](const std::string& s) {
        j += '"'; for (char c : s) { if (c == '"' || c == '\\') { j += '\\'; j += c; } else if (static_cast<unsigned char>(c) >= 32) j += c; } j += '"';
    };
    for (int i = 0; i < kNumParams; ++i) num(q.s.params[i], i);
    j += "],\"seg\":["; for (int i = 0; i < 4; ++i) num(q.s.seg[i], i);
    j += "],\"heads\":["; for (int i = 0; i < kVoices; ++i) num(q.s.heads[i], i);
    j += "],\"amps\":["; for (int i = 0; i < kVoices; ++i) num(q.s.amps[i], i);
    j += "],\"notes\":["; for (int i = 0; i < kVoices; ++i) num(q.s.notes[i], i);
    j += "],\"loop\":["; for (int i = 0; i < 3; ++i) num(q.s.loop[i], i);
    j += "],\"level\":"; num(q.s.level, false); j += ",\"bend\":"; num(q.s.bend, false); j += ",\"seconds\":"; num(q.s.seconds, false); j += ",\"preset\":"; num(q.preset, false);
    j += ",\"name\":"; quoted(q.name); j += ",\"ev\":[";
    for (int i = 0; i < q.s.numEvents; ++i) { auto& e = q.s.events[i]; j += i ? ",[" : "["; num(e.pos, false); num(e.size, true); num(e.ratio, true); num(e.pan, true); num(e.level, true); j += "]"; }
    return j + "]});0";
}

// A message from the page is four lines: kind, index, value, name. What is not about the sound
// ("ready", "focus", "update") is left to the window: this returns its kind, and "" for the rest.
#define CILPA_PAGE_MESSAGE "[m.t, m.i ?? m.n ?? -1, m.v ?? 0, m.name ?? \"\"].join(\"\\n\")"
inline std::string receive(const std::string& s, UiHost& host) {
    std::string f[4]; size_t at = 0;
    for (int i = 0; i < 4; ++i) { size_t e = i < 3 ? s.find('\n', at) : s.size(); if (e == std::string::npos) return {}; f[i] = s.substr(at, e - at); at = e + 1; }
    const std::string& t = f[0]; int i = -1; float v = 0;
    std::from_chars(f[1].data(), f[1].data() + f[1].size(), i); auto r = std::from_chars(f[2].data(), f[2].data() + f[2].size(), v);
    if (t == "ready" || t == "focus" || t == "update") return t;
    if (t == "name") { if (!f[3].empty() && f[3].size() <= 120) host.uiName(f[3]); return {}; }
    if (i < 0) return {};
    if (t == "note") { if (i < 128 && v >= 0 && v < 128) host.uiNote(i, int(v)); return {}; }
    if (t == "preset") { if (i < kNumPresets) host.uiPreset(i); return {}; }
    if (i >= kNumParams) return {};
    if (t == "begin") host.uiBegin(i); else if (t == "end") host.uiEnd(i); else if (t == "set" && r.ec == std::errc() && std::isfinite(v)) host.uiSet(i, v);
    return {};
}

} // namespace cilpa
