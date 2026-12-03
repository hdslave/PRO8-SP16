// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO8 effects: BBD chorus (I / II / I+II, rate, depth, mix), delay (tape / BBD / digital ping-pong, free or tempo-synced),
// reverb (plate / hall / cloud with shimmer). Runs after the voice engine (mono in, stereo out); the engine itself is untouched.
// Parameters are stored with each preset as 20 values 0..65535 (FX_KEYS order), see app/p800app.mm (SysEx block 0x7D, .fxp).
#pragma once
#include <cmath>
#include "p800_math.h"
#include <cstdint>
#include <vector>
#include <algorithm>
#include <array>

namespace p800fx {

[[maybe_unused]] static const char* FX_KEYS[] = {"ch_on", "ch_mode", "ch_rate", "ch_depth", "ch_mix",
                                "dl_on", "dl_type", "dl_sync", "dl_time", "dl_div", "dl_fb", "dl_tone", "dl_mix",
                                "rv_on", "rv_type", "rv_size", "rv_pre", "rv_damp", "rv_mix", "rv_shim"};
constexpr int FX_N = 20;
// delay divisions in beats: 1/2, 1/4 dotted, 1/4, 1/8 dotted, 1/4 triplet, 1/8, 1/8 triplet, 1/16 dotted, 1/16, 1/16 triplet, 1/32
static const double DL_BEATS[11] = {2.0, 1.5, 1.0, 0.75, 2.0 / 3, 0.5, 1.0 / 3, 0.375, 0.25, 1.0 / 6, 0.125};
// defaults (0..65535): chorus off, mode I, rate/depth centre, mix 50 %; delay off, tape, synced 1/8 dotted, fb 35 %,
// tone centre, mix 25 %; reverb off, hall, size 55 %, pre 15 %, damp 40 %, mix 25 %, shimmer 0
// enums: index i is stored as i * 21846 (3 choices) or i * 5958 + 100 (11 delay divisions); switches 0 / 65535
static const uint16_t FX_DEFAULT[FX_N] = {0, 0, 32768, 32768, 32768,
                                          0, 0, 65535, 26000, 3 * 5958 + 100, 23000, 32768, 16384,
                                          0, 21846, 36000, 9830, 26214, 16384, 0};

static const double PI = 3.14159265358979323846;
struct OnePole { double a = 0, z = 0; void lp(double hz, double sr) { a = 1.0 - p800math::exp(-2 * PI * hz / sr); } double operator()(double x) { z += a * (x - z); return z; } };
struct Line {   // circular delay line with cubic (Hermite) fractional read
    std::vector<float> b; int w = 0, m = 0;
    void init(int n) { int s = 1; while (s < n + 4) s <<= 1; b.assign(s, 0.f); m = s - 1; w = 0; }
    void push(double x) { b[w] = (float)x; w = (w + 1) & m; }
    double tap(double d) const {   // d samples back (>= 1)
        const double p = w - d;
#ifdef PRO8_SP16
        // The allocated delay lines keep both operands in the 32-bit range.
        const int truncated = static_cast<int>(p);
        const int i = truncated - (truncated > p);
#else
        const int i = static_cast<int>(p800math::floor(p));
#endif
        const double f = p - i;
        double y0 = b[(i - 1) & m], y1 = b[i & m], y2 = b[(i + 1) & m], y3 = b[(i + 2) & m];
        double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    double at(int d) const { return b[(w - d) & m]; }
};
struct Allpass { Line l; int d = 1; double g = 0.6; void init(int n, double gg) { l.init(n + 2); d = n; g = gg; }
    double operator()(double x) { double v = l.at(d); double u = x + g * v; l.push(u); return v - g * u; } };

class FX {
public:
    explicit FX(double sr = 48000) { set_sample_rate(sr); for (int k = 0; k < FX_N; ++k) p[k] = FX_DEFAULT[k]; }
    void set_sample_rate(double s) {
        sr = s; ch.init((int)(0.03 * sr)); dlL.init((int)(2.6 * sr)); dlR.init((int)(2.6 * sr)); pre.init((int)(0.25 * sr));
        static const double PL[8] = {0.0213, 0.0279, 0.0331, 0.0397, 0.0437, 0.0491, 0.0553, 0.0617};   // seconds, mutually prime-ish
        for (int i = 0; i < 8; ++i) { fdn[i].init((int)(PL[i] * 2.6 * sr) + 64); base[i] = PL[i]; }
        static const double DF[4] = {0.0047, 0.0036, 0.0127, 0.0093};
        for (int i = 0; i < 4; ++i) dif[i].init((int)(DF[i] * sr), 0.7);
        sh.init((int)(0.2 * sr)); tone_l.lp(9000, sr); tone_r.lp(9000, sr);
        bbd_a = 1.0 - p800math::exp(-2 * PI * 9000 / sr);
        dirty = AllGroups;
#ifdef PRO8_SP16
        chSamples = dlSamples = rvSamples = 0;
#endif
    }
    void set(int k, int v) {
        if (k < 0 || k >= FX_N) return;
        const int value = std::clamp(v, 0, 65535);
        if (p[k] == value) return;
        p[k] = value;
        dirty |= k < 5 ? Chorus : k < 13 ? Delay : Reverb;
    }
    bool bypassed() const { return p[0] <= 32767 && p[5] <= 32767 && p[13] <= 32767; }
    int get(int k) const { return p[k]; }
    void set_tempo(double b) {
        const double tempo = std::max(20.0, b);
        if (bpm != tempo) dirty |= Delay;
        bpm = tempo;
    }
    void reset() { for (auto& f : fdn) std::fill(f.b.begin(), f.b.end(), 0.f); std::fill(dlL.b.begin(), dlL.b.end(), 0.f); std::fill(dlR.b.begin(), dlR.b.end(), 0.f); }
#ifdef PRO8_SP16
    void reset_runtime() {
        // Every writer starts at zero after reset. Before its first wrap only
        // the prefix can contain audio, even if a program bypassed this group.
        auto clear = [](Line& line, size_t samples) {
            std::fill_n(line.b.begin(), std::min(samples, line.b.size()), 0.f);
            line.w = 0;
        };
        clear(ch, chSamples);
        clear(dlL, dlSamples);
        clear(dlR, dlSamples);
        clear(pre, rvSamples);
        clear(sh, rvSamples);
        for (auto& line : fdn) clear(line, rvSamples);
        for (auto& filter : dif) clear(filter.l, rvSamples);
        chSamples = dlSamples = rvSamples = 0;
        ph1 = wph = fph = mph = gph = hp_z = 0;
        ph2 = 0.25; dcur = 12000;
        std::fill_n(dz, 8, 0.0);
        tone_l.z = tone_r.z = bl1 = bl2 = br1 = br2 = 0;
    }
#endif

