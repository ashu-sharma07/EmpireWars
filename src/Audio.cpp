#include "Audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace ew {

namespace {

constexpr float SR  = 44100.f;
constexpr float TAU = 6.2831853f;
constexpr float PI  = 3.14159265f;

using Buf = std::vector<float>;

// ------------------------------------------------------------------ DSP --
struct Rng {
    uint32_t s;
    explicit Rng(uint32_t seed = 1) : s((seed * 2654435761u + 12345u) | 1u) {}
    uint32_t u() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float uni() { return float(u() >> 8) * (1.f / 16777216.f); }
    float bi() { return uni() * 2.f - 1.f; }
};

struct OnePole {                       // low-pass; (x - lp) is the matching high-pass
    float y = 0;
    float run(float x, float fc) {
        float a = 1.f - std::exp(-TAU * fc / SR);
        y += a * (x - y);
        return y;
    }
};

struct SVF {                           // state variable filter (Chamberlin)
    float low = 0, band = 0, high = 0;
    void run(float x, float fc, float damp) {
        float f = 2.f * std::sin(PI * std::min(fc, SR * 0.2f) / SR);
        high = x - low - damp * band;
        band += f * high;
        low += f * band;
    }
};

float saw(float ph) { return 2.f * (ph - std::floor(ph)) - 1.f; }
float tri(float ph) { return 4.f * std::abs(ph - std::floor(ph + 0.5f)) - 1.f; }
float sqr(float ph) { return (ph - std::floor(ph)) < 0.5f ? 1.f : -1.f; }
float midiHz(float n) { return 440.f * std::pow(2.f, (n - 69.f) / 12.f); }
float smoothstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Schroeder reverb: 4 combs + 2 all-passes
struct Reverb {
    static constexpr int NC = 4, NA = 2;
    std::vector<float> comb[NC], ap[NA];
    int ci[NC] = {0}, ai[NA] = {0};
    float damp[NC] = {0};
    float fb = 0.82f, damping = 0.25f;

