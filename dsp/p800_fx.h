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
#ifdef PRO8_SP16
inline const double LOG2_TEN = p800math::log2(10.0);
#endif
inline double flush_denorm(double x) { return std::fabs(x) < 1e-30 ? 0.0 : x; }
struct OnePole {
    double a = 0, z = 0;
    void lp(double hz, double sr) { a = 1.0 - p800math::exp(-2 * PI * std::min(hz, 0.45 * sr) / sr); }
    double operator()(double x) { z = flush_denorm(z + a * (x - z)); return z; }
};
struct Line {   // circular delay line with cubic (Hermite) fractional read
    // A cleared line reads silence until each slot has been written again. Until the write position first wraps after
    // a clear, the written slots are the w slots behind it; once it has wrapped (full), reads skip that check.
    std::vector<float> b; int w = 0, m = 0; bool full = false; double maxTap = -2;
    void init(int n) { int s = 1; while (s < n + 8) s <<= 1; b.assign(s, 0.f); m = s - 1; maxTap = m - 2; clear(); }
    void clear() { w = 0; full = false; }
    float read(int idx) const {
        const int dist = ((w - idx - 1) & m) + 1;
        return full || dist <= w ? b[idx & m] : 0.f;
    }
    void push(double x) { b[w] = (float)x; w = (w + 1) & m; if (w == 0) full = true; }
    double tap(double d) const {   // d samples back (>= 2)
        if (!(d >= 2.0 && d <= maxTap)) {   // in range, the checks below leave d unchanged
            if (!std::isfinite(d) || m < 3) return 0;
            d = std::clamp(d, 2.0, (double)(m - 2));
        }
        const double p = w - d;
#ifdef PRO8_SP16
        // The allocated delay lines keep both operands in the 32-bit range.
        const int truncated = static_cast<int>(p);
        const int i = truncated - (truncated > p);
#else
        const int i = static_cast<int>(p800math::floor(p));
#endif
        const double f = p - i;
        double y0, y1, y2, y3;
#ifdef PRO8_SP16
        // Before the first wrap all initialized samples are in [0,w).
        // A window straddling either boundary still needs the checked reads.
        if (!full && i + 2 < 0) return 0.0;
        if (!full && i >= 1 && i + 2 < w) {
            y0 = b[i - 1]; y1 = b[i]; y2 = b[i + 1]; y3 = b[i + 2];
        } else
#endif
        if (full) { y0 = b[(i - 1) & m]; y1 = b[i & m]; y2 = b[(i + 1) & m]; y3 = b[(i + 2) & m]; }
        else { y0 = read(i - 1); y1 = read(i); y2 = read(i + 1); y3 = read(i + 2); }
        double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    double at(int d) const {
        if (full && d > 0 && d <= m) return b[(w - d) & m];
        if (d <= 0 || m < 1) return 0.0;
        const int idx = w - std::min(d, m);
        return full ? b[idx & m] : read(idx);
    }
};
struct Allpass {
#ifdef PRO8_SP16
    // A fixed integral delay can replace the expired sample in its own slot.
    // Clearing is constant-time, including when a reverb type changes live.
    std::vector<float> ring;
    unsigned pos = 0;
    bool full = false;
    double g = 0.6;
    void init(int n, double gg) { ring.resize(std::max(1, n)); g = gg; clear(); }
    void clear() { pos = 0; full = false; }
    double operator()(double x) {
        const double v = full ? ring[pos] : 0.0;
        const double u = x + g * v;
        ring[pos] = float(u);
        if (++pos == ring.size()) { pos = 0; full = true; }
        return v - g * u;
    }
#else
    Line l; int d = 1; double g = 0.6;
    void init(int n, double gg) { l.init(n + 4); d = std::max(1, n); g = gg; }
    void clear() { l.clear(); }
    double operator()(double x) { double v = l.at(d); double u = x + g * v; l.push(u); return v - g * u; }
#endif
};

class FX {
public:
    explicit FX(double sr = 48000) {
        for (int k = 0; k < FX_N; ++k) p[k] = FX_DEFAULT[k];
        set_sample_rate(sr);
    }
    void set_sample_rate(double s) {
        if (!std::isfinite(s) || s < 8000.0) s = 48000.0;
        sr = s;
        ch.init((int)(0.03 * sr) + 8);
        dlL.init((int)(2.6 * sr) + 8);
        dlR.init((int)(2.6 * sr) + 8);
        pre.init((int)(0.25 * sr) + 8);
        static const double PL[8] = {0.0213, 0.0279, 0.0331, 0.0397, 0.0437, 0.0491, 0.0553, 0.0617};   // seconds, mutually prime-ish
        for (int i = 0; i < 8; ++i) { fdn[i].init((int)(PL[i] * 2.6 * sr) + 256); base[i] = PL[i]; }
        static const double DF[4] = {0.0047, 0.0036, 0.0127, 0.0093};
        for (int i = 0; i < 4; ++i) dif[i].init((int)(DF[i] * sr), 0.7);
        sh.init((int)(0.2 * sr) + 8);
        bbdAlpha = 1.0 - p800math::exp(-2 * PI * std::min(9000.0, 0.45 * sr) / sr);
        hp_a = 1.0 - p800math::exp(-2 * PI * 70.0 / sr);
        gateAlpha = 1.0 - p800math::exp(-1.0 / (0.008 * sr));
        dlGlide[0] = 1.0 - p800math::exp(-4.0 / sr);
        dlGlide[1] = 1.0 - p800math::exp(-20.0 / sr);
        tone_l.lp(9000, sr); tone_r.lp(9000, sr); tone_fb.lp(9000, sr);
        dirty = AllGroups;
        toneType = -1;
        reverbShape.type = -1;
        reset();
    }
    void set(int k, int v) {
        if (k < 0 || k >= FX_N) return;
        const int value = std::clamp(v, 0, 65535);
        if (p[k] == value) return;
        p[k] = value;
        dirty |= k < 5 ? Chorus : k < 13 ? Delay : Reverb;
    }
    // Every effect is switched off and has faded out: process() would copy the input to both outputs.
    bool bypassed() const {
        return p[0] <= 32767 && p[5] <= 32767 && p[13] <= 32767 && chGate == 0 && dlGate == 0 && rvGate == 0;
    }
    int get(int k) const { return (k >= 0 && k < FX_N) ? p[k] : 0; }
    void set_tempo(double b) {
        if (!std::isfinite(b)) return;
        const double tempo = std::clamp(b, 20.0, 400.0);
        if (bpm != tempo) dirty |= Delay;
        bpm = tempo;
    }
    void reset() {
        clear_chorus();
        clear_delay();
        clear_reverb();
        activeDlType = lastDlType = std::min(2, p[6] * 3 / 65536);
        activeRvType = lastRvType = std::min(2, p[14] * 3 / 65536);
        chGate = p[0] > 32767 ? 1.0 : 0.0;
        dlGate = p[5] > 32767 ? 1.0 : 0.0;
        rvGate = p[13] > 32767 ? 1.0 : 0.0;
        dcur = delay_target_samples();
        rvPreCur = (p[16] / 65535.0) * 0.2 * sr;
        rvScaleCur = reverb_scale(activeRvType, p[15] / 65535.0);
        chSteady = dlSteady = rvSteady = rvGlideSteady = false;
    }
#ifdef PRO8_SP16
    // A reset track also restarts the modulation phases, so it renders like a newly activated one.
    void reset_runtime() {
        reset();
        ph1 = wph = fph = mph = gph = 0;
        ph2 = 0.25;
    }
#endif

