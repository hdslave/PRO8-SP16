// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO8 effects: BBD chorus (I / II / I+II, rate, depth, mix), delay (tape / BBD / digital ping-pong, free or tempo-synced),
// reverb (plate / hall / cloud with shimmer). Runs after the voice engine (mono in, stereo out); the engine itself is untouched.
// Parameters are stored with each preset as 20 values 0..65535 (FX_KEYS order), see app/p800app.mm (SysEx block 0x7D, .fxp).
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>
#include <algorithm>
#include <array>

namespace p800fx {

static const char* FX_KEYS[] = {"ch_on", "ch_mode", "ch_rate", "ch_depth", "ch_mix",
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
inline double flush_denorm(double x) { return std::fabs(x) < 1e-30 ? 0.0 : x; }
struct OnePole {
    double a = 0, z = 0;
    void lp(double hz, double sr) { a = 1.0 - std::exp(-2 * PI * std::min(hz, 0.45 * sr) / sr); }
    double operator()(double x) { z = flush_denorm(z + a * (x - z)); return z; }
};
struct Line {   // circular delay line with cubic (Hermite) fractional read
    std::vector<float> b; int w = 0, m = 0, filled = 0;
    void init(int n) { int s = 1; while (s < n + 8) s <<= 1; b.assign(s, 0.f); m = s - 1; clear(); }
    void clear() { w = filled = 0; }
    float read(int idx) const {
        const int dist = ((w - idx - 1) & m) + 1;
        return dist <= filled ? b[idx & m] : 0.f;
    }
    void push(double x) { b[w] = (float)x; w = (w + 1) & m; if (filled <= m) ++filled; }
    double tap(double d) const {   // d samples back (>= 2)
        if (!std::isfinite(d) || m < 3) return 0;
        d = std::clamp(d, 2.0, (double)(m - 2));
        double p = w - d; int i = (int)std::floor(p); double f = p - i;
        double y0 = read(i - 1), y1 = read(i), y2 = read(i + 1), y3 = read(i + 2);
        double c1 = 0.5 * (y2 - y0), c2 = y0 - 2.5 * y1 + 2 * y2 - 0.5 * y3, c3 = 0.5 * (y3 - y0) + 1.5 * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
    double at(int d) const { return d <= 0 || m < 1 ? 0.0 : read(w - std::min(d, m)); }
};
struct Allpass {
    Line l; int d = 1; double g = 0.6;
    void init(int n, double gg) { l.init(n + 4); d = std::max(1, n); g = gg; }
    void clear() { l.clear(); }
    double operator()(double x) { double v = l.at(d); double u = x + g * v; l.push(u); return v - g * u; }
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
        bbdAlpha = 1.0 - std::exp(-2 * PI * std::min(9000.0, 0.45 * sr) / sr);
        hp_a = 1.0 - std::exp(-2 * PI * 70.0 / sr);
        gateAlpha = 1.0 - std::exp(-1.0 / (0.008 * sr));
        dlGlide[0] = 1.0 - std::exp(-4.0 / sr);
        dlGlide[1] = 1.0 - std::exp(-20.0 / sr);
        tone_l.lp(9000, sr); tone_r.lp(9000, sr); tone_fb.lp(9000, sr);
        reset();
    }
    void set(int k, int v) { if (k >= 0 && k < FX_N) p[k] = std::clamp(v, 0, 65535); }
    int get(int k) const { return (k >= 0 && k < FX_N) ? p[k] : 0; }
    void set_tempo(double b) { if (std::isfinite(b)) bpm = std::clamp(b, 20.0, 400.0); }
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
    }

    // mono in -> stereo out (in place safe for L == in)
    void process(const float* in, float* L, float* R, int n) {
        auto u = [&](int k) { return p[k] / 65535.0; };
        const bool chOn = p[0] > 32767, dlOn = p[5] > 32767, rvOn = p[13] > 32767;
        const int chMode = std::min(2, p[1] * 3 / 65536);
        const int targetDlType = std::min(2, p[6] * 3 / 65536);
        const int targetRvType = std::min(2, p[14] * 3 / 65536);

        // chorus: BBD, two taps modulated in anti-phase (L / R); I slow and shallow, II faster and deeper, I+II both LFOs
        const double rmul = std::pow(4.0, 2 * u(2) - 1), dmul = 2 * u(3), chMix = u(4);
        const double r1 = (chMode == 1 ? 0.83 : 0.5) * rmul, r2 = 0.83 * rmul, dep = (chMode == 1 ? 2.2e-3 : 1.6e-3) * dmul * sr, base_d = 3.6e-3 * sr;
        const double dtarget = delay_target_samples();
        const double fb = 0.95 * u(10), dlMix = u(12);
        const double size = u(15), damp = u(17), rvMix = u(18);
        const double preTarget = u(16) * 0.2 * sr;

        for (int i = 0; i < n; ++i) {
            double x = in[i], l = x, r = x;

            // ---- Chorus (with smooth gate and stale-buffer clearing)
            const bool chWasActive = chGate > 0;
            chGate = flush_denorm(chGate + gateAlpha * ((chOn ? 1.0 : 0.0) - chGate));
            if (chGate < 1e-5 && !chOn) chGate = 0;
            if (chGate > 0) {
                ph1 += r1 / sr; if (ph1 >= 1) ph1 -= 1; ph2 += r2 / sr; if (ph2 >= 1) ph2 -= 1;
                auto tri = [](double ph) { return ph < 0.5 ? 4 * ph - 1 : 3 - 4 * ph; };
                double m = chMode == 2 ? 0.6 * tri(ph1) + 0.4 * tri(ph2) : tri(ph1);
                ch.push(x);
                double wl = bbd_l(ch.tap(base_d + dep * (1 + m) * 0.5 + 2));
                double wr = bbd_r(ch.tap(base_d + dep * (1 - m) * 0.5 + 2));
                const double cm = chMix * chGate;
                l = (x + cm * wl) / (1 + 0.5 * cm);
                r = (x + cm * wr) / (1 + 0.5 * cm);
            } else if (chWasActive) {
                clear_chorus();
            }

            // ---- Delay (smooth gate, sample-rate-independent glide, symmetric L/R tone)
            const bool dlWasActive = dlGate > 0;
            if (ramp_gate(dlGate, activeDlType, targetDlType, dlOn)) {
                if (activeDlType != lastDlType) {
                    if ((activeDlType == 2) != (lastDlType == 2)) clear_delay();
                    lastDlType = activeDlType;
                }
                const int dlType = activeDlType;
                const double toneHz = dlType == 0 ? 1500 * std::pow(6.0, u(11))
                                    : dlType == 1 ? 900 * std::pow(5.0, u(11))
                                                  : 2500 * std::pow(7.0, u(11));
                tone_l.lp(toneHz, sr); tone_r.lp(toneHz, sr); tone_fb.lp(toneHz, sr);
                dcur = flush_denorm(dcur + (dtarget - dcur) * dlGlide[dlType != 0]);
                double wob = 0;
                if (dlType == 0) {
                    wph += 0.55 / sr; fph += 5.8 / sr; if (wph >= 1) wph -= 1; if (fph >= 1) fph -= 1;
                    wob = (0.0011 * std::sin(2 * PI * wph) + 0.00018 * std::sin(2 * PI * fph)) * sr;
                } else if (dlType == 1) {
                    wph += 0.3 / sr; if (wph >= 1) wph -= 1;
                    wob = 0.0007 * std::sin(2 * PI * wph) * sr;
                }
                const double d = std::max(2.0, dcur + wob);
                const double dm = dlMix * dlGate;
                double yl, yr;
                if (dlType == 2) {   // digital ping-pong: L -> R -> L
                    yl = tone_l(dlL.tap(d));
                    yr = tone_r(dlR.tap(d));
                    hp_z = flush_denorm(hp_z + hp_a * (yl - hp_z)); yl -= hp_z;
                    hp_r = flush_denorm(hp_r + hp_a * (yr - hp_r)); yr -= hp_r;
                    dlL.push(0.5 * (l + r) + fb * yr);
                    dlR.push(fb * yl);
                } else {             // tape / BBD: one line, saturated, darker on every pass; R reads a little later for width
                    double rawL = dlL.tap(d), rawR = 0.95 * dlL.tap(d + 0.011 * sr);
                    double f = tone_fb(rawL);
                    hp_z = flush_denorm(hp_z + hp_a * (f - hp_z)); f -= hp_z;
                    const double drive = dlType == 0 ? 1.6 : 1.2;
                    f = std::tanh(drive * f) / drive;
                    dlL.push(0.5 * (l + r) + fb * f);
                    yl = tone_l(rawL);
                    yr = tone_r(rawR);
                }
                l += dm * yl; r += dm * yr;
            } else if (dlWasActive) {
                clear_delay();
            }

            // ---- Reverb (smooth gate, reset on type switch, smoothed size/predelay, shimmer clear)
            const bool rvWasActive = rvGate > 0;
            if (ramp_gate(rvGate, activeRvType, targetRvType, rvOn)) {
                if (activeRvType != lastRvType) {
                    clear_reverb();
                    lastRvType = activeRvType;
                    rvScaleCur = reverb_scale(activeRvType, size);
                }
                const int rvType = activeRvType;
                const double shim = rvType == 2 ? u(19) : 0.0;
                const double rt60 = rvType == 0 ? 0.6 + 3.4 * size : rvType == 1 ? 1.2 + 7.0 * size : 3.0 + 17.0 * size;
                const double scaleTarget = reverb_scale(rvType, size);
                rvScaleCur = flush_denorm(rvScaleCur + gateAlpha * (scaleTarget - rvScaleCur));
                rvPreCur = flush_denorm(rvPreCur + gateAlpha * (preTarget - rvPreCur));
                const double dampHz = (rvType == 0 ? 12000 : rvType == 1 ? 8000 : 6000) * std::pow(0.12, damp);
                const double modDepth = (rvType == 2 ? 0.0024 : rvType == 1 ? 0.0006 : 0.0003) * sr;
                const double da = 1.0 - std::exp(-2 * PI * std::min(dampHz, 0.45 * sr) / sr);
                const double dg = rvType == 0 ? 0.75 : 0.65;
                for (int k = 0; k < 4; ++k) dif[k].g = dg;

                const double monoIn = 0.5 * (l + r);
                pre.push(monoIn);
                double s = rvPreCur <= 1.0 ? monoIn : pre.tap(std::max(2.0, rvPreCur));
                if (rvPreCur > 1.0 && rvPreCur < 3.0) s = monoIn + (s - monoIn) * ((rvPreCur - 1.0) * 0.5);
                for (auto& a : dif) s = a(s);
                double o[8], dl[8], g[8];
                mph += (rvType == 2 ? 0.35 : 0.8) / sr; if (mph >= 1) mph -= 1;
                for (int k = 0; k < 8; ++k) {
                    dl[k] = base[k] * rvScaleCur * sr;
                    g[k] = std::pow(10.0, -3.0 * dl[k] / (rt60 * sr)) * (1.0 - 0.12 * shim);
                    double md = modDepth * std::sin(2 * PI * (mph + k * 0.125));
                    o[k] = fdn[k].tap(std::max(4.0, dl[k] + md));
                    dz[k] = flush_denorm(dz[k] + da * (o[k] - dz[k]));
                    o[k] = dz[k];
                }
                double sum = 0; for (int k = 0; k < 8; ++k) sum += o[k]; sum *= 0.25;   // Householder: o - 2/N sum
                double shv = 0;
                if (shim > 1e-6) {   // octave up: two crossfaded grains reading at double speed
                    shActive = true;
                    sh.push(0.5 * (o[0] + o[3])); const double G = 0.1 * sr;
                    gph += 1.0 / G; if (gph >= 1) gph -= 1;
                    auto grain = [&](double ph) { double d = G * (1 - ph) + 2; return sh.tap(d) * std::sin(PI * ph); };
                    shv = shim * 0.18 * (grain(gph) + grain(std::fmod(gph + 0.5, 1.0)));
                } else if (shActive) {
                    sh.clear(); gph = 0; shActive = false;
                }
                for (int k = 0; k < 8; ++k) fdn[k].push(g[k] * (o[k] - sum) + (k & 1 ? -s : s) * 0.5 + (k < 2 ? shv * g[k] : 0));
                double wl = o[0] - o[2] + o[4] - o[6], wr = o[1] - o[3] + o[5] - o[7];
                const double rm = rvMix * rvGate;
                l += rm * 0.7 * wl; r += rm * 0.7 * wr;
            } else if (rvWasActive) {
                clear_reverb();
            }

            L[i] = (float)l; R[i] = (float)r;
        }
    }
private:
    double sr = 48000, bpm = 120;
    int p[FX_N]{};
    Line ch, dlL, dlR, pre, sh; std::array<Line, 8> fdn; std::array<Allpass, 4> dif; double base[8] = {};
    double ph1 = 0, ph2 = 0.25, wph = 0, fph = 0, mph = 0, gph = 0, dcur = 12000;
    double hp_a = 0, hp_z = 0, hp_r = 0, dz[8] = {};
    double bbdAlpha = 0.5, gateAlpha = 0.01, dlGlide[2] = {0.00008, 0.0004};
    double chGate = 0, dlGate = 0, rvGate = 0, rvPreCur = 0, rvScaleCur = 1.0;
    int activeDlType = 0, lastDlType = 0, activeRvType = 1, lastRvType = 1;
    bool shActive = false;
    OnePole tone_l, tone_r, tone_fb;
    double bl1 = 0, bl2 = 0, br1 = 0, br2 = 0;

    static double reverb_scale(int type, double size) {
        return type == 0 ? 0.55 + 0.25 * size : type == 1 ? 0.9 + 0.6 * size : 1.4 + 1.2 * size;
    }
    double delay_target_samples() const {
        double dsec = p[7] > 32767 ? DL_BEATS[std::min(10, p[9] * 11 / 65536)] * 60.0 / bpm
                                   : 0.01 * std::pow(200.0, p[8] / 65535.0);
        return std::min(dsec, 2.5) * sr;
    }
    bool ramp_gate(double& gate, int& activeType, int targetType, bool enabled) {
        if (gate < 0.001) {
            if (activeType != targetType) {
                activeType = targetType;
                gate = 0;
            }
            if (!enabled) gate = 0;
        }
        gate = flush_denorm(gate + gateAlpha * ((enabled && activeType == targetType ? 1.0 : 0.0) - gate));
        if (gate < 1e-5 && (!enabled || activeType != targetType)) gate = 0;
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
    double bbd_l(double x) { bl1 = flush_denorm(bl1 + bbdAlpha * (x - bl1)); bl2 = flush_denorm(bl2 + bbdAlpha * (bl1 - bl2)); return bl2; }
    double bbd_r(double x) { br1 = flush_denorm(br1 + bbdAlpha * (x - br1)); br2 = flush_denorm(br2 + bbdAlpha * (br1 - br2)); return br2; }
};

}  // namespace p800fx