    // mono in -> stereo out (in place safe for L == in)
    void process(const float* in, float* L, float* R, int n) {
        const bool chOn = p[0] > 32767, dlOn = p[5] > 32767, rvOn = p[13] > 32767;
#ifdef PRO8_SP16
        if (!chOn && !dlOn && !rvOn) {
            if (R != in) std::copy_n(in, n, R);
            if (L != in) std::copy_n(in, n, L);
            return;
        }
        // Count frames per group once per block. Saturate on long-running tracks.
        const auto countWrites = [n](size_t& count) { count += std::min(size_t(n), SIZE_MAX - count); };
        if (chOn) countWrites(chSamples);
        if (dlOn) countWrites(dlSamples);
        if (rvOn) countWrites(rvSamples);
#endif
        if (dirty) {
            if (dirty & Chorus) update_chorus();
            if (dirty & Delay) update_delay();
            if (dirty & Reverb) update_reverb();
            dirty = 0;
        }
        const auto& c = coefficients;

        for (int i = 0; i < n; ++i) {
            double x = in[i], l = x, r = x;
            if (chOn) {
                ph1 += c.chStep1; if (ph1 >= 1) ph1 -= 1; ph2 += c.chStep2; if (ph2 >= 1) ph2 -= 1;
                auto tri = [](double ph) { return ph < 0.5 ? 4 * ph - 1 : 3 - 4 * ph; };
                double m = c.chMode == 2 ? 0.6 * tri(ph1) + 0.4 * tri(ph2) : tri(ph1);
                ch.push(x);
                double wl = bbd_l(ch.tap(c.chBase + c.chDepth * (1 + m) * 0.5 + 1));
                double wr = bbd_r(ch.tap(c.chBase + c.chDepth * (1 - m) * 0.5 + 1));
                l = x + c.chMix * (wl - x * 0.0); r = x + c.chMix * (wr - x * 0.0);
                l *= c.chLevel; r *= c.chLevel;
            }
            if (dlOn) {
                dcur += (c.dlTarget - dcur) * (c.dlType == 0 ? 0.00008 : 0.0004);
                double wob = 0;
                if (c.dlType == 0) { wph += c.wowStep; fph += c.flutterStep; if (wph >= 1) wph -= 1; if (fph >= 1) fph -= 1; wob = (0.0011 * p800math::sin_phase(2 * PI * wph) + 0.00018 * p800math::sin_phase(2 * PI * fph)) * sr; }
                if (c.dlType == 1) { wph += c.wowStep; if (wph >= 1) wph -= 1; wob = 0.0007 * p800math::sin_phase(2 * PI * wph) * sr; }
                double d = std::max(2.0, dcur + wob), yl, yr;
                if (c.dlType == 2) {   // digital ping-pong: L -> R -> L
                    yl = dlL.tap(d); yr = dlR.tap(d);
                    double fl = tone_l(yl), fr = tone_r(yr);
                    dlL.push(0.5 * (l + r) + c.dlFeedback * fr); dlR.push(c.dlFeedback * fl);
                    yl = fl; yr = fr;
                } else {             // tape / BBD: one line, saturated, darker on every pass; R reads a little later for width
                    yl = dlL.tap(d); yr = dlL.tap(d + c.dlWidth);
                    double f = tone_l(yl); hp_z += hp_a * (f - hp_z); f -= hp_z;
                    f = p800math::tanh(c.dlDrive * f) / c.dlDrive;
                    dlL.push(0.5 * (l + r) + c.dlFeedback * f);
                    yl = tone_r(yl); yr = yr * 0.95;
                }
                l += c.dlMix * yl; r += c.dlMix * yr;
            }
            if (rvOn) {
                pre.push(0.5 * (l + r)); double s = c.preN > 0 ? pre.at(c.preN) : 0.5 * (l + r);
                for (auto& a : dif) s = a(s);
                double o[8];
                mph += c.rvStep; if (mph >= 1) mph -= 1;
#ifdef PRO8_SP16
                const double phase = 2 * PI * mph;
                const double sine = p800math::sin_phase(phase), cosine = p800math::sin_phase(phase + PI * 0.5);
                constexpr double diagonal = 0.7071067811865475244;
                const double rising = (sine + cosine) * diagonal, falling = (cosine - sine) * diagonal;
                const double modulation[] = {sine, rising, cosine, falling, -sine, -rising, -cosine, -falling};
#endif
                for (int k = 0; k < 8; ++k) {
#ifdef PRO8_SP16
                    double md = c.rvDepth * modulation[k];
#else
                    double md = c.rvDepth * p800math::sin(2 * PI * (mph + k * 0.125));
#endif
                    o[k] = fdn[k].tap(std::max(4.0, c.rvDelay[k] + md)); dz[k] += c.rvDamping * (o[k] - dz[k]); o[k] = dz[k];
                }
                double sum = 0; for (int k = 0; k < 8; ++k) sum += o[k]; sum *= 0.25;   // Householder: o - 2/N sum
                double shv = 0;
                if (c.shimmer > 0) {   // octave up: two crossfaded grains reading at double speed
                    sh.push(0.5 * (o[0] + o[3]));
                    gph += c.grainStep; if (gph >= 1) gph -= 1;
                    auto grain = [&](double ph) { double d = c.grainLength * (1 - ph) + 2; return sh.tap(d) * p800math::sin_phase(PI * ph); };
                    const double shifted = gph + 0.5;
                    shv = c.shimmer * 0.18 * (grain(gph) + grain(shifted < 1.0 ? shifted : shifted - 1.0));
                }
                for (int k = 0; k < 8; ++k)
                    fdn[k].push(c.rvGain[k] * (o[k] - sum) + (k & 1 ? -s : s) * 0.5 + (k < 2 ? shv * c.rvGain[k] : 0));
                double wl = o[0] - o[2] + o[4] - o[6], wr = o[1] - o[3] + o[5] - o[7];
                l += c.rvMix * 0.7 * wl; r += c.rvMix * 0.7 * wr;
            }
            L[i] = (float)l; R[i] = (float)r;
        }
    }
private:
    struct Coefficients {
        int chMode, dlType, preN;
        double chStep1, chStep2, chDepth, chBase, chMix, chLevel;
        double dlTarget, dlFeedback, dlMix, dlDrive, dlWidth, wowStep, flutterStep;
        double rvStep, rvDepth, rvDamping, rvMix, shimmer, grainStep, grainLength;
        double rvGain[8], rvDelay[8];
    } coefficients{};
    enum : unsigned { Chorus = 1, Delay = 2, Reverb = 4, AllGroups = Chorus | Delay | Reverb };
    unsigned dirty = AllGroups;
#ifdef PRO8_SP16
    size_t chSamples = 0, dlSamples = 0, rvSamples = 0;
#endif
    double normalized(int k) const { return p[k] / 65535.0; }

