// Prints the interface description, and frames of live state, for the browser preview.
#include "../src/CilpaJson.h"
#include "../src/CilpaEngine.h"
using namespace cilpa;
int main(int argc, char** argv) {
    int pre = argc > 1 ? atoi(argv[1]) : 0;
    printf("{\"desc\":%s,\"frames\":[", describeJson().c_str());
    std::unique_ptr<Engine> e(new Engine); float v[kNumParams]; loadPreset(pre, v);
    for (int i = 0; i < kNumParams; ++i) e->set(i, v[i]);
    for (int n : {45, 57, 64, 71}) e->midi(0x90, uint8_t(n), 100);
    std::vector<float> b(1600); Snapshot s;
    for (int f = 0; f < 60; ++f) {
        e->render(&b[0], &b[0] + 0, 1600); e->snapshot(s);
        printf("%s{\"preset\":%d,\"p\":[", f ? "," : "", pre);
        for (int i = 0; i < kNumParams; ++i) printf("%s%g", i ? "," : "", s.params[i]);
        printf("],\"seg\":[%g,%g,%g,1],\"heads\":[", s.seg[0], s.seg[1], s.seg[2]);
        for (int i = 0; i < kVoices; ++i) printf("%s%g", i ? "," : "", s.heads[i]);
        printf("],\"amps\":["); for (int i = 0; i < kVoices; ++i) printf("%s%g", i ? "," : "", s.amps[i]);
        printf("],\"notes\":["); for (int i = 0; i < kVoices; ++i) printf("%s%d", i ? "," : "", s.notes[i]);
        printf("],\"loop\":[%g,%g,%g", s.loop[0], s.loop[1], s.loop[2]); printf("],\"level\":%g,\"bend\":%g,\"seconds\":%g,\"ev\":[", s.level, s.bend, s.seconds);
        for (int i = 0; i < s.numEvents; ++i) printf("%s[%g,%g,%g,%g,%g]", i ? "," : "", s.events[i].pos, s.events[i].size, s.events[i].ratio, s.events[i].pan, s.events[i].level);
        printf("]}");
    }
    printf("]}\n");
}
