// Cilpa (alpha): the sound engine. Plain C++17 with no dependencies.
//
// Each note owns a "tape": a short performance of a stepped, pocket-calculator
// style waveform, shaped by the eight digits. The tape is never stored. A grain
// computes the piece of tape under it, so every digit can move while notes sound.
#pragma once
#include "CilpaParams.h"
#include "CilpaSources.h"
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace cilpa {

constexpr float kPi = 3.14159265358979f;
constexpr int kTableBits = 11, kTableSize = 1 << kTableBits, kMips = 10; // mip k holds 512 >> k harmonics
constexpr int kVoices = 10, kGrainsPerVoice = 40, kBlock = 16;

struct Rng {
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return float(next() >> 8) * (1.0f / 16777216.0f); }   // 0..1
    float bi() { return uni() * 2.0f - 1.0f; }                          // -1..1
    float tri() { return uni() - uni(); }                               // -1..1, centre weighted
};

inline float semis(float s) { return std::exp2(s / 12.0f); }
inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
inline float softclip(float x) { // Pade tanh, exact at the ends
    if (x > 3) return 1;
    if (x < -3) return -1;
    float x2 = x * x; return x * (27 + x2) / (27 + 9 * x2);
}

// ---------------------------------------------------------------- waveforms
struct Waves {
    std::vector<float> data;
    float raise[1025];
    const float* table(int tone, int variant, int mip) const {
        return &data[size_t((tone * 2 + variant) * kMips + mip) * (kTableSize + 1)];
    }
    static const Waves& get() { static const Waves w; return w; }
    static float pulse(float x, float width) { x -= std::floor(x); return x < width ? 1.f : -1.f; }
    static float step(int tone, int i) {
        float x = (i + 0.5f) / 64.0f;
        switch (tone) {
            case 0: return pulse(x, .25f) + .5f * pulse(2 * x, .25f);
            case 1: return .6f * pulse(x, .5f) + .45f * pulse(2 * x, .5f) + .3f * pulse(4 * x, .25f);
            case 2: return std::floor((1 - x) * 8) / 3.5f - 1 + .15f * pulse(8 * x, .5f);
            case 3: return std::floor((1 - std::fabs(2 * x - 1)) * 4) / 1.5f - 1;
            case 4: return pulse(x, .125f) + .3f * pulse(x + .5f, .25f);
            case 5: return pulse(x, .1875f) - .55f * pulse(3 * x, .5f);
            case 6: return pulse(x, .3125f) + .7f * pulse(x + .125f, .0625f) - .3f * pulse(3 * x, .33f);
            case 7: return pulse(x, .0625f) + .6f * pulse(7 * x, .5f);
            case 8: return pulse(x, .5f) * pulse(3 * x, .5f) + .4f * pulse(5 * x, .25f);
            default: { uint32_t h = uint32_t(i / 2) * 2654435761u; h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
                       return float(h & 7) / 3.5f - 1; }
        }
    }
private:
    Waves() : data(size_t(10 * 2 * kMips) * (kTableSize + 1)) {
        for (int i = 0; i <= 1024; ++i) raise[i] = 0.5f - 0.5f * std::cos(kPi * i / 1024.0f);
        std::vector<float> sine(kTableSize);
        for (int i = 0; i < kTableSize; ++i) sine[i] = std::sin(2 * kPi * i / kTableSize);
        // harmonic where the roll-off starts, for the struck and the settled version of each tone
        const float corner[10][2] = {{14, 3}, {20, 7}, {16, 8}, {5, 3}, {18, 4}, {12, 4}, {11, 7}, {30, 9}, {24, 8}, {40, 14}};
        for (int tone = 0; tone < 10; ++tone) for (int var = 0; var < 2; ++var) {
            float re[64], im[64];
            for (int h = 0; h < 64; ++h) {
                re[h] = im[h] = 0;
                for (int i = 0; i < 64; ++i) {
                    float a = 2 * kPi * h * (i + .5f) / 64, s = step(tone, i);
                    re[h] += s * std::cos(a) / 32; im[h] += s * std::sin(a) / 32;
                }
            }
            std::vector<float> acc(kTableSize, 0.f);
            int done = 0; float power = 0;
            for (int m = kMips - 1; m >= 0; --m) {
                int top = 512 >> m;
                for (int h = done + 1; h <= top; ++h) {
                    float x = kPi * h / 64, sinc = std::sin(x) / x;       // the staircase itself
                    if ((h / 64) & 1) sinc = -sinc;                       // half-step sampling offset
                    float r = h / corner[tone][var], g = sinc / std::sqrt(1 + r * r * r);
                    float a = re[h & 63] * g, b = im[h & 63] * g;
                    power += .5f * (a * a + b * b);
                    if (a * a + b * b < 1e-12f) continue;
                    for (int i = 0; i < kTableSize; ++i) {
                        int k = (h * i) & (kTableSize - 1);
                        acc[i] += a * sine[(k + kTableSize / 4) & (kTableSize - 1)] + b * sine[k];
                    }
                }
                done = top;
                float* t = &data[size_t((tone * 2 + var) * kMips + m) * (kTableSize + 1)];
                std::copy(acc.begin(), acc.end(), t); t[kTableSize] = t[0];
            }
            float g = .3f / std::sqrt(power);
            float* t = &data[size_t((tone * 2 + var) * kMips) * (kTableSize + 1)];
            for (int i = 0; i < kMips * (kTableSize + 1); ++i) t[i] *= g;
        }
    }
};