    // mono in -> stereo out (in place safe for L == in)
    void process(const float* in, float* L, float* R, int n) {
        if (bypassed()) {
            if (R != in) std::copy_n(in, n, R);
            if (L != in) std::copy_n(in, n, L);
            return;
        }
        if (dirty) {
            if (dirty & Chorus) update_chorus();
            if (dirty & Delay) update_delay();
            if (dirty & Reverb) update_reverb();
            dirty = 0;
        }
        const auto& c = coefficients;
        const bool chOn = p[0] > 32767, dlOn = p[5] > 32767, rvOn = p[13] > 32767;
        // A steady gate is a fixed point of its ramp, valid while the effect stays on with the same type.
        if (!chOn) chSteady = false;
        if (!(dlOn && activeDlType == c.dlType)) dlSteady = false;
        if (!(rvOn && activeRvType == c.rvType)) rvSteady = false;

        for (int i = 0; i < n; ++i) {
            double x = in[i], l = x, r = x;

            // ---- Chorus (with smooth gate and stale-buffer clearing)
            const bool chWasActive = chGate > 0;
            if (!chSteady) {
                const double previous = chGate;
                chGate = flush_denorm(chGate + gateAlpha * ((chOn ? 1.0 : 0.0) - chGate));
                if (chGate < 1e-5 && !chOn) chGate = 0;
                chSteady = chOn && chGate == previous;
            }
            if (chGate > 0) {
                ph1 += c.chStep1; if (ph1 >= 1) ph1 -= 1; ph2 += c.chStep2; if (ph2 >= 1) ph2 -= 1;
                auto tri = [](double ph) { return ph < 0.5 ? 4 * ph - 1 : 3 - 4 * ph; };
                double m = c.chMode == 2 ? 0.6 * tri(ph1) + 0.4 * tri(ph2) : tri(ph1);
                ch.push(x);
                double wl = bbd_l(ch.tap(c.chBase + c.chDepth * (1 + m) * 0.5 + 2));
                double wr = bbd_r(ch.tap(c.chBase + c.chDepth * (1 - m) * 0.5 + 2));
                const double cm = c.chMix * chGate;
                l = (x + cm * wl) / (1 + 0.5 * cm);
                r = (x + cm * wr) / (1 + 0.5 * cm);
            } else if (chWasActive) {
                clear_chorus();
            }

            // ---- Delay (smooth gate, sample-rate-independent glide, symmetric L/R tone)
            const bool dlWasActive = dlGate > 0;
            if (ramp_gate(dlGate, activeDlType, c.dlType, dlOn, dlSteady)) {
                if (activeDlType != lastDlType) {
                    if ((activeDlType == 2) != (lastDlType == 2)) clear_delay();
                    lastDlType = activeDlType;
                }
                const int dlType = activeDlType;
                if (toneType != dlType) update_tone(dlType);
                dcur = flush_denorm(dcur + (c.dlTarget - dcur) * dlGlide[dlType != 0]);
                double wob = 0;
                if (dlType == 0) {
                    wph += c.wowStep[0]; fph += c.flutterStep; if (wph >= 1) wph -= 1; if (fph >= 1) fph -= 1;
                    wob = (0.0011 * p800math::sin_phase(2 * PI * wph) + 0.00018 * p800math::sin_phase(2 * PI * fph)) * sr;
                } else if (dlType == 1) {
                    wph += c.wowStep[1]; if (wph >= 1) wph -= 1;
                    wob = 0.0007 * p800math::sin_phase(2 * PI * wph) * sr;
                }
                const double d = std::max(2.0, dcur + wob);
                const double dm = c.dlMix * dlGate;
                double yl, yr;
                if (dlType == 2) {   // digital ping-pong: L -> R -> L
                    yl = tone_l(dlL.tap(d));
                    yr = tone_r(dlR.tap(d));
                    hp_z = flush_denorm(hp_z + hp_a * (yl - hp_z)); yl -= hp_z;
                    hp_r = flush_denorm(hp_r + hp_a * (yr - hp_r)); yr -= hp_r;
                    dlL.push(0.5 * (l + r) + c.dlFeedback * yr);
                    dlR.push(c.dlFeedback * yl);
                } else {             // tape / BBD: one line, saturated, darker on every pass; R reads a little later for width
                    double rawL = dlL.tap(d), rawR = 0.95 * dlL.tap(d + c.dlWidth);
                    double f = tone_fb(rawL);
                    hp_z = flush_denorm(hp_z + hp_a * (f - hp_z)); f -= hp_z;
                    const double drive = dlType == 0 ? 1.6 : 1.2;
                    f = p800math::tanh(drive * f) / drive;
                    dlL.push(0.5 * (l + r) + c.dlFeedback * f);
                    yl = tone_l(rawL);
                    yr = tone_r(rawR);
                }
                l += dm * yl; r += dm * yr;
            } else if (dlWasActive) {
                clear_delay();
            }

            // ---- Reverb (smooth gate, reset on type switch, smoothed size/predelay, shimmer clear)
            const bool rvWasActive = rvGate > 0;
            if (ramp_gate(rvGate, activeRvType, c.rvType, rvOn, rvSteady)) {
                if (activeRvType != lastRvType) {
                    clear_reverb();
                    lastRvType = activeRvType;
                    rvScaleCur = reverb_scale(activeRvType, c.rvSize);
                    rvGlideSteady = false;
                }
                if (reverbShape.type != activeRvType) update_reverb_shape(activeRvType);
                const auto& rv = reverbShape;
                // Once neither glide moves, both stay put and the gains match the size until a target changes.
                if (!rvGlideSteady) {
                    const double scale = rvScaleCur, preDelay = rvPreCur;
                    rvScaleCur = flush_denorm(rvScaleCur + gateAlpha * (rv.scaleTarget - rvScaleCur));
                    rvPreCur = flush_denorm(rvPreCur + gateAlpha * (c.preTarget - rvPreCur));
                    if (!reverbGains.valid || reverbGains.scale != rvScaleCur) update_reverb_gains();
                    rvGlideSteady = rvScaleCur == scale && rvPreCur == preDelay;
                }

                const double monoIn = 0.5 * (l + r);
                pre.push(monoIn);
                double s = rvPreCur <= 1.0 ? monoIn : pre.tap(std::max(2.0, rvPreCur));
                if (rvPreCur > 1.0 && rvPreCur < 3.0) s = monoIn + (s - monoIn) * ((rvPreCur - 1.0) * 0.5);
                for (auto& a : dif) s = a(s);
                double o[8];
                mph += rv.step; if (mph >= 1) mph -= 1;
#ifdef PRO8_SP16
                const double phase = 2 * PI * mph;
                const double sine = p800math::sin_phase(phase), cosine = p800math::sin_phase(phase + PI * 0.5);
                constexpr double diagonal = 0.7071067811865475244;
                const double rising = (sine + cosine) * diagonal, falling = (cosine - sine) * diagonal;
                const double modulation[] = {sine, rising, cosine, falling, -sine, -rising, -cosine, -falling};
#endif
                for (int k = 0; k < 8; ++k) {
#ifdef PRO8_SP16
                    double md = rv.depth * modulation[k];
#else
                    double md = rv.depth * p800math::sin(2 * PI * (mph + k * 0.125));
#endif
                    o[k] = fdn[k].tap(std::max(4.0, reverbGains.delay[k] + md));
                    dz[k] = flush_denorm(dz[k] + rv.damping * (o[k] - dz[k]));
                    o[k] = dz[k];
                }
                double sum = 0; for (int k = 0; k < 8; ++k) sum += o[k]; sum *= 0.25;   // Householder: o - 2/N sum
                double shv = 0;
                if (rv.shimmer > 1e-6) {   // octave up: two crossfaded grains reading at double speed
                    shActive = true;
                    sh.push(0.5 * (o[0] + o[3]));
                    gph += c.grainStep; if (gph >= 1) gph -= 1;
                    auto grain = [&](double ph) { double d = c.grainLength * (1 - ph) + 2; return sh.tap(d) * p800math::sin_phase(PI * ph); };
                    const double shifted = gph + 0.5;
                    shv = rv.shimmer * 0.18 * (grain(gph) + grain(shifted < 1.0 ? shifted : shifted - 1.0));
                } else if (shActive) {
                    sh.clear(); gph = 0; shActive = false;
                }
                const double* g = reverbGains.gain;
                for (int k = 0; k < 8; ++k) fdn[k].push(g[k] * (o[k] - sum) + (k & 1 ? -s : s) * 0.5 + (k < 2 ? shv * g[k] : 0));
                double wl = o[0] - o[2] + o[4] - o[6], wr = o[1] - o[3] + o[5] - o[7];
                const double rm = c.rvMix * rvGate;
                l += rm * 0.7 * wl; r += rm * 0.7 * wr;
            } else if (rvWasActive) {
                clear_reverb();
            }

            L[i] = (float)l; R[i] = (float)r;
        }
    }
private:
    // Values that change only with the parameters or the sample rate.
    struct Coefficients {
        int chMode, dlType, rvType;
        double chStep1, chStep2, chDepth, chBase, chMix;
        double dlTarget, dlFeedback, dlMix, dlWidth, wowStep[2], flutterStep;
        double rvSize, rvMix, preTarget, grainStep, grainLength;
    } coefficients{};
    // Reverb values for the type that is sounding, which can lag the type parameter while the old one fades out.
    struct ReverbShape {
        int type = -1;
        double rt60, scaleTarget, shimmer, damping, depth, step;
    } reverbShape;
    // Loop delays and gains for the current smoothed size.
    struct ReverbGains {
        bool valid = false;
        double scale = 0, delay[8], gain[8];
    } reverbGains;
    int toneType = -1;
    enum : unsigned { Chorus = 1, Delay = 2, Reverb = 4, AllGroups = Chorus | Delay | Reverb };
    unsigned dirty = AllGroups;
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
    }
    void update_delay() {
        auto& c = coefficients;
        c.dlType = std::min(2, p[6] * 3 / 65536);
        c.dlTarget = delay_target_samples();
        c.dlFeedback = 0.95 * normalized(10);
        c.dlMix = normalized(12);
        c.dlWidth = 0.011 * sr;
        c.wowStep[0] = 0.55 / sr;
        c.wowStep[1] = 0.3 / sr;
        c.flutterStep = 5.8 / sr;
        toneType = -1;
    }
    void update_tone(int type) {
        const double toneHz = type == 0 ? 1500 * p800math::pow(6.0, normalized(11))
                            : type == 1 ? 900 * p800math::pow(5.0, normalized(11))
                                        : 2500 * p800math::pow(7.0, normalized(11));
        tone_l.lp(toneHz, sr); tone_r.lp(toneHz, sr); tone_fb.lp(toneHz, sr);
        toneType = type;
    }
    void update_reverb() {
        auto& c = coefficients;
        c.rvType = std::min(2, p[14] * 3 / 65536);
        c.rvSize = normalized(15);
        c.rvMix = normalized(18);
        c.preTarget = normalized(16) * 0.2 * sr;
        c.grainLength = 0.1 * sr;
        c.grainStep = 1.0 / c.grainLength;
        reverbShape.type = -1;
        rvGlideSteady = false;
    }
    void update_reverb_shape(int type) {
        auto& rv = reverbShape;
        const double size = coefficients.rvSize, damp = normalized(17);
        rv.type = type;
        rv.shimmer = type == 2 ? normalized(19) : 0.0;
        rv.rt60 = type == 0 ? 0.6 + 3.4 * size : type == 1 ? 1.2 + 7.0 * size : 3.0 + 17.0 * size;
        rv.scaleTarget = reverb_scale(type, size);
        const double dampHz = (type == 0 ? 12000 : type == 1 ? 8000 : 6000) * p800math::pow(0.12, damp);
        rv.damping = 1.0 - p800math::exp(-2 * PI * std::min(dampHz, 0.45 * sr) / sr);
        rv.depth = (type == 2 ? 0.0024 : type == 1 ? 0.0006 : 0.0003) * sr;
        rv.step = (type == 2 ? 0.35 : 0.8) / sr;
        const double dg = type == 0 ? 0.75 : 0.65;
        for (auto& stage : dif) stage.g = dg;
        reverbGains.valid = false;
        rvGlideSteady = false;
    }
    void update_reverb_gains() {
        auto& gains = reverbGains;
        const auto& rv = reverbShape;
        gains.valid = true;
        gains.scale = rvScaleCur;
        for (int k = 0; k < 8; ++k) {
            gains.delay[k] = base[k] * rvScaleCur * sr;
#ifdef PRO8_SP16
            // p800math::pow(10, x) computes exp2(log2(10) * x); the logarithm of the base is computed once.
            gains.gain[k] = p800math::exp2(LOG2_TEN * (-3.0 * gains.delay[k] / (rv.rt60 * sr))) * (1.0 - 0.12 * rv.shimmer);
#else
            gains.gain[k] = p800math::pow(10.0, -3.0 * gains.delay[k] / (rv.rt60 * sr)) * (1.0 - 0.12 * rv.shimmer);
#endif
        }
    }