    void update_chorus() {
        auto& c = coefficients;
        c.chMode = std::min(2, p[1] * 3 / 65536);

        const double rmul = p800math::pow(4.0, 2 * normalized(2) - 1);
        c.chStep1 = ((c.chMode == 1 ? 0.83 : 0.5) * rmul) / sr;
        c.chStep2 = (0.83 * rmul) / sr;
        c.chDepth = (c.chMode == 1 ? 2.2e-3 : 1.6e-3) * (2 * normalized(3)) * sr;
        c.chBase = 3.6e-3 * sr;
        c.chMix = normalized(4);
        c.chLevel = 1.0 / (1 + 0.5 * c.chMix);
    }
    void update_delay() {
        auto& c = coefficients;
        c.dlType = std::min(2, p[6] * 3 / 65536);
        const double dsec = p[7] > 32767 ? DL_BEATS[std::min(10, p[9] * 11 / 65536)] * 60.0 / bpm
                                        : 0.01 * p800math::pow(200.0, normalized(8));
        c.dlTarget = std::min(dsec, 2.5) * sr;
        c.dlFeedback = 0.95 * normalized(10);
        c.dlMix = normalized(12);
        c.dlDrive = c.dlType == 0 ? 1.6 : 1.2;
        c.dlWidth = 0.011 * sr;
        c.wowStep = (c.dlType == 0 ? 0.55 : 0.3) / sr;
        c.flutterStep = 5.8 / sr;
        const double toneHz = c.dlType == 0 ? 1500 * p800math::pow(6.0, normalized(11)) :
                              c.dlType == 1 ? 900 * p800math::pow(5.0, normalized(11)) : 2500 * p800math::pow(7.0, normalized(11));
        tone_l.lp(toneHz, sr); tone_r.lp(toneHz, sr);
        hp_a = 1.0 - p800math::exp(-2 * PI * 70 / sr);
    }
    void update_reverb() {
        auto& c = coefficients;
        const int rvType = std::min(2, p[14] * 3 / 65536);
        const double size = normalized(15), damp = normalized(17);
        const double rt60 = rvType == 0 ? 0.6 + 3.4 * size : rvType == 1 ? 1.2 + 7.0 * size : 3.0 + 17.0 * size;
        const double scale = rvType == 0 ? 0.55 + 0.25 * size : rvType == 1 ? 0.9 + 0.6 * size : 1.4 + 1.2 * size;
        const double dampHz = (rvType == 0 ? 12000 : rvType == 1 ? 8000 : 6000) * p800math::pow(0.12, damp);
        c.rvDamping = 1.0 - p800math::exp(-2 * PI * dampHz / sr);
        c.rvStep = (rvType == 2 ? 0.35 : 0.8) / sr;
        c.rvDepth = (rvType == 2 ? 0.0024 : rvType == 1 ? 0.0006 : 0.0003) * sr;
        c.rvMix = normalized(18);
        c.shimmer = rvType == 2 ? normalized(19) : 0.0;
        c.preN = static_cast<int>(normalized(16) * 0.2 * sr);
        c.grainLength = 0.1 * sr;
        c.grainStep = 1.0 / c.grainLength;
        for (int i = 0; i < 8; ++i) {
            c.rvDelay[i] = base[i] * scale * sr;
            c.rvGain[i] = p800math::pow(10.0, -3.0 * c.rvDelay[i] / (rt60 * sr)) * (1.0 - 0.12 * c.shimmer);
        }
        for (auto& stage : dif) stage.g = rvType == 0 ? 0.75 : 0.65;
    }

    double sr = 48000, bpm = 120;
    int p[FX_N];
    Line ch, dlL, dlR, pre, sh; std::array<Line, 8> fdn; std::array<Allpass, 4> dif; double base[8] = {};
    double ph1 = 0, ph2 = 0.25, wph = 0, fph = 0, mph = 0, gph = 0, dcur = 12000, hp_a = 0, hp_z = 0, dz[8] = {};
    OnePole tone_l, tone_r;
    double bbd_a = 0, bl1 = 0, bl2 = 0, br1 = 0, br2 = 0;
    double bbd_l(double x) { bl1 += bbd_a * (x - bl1); bl2 += bbd_a * (bl1 - bl2); return bl2; }   // BBD anti-alias / reconstruction
    double bbd_r(double x) { br1 += bbd_a * (x - br1); br2 += bbd_a * (br1 - br2); return br2; }
};

}  // namespace p800fx