// ---------------------------------------------------------------- the tape made by the eight digits
struct Tape {
    float a, d, s, st, r, len, vib, trem;
    float breath, chiff, settle;
    void set(const float* p) {
        a = .003f * std::pow(1.95f, p[P_ATTACK]);            // 3 ms .. 1.2 s
        d = .05f * std::pow(1.6f, p[P_DECAY]);               // 50 ms .. 3.4 s
        s = p[P_SUSTAIN] / 9;
        st = .06f * std::pow(1.65f, p[P_SUSTIME]);           // 60 ms .. 5.4 s
        r = .05f * std::pow(1.62f, p[P_RELEASE]);            // 50 ms .. 3.8 s
        len = a + d + st + r;
        vib = p[P_VIBRATO] * 7; trem = p[P_TREMOLO] * .1f;
        static const float br[10] = {.0f, .01f, .03f, .09f, 0, .01f, .04f, 0, .03f, .12f};
        static const float ch[10] = {.5f, .15f, .2f, .5f, .8f, .8f, .25f, .4f, .5f, .6f};
        int t = int(p[P_TONE]); breath = br[t]; chiff = ch[t];
        settle = .25f * d + .06f;
    }
    float env(float t) const {
        if (t <= 0) return 0;
        if (t < a) return t / a;
        t -= a; if (t < d) { float x = 1 - t / d; return s + (1 - s) * x * x; }
        t -= d; if (t < st) return s * (1 - .35f * t / st);
        t -= st; if (t < r) { float x = 1 - t / r; return s * .65f * x * x; }
        return 0;
    }
    float tremolo(float t) const { // a rounded square, like a relay with soft contacts
        if (trem <= 0) return 1;
        return 1 - trem * (.5f + .5f * softclip(3 * std::sin(2 * kPi * 6.3f * t)));
    }
    float vibratoCents(float t) const {
        return vib <= 0 ? 0 : vib * clamp01(t * 3 - .3f) * std::sin(2 * kPi * 5.4f * t);
    }
};

struct Grain {
    bool on = false;
    float phase, ratio, t, rate;       // t: seconds into the tape
    float x, dx;                       // window progress 0..1
    float morph, gl, gr, noise;
    double sp;                         // read position when cutting from a recorded tape
    float hold;                        // level of this side of the loop seam
};

struct Voice {
    Grain g[kGrainsPerVoice];
    int note = -1; float vel = 0;
    bool gate = false, active = false, sustained = false;
    uint64_t age = 0;
    float amp = 0, pitch = 60, target = 60, sag = 0, fall = 0;
    float play = 0, dir = 1, nextGrain = 0, phase = 0, bodyPhase = 0;
    float drift = 0, driftTo = 0, driftT = 0, inc = 0;
    float lastAmp = 0;
};

// ---------------------------------------------------------------- data for the picture
struct GrainEvent { float pos, size, ratio, pan, level; };
struct Snapshot {
    float params[kNumParams];
    float loop[3];                     // loop start, loop end and seam width as fractions of the tape
    float seg[4];                      // ends of attack, decay, sustain and release as fractions of the tape
    float heads[kVoices];              // playhead 0..1, or -1
    float amps[kVoices];
    int notes[kVoices];
    float level, bend, seconds;
    int numEvents;
    GrainEvent events[64];
};

class Engine {
public:
    Engine() { for (int i = 0; i < kNumParams; ++i) p_[i].store(kParams[i].def); Waves::get(); Sources::get(); prepare(48000); }