    double sr = 48000, bpm = 120;
    int p[FX_N]{};
    Line ch, dlL, dlR, pre, sh; std::array<Line, 8> fdn; std::array<Allpass, 4> dif; double base[8] = {};
    double ph1 = 0, ph2 = 0.25, wph = 0, fph = 0, mph = 0, gph = 0, dcur = 12000;
    double hp_a = 0, hp_z = 0, hp_r = 0, dz[8] = {};
    double bbdAlpha = 0.5, gateAlpha = 0.01, dlGlide[2] = {0.00008, 0.0004};
    double chGate = 0, dlGate = 0, rvGate = 0, rvPreCur = 0, rvScaleCur = 1.0;
    int activeDlType = 0, lastDlType = 0, activeRvType = 1, lastRvType = 1;
    bool shActive = false;
    bool chSteady = false, dlSteady = false, rvSteady = false, rvGlideSteady = false;
    OnePole tone_l, tone_r, tone_fb;
    double bl1 = 0, bl2 = 0, br1 = 0, br2 = 0;

    static double reverb_scale(int type, double size) {
        return type == 0 ? 0.55 + 0.25 * size : type == 1 ? 0.9 + 0.6 * size : 1.4 + 1.2 * size;
    }
    double delay_target_samples() const {
        double dsec = p[7] > 32767 ? DL_BEATS[std::min(10, p[9] * 11 / 65536)] * 60.0 / bpm
                                   : 0.01 * p800math::pow(200.0, p[8] / 65535.0);
        return std::min(dsec, 2.5) * sr;
    }
    bool ramp_gate(double& gate, int& activeType, int targetType, bool enabled, bool& steady) {
        if (steady) return true;
        const double previous = gate;
        const int previousType = activeType;
        if (gate < 0.001) {
            if (activeType != targetType) {
                activeType = targetType;
                gate = 0;
            }
            if (!enabled) gate = 0;
        }
        gate = flush_denorm(gate + gateAlpha * ((enabled && activeType == targetType ? 1.0 : 0.0) - gate));
        if (gate < 1e-5 && (!enabled || activeType != targetType)) gate = 0;
        steady = enabled && activeType == targetType && activeType == previousType && gate == previous;
        return gate > 0;
    }
    void clear_chorus() { ch.clear(); bl1 = bl2 = br1 = br2 = 0; }
    void clear_delay() { dlL.clear(); dlR.clear(); tone_l.z = tone_r.z = tone_fb.z = hp_z = hp_r = 0; }
    void clear_reverb() {
        pre.clear(); sh.clear(); shActive = false; gph = 0;
        for (auto& f : fdn) f.clear();
        for (auto& a : dif) a.clear();
        for (double& z : dz) z = 0;
    }
    double bbd_l(double x) { bl1 = flush_denorm(bl1 + bbdAlpha * (x - bl1)); bl2 = flush_denorm(bl2 + bbdAlpha * (bl1 - bl2)); return bl2; }   // BBD anti-alias / reconstruction
    double bbd_r(double x) { br1 = flush_denorm(br1 + bbdAlpha * (x - br1)); br2 = flush_denorm(br2 + bbdAlpha * (br1 - br2)); return br2; }
};

}  // namespace p800fx
