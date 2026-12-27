// Cilpa (alpha): the recorded tapes. Each one is performed by a small physical or
// additive model when the plug-in loads, then kept in memory for the grains to cut.
// All of them loop without a seam and are tuned to middle C.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace cilpa {

constexpr int kNumSources = 13;            // 0 is the calculator, which is computed live
constexpr int kSrcRate = 48000, kSrcLen = 1 << 18, kSrcMips = 4;   // 5.46 s; each mip is an octave darker and half as long
constexpr double kSrcRoot = 261.6255653;

class Sources {
public:
    static const Sources& get() { static const Sources s; return s; }
    const float* data(int src, int mip) const { return mips_[src][mip].data(); }

private:
    using Buf = std::vector<float>;
    static constexpr int F = 24000, N = kSrcLen + F;   // rendered with a tail that is folded into the start
    static constexpr float T = 6.2831853f;
    Buf mips_[kNumSources][kSrcMips];

    struct R { uint32_t s; float u() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return float(s >> 8) / 16777216.f; } float b() { return 2 * u() - 1; } };
    struct Reson { // two-pole resonator, unity-ish peak
        float a1 = 0, a2 = 0, g = 0, y1 = 0, y2 = 0;
        void tune(float f, float bw) { float r = std::exp(-3.14159f * bw / kSrcRate); a1 = 2 * r * std::cos(T * f / kSrcRate); a2 = -r * r; g = (1 - r) * std::sqrt(1 - 2 * r * std::cos(2 * T * f / kSrcRate) + r * r); }
        float operator()(float x) { float y = g * x + a1 * y1 + a2 * y2; y2 = y1; y1 = y; return y; }
    };
    static float sn(double ph) { static const std::vector<float> t = [] { std::vector<float> v(4097); for (int i = 0; i <= 4096; ++i) v[size_t(i)] = std::sin(T * i / 4096); return v; }();
        ph -= std::floor(ph); float x = float(ph * 4096); int i = int(x); return t[size_t(i)] + (t[size_t(i) + 1] - t[size_t(i)]) * (x - i); }

    static void partial(Buf& b, int at, double f, float amp, float decay, float attack = .002f) {
        double ph = 0; float e = amp, k = std::exp(-1 / (decay * kSrcRate)); int a = std::max(1, int(attack * kSrcRate));
        for (int i = at; i < N && e > 1e-5f; ++i, e *= k) { b[size_t(i)] += e * sn(ph) * std::min(1.f, float(i - at) / a); ph += f / kSrcRate; }
    }
    static void pluck(Buf& b, int at, double f, float amp, float bright, float sustain, R& r) { // Karplus-Strong
        int n = int(kSrcRate / f); float frac = float(kSrcRate / f - n), lp = 0, last = 0; std::vector<float> d(size_t(n) + 1);
        for (auto& x : d) { lp += (r.b() - lp) * bright; x = lp; }
        int w = 0; float prev = 0;
        for (int i = at; i < N; ++i) {
            float x = d[size_t(w)], y = (x + prev) * .5f * sustain; prev = x;
            float o = last + (y - last) * (1 - frac * .5f); last = y; d[size_t(w)] = o; if (++w > n) w = 0;
            b[size_t(i)] += amp * x;
        }
    }
    static void vowel(Reson* f, float* cur, int v, float amt) { // i-th vowel, slid towards
        static const float t[6][3] = {{800, 1150, 2900}, {450, 800, 2830}, {325, 700, 2700}, {400, 1700, 2600}, {270, 2140, 2950}, {600, 1040, 2250}};
        for (int i = 0; i < 3; ++i) { if (amt >= 1) cur[i] = t[v][i]; else cur[i] += (t[v][i] - cur[i]) * amt; f[i].tune(cur[i], 80 + 40.f * i); }
    }

    static void perform(int src, Buf& b) {
        R r{uint32_t(src) * 7919u + 12345u}; const double C = kSrcRoot; const int S = kSrcRate;
        switch (src) {
        case 1: { // Choir: five throats, vowels drifting ah - oh - oo
            static const float fa[4][3] = {{800, 1150, 2900}, {450, 800, 2830}, {325, 700, 2700}, {600, 1040, 2250}};
            const int H = 22; std::vector<float> w(size_t(H) + 1);
            for (int v = 0; v < 5; ++v) {
                double ph = r.u(); float det = 1 + r.b() * .006f, vr = 4.6f + r.u(), vp = r.u(), of = r.u();
                double mul = v == 4 ? .5 : 1;
                for (int i = 0; i < N; ++i) {
                    if (i % 512 == 0) { float x = std::fmod(float(i) / kSrcLen * 4 + of, 4.f); int k = int(x); float m = x - k; m = m * m * (3 - 2 * m);
                        for (int h = 1; h <= H; ++h) { float f = float(C * mul * h), a = 0; for (int j = 0; j < 3; ++j) { float c = fa[k][j] + (fa[(k + 1) & 3][j] - fa[k][j]) * m, q = (f - c) / (90 + 45.f * j); a += (j == 0 ? 1.f : j == 1 ? .6f : .22f) / (1 + q * q); } w[size_t(h)] = (a + .03f) / std::pow(float(h), .35f); } }
                    double t = double(i) / S; ph += C * mul * det * (1 + .006 * sn(t * vr + vp)) / S; if (ph > 4096) ph -= 4096;
                    float s = 0; for (int h = 1; h <= H; ++h) s += w[size_t(h)] * sn(ph * h); b[size_t(i)] += s * (.8f + .2f * sn(t * .37 + of));
                }
            } break; }
        case 2: { // Zither: strummed
            const double st[] = {.5, .75, 1, 1.5, 2, 3}; int at = 0;
            for (int k = 0; k < 13; ++k) { bool down = k % 2 == 0; int n = 3 + int(r.u() * 4); for (int j = 0; j < n; ++j) pluck(b, std::min(N - 1, at + int(j * S * .021)), C * st[(down ? j : 5 - j)], .5f + .3f * r.u(), .55f, .9975f, r); at += int(S * (k % 3 == 2 ? .62 : .41)); } break; }
        case 3: { // Music box: wound twice, some teeth missing
            const double seq[] = {2, 3, 4, 2, 0, 3, 2, 6, 4, 0, 3, 2, 1, 2, 4, 3, 6, 0, 2, 3}; int at = 0;
            for (double q : seq) { if (q > 0) { double f = C * q; float a = .5f + .3f * r.u(); partial(b, at, f, a, .9f); partial(b, at, f * 2.756, a * .4f, .28f); partial(b, at, f * 5.404, a * .22f, .09f); for (int i = 0; i < 300 && at + i < N; ++i) b[size_t(at + i)] += r.b() * .12f * (1 - i / 300.f); } at += int(S * (.27 + .03 * r.u())); } break; }
        case 4: { // Glass: rims of three wine glasses
            const double g[3] = {1, 1.5, 2}; for (int k = 0; k < 3; ++k) { const double m[4] = {1, 2.32, 4.25, 6.63}; for (int j = 0; j < 4; ++j) { double ph = r.u(); float rt = .3f + r.u() * .5f, p0 = r.u(); for (int i = 0; i < N; ++i) { double t = double(i) / S; float sw = .5f + .5f * sn(t * rt + p0); b[size_t(i)] += sw * sw / (1 + 2.6f * j) * (k ? .55f : 1) * sn(ph) * (1 + .12f * sn(t * 5.7)); ph += C * g[k] * m[j] * (1 + .0015 * sn(t * .8 + k)) / S; } } }
            Reson q; q.tune(float(C * 4), 60); for (int i = 0; i < N; ++i) b[size_t(i)] += q(r.b()) * 1.4f; break; }
        case 5: { // Felt piano: practised quietly at night
            const double st[] = {1, 1.5, 2, .5, 1.5, 3, 1}; int at = 0;
            for (double q : st) { double f = C * q; for (int u = 0; u < 2; ++u) for (int h = 1; h <= 12 && f * h < 9000; ++h) partial(b, at, f * h * std::sqrt(1 + .0004 * h * h) * (u ? 1.0011 : 1), .5f / std::pow(float(h), 1.55f), 1.5f / (1 + .35f * h), .006f);
                Reson th; th.tune(110, 70); for (int i = 0; i < 5000 && at + i < N; ++i) b[size_t(at + i)] += th(r.b()) * 1.3f * std::exp(-i / 900.f); at += int(S * .82); } break; }
        case 6: { // Reed organ: leaking bellows
            for (double q : {.5, 1., 1.003, 1.5, 2.004}) { double ph = r.u(); float p0 = r.u(); for (int i = 0; i < N; ++i) { double t = double(i) / S; float s = 0; for (int h = 1; h <= 14; ++h) s += sn(ph * h) / (h + .5f) * ((h % 2) ? 1.f : .55f); b[size_t(i)] += s * (.82f + .18f * sn(t * .55 + p0)) * .5f; ph += C * q * (1 + .0012 * sn(t * .9 + p0)) / S; } }
            float lp = 0; for (int i = 0; i < N; ++i) { lp += (r.b() - lp) * .12f; b[size_t(i)] += lp * .12f; } break; }
        case 7: { // Bell: heard across a lake
            const float m[] = {.5f, 1, 1.189f, 1.5f, 2, 2.51f, 2.66f, 3.01f, 4.17f, 5.43f}, a[] = {.7f, 1, .75f, .4f, .8f, .3f, .3f, .28f, .22f, .15f}, d[] = {5, 3.4f, 2.6f, 2, 1.7f, 1.1f, 1, .8f, .5f, .35f};
            for (int s = 0; s < 3; ++s) for (int k = 0; k < 10; ++k) for (int u = 0; u < 2; ++u) partial(b, int(s * S * 1.9), C * m[k] * (u ? 1.0016 : 1), a[k] * (s == 1 ? .6f : 1) * .5f, d[k], .003f); break; }
        case 8: { // Shortwave: between two stations
            Reson v[3]; double p1 = 0, p2 = 0, p3 = 0;
            for (int i = 0; i < N; ++i) { double t = double(i) / S; if (i % 256 == 0) for (int k = 0; k < 3; ++k) v[k].tune(500 + 900.f * k + 420 * sn(t * (.23 + .1 * k) + .3 * k), 220);
                float n = r.b(), x = 0; for (auto& q : v) x += q(n) * 1.8f;
                p1 += C * (2 + 1.4 * sn(t * .31) * sn(t * .13 + .2)) / S; p2 += C * 3 / S; p3 += C / S; bool key = (int(t * 9) * 2654435761u >> 29) > 3;
                b[size_t(i)] = x * (.6f + .4f * sn(t * 1.7)) + .32f * sn(p1) * (.5f + .5f * sn(t * .4)) + (key ? .4f * sn(p2) : 0) + .3f * sn(p3 + .3 * sn(p3 * 3)) * (.5f + .5f * sn(t * 6.1)); } break; }
        case 9: { // Rain: on a tin roof
            float lp = 0; for (int i = 0; i < N; ++i) { float n = r.b(); lp += (n - lp) * .25f; b[size_t(i)] += (n - lp) * .07f; }
            const double sc[] = {1, 1.5, 2, 3, 4, 6, 8}; for (int k = 0; k < 420; ++k) partial(b, int(r.u() * (N - 100)), C * sc[int(r.u() * 7)] * (1 + r.b() * .02), .1f + .5f * r.u() * r.u(), .012f + .05f * r.u() * r.u(), .0005f); break; }
        case 10: { // Whale: a long way down
            for (int c = 0; c < 5; ++c) { double ph = 0; int at = int(c * S * 1.12), len = int(S * (1.3 + r.u())); double f0 = C * (c % 2 ? .75 : .5), up = .3 + r.u() * 1.2;
                for (int i = 0; i < len && at + i < N; ++i) { float x = float(i) / len, e = std::sin(3.14159f * x); double f = f0 * (1 + up * std::pow(std::sin(3.14159 * x * .8), 3) + .015 * sn(i * 7. / S)); ph += f / S; b[size_t(at + i)] += e * e * (sn(ph + .25 * sn(ph * 2)) + .35f * sn(ph * 3) * x + .2f * sn(ph * 5) * x * x); } } break; }
        case 11: { // Numbers: a voice counting in no language
            Reson v[3], hs; float cur[3]; double ph = 0; vowel(v, cur, 0, 1); hs.tune(5200, 1800); int syl = 0, left = 0, len = 1, con = 0; float pitch = 1, pt = 1;
            for (int i = 0; i < N; ++i) { if (left-- <= 0) { ++syl; len = left = int(S * (.17 + .17 * r.u())); if (syl % 4 == 0) left = len = int(S * .42); con = int(r.u() * 3); static const float ps[] = {1, 1.122f, .891f, 1, 1.189f}; pt = ps[int(r.u() * 5)]; }
                float x = 1 - float(left) / len; if (i % 64 == 0) vowel(v, cur, (syl * 5 + int(x * 1.6f)) % 6, .05f); pitch += (pt - pitch) * .0004f;
                ph += C * .5 * pitch * (1 + .008 * sn(i * 5.5 / S)) / S; ph -= std::floor(ph); float g = float(ph) < .4f ? float(ph) * 5 - 1 : -.6f * float(1 - ph);
                float e = std::min(1.f, x * 9) * std::min(1.f, (1 - x) * 5), o = 0; if (syl % 4 == 3) e *= .25f; g = g * e + r.b() * .03f; for (int k = 0; k < 3; ++k) o += v[k](g) * (k ? 2.2f : 3);
                b[size_t(i)] = o + (con == 1 && x < .22f ? hs(r.b()) * 1.5f * (1 - x / .22f) : hs(0)); } break; }
        case 12: { // Dust: a drum machine with sand in it
            const char* k = "x..x..x...x.x...x.x...x...x.x..x", *s = "....x.......x..x....x..x....x.xx", *h = "x.xxx.x.xxx.xxx.x.xxx.xxx.x.xxxx"; const int st = kSrcLen / 32;
            for (int j = 0; j < 32; ++j) { int at = j * st + ((j & 1) ? st / 7 : 0);
                if (k[j] == 'x') { double ph = 0; for (int i = 0; i < 9000 && at + i < N; ++i) { ph += (C * .25 + 190 * std::exp(-i / 500.)) / S; b[size_t(at + i)] += 1.1f * sn(ph) * std::exp(-i / 2600.f); } }
                if (s[j] == 'x') { double ph = 0; float lp = 0; for (int i = 0; i < 7000 && at + i < N; ++i) { ph += C * .75 / S; float n = r.b(); lp += (n - lp) * .5f; b[size_t(at + i)] += (.7f * lp + .4f * sn(ph) * std::exp(-i / 700.f)) * std::exp(-i / 1900.f); } }
                if (h[j] == 'x') { float lp = 0; int d = j % 8 == 6 ? 2600 : 600; for (int i = 0; i < 5000 && at + i < N; ++i) { float n = r.b(); lp += (n - lp) * .5f; b[size_t(at + i)] += (n - lp) * .4f * std::exp(-float(i) / d); } } }
            float held = 0; for (int i = 0; i < N; ++i) { if (i % 3 == 0) held = std::round(b[size_t(i)] * 24) / 24; b[size_t(i)] = held; } break; }
        }
    }

    void finish(int src, Buf& b) {
        Buf m(static_cast<size_t>(kSrcLen));
        for (int i = 0; i < kSrcLen; ++i) { m[size_t(i)] = b[size_t(i)]; if (i < F) { float x = float(i) / F * 1.5707963f; m[size_t(i)] = b[size_t(i)] * std::sin(x) + b[size_t(kSrcLen + i)] * std::cos(x); } }
        double dc = 0, p = 0; for (float x : m) dc += x; dc /= kSrcLen; for (float& x : m) { x -= float(dc); p += x * x; }
        float g = .26f / float(std::sqrt(p / kSrcLen)); for (float& x : m) { x *= g; x = x / std::sqrt(1 + .25f * x * x); }
        for (int k = 0; k < kSrcMips; ++k) {
            Buf& o = mips_[src][k]; o = m; o.push_back(o[0]); if (k == kSrcMips - 1) break;
            static const float q[4] = {.3115f, -.0935f, .0427f, -.0187f}; // half-band low pass, side taps at odd distances
            Buf d(m.size() / 2); const size_t mask = m.size() - 1;
            for (size_t i = 0; i < d.size(); ++i) { size_t c = i * 2; float y = .5f * m[c]; for (int t = 0; t < 4; ++t) { size_t o1 = size_t(2 * t + 1); y += q[t] * (m[(c + o1) & mask] + m[(c - o1) & mask]); } d[i] = y; }
            m.swap(d);
        }
    }

    Sources() {
        sn(0); std::vector<std::thread> pool; // four at a time keeps loading short without flooding the machine
        for (int w = 0; w < 4; ++w) pool.emplace_back([this, w] { for (int s = 1 + w; s < kNumSources; s += 4) { Buf b(static_cast<size_t>(N)); perform(s, b); finish(s, b); } });
        for (auto& t : pool) t.join();
    }
};

} // namespace cilpa