    void prepare(double sr) {
        sr_ = float(sr);
        echoN_ = int(sr * 1.8) + 8; echoL_.assign(size_t(echoN_), 0); echoR_.assign(size_t(echoN_), 0);
        static const int base[8] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797};
        for (int i = 0; i < 8; ++i) { fdnLen_[i] = int(base[i] * sr / 48000 * 1.35); fdn_[i].assign(size_t(fdnLen_[i]) + 64, 0); }
        preN_ = int(sr * .12) + 8; pre_.assign(size_t(preN_), 0);
        reset();
    }

    void reset() {
        for (auto& v : v_) v = Voice();
        rng_ = Rng(); clock_ = 0; time_ = 0;
        std::fill(echoL_.begin(), echoL_.end(), 0.f); std::fill(echoR_.begin(), echoR_.end(), 0.f);
        for (auto& l : fdn_) std::fill(l.begin(), l.end(), 0.f);
        std::fill(pre_.begin(), pre_.end(), 0.f);
        echoW_ = preW_ = 0; for (int& w : fdnW_) w = 0;
        for (float& x : fdnLp_) x = 0;
        fL_ = fR_ = bL_ = bR_ = Svf(); for (float& x : bodyEnv_) x = 0; hpL_ = hpR_ = eLpL_ = eLpR_ = eHpL_ = eHpR_ = 0;
        holdL_ = holdR_ = prevL_ = prevR_ = 0; holdT_ = 0; hissLp_ = 0; act_ = 0; drop_ = dropTo_ = 1; dropT_ = 0; crackle_ = 0;
        wowPh_ = flPh_ = 0; wowRate_ = .5f; flLp_ = 0; pedal_ = false; mod_ = 0; bend_ = bendTo_ = 0;
        lastPitch_ = -1; meter_ = 0; wowCents_ = 0;
        load(cur_); tape_.set(cur_); gSm_ = Smooth(); primed_ = false; echoSm_ = -1;
    }

    void set(int id, float v) { p_[id].store(clampParam(id, v), std::memory_order_relaxed); }
    float get(int id) const { return p_[id].load(std::memory_order_relaxed); }
    void setTempo(double bpm) { if (bpm > 20 && bpm < 999) bpm_ = float(bpm); }

    void midi(uint8_t status, uint8_t d1, uint8_t d2) {
        switch (status & 0xF0) {
            case 0x90: if (d2) noteOn(d1, d2 / 127.0f); else noteOff(d1); break;
            case 0x80: noteOff(d1); break;
            case 0xB0:
                if (d1 == 1) mod_ = d2 / 127.0f;
                else if (d1 == 64) { pedal_ = d2 >= 64; if (!pedal_) for (auto& v : v_) if (v.sustained) { v.sustained = false; v.gate = false; } }
                else if (d1 == 120) for (auto& v : v_) v = Voice();
                else if (d1 == 121) { mod_ = 0; bendTo_ = 0; pedal_ = false; }
                else if (d1 == 123) for (auto& v : v_) { v.gate = false; v.sustained = false; }
                break;
            case 0xE0: bendTo_ = float(((d2 << 7) | d1) - 8192) / 8192.0f; break;
        }
    }

    // Notes from the on-screen keyboard arrive on another thread and wait here.
    void queueUiMidi(uint8_t s, uint8_t a, uint8_t b) {
        uint32_t w = uiW_.load(std::memory_order_relaxed);
        if (w - uiR_.load(std::memory_order_acquire) >= 64) return;
        uiQ_[w & 63] = uint32_t(s) << 16 | uint32_t(a) << 8 | b;
        uiW_.store(w + 1, std::memory_order_release);
    }

    void render(float* L, float* R, int n) {
        uint32_t r = uiR_.load(std::memory_order_relaxed);
        while (r != uiW_.load(std::memory_order_acquire)) {
            uint32_t m = uiQ_[r & 63]; midi(uint8_t(m >> 16), uint8_t(m >> 8), uint8_t(m)); ++r;
        }
        uiR_.store(r, std::memory_order_release);
        while (n > 0) { int k = std::min(n, kBlock); block(L, R, k); L += k; R += k; n -= k; }
    }

    // How long sound can go on after the last note is released.
    double tailSeconds() const { return 12.0; }

    // Called from the interface thread. Reads are of plain floats that may be one block old.
    void snapshot(Snapshot& s) {
        for (int i = 0; i < kNumParams; ++i) s.params[i] = get(i);
        Tape t; t.set(s.params);
        s.seg[0] = t.a / t.len; s.seg[1] = (t.a + t.d) / t.len; s.seg[2] = (t.a + t.d + t.st) / t.len; s.seg[3] = 1;
        for (int i = 0; i < kVoices; ++i) {
            s.heads[i] = uiHead_[i].load(std::memory_order_relaxed);
            s.amps[i] = uiAmp_[i].load(std::memory_order_relaxed);
            s.notes[i] = uiNote_[i].load(std::memory_order_relaxed);
        }
        s.level = uiLevel_.load(std::memory_order_relaxed);
        s.bend = uiBend_.load(std::memory_order_relaxed);
        s.seconds = t.len;
        LoopRange lr = loopRange(t, s.params); s.loop[0] = lr.a / t.len; s.loop[1] = lr.b / t.len; s.loop[2] = lr.x / t.len;
        uint32_t w = evW_.load(std::memory_order_acquire), r = evR_;
        if (w - r > 128) r = w - 64;
        s.numEvents = 0;
        while (r != w && s.numEvents < 64) s.events[s.numEvents++] = ev_[r++ & 255];
        evR_ = r;
    }

