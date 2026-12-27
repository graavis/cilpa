// Offline test: renders each factory preset to a wav and checks the output.
#include "../src/CilpaEngine.h"
#include <chrono>
#include <cstdlib>
using namespace cilpa;
static void wav(const char* path, const std::vector<float>& L, const std::vector<float>& R, int sr) {
    FILE* f = fopen(path, "wb"); uint32_t n = uint32_t(L.size()) * 4, v; uint16_t s;
    fwrite("RIFF", 1, 4, f); v = 36 + n; fwrite(&v, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); v = 16; fwrite(&v, 4, 1, f);
    s = 1; fwrite(&s, 2, 1, f); s = 2; fwrite(&s, 2, 1, f); v = uint32_t(sr); fwrite(&v, 4, 1, f); v *= 4; fwrite(&v, 4, 1, f);
    s = 4; fwrite(&s, 2, 1, f); s = 16; fwrite(&s, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&n, 4, 1, f);
    for (size_t i = 0; i < L.size(); ++i) { int16_t a = int16_t(L[i] * 32767), b = int16_t(R[i] * 32767); fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f); }
    fclose(f);
}
int main(int argc, char** argv) {
    const char* dir = argc > 1 ? argv[1] : "."; const int sr = argc > 2 ? atoi(argv[2]) : 48000;
    bool ok = true;
    struct Ev { float t; int note; bool on; };
    // a slow four-chord figure with a melody, 14 s and a tail
    std::vector<Ev> chord, bass;
    const int ch[4][4] = {{57, 64, 67, 72}, {53, 60, 64, 69}, {60, 64, 67, 71}, {55, 59, 62, 69}};
    for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) { chord.push_back({c * 3.f + k * .25f, ch[c][k], true}); chord.push_back({c * 3.f + 2.7f, ch[c][k], false}); }
    for (int c = 0; c < 4; ++c) { bass.push_back({c * 3.f, ch[c][0] - 24, true}); bass.push_back({c * 3.f + 1.4f, ch[c][0] - 24, false}); bass.push_back({c * 3.f + 1.5f, ch[c][1] - 24, true}); bass.push_back({c * 3.f + 2.8f, ch[c][1] - 24, false}); }
    const int first = argc > 3 ? atoi(argv[3]) : 0, every = argc > 4 ? atoi(argv[4]) : 1;   // split the work over several processes
    for (int i = first; i < kNumPresets; i += every) {
        std::unique_ptr<Engine> e(new Engine); float v[kNumParams]; loadPreset(i, v);
        for (int k = 0; k < kNumParams; ++k) e->set(k, v[k]);
        e->prepare(sr); e->setTempo(92);
        auto evs = kPresets[i].group == G_BASS ? bass : chord;
        std::vector<float> L(size_t(sr) * 17), R(L.size());
        auto t0 = std::chrono::steady_clock::now();
        const int bs = 256;
        for (size_t p = 0; p < L.size(); p += bs) {
            for (auto& q : evs) if (q.t * sr >= p && q.t * sr < p + bs) e->midi(q.on ? 0x90 : 0x80, uint8_t(q.note), 92);
            e->render(&L[p], &R[p], int(std::min<size_t>(bs, L.size() - p)));
        }
        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        float peak = 0; double ms = 0, end = 0, corr = 0, dc = 0; size_t clip = 0; bool bad = false;
        for (size_t p = 0; p < L.size(); ++p) { float a = L[p], b = R[p]; if (!(a == a) || !(b == b)) bad = true; peak = std::max(peak, std::max(std::fabs(a), std::fabs(b)));
            if (p < size_t(sr) * 12) ms += a * a + b * b, corr += a * b; dc += a; if (std::fabs(a) > .7f) ++clip; if (p > L.size() - size_t(sr) / 4) end += a * a; }
        double rms = 10 * std::log10(ms / (sr * 24.) + 1e-12);
        printf("%-28s peak %.2f  rms %6.1f dB  corr %+.2f  limited %.2f%%  tail %6.1f dB  dc %.4f  cpu %.1f%%%s\n", kPresets[i].title, peak, rms, 2 * corr / ms, 100. * clip / L.size(), 10 * std::log10(end / (sr / 4) + 1e-12), dc / L.size(), 100 * el / 17, bad ? "  NaN" : "");
        ok = ok && !bad && peak > .05f && peak < 1.f;
        char path[512]; snprintf(path, sizeof path, "%s/%02d.wav", dir, i + 1); wav(path, L, R, sr);
    }
    return ok ? 0 : 1;
}