    explicit Reverb(int spread = 0, float feedback = 0.82f) : fb(feedback) {
        const int cl[NC] = {1116, 1188, 1277, 1356};
        const int al[NA] = {556, 441};
        for (int i = 0; i < NC; ++i) comb[i].assign(cl[i] + spread, 0.f);
        for (int i = 0; i < NA; ++i) ap[i].assign(al[i] + spread / 2, 0.f);
    }
    float run(float in) {
        float out = 0;
        for (int i = 0; i < NC; ++i) {
            float y = comb[i][ci[i]];
            damp[i] += damping * (y - damp[i]);
            comb[i][ci[i]] = in * 0.3f + damp[i] * fb;
            if (++ci[i] >= int(comb[i].size())) ci[i] = 0;
            out += y;
        }
        out *= 0.25f;
        for (int i = 0; i < NA; ++i) {
            float y = ap[i][ai[i]];
            float x = out + y * 0.5f;
            ap[i][ai[i]] = x;
            out = y - out * 0.5f;
            if (++ai[i] >= int(ap[i].size())) ai[i] = 0;
        }
        return out;
    }
};

template <class F>
Buf make(float dur, F&& f) {
    const int n = int(dur * SR);
    Buf b(n);
    for (int i = 0; i < n; ++i) b[i] = f(float(i) / SR, i);
    return b;
}

void addReverb(Buf& b, float wet, float tail, float feedback = 0.84f) {
    Reverb rv(0, feedback);
    const size_t extra = size_t(tail * SR);
    const size_t n = b.size();
    b.resize(n + extra, 0.f);
    for (size_t i = 0; i < b.size(); ++i) {
        float dry = b[i];
        b[i] = dry + rv.run(dry) * wet;
    }
}

void finish(Buf& b, float peak = 0.85f) {
    float mx = 1e-6f;
    for (float v : b) mx = std::max(mx, std::abs(v));
    const float g = peak / mx;
    const int fi = 40, fo = std::min<int>(int(0.012f * SR), int(b.size() / 2));
    for (size_t i = 0; i < b.size(); ++i) {
        float v = b[i] * g;
        if (int(i) < fi) v *= float(i) / fi;                       // fade in (no click)
        if (i + fo > b.size()) v *= float(b.size() - i) / fo;      // fade out
        b[i] = v;
    }
}

float ping(float t, float f, float tau) { return std::sin(TAU * f * t) * std::exp(-t / tau); }

// --------------------------------------------------------- sound effects --

Buf sfxSword(int v) {
    Rng r(10 + v);
    const float f1 = 1900.f + r.uni() * 800.f;
    Buf b = make(0.4f, [&](float t, int) {
        float clang = 0.55f * ping(t, f1, 0.07f) + 0.35f * ping(t, f1 * 2.76f, 0.04f) + 0.25f * ping(t, f1 * 5.4f, 0.02f) +
                      0.25f * ping(t, f1 * 0.52f, 0.16f);
        float tick = r.bi() * std::exp(-t / 0.004f);
        float thud = std::sin(TAU * (110.f + 60.f * std::exp(-t / 0.02f)) * t) * std::exp(-t / 0.06f) * 0.6f;
        return clang + tick * 0.8f + thud;
    });
    addReverb(b, 0.12f, 0.1f);
    finish(b);
    return b;
}

Buf sfxArrowShoot(int v) {
    Rng r(30 + v);
    SVF f;
    const float base = 280.f + r.uni() * 60.f;
    Buf b = make(0.26f, [&](float t, int) {
        float twang = std::sin(TAU * (base + 140.f * std::exp(-t / 0.03f)) * t + 0.4f * std::sin(TAU * 38.f * t)) * std::exp(-t / 0.09f);
        f.run(r.bi(), 3200.f * std::exp(-t / 0.1f) + 700.f, 0.5f);
        float whoosh = f.band * std::min(t / 0.015f, 1.f) * std::exp(-t / 0.07f) * 1.4f;
        return twang * 0.7f + whoosh;
    });
    finish(b);
    return b;
}

Buf sfxArrowHit(int v) {
    Rng r(40 + v);
    OnePole lp;
    Buf b = make(0.2f, [&](float t, int) {
        float n = lp.run(r.bi(), 1400.f) * std::exp(-t / 0.03f) * 2.f;
        float thud = std::sin(TAU * (210.f - 90.f * std::min(t / 0.05f, 1.f)) * t) * std::exp(-t / 0.05f);
        return n + thud * 0.7f;
    });
    finish(b);
    return b;
}

Buf sfxFireCast(int v) {
    Rng r(50 + v);
    SVF f;
    OnePole flutter;
    Buf b = make(0.6f, [&](float t, int) {
        float fl = 0.6f + 0.8f * flutter.run(r.bi(), 28.f) * 6.f;
        f.run(r.bi(), 350.f + 2400.f * smoothstep(0.f, 0.45f, t), 0.45f);
        float env = smoothstep(0.f, 0.12f, t) * std::exp(-std::max(0.f, t - 0.15f) / 0.17f);
        float crack = (r.uni() < 0.004f) ? r.bi() * 0.8f : 0.f;
        return (f.band * env * std::clamp(fl, 0.2f, 1.6f) * 1.6f) + crack * env;
    });
    addReverb(b, 0.15f, 0.2f);
    finish(b);
    return b;
}

Buf sfxFireBlast(int v) {
    Rng r(60 + v);
    OnePole lp, hp;
    float crack = 0;
    Buf b = make(1.0f, [&](float t, int) {
        float boom = std::sin(TAU * (34.f + 90.f * std::exp(-t / 0.09f)) * t) * std::exp(-t / 0.28f);
        float body = lp.run(r.bi(), 520.f) * std::exp(-t / 0.22f) * 2.2f;
        if (r.uni() < 0.012f * std::exp(-t / 0.5f)) crack = r.uni();
        crack *= 0.992f;
        float h = r.bi();
        float sizzle = (h - hp.run(h, 3500.f)) * crack * 0.6f;
        float blast = r.bi() * std::exp(-t / 0.012f) * 0.9f;
        return boom * 1.1f + body + sizzle + blast;
    });
    addReverb(b, 0.2f, 0.3f);
    finish(b);
    return b;
}

Buf sfxIceShoot(int v) {
    Rng r(70 + v);
    Buf b = make(0.35f, [&](float t, int) {
        float sweep = std::sin(TAU * (1500.f + 1100.f * std::exp(-t / 0.05f)) * t) * std::exp(-t / 0.12f);
        float sp = ping(t, 4200.f + r.uni() * 0.f, 0.08f) * 0.4f + ping(t, 6300.f, 0.05f) * 0.25f;
        float air = r.bi() * std::exp(-t / 0.03f) * 0.25f;
        return sweep * 0.7f + sp + air;
    });
    addReverb(b, 0.18f, 0.15f);
    finish(b);
    return b;
}

Buf sfxIceHit(int v) {
    Rng r(80 + v);
    OnePole lp;
    const float p1 = 3200.f + r.uni() * 1500.f, p2 = 4800.f + r.uni() * 1800.f, p3 = 6500.f + r.uni() * 1500.f;
    Buf b = make(0.45f, [&](float t, int) {
        float n = r.bi();
        float shat = (n - lp.run(n, 5000.f)) * std::exp(-t / 0.05f);
        float glass = ping(t, p1, 0.1f) * 0.5f + ping(t - 0.02f > 0 ? t - 0.02f : 0.f, p2, 0.12f) * 0.4f * (t > 0.02f) +
                      ping(t > 0.045f ? t - 0.045f : 0.f, p3, 0.1f) * 0.3f * (t > 0.045f);
        return shat * 0.9f + glass;
    });
    addReverb(b, 0.2f, 0.2f);
    finish(b);
    return b;
}

Buf sfxWaterCast(int v) {
    Rng r(90 + v);
    OnePole lp;
    float ph = 0;
    Buf b = make(0.6f, [&](float t, int) {
        float f = 260.f + 700.f * smoothstep(0.f, 0.3f, t) + 40.f * std::sin(TAU * 9.f * t);
        ph += f / SR;
        float bub = std::sin(TAU * ph) * std::sin(PI * std::min(t / 0.5f, 1.f)) * 0.5f;
        float sw = lp.run(r.bi(), 1400.f) * smoothstep(0.f, 0.3f, t) * std::exp(-std::max(0.f, t - 0.3f) / 0.12f) * 1.4f;
        return bub + sw;
    });
    addReverb(b, 0.2f, 0.2f);
    finish(b);
    return b;
}

Buf sfxWaterSplash(int v) {
    Rng r(100 + v);
    SVF f;
    const int pops = 4;
    float popT[pops], popF[pops];
    for (int i = 0; i < pops; ++i) { popT[i] = 0.04f + r.uni() * 0.3f; popF[i] = 500.f + r.uni() * 1200.f; }
    Buf b = make(0.6f, [&](float t, int) {
        f.run(r.bi(), 1800.f - 900.f * std::min(t / 0.4f, 1.f), 0.7f);
        float splash = f.band * smoothstep(0.f, 0.02f, t) * std::exp(-t / 0.12f) * 1.6f;
        float bubbles = 0;
        for (int i = 0; i < pops; ++i)
            if (t > popT[i]) bubbles += std::sin(TAU * (popF[i] + 900.f * std::exp(-(t - popT[i]) / 0.02f)) * (t - popT[i])) * std::exp(-(t - popT[i]) / 0.03f) * 0.3f;
        return splash + bubbles;
    });
    addReverb(b, 0.2f, 0.15f);
    finish(b);
    return b;
}

Buf sfxHeal(int v) {
    Rng r(110 + v);
    const float base = v == 0 ? 880.f : 988.f;
    Buf b = make(1.1f, [&](float t, int) {
        float s = 0;
        const float notes[3] = {1.f, 1.5f, 2.f};
        for (int k = 0; k < 3; ++k) {
            float tt = t - 0.07f * k;
            if (tt <= 0) continue;
            float vib = 1.f + 0.004f * std::sin(TAU * 5.f * tt);
            s += (std::sin(TAU * base * notes[k] * vib * tt) + 0.3f * std::sin(TAU * base * notes[k] * 2.f * tt)) * std::exp(-tt / 0.28f);
        }
        return s * 0.5f + r.bi() * 0.003f;
    });
    addReverb(b, 0.35f, 0.5f);
    finish(b);
    return b;
}

Buf sfxTitanSlam(int v) {
    Rng r(120 + v);
    OnePole lp, mid;
    Buf b = make(1.3f, [&](float t, int) {
        float boom = std::sin(TAU * (26.f + 70.f * std::exp(-t / 0.12f)) * t) * std::exp(-t / 0.45f);
        float rumble = lp.run(r.bi(), 220.f) * std::exp(-t / 0.4f) * 2.6f;
        float crack = (r.bi() - mid.run(r.bi(), 2200.f)) * std::exp(-t / 0.02f);
        return boom * 1.3f + rumble + crack * 0.5f;
    });
    addReverb(b, 0.2f, 0.3f);
    finish(b);
    return b;
}

Buf sfxDeathFire(int v) {
    Rng r(130 + v);
    OnePole lp;
    float crack = 0;
    Buf b = make(0.6f, [&](float t, int) {
        float cut = 3200.f * std::exp(-t / 0.18f) + 250.f;
        float n = lp.run(r.bi(), cut) * std::exp(-t / 0.2f) * 2.f;
        float whoof = std::sin(TAU * (60.f + 160.f * std::exp(-t / 0.1f)) * t) * std::exp(-t / 0.18f);
        if (r.uni() < 0.01f) crack = r.uni();
        crack *= 0.99f;
        return n + whoof * 0.8f + r.bi() * crack * 0.25f;
    });
    finish(b);
    return b;
}

Buf sfxDeathWater(int v) {
    Rng r(140 + v);
    SVF f;
    float ph = 0;
    Buf b = make(0.6f, [&](float t, int) {
        float fr = 950.f * std::exp(-t / 0.22f) + 160.f;
        ph += fr / SR;
        float bub = std::sin(TAU * ph) * std::exp(-t / 0.2f) * (0.7f + 0.3f * std::sin(TAU * 18.f * t));
        f.run(r.bi(), 900.f, 0.8f);
        return bub * 0.8f + f.band * std::exp(-t / 0.14f) * 1.0f;
    });
    addReverb(b, 0.2f, 0.15f);
    finish(b);
    return b;
}

Buf sfxUnitReady(int v) {   // variant 0: brass blip (Fire), variant 1: bell (Water)
    Rng r(150 + v);
    OnePole lp;
    Buf b;
    if (v == 0) {
        b = make(0.4f, [&](float t, int) {
            float f = t < 0.12f ? 196.f : 294.f;
            float tt = t < 0.12f ? t : t - 0.12f;
            float env = std::min(tt / 0.01f, 1.f) * std::exp(-tt / 0.12f);
            return lp.run(saw(f * t) + 0.5f * sqr(f * 1.004f * t), 1800.f) * env;
        });
    } else {
        b = make(0.6f, [&](float t, int) {
            float s = ping(t, 784.f, 0.25f) * 0.6f + ping(t, 784.f * 2.76f, 0.1f) * 0.2f;
            float t2 = t - 0.1f;
            if (t2 > 0) s += ping(t2, 1175.f, 0.25f) * 0.6f + ping(t2, 1175.f * 2.76f, 0.1f) * 0.2f;
            return s;
        });
    }
    addReverb(b, 0.2f, 0.2f);
    finish(b);
    return b;
}

Buf sfxUi(Sfx id) {
    Rng r(160 + int(id));
    OnePole lp;
    Buf b;
    switch (id) {
    case Sfx::UiClick:
        b = make(0.07f, [&](float t, int) { return std::sin(TAU * 1250.f * t) * std::exp(-t / 0.012f) + r.bi() * std::exp(-t / 0.002f) * 0.3f; });
        break;
    case Sfx::UiSelect:
        b = make(0.12f, [&](float t, int) { return tri((620.f + 380.f * smoothstep(0.f, 0.05f, t)) * t) * std::exp(-t / 0.04f); });
        break;
    case Sfx::UiBuy:
        b = make(0.4f, [&](float t, int) {
            float s = ping(t, 1318.f, 0.1f);
            if (t > 0.07f) s += ping(t - 0.07f, 1760.f, 0.16f);
            return s * 0.7f + r.bi() * std::exp(-t / 0.01f) * 0.15f;
        });
        break;
    case Sfx::UiError:
        b = make(0.3f, [&](float t, int) {
            float g = (t < 0.1f || (t > 0.14f && t < 0.24f)) ? 1.f : 0.f;
            return lp.run(sqr(118.f * t) + saw(121.f * t) * 0.5f, 700.f) * g;
        });
        break;
    case Sfx::UiOrder:
        b = make(0.3f, [&](float t, int) {
            float s = ping(t, 523.f, 0.08f);
            if (t > 0.08f) s += ping(t - 0.08f, 784.f, 0.12f);
            return s * 0.8f + (t < 0.1f ? tri(523.f * 2.f * t) * 0.2f * std::exp(-t / 0.05f) : 0.f);
        });
        break;
    default:  // UiPause
        b = make(0.25f, [&](float t, int) { return std::sin(TAU * (500.f - 160.f * smoothstep(0.f, 0.2f, t)) * t) * std::exp(-t / 0.09f); });
        break;
    }
    finish(b, 0.8f);
    return b;
}

Buf brassNote(float freq, float dur, float cutoff, float vib = 0.003f) {
    OnePole lp;
    return make(dur, [&](float t, int) {
        float f = freq * (1.f + vib * std::sin(TAU * 5.f * t) * smoothstep(0.1f, 0.4f, t));
        float env = std::min(t / 0.04f, 1.f) * std::exp(-t / (dur * 0.8f));
        float c = cutoff * (0.35f + 0.65f * std::min(t / 0.12f, 1.f));
        return lp.run(saw(f * t) + 0.6f * sqr(f * 1.003f * t) + 0.5f * saw(f * 0.5f * t), c) * env;
    });
}

void mixInto(Buf& dst, const Buf& src, float at, float gain) {
    size_t o = size_t(at * SR);
    if (dst.size() < o + src.size()) dst.resize(o + src.size(), 0.f);
    for (size_t i = 0; i < src.size(); ++i) dst[o + i] += src[i] * gain;
}

Buf sfxAlertHorn() {
    Buf b;
    const float notes[2] = {98.f, 98.f};
    mixInto(b, brassNote(notes[0], 0.45f, 1300.f), 0.0f, 0.8f);
    mixInto(b, brassNote(notes[1] * 1.5f, 0.45f, 1300.f), 0.0f, 0.5f);
    mixInto(b, brassNote(98.f * 1.122f, 0.8f, 1500.f), 0.5f, 0.8f);
    mixInto(b, brassNote(98.f * 1.122f * 1.5f, 0.8f, 1500.f), 0.5f, 0.5f);
    addReverb(b, 0.3f, 0.6f);
    finish(b);
    return b;
}

Buf sfxCaptureWin() {
    Buf b;
    const float notes[4] = {261.6f, 329.6f, 392.f, 523.3f};
    for (int i = 0; i < 4; ++i) mixInto(b, brassNote(notes[i], 0.9f, 2600.f), 0.11f * i, i == 3 ? 0.9f : 0.6f);
    Rng r(170);
    OnePole lp;
    Buf cym = make(0.8f, [&](float t, int) { float n = r.bi(); return (n - lp.run(n, 6000.f)) * std::exp(-t / 0.25f) * 0.35f; });
    mixInto(b, cym, 0.33f, 0.5f);
    addReverb(b, 0.35f, 0.7f);
    finish(b);
    return b;
}

Buf sfxCaptureLose() {
    Buf b;
    const float notes[3] = {196.f, 155.6f, 130.8f};
    for (int i = 0; i < 3; ++i) mixInto(b, brassNote(notes[i], 0.9f, 650.f, 0.006f), 0.28f * i, 0.8f);
    Rng r(171);
    OnePole lp;
    Buf rum = make(1.2f, [&](float t, int) { return lp.run(r.bi(), 140.f) * std::exp(-t / 0.5f) * 2.f + std::sin(TAU * 49.f * t) * std::exp(-t / 0.6f) * 0.4f; });
    mixInto(b, rum, 0.0f, 0.6f);
    addReverb(b, 0.3f, 0.6f);
    finish(b);
    return b;
}

Buf sfxLordFall() {
    Rng r(180);
    OnePole lp, hp;
    float crack = 0;
    Buf b = make(1.4f, [&](float t, int) {
        float boom = std::sin(TAU * (30.f + 110.f * std::exp(-t / 0.15f)) * t) * std::exp(-t / 0.5f);
        float body = lp.run(r.bi(), 380.f) * std::exp(-t / 0.35f) * 2.2f;
        float down = std::sin(TAU * (520.f * std::exp(-t / 0.4f) + 90.f) * t) * std::exp(-t / 0.45f) * 0.4f;
        if (r.uni() < 0.01f * std::exp(-t / 0.4f)) crack = r.uni();
        crack *= 0.99f;
        float h = r.bi();
        return boom * 1.2f + body + down + (h - hp.run(h, 3000.f)) * crack * 0.5f;
    });
    addReverb(b, 0.3f, 0.6f);
    finish(b);
    return b;
}

Buf sfxEmperorFall() {
    Rng r(190);
    OnePole lp, hp;
    float crack = 0;
    Buf b = make(3.0f, [&](float t, int) {
        float boom = std::sin(TAU * (20.f + 70.f * std::exp(-t / 0.3f)) * t) * std::exp(-t / 1.1f);
        float body = lp.run(r.bi(), 300.f) * std::exp(-t / 0.9f) * 2.4f;
        float tone = (std::sin(TAU * 98.f * t) + std::sin(TAU * 146.f * t) * 0.6f) * std::exp(-t / 0.9f) * 0.25f * smoothstep(0.f, 0.3f, t);
        if (r.uni() < 0.012f * std::exp(-t / 1.2f)) crack = r.uni();
        crack *= 0.992f;
        float h = r.bi();
        return boom * 1.3f + body + tone + (h - hp.run(h, 2500.f)) * crack * 0.6f;
    });
    addReverb(b, 0.35f, 0.9f);
    finish(b);
    return b;
}

Buf sfxInferno() {
    Rng r(200);
    SVF f;
    OnePole lp, hp;
    float crack = 0;
    Buf b = make(2.4f, [&](float t, int) {
        float swell = smoothstep(0.f, 0.55f, t);
        f.run(r.bi(), 250.f + 1500.f * swell, 0.35f);
        float roar = f.band * swell * std::exp(-std::max(0.f, t - 0.6f) / 0.7f) * 1.6f;
        float tb = t - 0.55f;
        float boom = tb > 0 ? std::sin(TAU * (32.f + 90.f * std::exp(-tb / 0.1f)) * tb) * std::exp(-tb / 0.45f) * 1.3f : 0.f;
        float body = tb > 0 ? lp.run(r.bi(), 450.f) * std::exp(-tb / 0.5f) * 2.2f : 0.f;
        if (t > 0.5f && r.uni() < 0.02f * std::exp(-(t - 0.5f) / 0.9f)) crack = r.uni();
        crack *= 0.992f;
        float h = r.bi();
        return roar + boom + body + (h - hp.run(h, 3500.f)) * crack * 0.7f + std::sin(TAU * 55.f * t) * swell * 0.15f;
    });
    addReverb(b, 0.3f, 0.7f);
    finish(b);
    return b;
}

Buf sfxTidalSurge() {
    Rng r(210);
    SVF f;
    OnePole lp, hp;
    Buf b = make(2.4f, [&](float t, int) {
        float swell = smoothstep(0.f, 0.9f, t) * std::exp(-std::max(0.f, t - 0.9f) / 0.5f);
        f.run(r.bi(), 280.f + 2200.f * smoothstep(0.f, 0.9f, t), 0.5f);
        float wave = f.band * swell * 1.8f;
        float n = r.bi();
        float foam = (n - hp.run(n, 2500.f)) * smoothstep(0.7f, 1.0f, t) * std::exp(-std::max(0.f, t - 1.0f) / 0.4f) * 0.5f;
        float low = lp.run(r.bi(), 120.f) * swell * 2.f;
        float chime = 0;
        const float cn[3] = {784.f, 988.f, 1175.f};
        for (int k = 0; k < 3; ++k) {
            float tt = t - 1.0f - 0.09f * k;
            if (tt > 0) chime += ping(tt, cn[k], 0.3f) * 0.3f;
        }
        return wave + foam + low + chime;
    });
    addReverb(b, 0.35f, 0.7f);
    finish(b);
    return b;
}

Buf sfxVictory() {
    Buf b;
    const float notes[6] = {261.6f, 392.f, 523.3f, 659.3f, 784.f, 1046.5f};
    const float times[6] = {0.0f, 0.22f, 0.44f, 0.66f, 0.88f, 1.4f};
    for (int i = 0; i < 6; ++i) {
        Buf n = brassNote(notes[i], i == 5 ? 2.0f : 0.5f, 3200.f);
        mixInto(b, n, times[i], i == 5 ? 1.0f : 0.7f);
    }
    mixInto(b, brassNote(523.3f, 2.0f, 2600.f), 1.4f, 0.6f);
    mixInto(b, brassNote(659.3f, 2.0f, 2600.f), 1.4f, 0.6f);
    Buf bells = make(2.4f, [&](float t, int) {
        float s = 0;
        const float bn[3] = {1046.5f, 1318.5f, 1568.f};
        for (int k = 0; k < 3; ++k) { float tt = t - 0.07f * k; if (tt > 0) s += ping(tt, bn[k], 0.5f) * 0.3f; }
        return s;
    });
    mixInto(b, bells, 1.4f, 0.8f);
    addReverb(b, 0.4f, 1.0f);
    finish(b);
    return b;
}

Buf sfxDefeat() {
    Buf b;
    const float notes[4] = {220.f, 196.f, 164.8f, 110.f};
    const float times[4] = {0.0f, 0.7f, 1.4f, 2.1f};
    for (int i = 0; i < 4; ++i) mixInto(b, brassNote(notes[i], i == 3 ? 2.2f : 0.9f, 700.f, 0.006f), times[i], 0.8f);
    Buf drone = make(4.0f, [&](float t, int) {
        return (std::sin(TAU * 55.f * t) + 0.5f * std::sin(TAU * 82.4f * t)) * smoothstep(0.f, 0.8f, t) * std::exp(-std::max(0.f, t - 2.5f) / 0.7f) * 0.3f;
    });
    mixInto(b, drone, 0.f, 1.f);
    addReverb(b, 0.45f, 1.0f);
    finish(b);
    return b;
}

constexpr int NS = int(Sfx::COUNT);

const char* SFX_NAMES[NS] = {
    "SwordHit", "ArrowShoot", "ArrowHit", "FireCast", "FireBlast", "IceShoot", "IceHit", "WaterCast", "WaterSplash",
    "Heal", "TitanSlam", "DeathFire", "DeathWater", "UnitReady",
    "UiClick", "UiSelect", "UiBuy", "UiError", "UiOrder", "UiPause",
    "AlertHorn", "CaptureWin", "CaptureLose", "LordFall", "EmperorFall", "Inferno", "TidalSurge", "Victory", "Defeat"};

// how many random variants each sound has
const int VARIANTS[NS] = {4, 3, 3, 2, 2, 2, 3, 2, 3, 2, 2, 3, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
// relative loudness of each sound (applied on top of the normalised sample)
const float LOUDNESS[NS] = {0.55f, 0.40f, 0.45f, 0.50f, 0.80f, 0.40f, 0.45f, 0.45f, 0.45f,
                            0.45f, 0.90f, 0.45f, 0.45f, 0.45f,
                            0.40f, 0.35f, 0.45f, 0.45f, 0.40f, 0.40f,
                            0.80f, 0.70f, 0.60f, 0.90f, 1.00f, 1.00f, 1.00f, 0.90f, 0.80f};
// minimum time between two instances (seconds); avoids a wall of identical sounds in big fights
const float MIN_GAP[NS] = {0.045f, 0.04f, 0.05f, 0.08f, 0.10f, 0.06f, 0.06f, 0.08f, 0.08f,
                           0.2f, 0.25f, 0.08f, 0.08f, 0.15f,
                           0.02f, 0.03f, 0.05f, 0.1f, 0.05f, 0.1f,
                           6.0f, 0.5f, 0.5f, 0.3f, 0.5f, 1.0f, 1.0f, 3.0f, 3.0f};
// how much the music/ambience are lowered for a moment when this plays: {amount, seconds}
const float DUCK[NS][2] = {{0, 0}, {0, 0}, {0, 0}, {0, 0}, {0.15f, 0.4f}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
                           {0, 0}, {0.15f, 0.5f}, {0, 0}, {0, 0}, {0, 0},
                           {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
                           {0.35f, 1.2f}, {0.5f, 1.6f}, {0.4f, 1.4f}, {0.4f, 1.2f}, {0.6f, 3.0f}, {0.45f, 2.0f}, {0.45f, 2.0f}, {0.9f, 4.5f}, {0.9f, 4.5f}};

} // namespace

// ============================================================ Impl =========

struct Audio::Impl {
    // ---- sound bank & voices ----
    std::vector<Buf> bank[NS];
    struct Voice {
        const float* data = nullptr;
        size_t len = 0;
        double pos = 0;
        float step = 1, gl = 0, gr = 0;
        bool active = false;
    };
    static constexpr int MAXV = 48;
    Voice voices[MAXV];
    uint64_t clock = 0;
    uint64_t lastPlayed[NS] = {};
    Rng rng{99};

    // ---- levels ----
    float master = 0.8f, sfxVol = 1.f, musicVol = 0.6f, ambVol = 0.7f;
    bool muted = false;
    float peak = 0;

    // ---- listener ----
    Vec2 lc{WORLD / 2, WORLD / 2};
    float lhw = 500, lhh = 400, lzoom = 1;

    // ---- ducking ----
    float duckGain = 1.f, duckTarget = 1.f, duckTimer = 0.f;

    // ---- ambience ----
    struct Ambience {
        float fire = 0, water = 0, battle = 0;
        float tFire = 0, tWater = 0, tBattle = 0;
        OnePole rumble, wL, wR, windL, windR, bat;
        SVF waveL, waveR, hiss;
        float crack = 0, tt = 0;
    } amb;

    // ---- music ----
    enum Kind { PadFire, PadWater, BassFire, BassWater, PluckFire, BellWater, BrassLead, FluteLead, Kick, Snare, Hat, Taiko, Tom, Shaker };
    struct SynthVoice {
        bool on = false;
        int kind = 0;
        float freq = 440, ph = 0, ph2 = 0, age = 0, dur = 1, vel = 1, pan = 0, send = 0.2f, fc = 2000;
        float lpState = 0, prevN = 0;
        SVF svf;
    };
    static constexpr int MAXS = 40;
    SynthVoice sv[MAXS];

    struct Pattern {
        float bpm;
        int chords[8][4];
        int bass[8];
        int tonic;
        int lead[4][16];          // scale degree or -1
        int leadLen[4][16];
    };
    Pattern pat[3];

    Theme theme = Theme::Menu, targetTheme = Theme::Menu;
    float intensity = 0.4f, targetIntensity = 0.4f;
    float themeFade = 0.f;               // 0..1, music level during theme changes (starts silent)
    double stepAcc = 0;
    int stepNo = 0;
    Reverb revL{0, 0.84f}, revR{23, 0.84f};

    Rng nrng{7};

    // ---------------------------------------------------------------- build
    void buildBank() {
        auto& B = bank;
        auto add = [&](Sfx s, Buf b) { B[int(s)].push_back(std::move(b)); };
        for (int v = 0; v < VARIANTS[int(Sfx::SwordHit)]; ++v) add(Sfx::SwordHit, sfxSword(v));
        for (int v = 0; v < VARIANTS[int(Sfx::ArrowShoot)]; ++v) add(Sfx::ArrowShoot, sfxArrowShoot(v));
        for (int v = 0; v < VARIANTS[int(Sfx::ArrowHit)]; ++v) add(Sfx::ArrowHit, sfxArrowHit(v));
        for (int v = 0; v < VARIANTS[int(Sfx::FireCast)]; ++v) add(Sfx::FireCast, sfxFireCast(v));
        for (int v = 0; v < VARIANTS[int(Sfx::FireBlast)]; ++v) add(Sfx::FireBlast, sfxFireBlast(v));
        for (int v = 0; v < VARIANTS[int(Sfx::IceShoot)]; ++v) add(Sfx::IceShoot, sfxIceShoot(v));
        for (int v = 0; v < VARIANTS[int(Sfx::IceHit)]; ++v) add(Sfx::IceHit, sfxIceHit(v));
        for (int v = 0; v < VARIANTS[int(Sfx::WaterCast)]; ++v) add(Sfx::WaterCast, sfxWaterCast(v));
        for (int v = 0; v < VARIANTS[int(Sfx::WaterSplash)]; ++v) add(Sfx::WaterSplash, sfxWaterSplash(v));
        for (int v = 0; v < VARIANTS[int(Sfx::Heal)]; ++v) add(Sfx::Heal, sfxHeal(v));
        for (int v = 0; v < VARIANTS[int(Sfx::TitanSlam)]; ++v) add(Sfx::TitanSlam, sfxTitanSlam(v));
        for (int v = 0; v < VARIANTS[int(Sfx::DeathFire)]; ++v) add(Sfx::DeathFire, sfxDeathFire(v));
        for (int v = 0; v < VARIANTS[int(Sfx::DeathWater)]; ++v) add(Sfx::DeathWater, sfxDeathWater(v));
        for (int v = 0; v < VARIANTS[int(Sfx::UnitReady)]; ++v) add(Sfx::UnitReady, sfxUnitReady(v));
        for (Sfx s : {Sfx::UiClick, Sfx::UiSelect, Sfx::UiBuy, Sfx::UiError, Sfx::UiOrder, Sfx::UiPause}) add(s, sfxUi(s));
        add(Sfx::AlertHorn, sfxAlertHorn());
        add(Sfx::CaptureWin, sfxCaptureWin());
        add(Sfx::CaptureLose, sfxCaptureLose());
        add(Sfx::LordFall, sfxLordFall());
        add(Sfx::EmperorFall, sfxEmperorFall());
        add(Sfx::Inferno, sfxInferno());
        add(Sfx::TidalSurge, sfxTidalSurge());
        add(Sfx::Victory, sfxVictory());
        add(Sfx::Defeat, sfxDefeat());
    }

    // Three musical themes. Chord notes are MIDI numbers. Lead phrases are generated once from a
    // fixed seed so every run sounds the same, with a different melody every two bars.
    void buildMusic() {
        auto setChords = [](Pattern& p, std::initializer_list<std::initializer_list<int>> ch, std::initializer_list<int> bass) {
            int i = 0;
            for (auto& c : ch) { int j = 0; for (int n : c) p.chords[i][j++] = n; ++i; }
            i = 0;
            for (int b : bass) p.bass[i++] = b;
        };
        // Fire: D minor, driving
        pat[int(Theme::Fire)].bpm = 104;
        pat[int(Theme::Fire)].tonic = 62;
        setChords(pat[int(Theme::Fire)],
                  {{50, 53, 57, 62}, {50, 53, 57, 62}, {46, 50, 53, 58}, {48, 52, 55, 60},
                   {50, 53, 57, 62}, {43, 46, 50, 55}, {46, 50, 53, 58}, {45, 49, 52, 57}},
                  {38, 38, 34, 36, 38, 31, 34, 33});
        // Water: A minor, flowing
        pat[int(Theme::Water)].bpm = 82;
        pat[int(Theme::Water)].tonic = 69;
        setChords(pat[int(Theme::Water)],
                  {{45, 48, 52, 57}, {41, 45, 48, 53}, {48, 52, 55, 60}, {43, 47, 50, 55},
                   {45, 48, 52, 57}, {41, 45, 48, 53}, {43, 47, 50, 55}, {40, 43, 47, 52}},
                  {33, 29, 36, 31, 33, 29, 31, 28});
        // Menu: E minor, hopeful
        pat[int(Theme::Menu)].bpm = 90;
        pat[int(Theme::Menu)].tonic = 64;
        setChords(pat[int(Theme::Menu)],
                  {{40, 43, 47, 52}, {40, 43, 47, 52}, {48, 52, 55, 60}, {48, 52, 55, 60},
                   {43, 47, 50, 55}, {43, 47, 50, 55}, {38, 42, 45, 50}, {38, 42, 45, 50}},
                  {28, 28, 36, 36, 31, 31, 26, 26});

        for (int t = 0; t < 3; ++t) {
            Rng r(1000 + t * 77);
            int deg = 4;
            for (int ph = 0; ph < 4; ++ph) {
                for (int s = 0; s < 16; ++s) { pat[t].lead[ph][s] = -1; pat[t].leadLen[ph][s] = 0; }
                int s = 0;
                while (s < 16) {
                    const bool onBeat = (s % 4) == 0;
                    if (r.uni() < (onBeat ? 0.8f : 0.3f)) {
                        int len = onBeat ? 2 + int(r.uni() * 3) : 1 + int(r.uni() * 2);
                        len = std::min(len, 16 - s);
                        int move = int(r.uni() * 5) - 2;
                        deg = std::clamp(deg + move, 1, 9);
                        if (s == 0 && ph % 2 == 0) deg = (r.uni() < 0.5f) ? 4 : 2;      // start phrases on stable notes
                        pat[t].lead[ph][s] = deg;
                        pat[t].leadLen[ph][s] = len;
                        s += len;
                    } else {
                        ++s;
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------ playing
    int freeVoice() {
        for (int i = 0; i < MAXV; ++i) if (!voices[i].active) return i;
        int best = 0;
        double bestFrac = -1;
        for (int i = 0; i < MAXV; ++i) {
            double frac = voices[i].pos / double(std::max<size_t>(1, voices[i].len));
            if (frac > bestFrac) { bestFrac = frac; best = i; }
        }
        return best;
    }

    void trigger(Sfx s, int variant, float gain, float pan, float pitch) {
        const int si = int(s);
        if (bank[si].empty() || gain < 0.01f) return;
        const uint64_t gap = uint64_t(MIN_GAP[si] * SR);
        if (lastPlayed[si] != 0 && clock - lastPlayed[si] < gap) return;
        lastPlayed[si] = clock ? clock : 1;
        variant = std::clamp(variant, 0, int(bank[si].size()) - 1);
        Voice& v = voices[freeVoice()];
        const Buf& b = bank[si][variant];
        v.data = b.data();
        v.len = b.size();
        v.pos = 0;
        v.step = pitch;
        const float g = gain * LOUDNESS[si];
        pan = std::clamp(pan, -1.f, 1.f);
        v.gl = g * std::sqrt(0.5f * (1.f - pan));
        v.gr = g * std::sqrt(0.5f * (1.f + pan));
        v.active = true;
        if (DUCK[si][0] > 0) {
            duckTarget = std::min(duckTarget, 1.f - DUCK[si][0]);
            duckTimer = std::max(duckTimer, DUCK[si][1]);
        }
    }

    // ----------------------------------------------------------- music synth
    void startVoice(int kind, float freq, float dur, float vel, float pan, float send, float fc = 2000) {
        int idx = -1;
        float oldest = -1;
        for (int i = 0; i < MAXS; ++i) {
            if (!sv[i].on) { idx = i; break; }
            if (sv[i].age > oldest) { oldest = sv[i].age; idx = i; }
        }
        SynthVoice& v = sv[idx];
        v = SynthVoice();
        v.on = true; v.kind = kind; v.freq = freq; v.dur = dur; v.vel = vel; v.pan = pan; v.send = send; v.fc = fc;
        v.ph = nrng.uni();
        v.ph2 = nrng.uni();
    }

    float renderVoice(SynthVoice& v) {
        const float dt = 1.f / SR;
        const float a = v.age;
        float s = 0, rel = 1.f;
        float endAt = v.dur;
        switch (v.kind) {
        case PadFire: {
            v.ph += v.freq * dt; v.ph2 += v.freq * 1.006f * dt;
            float x = saw(v.ph) + saw(v.ph2) + saw(v.ph * 0.5f) * 0.5f;
            v.lpState += (1.f - std::exp(-TAU * v.fc / SR)) * (x - v.lpState);
            float env = std::min(a / 0.45f, 1.f);
            if (a > v.dur) rel = std::max(0.f, 1.f - (a - v.dur) / 0.7f);
            endAt = v.dur + 0.7f;
            s = v.lpState * env * rel * 0.075f;
            break;
        }
        case PadWater: {
            v.ph += v.freq * (1.f + 0.002f * std::sin(TAU * 0.3f * a)) * dt; v.ph2 += v.freq * 0.5f * dt;
            float x = std::sin(TAU * v.ph) + 0.35f * std::sin(TAU * v.ph * 2.002f) + 0.4f * tri(v.ph2);
            float env = std::min(a / 0.8f, 1.f);
            if (a > v.dur) rel = std::max(0.f, 1.f - (a - v.dur) / 1.0f);
            endAt = v.dur + 1.0f;
            s = x * env * rel * 0.07f;
            break;
        }
        case BassFire: {
            v.ph += v.freq * dt;
            float x = saw(v.ph) + std::sin(TAU * v.ph) * 1.2f;
            v.lpState += (1.f - std::exp(-TAU * 380.f / SR)) * (x - v.lpState);
            float env = std::min(a / 0.008f, 1.f) * std::exp(-a / 0.3f);
            endAt = 0.9f;
            s = v.lpState * env * 0.26f;
            break;
        }
        case BassWater: {
            v.ph += v.freq * dt;
            float x = std::sin(TAU * v.ph) + 0.3f * std::sin(TAU * v.ph * 2.f);
            float env = std::min(a / 0.02f, 1.f) * std::exp(-a / 0.55f);
            endAt = 1.6f;
            s = x * env * 0.24f;
            break;
        }
        case PluckFire: {
            v.ph += v.freq * dt;
            float cut = 3600.f * std::exp(-a / 0.07f) + 450.f;
            v.lpState += (1.f - std::exp(-TAU * cut / SR)) * (saw(v.ph) + 0.4f * sqr(v.ph * 1.004f) - v.lpState);
            float env = std::min(a / 0.004f, 1.f) * std::exp(-a / 0.16f);
            endAt = 0.7f;
            s = v.lpState * env * 0.15f;
            break;
        }
        case BellWater: {
            float idx = 2.2f * std::exp(-a / 0.28f);
            v.ph += v.freq * dt; v.ph2 += v.freq * 3.5f * dt;
            float x = std::sin(TAU * v.ph + idx * std::sin(TAU * v.ph2));
            float env = std::min(a / 0.003f, 1.f) * std::exp(-a / 0.65f);
            endAt = 2.4f;
            s = x * env * 0.1f;
            break;
        }
        case BrassLead: {
            float f = v.freq * (1.f + 0.004f * std::sin(TAU * 5.f * a) * smoothstep(0.15f, 0.4f, a));
            v.ph += f * dt; v.ph2 += f * 1.004f * dt;
            float cut = 700.f + 2400.f * std::exp(-a / 0.2f) + v.fc * 0.2f;
            v.lpState += (1.f - std::exp(-TAU * cut / SR)) * (saw(v.ph) + 0.6f * sqr(v.ph2) - v.lpState);
            float env = std::min(a / 0.035f, 1.f);
            if (a > v.dur) rel = std::max(0.f, 1.f - (a - v.dur) / 0.15f);
            endAt = v.dur + 0.15f;
            s = v.lpState * env * rel * 0.11f;
            break;
        }
        case FluteLead: {
            float f = v.freq * (1.f + 0.005f * std::sin(TAU * 5.3f * a) * smoothstep(0.1f, 0.35f, a));
            v.ph += f * dt;
            float breath = (nrng.bi() * 0.03f) * smoothstep(0.f, 0.05f, a);
            float x = std::sin(TAU * v.ph) + 0.18f * std::sin(TAU * v.ph * 2.f) + breath;
            float env = std::min(a / 0.07f, 1.f);
            if (a > v.dur) rel = std::max(0.f, 1.f - (a - v.dur) / 0.3f);
            endAt = v.dur + 0.3f;
            s = x * env * rel * 0.12f;
            break;
        }
        case Kick: {
            v.ph += (42.f + 95.f * std::exp(-a / 0.035f)) * dt;
            s = std::sin(TAU * v.ph) * std::exp(-a / 0.15f) * 0.55f + nrng.bi() * std::exp(-a / 0.003f) * 0.15f;
            endAt = 0.5f;
            break;
        }
        case Snare: {
            v.svf.run(nrng.bi(), 1900.f, 0.7f);
            v.ph += 185.f * dt;
            s = (v.svf.band * std::exp(-a / 0.09f) * 0.9f + std::sin(TAU * v.ph) * std::exp(-a / 0.05f) * 0.5f) * 0.3f;
            endAt = 0.4f;
            break;
        }
        case Hat: {
            float n = nrng.bi();
            float hp = n - v.prevN;
            v.prevN = n;
            s = hp * std::exp(-a / (v.dur > 0.5f ? 0.12f : 0.03f)) * 0.09f;
            endAt = 0.5f;
            break;
        }
        case Taiko: {
            v.ph += (62.f + 70.f * std::exp(-a / 0.06f)) * dt;
            v.lpState += (1.f - std::exp(-TAU * 260.f / SR)) * (nrng.bi() - v.lpState);
            s = (std::sin(TAU * v.ph) * std::exp(-a / 0.38f) + v.lpState * std::exp(-a / 0.06f) * 2.f) * 0.5f;
            endAt = 1.4f;
            break;
        }
        case Tom: {
            v.ph += (95.f + 90.f * std::exp(-a / 0.05f)) * dt;
            s = std::sin(TAU * v.ph) * std::exp(-a / 0.2f) * 0.38f;
            endAt = 0.8f;
            break;
        }
        case Shaker: {
            v.svf.run(nrng.bi(), 6500.f, 0.8f);
            s = v.svf.band * std::exp(-a / 0.045f) * 0.1f * std::min(a / 0.004f, 1.f);
            endAt = 0.3f;
            break;
        }
        }
        v.age += dt;
        if (v.age > endAt) v.on = false;
        return s * v.vel;
    }

    int  stepsPerBar() const { return 16; }

    void musicStep(int step, const Pattern& p, Theme th) {
        const float I = intensity;
        const int bar = (step / 16) % 8, s = step % 16;
        const float spb = 60.f / p.bpm;                 // seconds per beat
        const float barDur = spb * 4.f;
        const bool fire = th == Theme::Fire;
        const bool menu = th == Theme::Menu;

        // pad: one chord per bar
        if (s == 0) {
            for (int k = 0; k < 4; ++k) {
                float f = midiHz(float(p.chords[bar][k]));
                startVoice(fire ? PadFire : PadWater, f, barDur * 1.02f, 0.9f, (k - 1.5f) * 0.25f, 0.3f, 650.f + 900.f * I);
            }
        }
        // bass
        const float bassOn = smoothstep(0.2f, 0.35f, I);
        if (bassOn > 0.01f) {
            bool hit = false;
            if (fire) hit = (s == 0 || s == 3 || s == 6 || s == 8 || s == 11 || s == 14);
            else hit = (s == 0 || s == 6 || s == 8 || s == 14);
            if (menu) hit = (s == 0 || s == 8);
            if (hit) startVoice(fire ? BassFire : BassWater, midiHz(float(p.bass[bar]) + 12.f), 0.5f, bassOn * (s == 0 ? 1.f : 0.75f), 0.f, 0.1f);
        }
        // arpeggio
        if (fire) {
            static const int arp[8] = {0, 2, 1, 3, 2, 1, 3, 2};
            if ((s % 2) == 0 && I > 0.1f) {
                int k = arp[(s / 2) % 8];
                startVoice(PluckFire, midiHz(float(p.chords[bar][k] + 12)), 0.4f, 0.55f + 0.35f * I, ((s / 2) % 2) ? 0.3f : -0.3f, 0.25f);
            }
        } else {
            static const int arpW[16] = {0, -1, 2, -1, 3, -1, 2, 1, 0, -1, 2, -1, 3, 2, 1, -1};
            int k = arpW[s];
            bool dense = I > 0.5f || (s % 4 == 0);
            if (k >= 0 && dense)
                startVoice(BellWater, midiHz(float(p.chords[bar][k] + 24)), 1.5f, 0.6f + 0.3f * I, (k - 1.5f) * 0.3f, 0.55f);
        }
        // drums
        const float dr = smoothstep(0.4f, 0.55f, I);
        if (fire && dr > 0.01f) {
            if (s == 0 || s == 6 || s == 10) startVoice(Kick, 0, 0.3f, dr * (s == 0 ? 1.f : 0.8f), 0.f, 0.05f);
            if (s == 14 && I > 0.85f) startVoice(Kick, 0, 0.3f, dr * 0.7f, 0.f, 0.05f);
            if (s == 8) startVoice(Snare, 0, 0.3f, dr, 0.f, 0.25f);
            if ((s == 0 || s == 8) && I > 0.6f) startVoice(Taiko, 0, 1.f, dr * 0.9f, 0.f, 0.3f);
            if (bar % 4 == 3 && s >= 12 && I > 0.7f) startVoice(Tom, 0, 0.5f, 0.8f, (s - 13) * 0.3f, 0.3f);
            if ((s % 2) == 0) startVoice(Hat, 0, 0.1f, (s % 4 == 0 ? 0.8f : 0.55f) * smoothstep(0.55f, 0.7f, I), 0.2f, 0.1f);
            else if (I > 0.9f) startVoice(Hat, 0, 0.1f, 0.4f, -0.2f, 0.1f);
        } else if (dr > 0.01f) {
            if (s == 0 || (s == 10 && I > 0.6f)) startVoice(Kick, 0, 0.3f, dr * 0.55f, 0.f, 0.1f);
            if (s % 2 == 0 && I > 0.45f) startVoice(Shaker, 0, 0.1f, 0.6f, (s % 4) ? 0.25f : -0.25f, 0.2f);
            else if (s % 2 == 1 && I > 0.7f) startVoice(Shaker, 0, 0.1f, 0.3f, 0.f, 0.2f);
            if (s == 8 && I > 0.8f) startVoice(Taiko, 0, 1.f, 0.55f, 0.f, 0.4f);
        }
        // lead melody
        const float leadOn = smoothstep(fire ? 0.62f : 0.55f, fire ? 0.8f : 0.7f, I);
        if (leadOn > 0.01f || menu) {
            const int phase = (bar / 2) % 4 ;
            const int sIdx = (bar % 2 == 0) ? s : s;        // each phrase lasts 2 bars: pattern is played over both
            int deg = p.lead[phase][sIdx];
            if (deg >= 0) {
                static const int scale[7] = {0, 2, 3, 5, 7, 8, 10};
                float note = float(p.tonic + scale[deg % 7] + 12 * (deg / 7));
                float dur = p.leadLen[phase][sIdx] * (spb / 4.f) * 0.95f;
                float g = menu ? 0.55f : leadOn;
                if (bar % 2 == 1 && !menu) g *= 0.85f;
                startVoice(fire ? BrassLead : FluteLead, midiHz(note), dur, g, 0.f, fire ? 0.3f : 0.5f, 600.f);
            }
        }
    }

    // ---------------------------------------------------------------- mixing
    void mixBlock(float* out, int frames) {
        const float dt = 1.f / SR;
        const Pattern* p = &pat[int(theme)];
        double samplesPerStep = double(SR) * 60.0 / p->bpm / 4.0;

        for (int i = 0; i < frames; ++i) {
            // ---- theme switching with a short fade ----
            if (targetTheme != theme) {
                themeFade -= dt / 0.7f;
                if (themeFade <= 0) {
                    themeFade = 0;
                    theme = targetTheme;
                    for (auto& v : sv) v.on = false;
                    stepNo = 0;
                    stepAcc = 1e9;               // trigger step 0 immediately
                    p = &pat[int(theme)];
                    samplesPerStep = double(SR) * 60.0 / p->bpm / 4.0;
                }
            } else {
                themeFade = std::min(1.f, themeFade + dt / 1.5f);
            }
            intensity += (targetIntensity - intensity) * (1.f - std::exp(-dt / (targetIntensity > intensity ? 1.2f : 3.0f)));

            // ---- sequencer ----
            stepAcc += 1.0;
            if (stepAcc >= samplesPerStep) {
                stepAcc -= samplesPerStep;
                if (stepAcc > samplesPerStep) stepAcc = 0;
                if (themeFade > 0.02f) musicStep(stepNo, *p, theme);
                ++stepNo;
            }

            // ---- ducking ----
            if (duckTimer > 0) duckTimer -= dt;
            else duckTarget = 1.f;
            duckGain += (duckTarget - duckGain) * (1.f - std::exp(-dt / (duckTarget < duckGain ? 0.05f : 0.6f)));

            // ---- sfx voices ----
            float sl = 0, sr = 0;
            for (Voice& v : voices) {
                if (!v.active) continue;
                size_t i0 = size_t(v.pos);
                if (i0 + 1 >= v.len) { v.active = false; continue; }
                float fr = float(v.pos - double(i0));
                float s = v.data[i0] * (1.f - fr) + v.data[i0 + 1] * fr;
                sl += s * v.gl;
                sr += s * v.gr;
                v.pos += v.step;
            }

            // ---- music voices ----
            float ml = 0, mr = 0, sendSum = 0;
            for (SynthVoice& v : sv) {
                if (!v.on) continue;
                float s = renderVoice(v);
                float pl = std::sqrt(0.5f * (1.f - v.pan)), pr = std::sqrt(0.5f * (1.f + v.pan));
                ml += s * pl;
                mr += s * pr;
                sendSum += s * v.send;
            }
            ml += revL.run(sendSum) * 0.9f;
            mr += revR.run(sendSum) * 0.9f;
            const float mg = musicVol * themeFade * themeFade * duckGain;
            ml *= mg; mr *= mg;

            // ---- ambience ----
            float al = 0, ar = 0;
            {
                Ambience& A = amb;
                const float k = 1.f - std::exp(-dt / 0.8f);
                A.fire += (A.tFire - A.fire) * k;
                A.water += (A.tWater - A.water) * k;
                A.battle += (A.tBattle - A.battle) * k;
                A.tt += dt;
                if (A.fire > 0.003f) {
                    float rum = A.rumble.run(nrng.bi(), 75.f) * 5.f * (0.7f + 0.3f * std::sin(TAU * 0.13f * A.tt));
                    if (nrng.uni() < 0.0005f) A.crack = nrng.uni();
                    A.crack *= 0.9945f;
                    float n = nrng.bi();
                    float c = (n - A.hiss.low) * A.crack;
                    A.hiss.low += 0.35f * (n - A.hiss.low);
                    al += (rum * 0.55f + c * 0.5f) * A.fire;
                    ar += (rum * 0.55f + c * 0.5f * (nrng.uni() < 0.5f ? 1.f : 0.3f)) * A.fire;
                }
                if (A.water > 0.003f) {
                    float swell = 0.5f + 0.5f * std::sin(TAU * 0.11f * A.tt);
                    float swell2 = 0.5f + 0.5f * std::sin(TAU * 0.07f * A.tt + 1.7f);
                    A.waveL.run(nrng.bi(), 380.f + 650.f * swell, 0.9f);
                    A.waveR.run(nrng.bi(), 380.f + 650.f * swell2, 0.9f);
                    float wl = A.waveL.band * swell * swell * 1.6f;
                    float wr = A.waveR.band * swell2 * swell2 * 1.6f;
                    float windL = A.windL.run(nrng.bi(), 520.f) * 0.7f * (0.4f + 0.6f * swell2);
                    float windR = A.windR.run(nrng.bi(), 520.f) * 0.7f * (0.4f + 0.6f * swell);
                    al += (wl + windL * 0.35f) * A.water;
                    ar += (wr + windR * 0.35f) * A.water;
                }
                if (A.battle > 0.003f) {
                    float b = A.bat.run(nrng.bi(), 160.f) * 3.f * (0.6f + 0.4f * std::sin(TAU * 0.4f * A.tt));
                    al += b * 0.35f * A.battle;
                    ar += b * 0.35f * A.battle;
                }
                al *= ambVol * 0.55f * (0.55f + 0.45f * duckGain);
                ar *= ambVol * 0.55f * (0.55f + 0.45f * duckGain);
            }

            float l = (sl * sfxVol + ml + al) * master;
            float r = (sr * sfxVol + mr + ar) * master;
            if (muted) l = r = 0;
            l = std::tanh(l * 0.95f);
            r = std::tanh(r * 0.95f);
            peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
            out[i * 2] = l;
            out[i * 2 + 1] = r;
        }
        clock += uint64_t(frames);
    }
};

// ============================================================ Audio API =====

Audio::Audio() : d_(new Impl) {}
Audio::~Audio() { shutdown(); delete d_; }

const char* Audio::name(Sfx s) { return SFX_NAMES[int(s)]; }
int Audio::variants(Sfx s) const { return int(d_->bank[int(s)].size()); }
const std::vector<float>& Audio::sample(Sfx s, int variant) const { return d_->bank[int(s)][size_t(variant)]; }
float Audio::peakSinceReset() { float p = d_->peak; d_->peak = 0; return p; }
uint64_t Audio::framesMixed() const { return d_->clock; }
int Audio::activeVoices() const {
    int n = 0;
    for (auto& v : d_->voices) n += v.active;
    return n;
}

static void SDLCALL audioCallback(void* ud, Uint8* stream, int len) {
    auto* d = static_cast<Audio::Impl*>(ud);
    d->mixBlock(reinterpret_cast<float*>(stream), len / int(sizeof(float) * 2));
}

bool Audio::init(const Settings& s, bool openDevice) {
    d_->buildBank();
    d_->buildMusic();
    applySettings(s);
    if (!openDevice) return true;

    if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "audio unavailable: %s\n", SDL_GetError());
        return false;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = int(SR);
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = audioCallback;
    want.userdata = d_;
    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (!dev_) {
        std::fprintf(stderr, "audio device unavailable: %s\n", SDL_GetError());
        return false;
    }
    if (have.freq != int(SR) || have.format != AUDIO_F32SYS || have.channels != 2) {
        std::fprintf(stderr, "audio device gave an unexpected format (%d Hz, %d ch), running silent\n", have.freq, have.channels);
        SDL_CloseAudioDevice(dev_);
        dev_ = 0;
        return false;
    }
    SDL_PauseAudioDevice(dev_, 0);
    return true;
}

void Audio::shutdown() {
    if (dev_) {
        SDL_CloseAudioDevice(dev_);
        dev_ = 0;
    }
}

namespace {
struct Lock {
    SDL_AudioDeviceID dev;
    explicit Lock(SDL_AudioDeviceID d) : dev(d) { if (dev) SDL_LockAudioDevice(dev); }
    ~Lock() { if (dev) SDL_UnlockAudioDevice(dev); }
};
} // namespace

void Audio::applySettings(const Settings& s) {
    Lock l(dev_);
    d_->master = s.master;
    d_->sfxVol = s.sfx;
    d_->musicVol = s.music;
    d_->ambVol = s.ambience;
}

void Audio::setMuted(bool m) { Lock l(dev_); muted_ = m; d_->muted = m; }

void Audio::setListener(Vec2 center, float halfW, float halfH, float zoom) {
    Lock l(dev_);
    d_->lc = center;
    d_->lhw = std::max(50.f, halfW);
    d_->lhh = std::max(50.f, halfH);
    d_->lzoom = zoom;
}

void Audio::play(Sfx s, float gain, float pan, float pitch, int variant) {
    Lock l(dev_);
    int n = int(d_->bank[int(s)].size());
    if (n == 0) return;
    int v = variant >= 0 ? variant % n : int(d_->rng.uni() * n) % n;
    d_->trigger(s, v, gain, pan, pitch * (1.f + 0.04f * d_->rng.bi()));
}

void Audio::playAt(Sfx s, Vec2 pos, float gain, float pitch) {
    Lock l(dev_);
    Impl& d = *d_;
    const float dx = (pos.x - d.lc.x) / d.lhw, dy = (pos.y - d.lc.y) / d.lhh;
    const float dd = std::max(std::abs(dx), std::abs(dy));
    float g = dd <= 1.f ? 1.f : std::max(0.f, 1.f - (dd - 1.f) * 1.3f);
    g *= std::clamp(d.lzoom * 1.15f, 0.4f, 1.f);
    if (g < 0.04f) return;
    int n = int(d.bank[int(s)].size());
    if (n == 0) return;
    int v = int(d.rng.uni() * n) % n;
    d.trigger(s, v, gain * g, std::clamp(dx, -1.f, 1.f) * 0.75f, pitch * (1.f + 0.07f * d.rng.bi()));
}

void Audio::handleEvent(const GameEvent& e, int player) {
    const bool fire = e.team == Empire::Fire;
    const bool mine = player >= 0 && idx(e.team) == player;
    switch (e.type) {
    case EventType::Melee:
        if (e.unit == UnitType::Titan) playAt(Sfx::TitanSlam, e.pos, 1.f);
        else playAt(Sfx::SwordHit, e.pos, 0.9f);
        break;
    case EventType::Shoot:
        if (e.unit == UnitType::Archer) playAt(fire ? Sfx::ArrowShoot : Sfx::IceShoot, e.pos, 0.8f);
        else playAt(fire ? Sfx::FireCast : Sfx::WaterCast, e.pos, e.unit == UnitType::Mage ? 0.9f : 0.7f);
        break;
    case EventType::Impact:
        if (e.unit == UnitType::Archer) playAt(fire ? Sfx::ArrowHit : Sfx::IceHit, e.pos, 0.8f);
        else if (fire) playAt(Sfx::FireBlast, e.pos, 0.35f, 1.3f);
        else playAt(Sfx::WaterSplash, e.pos, 0.6f);
        break;
    case EventType::Splash: playAt(Sfx::FireBlast, e.pos, 0.9f); break;
    case EventType::Heal:   playAt(Sfx::Heal, e.pos, 0.7f); break;
    case EventType::Death:
        if (e.unit == UnitType::Emperor || e.unit == UnitType::Lord) break;     // have their own sounds
        playAt(fire ? Sfx::DeathFire : Sfx::DeathWater, e.pos, e.unit == UnitType::Titan ? 1.2f : 0.8f, e.unit == UnitType::Titan ? 0.7f : 1.f);
        break;
    case EventType::Spawn:
        if (mine) play(Sfx::UnitReady, 0.7f, 0.f, 1.f, fire ? 0 : 1);   // brass for Fire, bell for Water
        break;
    case EventType::LordAttacked:
    case EventType::EmperorAttacked:
        if (mine) play(Sfx::AlertHorn, 0.9f);
        break;
    case EventType::LordFell:    playAt(Sfx::LordFall, e.pos, 1.f); break;
    case EventType::EmperorFell: play(Sfx::EmperorFall, 1.f); break;
    case EventType::RegionCaptured:
        if (player < 0 || mine) play(Sfx::CaptureWin, 0.9f);
        else play(Sfx::CaptureLose, 0.9f);
        break;
    case EventType::Inferno:     playAt(Sfx::Inferno, e.pos, 1.f); break;
    case EventType::TidalSurge:  playAt(Sfx::TidalSurge, e.pos, 1.f); break;
    case EventType::Hurt: break;
    }
}

void Audio::setMusic(Theme t, float intensity) {
    Lock l(dev_);
    d_->targetTheme = t;
    d_->targetIntensity = std::clamp(intensity, 0.f, 1.f);
}

void Audio::setAmbience(float fire, float water, float battle) {
    Lock l(dev_);
    d_->amb.tFire = std::clamp(fire, 0.f, 1.f);
    d_->amb.tWater = std::clamp(water, 0.f, 1.f);
    d_->amb.tBattle = std::clamp(battle, 0.f, 1.f);
}

void Audio::duck(float amount, float seconds) {
    Lock l(dev_);
    d_->duckTarget = std::min(d_->duckTarget, 1.f - amount);
    d_->duckTimer = std::max(d_->duckTimer, seconds);
}

void Audio::mix(float* out, int frames) {
    Lock l(dev_);
    d_->mixBlock(out, frames);
}

bool writeWav(const std::string& path, const std::vector<float>& st, int rate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    const uint32_t frames = uint32_t(st.size() / 2), dataBytes = frames * 4, chunk = 36 + dataBytes;
    auto w32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto w16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4); w32(chunk); f.write("WAVEfmt ", 8);
    w32(16); w16(1); w16(2); w32(uint32_t(rate)); w32(uint32_t(rate) * 4); w16(4); w16(16);
    f.write("data", 4); w32(dataBytes);
    for (float v : st) {
        int16_t s = int16_t(std::clamp(v, -1.f, 1.f) * 32767.f);
        f.write(reinterpret_cast<const char*>(&s), 2);
    }
    return bool(f);
}

} // namespace ew