private:
    struct Svf {
        float a = 0, b = 0;
        float lp(float x, float g, float k) {
            float h = (x - (g + k) * a - b) / (1 + g * (g + k));
            float bp = g * h + a; a = g * h + bp;
            float l = g * bp + b; b = g * bp + l; return l;
        }
    };
    struct Smooth { float level = 0, body = 0, echo = 0, fb = 0, space = 0, cut = 7000, age = 0, hiss = 0; };

    void load(float* c) const { for (int i = 0; i < kNumParams; ++i) c[i] = p_[i].load(std::memory_order_relaxed); }

    void noteOn(int note, float vel) {
        Voice* best = nullptr; float bestScore = 1e30f;
        for (auto& v : v_) {
            if (v.active && v.note == note && v.gate) v.gate = false, v.sustained = false;
            float score = !v.active ? -1 : (v.gate ? 1e6f : 0) + v.amp * 1000 + float(v.age) * 1e-3f;
            if (score < bestScore) { bestScore = score; best = &v; }
        }
        Voice& v = *best;
        float glide = cur_[P_GLIDE];
        bool wasActive = v.active;
        for (auto& g : v.g) if (!wasActive) g.on = false;
        v.note = note; v.vel = vel; v.gate = true; v.sustained = false; v.active = true; v.age = ++clock_;
        v.target = float(note);
        v.pitch = (glide > 1 && lastPitch_ >= 0) ? lastPitch_ : float(note);
        lastPitch_ = float(note);
        v.sag = 1; v.fall = 0; v.play = 0; v.dir = 1; v.nextGrain = 0;
        if (!wasActive) { v.amp = 0; v.phase = rng_.uni(); v.lastAmp = 0; }
        v.drift = rng_.bi() * .5f; v.driftTo = rng_.bi(); v.driftT = 0;
    }

    void noteOff(int note) {
        for (auto& v : v_) if (v.active && v.note == note && v.gate && !v.sustained) {
            if (pedal_) v.sustained = true; else v.gate = false;
        }
    }

    // Where the loop turns round. As the seam melts, the loop leaves out the first
    // attack and the dying tail, and its two ends overlap for x seconds.
    struct LoopRange { float a, b, x; };
    static LoopRange loopRange(const Tape& t, const float* p) {
        const float m = p[P_SEAM] * .01f, at = p[P_POSITION] * .01f * t.len;
        LoopRange r;
        r.b = lerp(t.len, t.s < .15f ? t.a + .7f * t.d : t.a + t.d + t.st, m);
        r.a = m * (t.a + .35f * t.d);
        if (at > r.b - .05f * t.len) r.b = std::min(t.len, at + .25f * t.len);
        r.x = std::max(1e-4f, std::min(r.a, (r.b - r.a) * .45f));
        return r;
    }

    // Sprayed grains turn back at the ends of the tape.
    float foldPos(float t) const {
        const float len = tape_.len;
        t = std::fabs(t); t = std::fmod(t, 2 * len); return t > len ? 2 * len - t : t;
    }

    void spawn(Voice& v, float head, float hold) {
        Grain* g = nullptr;
        for (auto& c : v.g) if (!c.on) { g = &c; break; }
        if (!g) return;
        const float spray = cur_[P_SPRAY] * .01f, off = rng_.tri() * spray * spray * tape_.len * .5f + rng_.bi() * spray * .02f;
        float dur = cur_[P_SIZE] * .001f * (1 + rng_.bi() * spray * .5f);
        bool rev = rng_.uni() * 100 < cur_[P_REVERSE];
        float st = rng_.tri() * cur_[P_SCATTER] * .01f;
        if (rng_.uni() * 100 < cur_[P_OCTAVES]) { float u = rng_.uni(); st += u < .45f ? 12 : (u < .75f ? -12 : (u < .9f ? 7 : 24)); }
        g->ratio = semis(st);
        g->rate = rev ? -1.f : 1.f;
        g->t = foldPos(head + off + (rev ? dur : 0));
        g->phase = v.phase + off * v.inc * sr_; g->phase -= std::floor(g->phase);
        g->x = 0; g->dx = 1 / std::max(8.f, dur * sr_);
        g->morph = 1 - std::exp(-g->t / tape_.settle) * (.55f + .45f * v.vel);
        float overlap = std::max(1.f, cur_[P_DENSITY] * dur * .5f);
        const bool recorded = cur_[P_SOURCE] > .5f;
        float loose = recorded ? 1 : clamp01(spray * 6 + cur_[P_SCATTER] * .02f + cur_[P_OCTAVES] * .01f);
        g->sp = double(g->t / tape_.len) * kSrcLen; g->hold = lerp(hold, std::sqrt(hold), loose);
        float lvl = std::pow(overlap, -lerp(1.f, .5f, loose)) * 1.15f * g->hold;
        float pan = rng_.bi() * cur_[P_SPREAD] * .01f, a = (pan + 1) * kPi / 4;
        g->gl = std::cos(a) * lvl * 1.414f; g->gr = std::sin(a) * lvl * 1.414f;
        g->noise = 0; g->on = true;

        uint32_t w = evW_.load(std::memory_order_relaxed);
        ev_[w & 255] = {g->t / tape_.len, dur / tape_.len, g->ratio, pan, g->hold * v.amp * tape_.env(g->t) * (.4f + .6f * v.vel)};
        evW_.store(w + 1, std::memory_order_release);
    }

    static int mipFor(float inc) { // inc: cycles per sample
        int m = 0; float h = 512 * inc;
        while (h > .47f && m < kMips - 1) { h *= .5f; ++m; }
        return m;
    }

    void block(float* L, float* R, int n) {
        const Waves& W = Waves::get();
        load(cur_); tape_.set(cur_);
        const float dt = n / sr_; time_ += dt;
        const float* p = cur_;
        const int tone = int(p[P_TONE]);

        // --- the transport: one wobble shared by everything on the tape
        const float wow = clamp01(p[P_WOW] * .01f + mod_ * .7f), flut = clamp01(p[P_FLUTTER] * .01f + mod_ * .35f);
        wowPh_ += wowRate_ * dt; if (wowPh_ >= 1) { wowPh_ -= 1; wowRate_ = .32f + .5f * rng_.uni(); }
        flPh_ += (8.7f + 3 * flLp_) * dt; flPh_ -= std::floor(flPh_);
        flLp_ += (rng_.bi() - flLp_) * std::min(1.f, dt * 30);
        float w1 = std::sin(2 * kPi * wowPh_);
        wowCents_ = wow * wow * 75 * (w1 + .3f * std::sin(4 * kPi * wowPh_ + 1.1f));
        float flCents = flut * flut * 34 * (std::sin(2 * kPi * flPh_) + 2.5f * flLp_);
        float flAmp = 1 - flut * .42f * (.5f + .5f * std::sin(2 * kPi * flPh_ + 2.f) * (1 + 2 * flLp_));
        bend_ += (bendTo_ - bend_) * std::min(1.f, dt * 90);
        const float common = (wowCents_ + flCents) * .01f + bend_ * p[P_BENDRANGE];
        uiBend_.store((wowCents_ + flCents) * .01f + bend_ * 4, std::memory_order_relaxed);

        // --- voices
        float dl[kBlock] = {0}, dr[kBlock] = {0};
        const float body = p[P_BODY] * .01f;
        if (!primed_) { gSm_.body = body; }
        gSm_.body += (body - gSm_.body) * std::min(1.f, dt * 60);
        const float gGrain = std::cos(gSm_.body * kPi / 2), gBody = std::sin(gSm_.body * kPi / 2) * .8f;
        const float shape = .02f + .96f * p[P_SHAPE] * .01f, sA = 1024 / shape, sB = 1024 / (1 - shape);
        const float relK = std::exp(-dt * 4.6f / (tape_.r + .02f)), attK = 1 - std::exp(-dt / (.0015f + tape_.a * .35f));
        const float glideK = p[P_GLIDE] > 1 ? 1 - std::exp(-dt * 4000 / p[P_GLIDE]) : 1;
        const float sagAmt = p[P_SAG] * .01f;
        const int mode = int(p[P_LOOPMODE]), src = int(p[P_SOURCE]);
        const LoopRange lr = loopRange(tape_, p);

        for (int vi = 0; vi < kVoices; ++vi) {
            Voice& v = v_[vi];
            if (!v.active) { uiHead_[vi].store(-1, std::memory_order_relaxed); uiAmp_[vi].store(0, std::memory_order_relaxed); uiNote_[vi].store(-1, std::memory_order_relaxed); continue; }
            v.pitch += (v.target - v.pitch) * glideK;
            v.sag *= std::exp(-dt / .16f);
            if (!v.gate) v.fall += (1 - v.fall) * (1 - std::exp(-dt / (tape_.r * .6f + .08f)));
            v.driftT -= dt;
            if (v.driftT <= 0) { v.driftT = .7f + 1.8f * rng_.uni(); v.driftTo = rng_.tri() * 1.3f; }
            v.drift += (v.driftTo - v.drift) * std::min(1.f, dt * 1.6f);
            if (v.gate) v.amp += (1 - v.amp) * attK; else v.amp *= relK;

            // playhead
            const float len = tape_.len;
            v.play += p[P_SCAN] * .01f * dt * v.dir;
            float head = p[P_POSITION] * .01f * len + v.play;
            float mix = 0, head2 = head;               // the far side of the seam and how much of it is heard
            const float scan = p[P_SCAN];
            if (mode == 2) {
                if ((head > len && scan > 0) || (head < 0 && scan < 0)) v.gate = false;
                head = std::min(len, std::max(0.f, head));
            } else if (mode == 1) {
                if (scan * v.dir > 0 && head > lr.b) v.dir = -v.dir;
                else if (scan * v.dir < 0 && head < lr.a) v.dir = -v.dir;
                head = std::min(len, std::max(0.f, head));
            } else {
                const float span = lr.b - lr.a;
                if (scan > 0 && head >= lr.b) { v.play -= span; head -= span; }
                else if (scan < 0 && head < lr.a) { v.play += span; head += span; }
                head = std::min(len, std::max(0.f, head));
                if (scan != 0 && head > lr.b - lr.x) { mix = clamp01((head - (lr.b - lr.x)) / lr.x); mix = mix * mix * (3 - 2 * mix); head2 = std::max(0.f, head - span); }
            }

            float driftSt = v.drift * p[P_DRIFT] * p[P_DRIFT] * .0001f * .75f;
            float st = v.pitch - 69 + common + driftSt - sagAmt * std::fabs(sagAmt) * (3.2f * v.sag + 7 * v.fall);
            v.inc = 440 * semis(st) / sr_;
            v.phase += v.inc * n; v.phase -= std::floor(v.phase);

            // new grains
            v.nextGrain -= dt;
            if (v.nextGrain <= 0 && gGrain > .001f && (v.gate || v.amp > .003f)) {
                if (mix < .999f) spawn(v, head, 1 - mix);
                if (mix > .001f) spawn(v, head2, mix);
                float loose = clamp01(p[P_SPRAY] * .025f + .1f);
                v.nextGrain += (1 / p[P_DENSITY]) * (1 + rng_.bi() * loose * .8f);
                if (v.nextGrain < 0) v.nextGrain = 0;
            }

            const float velAmp = .25f + .75f * v.vel, ampTo = v.amp * velAmp * flAmp;
            const float dAmp = (ampTo - v.lastAmp) / n;
            for (auto& g : v.g) {
                if (!g.on) continue;
                float env = tape_.env(g.t) * tape_.tremolo(g.t);
                float inc = v.inc * g.ratio * semis(tape_.vibratoCents(g.t) * .01f);
                if (src > 0) { recordedGrain(g, src, inc, env, v.lastAmp, dAmp, shape, sA, sB, gGrain, n, dt, dl, dr); continue; }
                if (inc > .45f) inc = .45f;
                const int m = mipFor(inc);
                const float *A = W.table(tone, 0, m), *B = W.table(tone, 1, m);
                float t2 = g.t + g.rate * dt; if (t2 < 0) t2 = 0;
                float env2 = tape_.env(t2) * tape_.tremolo(t2), dEnv = (env2 - env) / n;
                float nz = (tape_.breath + tape_.chiff * std::exp(-g.t * 90)) * .5f;
                float amp = v.lastAmp;
                for (int i = 0; i < n; ++i) {
                    float win = g.x < shape ? W.raise[int(g.x * sA) & 1023] : W.raise[1024 - std::min(1024, int((g.x - shape) * sB))];
                    float ph = g.phase * kTableSize; int k = int(ph); float f = ph - k; k &= kTableSize - 1;
                    float a = A[k] + (A[k + 1] - A[k]) * f, b = B[k] + (B[k + 1] - B[k]) * f;
                    float s = a + (b - a) * g.morph;
                    g.noise += (rng_.bi() - g.noise) * .35f;
                    s = (s + g.noise * nz) * env * win * amp * gGrain;
                    dl[i] += s * g.gl; dr[i] += s * g.gr;
                    env += dEnv; amp += dAmp;
                    g.phase += inc; if (g.phase >= 1) g.phase -= 1;
                    g.x += g.dx; if (g.x >= 1) { g.on = false; break; }
                }
                g.t = t2;
            }
            if (gBody > .001f) {
                float e = lerp(tape_.env(head), tape_.env(head2), mix) * tape_.tremolo(head), inc = v.inc * semis(tape_.vibratoCents(head) * .01f);
                if (inc > .45f) inc = .45f;
                int m = mipFor(inc); const float *A = W.table(tone, 0, m), *B = W.table(tone, 1, m);
                float morph = 1 - std::exp(-head / tape_.settle) * (.55f + .45f * v.vel);
                float ph = v.bodyPhase, amp = v.lastAmp;
                float eStep = (e - bodyEnv_[vi]) / n;
                for (int i = 0; i < n; ++i) {
                    float q = ph * kTableSize; int k = int(q); float f = q - k; k &= kTableSize - 1;
                    float a = A[k] + (A[k + 1] - A[k]) * f, b = B[k] + (B[k + 1] - B[k]) * f;
                    bodyEnv_[vi] += eStep;
                    float s = (a + (b - a) * morph) * bodyEnv_[vi] * amp * gBody;
                    dl[i] += s; dr[i] += s; amp += dAmp;
                    ph += inc; if (ph >= 1) ph -= 1;
                }
                v.bodyPhase = ph;
            }
            v.lastAmp = ampTo;
            uiHead_[vi].store(head / len, std::memory_order_relaxed);
            uiAmp_[vi].store(v.amp * tape_.env(head), std::memory_order_relaxed);
            uiNote_[vi].store(v.gate ? v.note : -1, std::memory_order_relaxed);
            if (!v.gate && v.amp < .0008f) { v.active = false; for (auto& g : v.g) g.on = false; }
        }

        effects(dl, dr, L, R, n, dt);
    }

    void recordedGrain(Grain& g, int src, float inc, float env, float amp, float dAmp, float shape, float sA, float sB, float gain, int n, float dt, float* dl, float* dr) {
        const Waves& W = Waves::get();
        double step = double(inc) * sr_ / kSrcRoot * kSrcRate / sr_;   // source samples per output sample
        int m = 0; double scale = 1; while (step * scale > 1.4 && m < kSrcMips - 1) { scale *= .5; ++m; }
        const float* d = Sources::get().data(src, m); const int mask = (kSrcLen >> m) - 1;
        const float t2 = std::max(0.f, g.t + g.rate * dt), dEnv = (tape_.env(t2) * tape_.tremolo(t2) - env) / n;
        step *= g.rate;
        for (int i = 0; i < n; ++i) {
            float win = g.x < shape ? W.raise[int(g.x * sA) & 1023] : W.raise[1024 - std::min(1024, int((g.x - shape) * sB))];
            double q = g.sp * scale; int k = int(q); float f = float(q - k); k &= mask;
            float s = (d[k] + (d[k + 1] - d[k]) * f) * env * win * amp * gain;
            dl[i] += s * g.gl; dr[i] += s * g.gr;
            env += dEnv; amp += dAmp; g.sp += step;
            if (g.sp < 0) g.sp += kSrcLen; else if (g.sp >= kSrcLen) g.sp -= kSrcLen;
            g.x += g.dx; if (g.x >= 1) { g.on = false; break; }
        }
        g.t = t2;
    }

    void effects(float* dl, float* dr, float* L, float* R, int n, float dt) {
        const float* p = cur_;
        Smooth to;
        to.level = p[P_LEVEL] <= -47.9f ? 0 : std::pow(10.f, p[P_LEVEL] / 20) * 1.6f;
        to.echo = p[P_ECHOMIX] * .01f; to.fb = p[P_ECHOFB] * .0098f; to.space = p[P_SPACE] * .01f;
        to.cut = p[P_FILTER]; to.age = p[P_AGE] * .01f; to.hiss = p[P_HISS] * .01f;
        float k = primed_ ? std::min(1.f, dt * 50) : 1; 
        auto sm = [k](float& a, float b) { a += (b - a) * k; };
        const float lev0 = gSm_.level;
        sm(gSm_.level, to.level); sm(gSm_.echo, to.echo); sm(gSm_.fb, to.fb); sm(gSm_.space, to.space);
        sm(gSm_.cut, to.cut); sm(gSm_.age, to.age); sm(gSm_.hiss, to.hiss);
        const float lev = primed_ ? lev0 : gSm_.level, dLev = (gSm_.level - lev) / n;
        const float age = gSm_.age;

        static const float beats[7] = {0, .25f, .5f, .75f, 1, 1.5f, 2};
        int sync = int(p[P_ECHOSYNC]);
        float echoSec = sync ? std::min(1.7f, beats[sync] * 60 / bpm_) : p[P_ECHOTIME] * .001f;
        if (echoSm_ < 0) echoSm_ = echoSec;
        const float g = std::tan(kPi * std::min(.45f, gSm_.cut / sr_)), bw = 17000 * std::pow(.2f, age);
        const float hpK = 1 - std::exp(-2 * kPi * (18 + 150 * age * age) / sr_);
        const float bwK = std::tan(kPi * std::min(.45f, bw / sr_));
        const float drive = 1 + 2.6f * age * age, unDrive = 1 / (1 + 1.1f * age * age);
        const float holdStep = std::min(1.f, 44000 * std::pow(.27f, age) / sr_);
        const float eLp = 1 - std::exp(-2 * kPi * (5200 - 3300 * age) / sr_), eHp = 1 - std::exp(-2 * kPi * 130 / sr_);

        // dropouts
        dropT_ -= dt;
        if (dropT_ <= 0) {
            if (dropTo_ < 1) { dropTo_ = 1; dropT_ = .15f + 2.2f * rng_.uni() / (.15f + age); }
            else { dropTo_ = 1 - age * age * (.2f + .6f * rng_.uni()); dropT_ = .02f + .09f * rng_.uni(); }
        }
        const float dropK = 1 - std::exp(-1 / (.008f * sr_));

        const float size = p[P_DISTANCE] * .01f, rt = .5f * std::pow(18.f, size);
        float fg[8]; for (int i = 0; i < 8; ++i) fg[i] = std::pow(10.f, -3.f * fdnLen_[i] / sr_ / rt);
        const float damp = 1 - std::exp(-2 * kPi * (6800 - 2600 * size) / sr_);
        const int preD = 1 + int((.004f + .05f * size) * sr_);
        const float actK = std::exp(-1 / (1.1f * sr_));
        float peak = 0;

        for (int i = 0; i < n; ++i) {
            float l = dl[i], r = dr[i];
            act_ = std::max(act_ * actK, std::min(1.f, 6 * (std::fabs(l) + std::fabs(r))));

            // tape: noise, saturation, worn bandwidth, coarse sampling
            float white = rng_.bi(); hissLp_ += (white - hissLp_) * .4f;
            if (gSm_.hiss > .001f && rng_.uni() < 3.2f * gSm_.hiss / sr_) crackle_ = rng_.bi() * .5f;
            crackle_ *= .82f;
            float hs = gSm_.hiss * gSm_.hiss * act_ * ((white - hissLp_ * .4f) * .035f + crackle_ * .25f);
            l += hs; r += hs * .9f + gSm_.hiss * gSm_.hiss * act_ * rng_.bi() * .01f;
            l = softclip(l * drive) * unDrive; r = softclip(r * drive) * unDrive;
            holdT_ += holdStep;
            if (holdT_ >= 1) { holdT_ -= 1; prevL_ = holdL_; prevR_ = holdR_; holdL_ = l; holdR_ = r; }
            if (age > .02f) { float m = std::min(1.f, age * 1.4f); l = lerp(l, lerp(prevL_, holdL_, holdT_), m); r = lerp(r, lerp(prevR_, holdR_, holdT_), m); }
            hpL_ += (l - hpL_) * hpK; hpR_ += (r - hpR_) * hpK; l -= hpL_; r -= hpR_;
            drop_ += (dropTo_ - drop_) * dropK;
            l = bL_.lp(l, bwK, 1.3f) * drop_; r = bR_.lp(r, bwK, 1.3f) * drop_;
            l = fL_.lp(l, g, 1.1f); r = fR_.lp(r, g, 1.1f);

            // echo: a second loop that wears a little on every pass
            echoSm_ += (echoSec - echoSm_) * (4 / sr_);
            float d = echoSm_ * (1 + wowCents_ * .00012f) * sr_;
            d = std::min(float(echoN_ - 4), std::max(2.f, d));
            float rp = float(echoW_) - d; if (rp < 0) rp += echoN_;
            int i0 = int(rp); float f = rp - i0; if (i0 >= echoN_) i0 -= echoN_; int i1 = i0 + 1 == echoN_ ? 0 : i0 + 1;
            float el = lerp(echoL_[size_t(i0)], echoL_[size_t(i1)], f), er = lerp(echoR_[size_t(i0)], echoR_[size_t(i1)], f);
            eLpL_ += (el - eLpL_) * eLp; eLpR_ += (er - eLpR_) * eLp;
            eHpL_ += (eLpL_ - eHpL_) * eHp; eHpR_ += (eLpR_ - eHpR_) * eHp;
            float wl = eLpL_ - eHpL_, wr = eLpR_ - eHpR_;
            echoL_[size_t(echoW_)] = softclip(l + (wr * .75f + wl * .25f) * gSm_.fb * 1.08f) + 1e-18f;
            echoR_[size_t(echoW_)] = softclip(r + (wl * .75f + wr * .25f) * gSm_.fb * 1.08f) + 1e-18f;
            if (++echoW_ == echoN_) echoW_ = 0;
            l += wl * gSm_.echo; r += wr * gSm_.echo;

            // space: eight-line feedback network
            pre_[size_t(preW_)] = (l + r) * .5f; int pr = preW_ - preD; if (pr < 0) pr += preN_;
            float in = pre_[size_t(pr)], side = (l - r) * .25f; if (++preW_ == preN_) preW_ = 0;
            float x[8];
            for (int j = 0; j < 8; ++j) { float y = fdn_[j][size_t(fdnW_[j])]; fdnLp_[j] += (y - fdnLp_[j]) * damp; x[j] = fdnLp_[j] * fg[j]; }
            float wetL = x[0] - x[2] + x[4] - x[6], wetR = x[1] - x[3] + x[5] - x[7];
            for (int h = 1; h < 8; h <<= 1) for (int a = 0; a < 8; a += h * 2) for (int b = a; b < a + h; ++b) { float u = x[b], w = x[b + h]; x[b] = u + w; x[b + h] = u - w; }
            for (int j = 0; j < 8; ++j) {
                fdn_[j][size_t(fdnW_[j])] = x[j] * .35355339f + (in + ((j & 1) ? -side : side)) * .5f + 1e-18f;
                if (++fdnW_[j] >= fdnLen_[j]) fdnW_[j] = 0;
            }
            float sp = gSm_.space; l = l * (1 - .45f * sp) + wetL * sp * .75f; r = r * (1 - .45f * sp) + wetR * sp * .75f;

            float gl = lev + dLev * i;
            l *= gl; r *= gl;
            // straight through until -3 dB or so, then round off
            L[i] = limit(l); R[i] = limit(r);
            peak = std::max(peak, std::max(std::fabs(L[i]), std::fabs(R[i])));
        }
        meter_ = std::max(peak, meter_ * std::exp(-dt / .25f));
        uiLevel_.store(meter_, std::memory_order_relaxed);
        primed_ = true;
    }

    static float limit(float x) {
        float a = std::fabs(x); if (a <= .7f) return x;
        float y = .7f + .29f * softclip((a - .7f) / .29f); return x < 0 ? -y : y;
    }

    std::atomic<float> p_[kNumParams];
    float cur_[kNumParams];
    float sr_ = 48000, bpm_ = 120;
    Tape tape_; Voice v_[kVoices]; float bodyEnv_[kVoices] = {0}; Rng rng_;
    uint64_t clock_ = 0; double time_ = 0;
    float wowPh_ = 0, wowRate_ = .5f, flPh_ = 0, flLp_ = 0, wowCents_ = 0, mod_ = 0, bend_ = 0, bendTo_ = 0, lastPitch_ = -1;
    bool pedal_ = false, primed_ = false;
    Smooth gSm_;
    std::vector<float> echoL_, echoR_, pre_, fdn_[8];
    int echoN_ = 0, echoW_ = 0, preN_ = 0, preW_ = 0, fdnLen_[8] = {0}, fdnW_[8] = {0};
    float fdnLp_[8] = {0}, echoSm_ = -1, eLpL_ = 0, eLpR_ = 0, eHpL_ = 0, eHpR_ = 0;
    Svf fL_, fR_, bL_, bR_;
    float hpL_ = 0, hpR_ = 0, holdL_ = 0, holdR_ = 0, prevL_ = 0, prevR_ = 0, holdT_ = 0;
    float hissLp_ = 0, act_ = 0, drop_ = 1, dropTo_ = 1, dropT_ = 0, crackle_ = 0, meter_ = 0;

    std::atomic<uint32_t> uiW_{0}, uiR_{0}; uint32_t uiQ_[64];
    std::atomic<uint32_t> evW_{0}; uint32_t evR_ = 0; GrainEvent ev_[256];
    std::atomic<float> uiHead_[kVoices], uiAmp_[kVoices], uiLevel_{0}, uiBend_{0};
    std::atomic<int> uiNote_[kVoices];
};

} // namespace cilpa
