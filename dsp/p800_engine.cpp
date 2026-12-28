// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO-800 behavioural DSP engine. Every law comes from docs/RESULTS.md; constants still to be calibrated are marked CAL.
#include "p800_engine.h"
#include <array>
#ifndef PRO8_SP16
#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <functional>
#endif
#include <algorithm>
#include <cmath>
#include <cstring>
#include "p800_math.h"
#include <string>
#include "p800_tables.h"
#include "p800_tables_gen.h"

namespace p800 {

static constexpr double PI = 3.14159265358979323846;
static inline double flush_denorm(double x) { return std::fabs(x) < 1e-30 ? 0.0 : x; }
#ifdef PRO8_SP16
// The SP-16 build flushes the oscillator coupling, noise, filter and output states every 64 frames
// (flush_block_states) instead of on every sample.
static inline double flush_later(double x) { return x; }
#else
static inline double flush_later(double x) { return flush_denorm(x); }
#endif
// exp attack = RC charge toward 1.2 cut at 1.0 (measured t10/t50/t90 = 0.15/0.67/1.92 s at 40960 slow)
static double EXP_ATT_TARGET = 1.2, EXP_ATT_TAU = 0.66;
// exp decay/release = RC fall toward 5 % below the end level, cut there (t-6/t-20 dB ratio 3.0 as measured)
static double EXP_FALL_UNDER = 0.05, EXP_FALL_TAU = 0.46;
// CAL: constants fitted by tools/cmp_*.py against the recordings
static double SYNC_DELTA = 0.14, SYNC_TIME = 0.0, SYNC_TAU = 0.0;   // phase A restarts at after a sync reset (negative of this)
static double OUT_LP_HZ = 17000.0, OUT_LP2_HZ = 41000.0, OUT_LP2_Q = 1.2;    // output rolloff (m_osc_full saw, 13 notes); 11 kHz with the black-box filter, 13.5 kHz with the grey-box V3320
static double A_DETUNE = 0.0;   // cents, osc A vs B (calibration aid)
static double PW_CV_HZ = 14.0;   // LFO -> PW depth falls with rate like a one-pole at ~14 Hz (m_mod_full PWM grid)
static double FENV_T = 1.07;     // filter env segments 7 % longer than the VCA's (pitch-exact poly-mod env takes, A/D fast+slow)
static double RES_SCALE = 1.0;   // overall resonance loop gain (calibration)
static double TUNE_C = 0.0;      // master tune in cents (SETTINGS: A = 440 Hz -> 0)
static double VINTAGE_X = 0.0;   // 0..1: VINTAGE above 50 % - random per-note detune (sigma 3 c), cutoff scatter (3 %), drift x3
static double VINTAGE = 0.0;     // 1: per-voice VCO tuning and scale compression as measured on the unit     // share of the resonance compensation gain seen by the input stage
       // in-loop odd-order softness (distortion growing with resonance)
[[maybe_unused]] static double OSC_HF_FC = 40000, OSC_HF_SLOPE = 0.0;   // off: it only compensated the VCF ceiling / res-0 errors fixed later   // VCO top-end loss above C5 (fc at C5, octaves of fc per octave of pitch)
static double TRI_DLY = 0.0, SQR_DLY = 0.0, EDGE_DLY = 4e-6;   // s, shaper delays vs the saw core
static double TRI_SKEW = 1.0;    // scale of the pitch-dependent triangle skew below
// triangle trough at 0.5+skew; the skew grows with pitch (fitted to the even harmonics of m_osc_full C1..C6)
static const Pt TRI_SKEW_T[] = {{24, 0.0014}, {36, 0.0020}, {48, 0.0030}, {60, 0.0031}, {72, 0.0035}, {84, 0.0030}, {96, 0.0030}};
static inline double tri_skew(double fhz) { return TRI_SKEW * interp(TRI_SKEW_T, 69.0 + 12.0 * p800math::log2(std::max(fhz, 1.0) / 440.0)); }
static const double TRI_AMP = 1.39, SQR_AMP = 0.82, NOISE_FULL = 0.365;
static double VCA_RING_F = 1.2, VCA_RING_Q = 0.5, VCA_RING_K = -0.07;   // fitted on 12 decay/release takes: tail level error 7.4 -> 3.5 dB
static double NOISE_LP_HZ = 40000.0;   // noise source: flat (its 11 kHz limit only made up for the black-box filter; grid cut 104: 3.4 -> 1.5 dB)
static double VOICE_NOISE = 2.2e-3;   // calibrated: gated hiss 2-20 kHz within 1 dB of the unit
static double CIRCUIT_NOISE = 3e-4;   // per-voice input noise; starts self-oscillation like the analog circuit

static inline double polyblep(double t, double dt) {
    if (t < dt) { double x = t / dt; return x + x - x * x - 1.0; }
    if (t > 1.0 - dt) { double x = (t - 1.0) / dt; return x * x + x + x + 1.0; }
    return 0.0;
}
static inline double wrap01(double x) { return x - p800math::floor(x); }

static inline double shaper_phase(double phase, double delay, double hz) {
#ifdef PRO8_SP16
    // osc_sample receives a nonnegative core phase. The unit calibration has
    // zero delay for both shapers, so its phase needs no general floor.
    if (delay == 0.0) return phase < 1.0 ? phase : phase - 1.0;
#endif
    return wrap01(phase - delay * hz);
}
// cutoff knob -> fc: fitted table (MIDI 16..120), the old measured law outside, joined smoothly
// cutoff knob -> linear fc before the filter's high-frequency compression (filt_warp); anchored on the resonant peaks
// of m_filter_full (res 120, 21:41) and the self-oscillation of m_env_full (filter env sustain sweep)
static double GB_KNOB0 = 70;   // CAL table value at cutoff knob 0 (A-51 factory: -38.9 -> -25.8 dB, unit -24.5; Starsky A-17: -5 -> -1 dB)
static double cutoff_hz_tab(double v, const double* T) {
    double m = v * 127.0 / 65535.0;
    if (m <= 16 && GB_KNOB0 > 0) return p800math::exp(p800math::log(GB_KNOB0) + m / 16.0 * (p800math::log(T[0]) - p800math::log(GB_KNOB0)));   // bottom of the knob (CAL)
    if (m <= 16) return interp(CUTOFF_HZ, v, true) * (T[0] / interp(CUTOFF_HZ, 16 * 65535.0 / 127, true));
    if (m >= 120) return interp(CUTOFF_HZ, v, true) * (T[13] / interp(CUTOFF_HZ, 120 * 65535.0 / 127, true));
    int i = std::min(12, (int)((m - 16) / 8)); double f = (m - FILT_FC_MIDI[i]) / 8.0;
    return p800math::exp(p800math::log(T[i]) + f * (p800math::log(T[i + 1]) - p800math::log(T[i])));
}
// low resonance: the spectrum-fitted table (m_filter_full); high resonance: the peak-anchored table + HF compression
// grey-box V3320 constants (CAL marks values fitted on recordings; the rest come from the circuit)
static double GB_R = 1.0;              // OUT2 branch weight against OUT4 at DC: passband-neutral (QCOMP; unit: bass flat/+1 dB with
                                       // resonance); 92k/74k current ratio 1.243 x the level difference of the two stages between them
static double GB_RHF = 0.70;           // OUT2 weight above GB_RQ*wc: the OUT2 node (gain-cell output, cap node) is loaded by its 74k
static double GB_RQ = 0.30;            // shelf corner / wc   (absolute grid fit incl. bass level: 1.61 dB; constant weight 2.51 dB)
static double GB_C1_HZ = 1.6;          // C1 2.2 uF into the resonance input with 74k||92k + 3.6k
static double GB_WC_SCALE = 1.13;      // pole frequency / FILT_FC_PK (grid fit, +-3 % over cut 24..88); peak = 0.538 wc = 0.608 x table
static double GB_LEAK_HZ = 0.5;        // gain-cell output impedance (~1 Mohm, V3320 datasheet) leaks each pole capacitor: fixed in Hz, so the
                                       // loop loses gain at low cutoffs (unit: self-oscillation from CC 113 at 80 Hz, CC 100 at 1.4 kHz; fit 1.7 %)
static double GB_KSLOPE = 0.015;      // CAL loop gain ~ (wc / 1 kHz)^KSLOPE (gain-cell current gain vs control voltage); with leak 0.5 Hz: self-oscillation onset 80 Hz..12 kHz within 0.7 CC of the unit (was -7.5 at 80 Hz, -5 at 12 kHz)
// CV paths (Behringer main board: 74HC4051 -> 10 nF hold -> TL064 -> 2k2 / 100 nF; Maffez voice trace: FSLEW 100k / 150 nF
// bridged by antiparallel diodes D16 on the filter CV, then FSUM with poly-mod and ext CV)
static double CV_RC_HZ = 723.4;        // 1 / (2 pi 2.2k 100n)
static double FSLEW_TAU = 0.015;       // 100k x 150 nF
static double FSLEW_OCT = 1.0;         // CAL diode threshold in octaves of filter CV (m_env_full filt_*: 99 c rms without the slew, 94 c with it)
static double GB_WC_MIN = 39.4, GB_WC_MAX = 36000.0;   // filter CV range of the unit: self-oscillation 21.2 Hz .. 20.45 kHz (m_fenv)
// V3320 exponential converter error at high control current: pole frequency compresses above ~10 kHz, as a function of
// frequency (so knob and envelope bend alike; m_greybox peaks + m_fenv env amounts)
static double GB_WARP_F = 35000.0;
[[maybe_unused]] static double GB_WARP_N = 3.0;   // search on m_fenv env amounts with the knob peaks held: rms ~20 c (was +370 c at amount 49152)
// VCO mixer (Maffez trace): each VCO's selected waves sum into 560 ohm, 47 uF coupling (~6 Hz), V13700 level OTA whose input
// sees tens of mV (saw 10 Vpp via 165k: +-17 mV against 2 VT = 52 mV) -> tanh(MIX_OTA_K x)/MIX_OTA_K per unit of saw amplitude
static double MIX_HP_HZ = 6.0, MIX_OTA_K = 0.1;   // OTA input practically linear: any visible tanh worsened the m_osc_full waves (0.48 -> 0.65 dB at 0.33)
// VCO floor: the 3340 goes far below audio (Starsky scan: oscillators at 16 and ~10 Hz at C1); the old 27.5 Hz clamp cut them
static double VCO_MIN_HZ = 5.0;
static double DRIFT_TAU = 90.0, DRIFT_C = 0.25;
static double OSC_SPREAD = 1.0;   // user control: x the measured per-oscillator tuning spread and drift (app: ROZRZUT OSC)
// AMP CV slew like FSLEW: RC (ASLEW_TAU) bridged by diodes (ASLEW_V of full CV): big moves pass, the last ASLEW_V creeps in/out
// (m_env_full fast decays: below -20 dB the unit falls ~20 dB per 70 ms, a plain RC-free CV dropped to zero)
static double AMP_ATT_START = -0.02;    // CAL amp attack start level (all amp env takes: 3.11 dB at -0.045, 3.07 at -0.02, 3.12 at 0)
static double ASLEW_TAU = 0.03, ASLEW_V = 0.06;   // m_env_full amp (all 170 takes): 3.77 -> 3.11 dB   // s, cents
static double GB_RES_VT = 4.5;         // CAL resonance OTA input scale (joint fit 25.11: nlgrid + test 4 + lock + sweeps + IMD, score 5.83 -> 5.44)
static double GB_IN_POL = -1.0;        // which side the IN1 cell cuts off (+1 positive peaks, -1 negative)
static double GB_IN_VS = 2.6;          // CAL IN1 cell IREF in signal units (m_greybox A+B fifth: 2nd and 3rd order IMD within +-2 dB at all levels, knee 0.3)
static double GB_STG2 = 16.0;          // CAL cell limit of stages 2-4 (joint fit; mild)
static double GB_STG_E = 0.3;           // knee of the one-sided stage cells
static double GB_STG_ONE = 0.0;         // stage cell limits one-sided (V3320 current-mode cells): 0 = symmetric tanh, +-1 = cut-off side
static double GB_STG_VS = 6.0;          // CAL stage-1 cell limit (m_lock: entrainment range by the 2nd harmonic 62/152/356 c vs 58/146/380 c on the unit)
static double GB_OUT = 1.0;            // output level of OUT4 relative to the old structure
// pole-frequency mapping (knob -> CV law): anchored on the 8 self-oscillation peaks of m_greybox (peak = 0.538 wc, wc = 1.13 x table)
static const double GB_FC_RAW[14] = {135.6, 197.6, 288.1, 422.1, 618.2, 906.0, 1326.8, 1942.1, 2861.4, 4234.0, 6291.0, 9473.6, 15644.4, 26018.3};   // peaks-anchored (with compression baked in)
static const Pt GB_RES_K[] = {{0, 0.21}, {8256, 0.54}, {16513, 0.88}, {24769, 1.12}, {33026, 1.45}, {41282, 1.74}, {49538, 1.99}, {57795, 2.26}, {65535, 2.51}};   // grid fit (cut 24, 56) x1.038 so the onset falls on the m_greybox sweep thresholds; slope continued
// V3320 gain cell, current mode: IOUT = (IREF - IIN) A; the cell cuts off as the input current approaches +IREF (one side only).
// Smooth one-sided limit in signal units: R = IREF, e = knee softness; small signals pass with gain 1.
static double GB_CELL_E = 0.4;
static inline double cell(double x, double R, double e = -1) {
    if (e < 0) e = GB_CELL_E;
    double z = 1.0 - x / R, e2 = e * e;
    return R * (0.5 * (1.0 + std::sqrt(1.0 + e2)) - 0.5 * (z + std::sqrt(z * z + e2)));
}
static inline double ftanh(double x) {
    if (std::fabs(x) > 3) return std::copysign(1.0, x);
    const double x2 = x * x;
    return x * (27 + x2) / (27 + 9 * x2);
}
// pulse: low from the saw reset to the edge, high after it. High time goes monotonically from ~92 % (PW 0) through
// 50 % to ~7.5 % (PW max) (first waveform test); the harmonic fit (PW_DUTY) only gives |d - 0.5|.
static double PW_MONO = 1.0;   // high time falls monotonically with PW (m_osc_full: PW 30 -> 72 % high, PW 80 -> 39 % high)
static inline double pw_edge(double v) { (void)PW_MONO; return 1.0 - interp(PW_HIGH, v); }   // low until the edge, high after
// Poly-mod osc B source (measured with B slowed to 10.6 Hz, tools/m_pmod.py): saw or tri selected -> a DC part plus
// the B triangle core; pulse -> 0..max square. Values = octaves at amount max; amount law (v/65535)^1.25.
static double PMF_DC = 2.03, PMF_AC = 0.56, PMF_SQ = 0.69;   // -> cutoff
static double PMA_DC = 0.697, PMA_AC = 0.24, PMA_SQ = 0.241;   // -> freq A (pulse part not measured, assumed half)
static double PM_TRI = 1.03;   // triangle source slightly stronger than saw (m_mod_full)
static inline double pm_src(const Patch& P, double ph, double duty, double dc, double ac, double sq) {
    // selected B waves are AVERAGED (m_mod_full: saw+pulse gives less than saw alone)
    // weighted: saw/tri 1.5, pulse 1.0 (fits saw+pulse and tri+pulse on freq A and filter)
    double y = 0, n = 0; double core = ac * (ph < 0.5 ? 1.0 - 4.0 * ph : -3.0 + 4.0 * ph);
    if (P.saw_b) { y += 1.5 * (dc + core); n += 1.5; }
    if (P.tri_b) { y += 1.5 * PM_TRI * (dc + core); n += 1.5; }
    if (P.sqr_b) { y += sq * (ph < duty ? 0.0 : 2.0); n += 1.0; }
    return n > 0 ? y / n : 0.0;
}

double Env::tick(double dt, double Ta, double Td, double S, double Tr, bool exp) {
    switch (st) {
    case Idle: lv = 0; break;
    case Attack:
        if (exp) { lv += (EXP_ATT_TARGET - lv) * (1.0 - p800math::exp(-dt / (EXP_ATT_TAU * Ta))); if (lv >= 1.0) { lv = 1; st = Decay; } }
        else { lv += dt / Ta; if (lv >= 1) { lv = 1; st = Decay; } }
        break;
    case Decay:
        if (exp) { double un = under < 0 ? EXP_FALL_UNDER : under; double tg = S - un * (1.0 - S); lv = tg + (lv - tg) * p800math::exp(-dt / (EXP_FALL_TAU * Td)); if (lv <= S + 1e-4) { lv = S; st = Sustain; } }
        else { lv -= dt / Td; if (lv <= S) { lv = S; st = Sustain; } }
        break;
    case Sustain: lv = S; break;
    case Release:
        if (exp) { double un = under < 0 ? EXP_FALL_UNDER : under; double tg = -un; lv = tg + (lv - tg) * p800math::exp(-dt / (EXP_FALL_TAU * Tr)); if (lv <= 1e-4) { lv = 0; st = Idle; } }
        else { lv -= dt / Tr; if (lv <= 0) { lv = 0; st = Idle; } }
        break;
    }
    return lv;
}

Engine::Engine(double s) {
    mono_held.reserve(128);
    uni_held.reserve(128);
    arp_held.reserve(128);
#ifndef PRO8_SP16
    if (nthreads < 0) nthreads = std::max(0, std::min(3, (int)std::thread::hardware_concurrency() - 1));
#endif
    set_character(VINTAGE, VINTAGE_X, OSC_SPREAD);
    u_tune = TUNE_C;
    set_sample_rate(s);
#ifndef PRO8_SP16
    std::mt19937 rng_x(4321);   // voices 9..64 draw from their own generator: the 8-voice random sequence stays as it was
#endif
    for (int i = 0; i < NV; ++i) {
        auto& v = V[i];
#ifdef PRO8_SP16
        auto& g = rng;
#else
        auto& g = i < NV_HW ? rng : rng_x;
#endif
        v.a.ph = (uni(g) + 1) / 2;
        v.b.ph = (uni(g) + 1) / 2;
        v.envelopes.fenv.start = v.envelopes.fenv.under = 0.0;
        v.envelopes.aenv.start = AMP_ATT_START;
        v.rs = 0x9E3779B97F4A7C15ULL * uint64_t(i + 1);
    }
}
#ifndef PRO8_SP16
// ---- voice workers: the voices share no state inside a block, so they can run on several cores; the mix is summed in
// voice order afterwards (bit-identical to one thread). Blocks with an arpeggio step, a knob glide or a voice steal run serially.
struct Engine::Pool {
    std::vector<std::thread> th; std::mutex m; std::condition_variable cv; std::atomic<int> done{0}; int gen = 0, nw; bool quit = false;
    void (*fn)(void*, int) = nullptr;
    void* ctx = nullptr;
    explicit Pool(int n) : nw(n) {
        for (int k = 0; k < n; ++k) th.emplace_back([this, k] { int seen = 0;
            for (;;) {
                void (*localFn)(void*, int) = nullptr;
                void* localCtx = nullptr;
                { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return quit || gen != seen; }); if (quit) return; seen = gen; localFn = fn; localCtx = ctx; }
                localFn(localCtx, k + 1);
                done.fetch_add(1, std::memory_order_release);
            } });
    }
    template <class F>
    void run(F&& f) {
        ctx = (void*)&f;
        fn = +[](void* p, int w) { (*(std::remove_reference_t<F>*)p)(w); };
        done.store(0, std::memory_order_relaxed);
        { std::lock_guard<std::mutex> l(m); ++gen; }
        cv.notify_all();
        f(0);
        while (done.load(std::memory_order_acquire) < nw) std::this_thread::yield();
    }
    ~Pool() { { std::lock_guard<std::mutex> l(m); quit = true; } cv.notify_all(); for (auto& t : th) t.join(); }
};
Engine::~Engine() { delete pool_; }
void Engine::set_threads(int n) { delete pool_; pool_ = nullptr; nthreads = n; if (nthreads > 0) pool_ = new Pool(nthreads); }
#else
Engine::~Engine() = default;
void Engine::set_threads(int) {}
#endif

void Engine::update_voice_rates() {
    cv_step = 1.0 - p800math::exp(-2 * PI * CV_RC_HZ * dt);
    amp_step = ASLEW_TAU > 0 ? 1.0 - p800math::exp(-dt / ASLEW_TAU) : 0;
    filter_step = 1.0 - p800math::exp(-dt / FSLEW_TAU);
    mixer_step = 1.0 - p800math::exp(-2 * PI * MIX_HP_HZ * dt);
    ring_g = p800math::tan(PI * VCA_RING_F * dt);
    const double ringQ = 0.5 / VCA_RING_Q;
    ring_width = 2 * ringQ + ring_g;
    ring_divisor = 1 + 2 * ringQ * ring_g + ring_g * ring_g;
    const double g = p800math::tan(PI * GB_C1_HZ * dt);
    resonance_hp = g / (1 + g);
}

void Engine::set_sample_rate(double s) {
    if (!std::isfinite(s) || s < 8000.0) s = 48000.0;
    for (auto& v : V) {
        v.m_inca = v.m_incb = Memo{};
        v.m_vint = Memo2{};
#ifndef PRO8_SP16
        v.m_hfa = v.m_hfb = Memo{};
        v.m_gl = v.m_gq = v.m_ks = v.m_vc = Memo{};
        v.m_warp = Memo2{};
#endif
    }
#ifdef PRO8_SP16
    out_sr = sr = s;
    dt = 1.0 / sr;
    lfoNoiseRate = 1.0 - p800math::exp(-2 * PI * 40.0 * dt);
    lfoNoiseScale = 0.36 / 0.577 / std::sqrt(lfoNoiseRate / (2 - lfoNoiseRate));
    outputHighpass = 1.0 / (1.0 + 2 * PI * OUT_HP_HZ * dt);
    drift_a_step = p800math::exp(-64.0 * dt / DRIFT_TAU);
    drift_b_step = DRIFT_C * std::sqrt(1 - drift_a_step * drift_a_step);
    knob_step = 1.0 - p800math::exp(-16.0 * dt / 0.010);
    update_voice_rates();
    for (auto& voice : V) voice.filter = {};
    controls_dirty = true;
#else
    out_sr = s; sr = 2.0 * s; dt = 1.0 / sr;
    if (sh_lfo.capacity() < 8192) { sh_lfo.reserve(8192); sh_ln.reserve(8192); sh_vib.reserve(8192); sh_pw.reserve(8192); }
    if (vbuf.capacity() < (size_t)NV * 2048) vbuf.reserve((size_t)NV * 2048);
    if (nthreads > 0 && !pool_) pool_ = new Pool(nthreads);
    {   // decimation FIR: Kaiser-windowed sinc, flat to ~0.46 out_sr
        const int N = DEC_TAPS; double fc = 0.46 * out_sr / sr, beta = 8.0, sum = 0;
        auto i0 = [](double x) { double s1 = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s1 += t; } return s1; };
        for (int k = 0; k < N; ++k) {
            double m = k - (N - 1) / 2.0, r = 2.0 * k / (N - 1) - 1.0;
            double sinc = m == 0 ? 2 * fc : p800math::sin(2 * PI * fc * m) / (PI * m);
            dec_h[k] = sinc * i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta); sum += dec_h[k];
        }
        for (int k = 0; k < N; ++k) dec_h[k] /= sum;
        for (auto& v : dec_buf) v = 0;
        dec_pos = 0;
    }
#endif
    {   // output stage of the unit (measured saw rolloff, every note): one-pole 14 kHz + two-pole 20 kHz Q 0.75 (bilinear)
#ifdef PRO8_SP16
        // Keep both output corners below Nyquist at the host rate.
        const auto inBand = [this](double hz) { return hz < 0.5 * sr ? hz : 0.49 * sr; };
        double w1 = p800math::tan(PI * inBand(OUT_LP_HZ) / sr); lp1_b = w1 / (1 + w1); lp1_a = (w1 - 1) / (w1 + 1);
        double w = p800math::tan(PI * std::min(OUT_LP2_HZ, 0.49 * sr) / sr), q = OUT_LP2_Q, n0 = 1 + w / q + w * w;
#else
        double w1 = p800math::tan(PI * std::min(OUT_LP_HZ, 0.45 * sr) / sr); lp1_b = w1 / (1 + w1); lp1_a = (w1 - 1) / (w1 + 1);
        double w = p800math::tan(PI * std::min(OUT_LP2_HZ, 0.45 * sr) / sr), q = OUT_LP2_Q, n0 = 1 + w / q + w * w;
#endif
        bq_b0 = w * w / n0; bq_b1 = 2 * bq_b0; bq_b2 = bq_b0; bq_a1 = 2 * (w * w - 1) / n0; bq_a2 = (1 - w / q + w * w) / n0;
    }
    vca_c = 1.0 - p800math::exp(-dt / 0.000665);   // firmware part; with the 723 Hz S&H RC in series the rise stays as measured (~2 ms 10-90 %)
    pw_cv_c = 1.0 - p800math::exp(-2 * PI * PW_CV_HZ * dt);
    noise_c = 1.0 - p800math::exp(-2 * PI * NOISE_LP_HZ * dt);
    { double c11 = 1.0 - p800math::exp(-2 * PI * 11000.0 * dt); noise_norm = 1.0 / std::sqrt(c11 / (2 - c11)); }   // level per Hz as calibrated (with the 11 kHz limit)
}

void Engine::reset() {
    all_notes_off();
    sustain_pedal = false;
    bend = wheel = pressure = 0;
#ifdef PRO8_SP16
    controls_dirty = true;       // the cached controls follow bend, wheel and pressure
    invalidate_pitch_targets();
#endif
    hp_x = hp_y = lp1_x = lp1_y = bq_z1 = bq_z2 = lfo_pw_sm = 0;
#ifndef PRO8_SP16
    for (auto& d : dec_buf) d = 0;
    dec_pos = 0;
#endif
    arp_pos = 0; arp_t = 0; arp_off_t = -1; arp_stepno = 0; arp_note = -1; arp_held.clear();
    for (auto& v : V) {
        v.note = -1; v.vel = 0; v.gate = false; v.steal = 0; v.pend_note = -1; v.pend_uslot = -1;
        auto& e = v.envelopes;
        e.aenv.st = Env::Idle; e.aenv.lv = 0; e.fenv.st = Env::Idle; e.fenv.lv = 0;
        for (auto& s : v.s) s = 0;
        v.sfb = v.spost = v.nz = v.sync_res = v.a_prev = 0;
#ifdef PRO8_SP16
        v.subPhase = v.hpBand = v.hpLow = 0;
#else
        v.hfa = v.hfb = v.xprev = 0;
#endif
        e.vca_sm = v.cv_a = v.cv_b = v.cv_f = v.cv_fs = v.mx_a = v.mx_b = e.cv_amp = e.cv_as = 0;
        e.rbp = e.rlp = 0; v.cv_ok = false;
    }
}

// knob -> pitch offset in cents for the oscillator frequency modes (0 Free, 1 Semi, 2 Oct, 3 FiHD -> Free)
static double FREE_OFFSET = 1.0;   // scale of the correction below
// cents added to the Free table (14:18 session), fitted on the sync survey (reset-to-edge times and harmonic fits, 246 takes)
static const Pt FREE_CORR[] = {{0, -14.0}, {65535, -14.0}};   // a knob-dependent fit (+8..-15 c) was worse on the 246 takes (3.66 vs 3.53 dB): error depends on note too -> refit from m_sync_fine
static double freq_cents(int mode, double v) {
    if (mode == 1) return (std::min(24.0, std::round(v / (65536.0 / 24.0))) - 12.0) * 100.0;
    if (mode == 2) {   // measured zone offsets relative to zone 0 (m_freq: -3445 floor, -2386, -1192, 0, +1192, +2384, +3575)
        static const double Z[7] = {-3600.0, -2400.0, -1200.0, 0.0, 1200.0, 2400.0, 3600.0};   // exact octaves (the unit: 1192 c)
        return Z[std::min(6, (int)(v * 7.0 / 65536.0))];
    }
    return interp(FREE_CENTS, v) + FREE_OFFSET * interp(FREE_CORR, v);
}

#ifdef PRO8_SP16
void Engine::update_oscillator_drift(Voice& v) const
{
    v.cachedSlot = Voice::uncachedSlot;
    v.vintageA = tuningSpread * (v.oscDeviationA + driftSpread * v.drift_a) + v.rja;
    v.vintageB = tuningSpread * (v.oscDeviationB + driftSpread * v.drift_b) + v.rjb;
}

Voice::PitchTargets Engine::oscillator_targets(const Voice& v, int index, double vibrato, double lfoCents) const
{
    double common = v.pitchCents + vibrato + u_tune;
    if (P.bend_target == 1) common += bend * (P.pitch_range / 2048.0) * 100.0;
    common += tuning_expression;
    if (P.unison && nvoices > 1) {
        const double dm = P.detune * 127.0 / 65535.0;
        const int slot = v.uslot >= 0 ? v.uslot : index;
        common += DETUNE_SLOPE[slot] * dm + DETUNE_OFS[slot] * std::min(1.0, dm / 8.0);
    }
    double a = common + A_DETUNE + controls.pitchA + (controls.pitchLfoA ? lfoCents : 0.0);
    double b = common + controls.pitchB + (controls.pitchLfoB ? lfoCents : 0.0);
    b += controls.fineB;
    if (u_vint > 0) { a += v.vintageA; b += v.vintageB; }
    return {a, b};
}

// The cutoff knob and the summed modulation determine every pole coefficient.
// Vintage trim and sample rate changes invalidate the voice's cached inputs.
void Engine::update_filter(Voice& v, int i, double oct) {
    auto& coef = v.filter;
    const double wk = controls.cutoff;
    coef.oct = oct;
    coef.knob = wk;
    double wc = oct == 0.0 ? wk : sharedWarp(oct, wk, [&](double shift, double hz) {
        const double r = controls.warp;
        const double scale = p800math::exp2(shift);
        return hz * scale / p800math::exp2_near_zero(p800math::log2(1.0 - r + r * scale * scale * scale) / 3.0);
    });
    if (u_vx > 0) wc *= v.rjf;
    if (u_vint > 0)
        wc *= v.m_vint(wc, u_vint, [&](double w, double) {
            const double shift = character[i].cutoffSlope * p800math::log2_normal(std::max(w, 1.0) / 1000.0);
            return character[i].cutoffScale * p800math::exp2_near_zero(shift);
        });
    wc = std::clamp(wc, GB_WC_MIN, std::min(GB_WC_MAX, 0.42 * sr));
    if (coef.hz != wc) {
        coef.hz = wc;
        // wc is already limited to 0.42 * sr. At 8 kHz and above the 0.5 Hz
        // leak stays inside the 0.45 limit and the shelf reaches at most
        // 0.126 * sr, always in the first octant of the tangent polynomial.
        const double gl = p800math::tan_positive(PI * (wc + GB_LEAK_HZ) * dt);
        const double gq = p800math::tan_reduced(PI * (GB_RQ * wc) * dt, false);
        coef.gl = gl / (1 + gl);
        coef.gq = gq / (1 + gq);
        coef.h1 = 1 - coef.gl;
        coef.ain = wc / (wc + GB_LEAK_HZ);
        coef.g = coef.gl * wc / (wc + GB_LEAK_HZ);
        coef.g2 = coef.g * coef.g;
        coef.a = coef.g2 * coef.g2 - GB_RHF * coef.g2 - (GB_R - GB_RHF) * coef.gq * coef.g2;
        // The clamped 39.4 Hz to 36 kHz range keeps this exponent within one tenth of an octave.
        coef.kSlope = p800math::exp2_fraction(p800math::log2_normal(wc / 1000.0) * GB_KSLOPE);
    }
}

void Engine::update_keytrack(Voice& voice) const {
    voice.keytrackOctaves = controls.keytrack * (voice.pitch - controls.keyReference) / 12.0;
    voice.keytrackCorrection = controls.keytrack * voice.pitchCorrection / 1200.0;
}

void Engine::update_velocity(Voice& voice) const {
    voice.ampVelocityGain = 1.0 - controls.ampVelocity * (1.0 - voice.velocityCurve);
    voice.filterVelocityGain = 1.0 - controls.filterVelocity * (1.0 - voice.velocity);
}

void Engine::update_resonance_gain() {
    for (int i = 0; i < NV_HW; ++i)
        resonanceGain[i] = controls.resonance * character[i].resonance * RES_SCALE;
}

void Engine::update_filter_bend() {
    controls.filterBend = bend * (P.pitch_range / 2048.0) / 12.0 * 0.93;
    controls.fixedFilterOctaves = (P.bend_target == 2 ? controls.filterBend : 0.0) + controls.filterPressure;
}

void Engine::update_controls() {
    const auto attack = [](double x, int speed) {
        return speed ? interp(ATT_T_SLOW, x, true) : interp(ATT_T_FAST, x, true);
    };
    const auto decay = [](double x, int speed) {
        return speed ? interp(DEC_T_SLOW, x, true) : interp(DEC_T_FAST, x, true);
    };
    const auto release = [](double x, int speed) {
        return speed ? interp(REL_T_SLOW, x, true) : interp(REL_T_FAST, x, true);
    };
    const auto envelope = [&](double ta, double td, double sustain, double tr, bool exponential, double undershoot) {
        Env::Rates rates{};
        rates.sustain = sustain;
        rates.exponential = exponential;
        if (exponential) {
            rates.attack = 1.0 - p800math::exp(-dt / (EXP_ATT_TAU * ta));
            rates.decay = p800math::exp(-dt / (EXP_FALL_TAU * td));
            rates.release = p800math::exp(-dt / (EXP_FALL_TAU * tr));
            rates.attackTarget = EXP_ATT_TARGET;
            rates.decayTarget = sustain - undershoot * (1.0 - sustain);
            rates.releaseTarget = -undershoot;
            rates.releaseEnd = 1e-4;
        } else {
            rates.attack = dt / ta;
            rates.decay = dt / td;
            rates.release = dt / tr;
        }
        rates.decayEnd = sustain + rates.releaseEnd;
        return rates;
    };
    // A moving filter or oscillator knob should not recalculate envelope time curves.
    const std::array ampInputs{P.ae_a, P.ae_d, P.ae_s, P.ae_r, double(P.ae_speed), double(P.ae_shape), dt};
    if (ampInputs != controls.ampInputs) {
        controls.ampInputs = ampInputs;
        controls.ampRates = envelope(attack(P.ae_a, P.ae_speed), decay(P.ae_d, P.ae_speed),
                                     interp(SUSTAIN, P.ae_s), release(P.ae_r, P.ae_speed), P.ae_shape, EXP_FALL_UNDER);
    }
    const std::array filterInputs{P.fe_a, P.fe_d, P.fe_s, P.fe_r, double(P.fe_speed), double(P.fe_shape), dt};
    if (filterInputs != controls.filterInputs) {
        controls.filterInputs = filterInputs;
        controls.filterReleaseTime = FENV_T * release(P.fe_r, P.fe_speed);
        controls.filterRates = envelope(FENV_T * attack(P.fe_a, P.fe_speed), FENV_T * decay(P.fe_d, P.fe_speed),
                                        P.fe_s / 65535.0, controls.filterReleaseTime, P.fe_shape, 0.0);
    }

    const auto pitch = [](double knob, double mode) { return freq_cents(static_cast<int>(mode), knob); };
    controls.pitchA = oscPitchA(P.freq_a, P.freqmode_a, pitch);
    controls.pitchB = oscPitchB(P.freq_b, P.freqmode_b, pitch);
    const double fine = P.fine_b - 32768.0;
    controls.fineB = fine > 0 ? fine / 32767.0 * 25.5 : fine / 32768.0 * 22.0;
    controls.subLevel = P.sub > 0 ? mixer_gain(P.sub) : 0;
    // Two integrators with trapezoidal feedback. Fade to a true bypass at the
    // bottom of the knob so zero preserves the original low-pass response.
    controls.hpBlend = std::min(1.0, P.hp_cutoff / 1024.0);
    if (controls.hpBlend > 0) {
        const double hz = 20 * p800math::exp2(P.hp_cutoff * (10.0 / 65535));
        controls.hpG = p800math::tan_positive(PI * std::min(hz * dt, 0.45));
        controls.hpK = 1.4142135623730951 - 1.314213562373095 * (P.hp_res / 65535.0);
        controls.hpNorm = 1 / (1 + controls.hpG * (controls.hpG + controls.hpK));
    }
    controls.mixA = mixer_gain(P.vol_a);
    controls.mixB = mixer_gain(P.vol_b);
    const double resonance = interp(GB_RES_K, P.res);
    if (controls.resonance != resonance) {
        controls.resonance = resonance;
        update_resonance_gain();
    }
    controls.modDelay = interp(MOD_DELAY_S, P.mod_delay);
    controls.pitchLfoA = (P.lfo_target & 1) && ((P.lfo_target & 8) || !(P.lfo_target & 24));
    controls.pitchLfoB = (P.lfo_target & 1) && ((P.lfo_target & 16) || !(P.lfo_target & 24));
    controls.filterLfo = (P.lfo_target & 2) != 0;
    controls.pulseLfo = (P.lfo_target & 4) != 0;
    static const double MW_AMT[] = {0.03, 0.125, 0.5, 1.0};
    const double amount = std::min(65535.0, P.lfo_amt + P.lfo_at * pressure / 127.0 +
                                            (P.mw_target == 0 ? wheel * MW_AMT[std::min<int>(P.mw_amt, 3)] * 65535.0 : 0.0));
    controls.lfoCents = 0.5 * interp(LFO_PP_CENTS, amount);
    controls.pwmAmount = amount / 65535.0;
    controls.vibratoDepth = P.vib_amt / 65535.0;
    controls.dynamicPitch = (P.vib_amt != 0 && (P.mw_target != 1 || wheel != 0)) ||
                            (controls.lfoCents != 0 && (controls.pitchLfoA || controls.pitchLfoB));
    invalidate_pitch_targets();
    controls.widthA = pw_edge(P.pw_a);
    controls.widthB = pw_edge(P.pw_b);
    if (!controls.pulseLfo) {
        controls.widthA = std::clamp(controls.widthA, 0.02, 0.98);
        controls.widthB = std::clamp(controls.widthB, 0.02, 0.98);
    }
    const double ampVelocity = P.amp_vel / 65535.0;
    const double filterVelocity = P.filt_vel / 65535.0;
    if (controls.ampVelocity != ampVelocity || controls.filterVelocity != filterVelocity) {
        controls.ampVelocity = ampVelocity;
        controls.filterVelocity = filterVelocity;
        for (auto& voice : V) update_velocity(voice);
    }
    controls.filterPressure = 0.047 * pressure * (P.vcf_at / 32768.0);
    update_filter_bend();
    controls.filterEnv = (P.fenv_amt - 32768.0) / 4096.0 * 1.38;
    if (controls.cutoffKnob != P.cutoff) {
        controls.cutoffKnob = P.cutoff;
        controls.cutoff = GB_WC_SCALE * cutoff_hz_tab(P.cutoff, GB_FC_RAW);
        const double ratio = controls.cutoff / GB_WARP_F;
        controls.warp = std::min(0.95, ratio * ratio * ratio);
    }
    controls.polyEnv = (P.pm_env - 32768.0) / 1000.0 * 182.0;
    controls.polyPitch = P.pm_freq ? interp(PM_FREQ_AMT, P.pm_oscb) : 0.0;
    controls.polyFilter = P.pm_filt ? p800math::pow(P.pm_oscb / 65535.0, 1.25) : 0.0;
    controls.noiseLevel = P.noise ? NOISE_FULL * p800math::pow(10.0, interp(NOISE_DB, P.noise) / 20.0) : 0.0;
    static const double KT[] = {0.0, 0.47, 0.945};
    const double keytrack = KT[std::min<int>(P.keytrk, 2)];
    const int reference = 24 + 12 * P.kbd_ref;
    if (controls.keytrack != keytrack || controls.keyReference != reference) {
        controls.keytrack = keytrack;
        controls.keyReference = reference;
        for (auto& voice : V) update_keytrack(voice);
    }
    controls.fixedFilterCV = controls.filterEnv == 0.0 && keytrack == 0.0 &&
                             (!controls.filterLfo || controls.lfoCents == 0.0);
    // Aftertouch to the VCA and bend to volume, which the SP-16 panel does not offer: the same gain as the desktop form.
    controls.vcaPressure = P.vca_at > 0 && pressure > 0;
    controls.vcaPressureGain = 1.0 + (P.vca_at / 65535.0) * (pressure / 127.0);
    controls.bendVolume = P.bend_target == 3;
    controls.vcaModulation = controls.vcaPressure || controls.bendVolume;
    controls_dirty = false;
}
#endif

void Engine::set_character(double vint, double vint_x, double spread) {
#ifdef PRO8_SP16
    if (vint != u_vint || (vint_x > 0) != (u_vx > 0))
        for (auto& voice : V) voice.filter.oct = std::nan("");
    if (vint != u_vint) {
        for (int i = 0; i < NV_HW; ++i) {
            if (vint > 0.0) {
                character[i] = {p800math::pow(VOICE_CUTOFF[i], vint), vint * VOICE_CSLOPE[i],
                                1.0 + vint * (VOICE_RES_K[i] - 1.0)};
            } else {
                character[i] = {};
            }
        }
        update_resonance_gain();
    }
    tuningSpread = vint * spread;
    driftSpread = 1.0 + 2.0 * vint_x;
    for (auto& voice : V) update_oscillator_drift(voice);
#endif
    u_vint = vint;
    u_vx = vint_x;
    u_spread = spread;
}

void Engine::start_voice(int i, int note, int vel, double interval, bool from_zero) {
    Voice& v = V[i];
    v.steal = 0; v.pend_note = -1; v.pend_uslot = -1;
    double target = note + interval;
    bool had = v.note >= 0;
    if (!had && last_pitch >= 0) { v.pitch = last_pitch; had = true; }   // a voice that never played glides from the last note played
    if (v.envelopes.aenv.st == Env::Idle && !v.gate) {   // the 3340s run all the time: a silent voice's oscillators are somewhere in their cycle
        v.a.ph = (uni(rng) + 1) / 2; v.b.ph = (uni(rng) + 1) / 2;
#ifdef PRO8_SP16
        v.subPhase = 0.5 * v.a.ph;
        v.hpBand = v.hpLow = 0;
#endif
        v.cv_ok = false;   // snap S&H CV filters to the new note/patch on silent start
    }
    v.note = note; v.vel = vel; v.gate = true; v.age = ++clock; v.interval = interval; v.t_on = 0;
#ifdef PRO8_SP16
    v.velocity = vel / 127.0;
    v.velocityCurve = p800math::pow(v.velocity, 1.15);
    update_velocity(v);
#endif
    if (u_vx > 0) { v.rja = u_vx * 3.0 * gauss(rng); v.rjb = u_vx * 3.0 * gauss(rng); v.rjf = p800math::exp(u_vx * 0.03 * gauss(rng)); }
    else { v.rja = v.rjb = 0; v.rjf = 1; }
#ifdef PRO8_SP16
    v.filter.oct = std::nan(""); // a new strike can choose a different cutoff trim
    update_oscillator_drift(v);
#endif
    v.pitch_target = target; last_pitch = target;
    double T = interp(GLIDE_T, P.glide);
    if (!had || T <= 0) { v.pitch = target; v.glide_rate = 0; }
    else if (P.glide_mode == 0) v.glide_rate = std::fabs(target - v.pitch) / T;
    else v.glide_rate = 12.0 / T;
    v.envelopes.aenv.gate_on(from_zero); v.envelopes.fenv.gate_on(from_zero);
}

// clock divisions in beats (quarter = 1), OB-6 style: HALF, QTR, 8th D, 8th, 8th S, 8th T, 16th, 16th S, 16th T, 32nd
static const double ARP_BEATS[10] = {2.0, 1.0, 0.75, 0.5, 0.5, 1.0 / 3, 0.25, 0.25, 1.0 / 6, 0.125};
static const bool ARP_SWING[10] = {false, false, false, false, true, false, false, true, false, false};
// LFO sync divisions: 4 bars, 2 bars, 1 bar, HALF, QTR, 8th D, 8th, 8th T, 16th, 16th T, 32nd (one LFO cycle)
static const double LFO_BEATS[11] = {16.0, 8.0, 4.0, 2.0, 1.0, 0.75, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125};
double Engine::arp_step_len() const {
    double b = ARP_BEATS[arp_div] * 60.0 / bpm;
    if (ARP_SWING[arp_div]) b *= (arp_stepno % 2 == 0) ? 4.0 / 3.0 : 2.0 / 3.0;   // swing 2:1 within each pair
    return b;
}
void Engine::arp_step() {
    if (arp_note >= 0) {
        int n = arp_note; arp_note = -1;
        for (auto& v : V) if (v.gate && (v.note == n || v.pend_note == n)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
    }
    if (arp_held.empty()) return;
    int base[128], nBase = 0;
    for (int n : arp_held) if (nBase < 128) base[nBase++] = n;
    if (nBase <= 0) return;
    if (arp_mode != 6) std::sort(base, base + nBase);
    int order[384], N = 0;
    for (int o = 0; o < arp_oct; ++o)
        for (int k = 0; k < nBase; ++k)
            if (base[k] + 12 * o <= 127 && N < 384) order[N++] = base[k] + 12 * o;
    if (N <= 0) return;
    int idx = 0;
    if (arp_mode == 2) idx = N - 1 - (arp_pos % N);
    else if (arp_mode == 3) { int L = std::max(1, 2 * N - 2); int k = arp_pos % L; idx = k < N ? k : L - k; }        // up/down, ends once
    else if (arp_mode == 4) { int L = 2 * N; int k = arp_pos % L; idx = k < N ? k : L - 1 - k; }                    // up then down, ends twice
    else if (arp_mode == 5) idx = (int)((uni(rng) + 1) * 0.5 * N) % N;
    else idx = arp_pos % N;
    ++arp_pos; ++arp_stepno; arp_note = order[idx];
    // arp notes are not keys: they bypass the key / held-note lists (MONO and UNISON would keep them as held keys)
    if (single()) { V[0].uslot = -1; start_voice(0, arp_note, arp_vel, 0, false); }
    else if (P.unison && !poly_uni) uni_play(arp_note, arp_vel);
    else note_on_poly(arp_note, arp_vel);
}
void Engine::note_on(int n, int vel) {
    if (vel == 0) { note_off(n); return; }
    keys[n & 127] = true;
    if (arp_mode) {
        arp_vel = vel;
        if (arp_held.empty()) { arp_pos = 0; arp_t = 0; arp_stepno = 0; arp_held.push_back(n); arp_step(); arp_off_t = arp_gate * arp_step_len(); }
        else if (std::find(arp_held.begin(), arp_held.end(), n) == arp_held.end()) arp_held.push_back(n);
        return;
    }
    if (single()) {
        mono_held.erase(std::remove_if(mono_held.begin(), mono_held.end(), [&](auto& h) { return h.first == n; }), mono_held.end());
        mono_held.push_back({n, vel});
#ifdef PRO8_SP16
        play_priority_key(n);
#else
        V[0].uslot = -1; start_voice(0, n, vel, 0, false);
#endif
        return;
    }
    if (P.unison && !poly_uni) {
        uni_held.erase(std::remove_if(uni_held.begin(), uni_held.end(), [&](auto& h) { return h.first == n; }), uni_held.end());
        uni_held.push_back({n, vel}); uni_play(n, vel); return;
    }
    note_on_poly(n, vel);
}
void Engine::uni_play(int n, int vel) {
        // all enabled voices play the note: voice slot 0 = root, slot j = pattern[j-1] semitones (0xFF = unused)
        int j = 0;
        for (int i = 0; i < NV; ++i) {
            if (!on(i)) continue;
            int iv = j >= uni_n || i >= NV_HW ? 0xFF : j == 0 ? 0 : (j - 1 < 7 ? P.unison_pattern[j - 1] : 0xFF);   // uni_n voices stack
            ++j;
            if (iv == 0xFF) { V[i].gate = false; V[i].pend_note = -1; V[i].envelopes.aenv.gate_off(); V[i].envelopes.fenv.gate_off(); continue; }
            V[i].uslot = i % NV_HW; start_voice(i, n, vel, iv, false);
        }
}
void Engine::note_on_poly(int n, int vel) {
    if (P.unison && poly_uni) {   // POLY UNISON: every note gets its own stack of uni_n voices (pattern intervals, detune fan by slot)
        for (auto& v : V) if (v.gate && (v.note == n || v.pend_note == n)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
        for (int k = 0; k < std::min(uni_n, pool()); ++k) {
            int iv = k == 0 ? 0 : (k - 1 < 7 ? P.unison_pattern[k - 1] : 0xFF);
            if (iv == 0xFF) continue;
            int i = alloc_voice(true); if (i < 0) break;
            Voice& v = V[i];
            if (v.gate) { v.steal = 0.005; v.pend_note = n; v.pend_vel = vel; v.pend_iv = iv; v.pend_uslot = k; v.gate = true; v.note = n; v.age = ++clock; }
            else { rr = i; v.uslot = k; start_voice(i, n, vel, iv, false); }
        }
        return;
    }
    // the same note goes back to the voice that played it (held or releasing): it retriggers from its envelope level,
    // no second voice sounds the same pitch (m_final 'assign': the unit's repeated / overlapping notes are level-constant)
    int pick = -1;
    for (int i = 0; i < NV; ++i) if (on(i) && V[i].note == n && V[i].steal <= 0 && V[i].pend_note < 0) { pick = i; break; }
    if (pick >= 0) { start_voice(pick, n, vel, 0, false); return; }
    // round robin over voices that are not held; steal the newest held note if all are held
    for (int k = 1; k <= nvoices; ++k) {
        int i = (rr + k) % nvoices;
        if (on(i) && !V[i].gate) { pick = i; break; }
    }
    if (pick >= 0) { rr = pick; V[pick].uslot = -1; start_voice(pick, n, vel, 0, false); return; }
    uint32_t best = 0;
    for (int i = 0; i < NV; ++i) if (on(i) && V[i].gate && V[i].age >= best) { best = V[i].age; pick = i; }
    if (pick < 0) return;
    Voice& v = V[pick];
    v.steal = 0.005; v.pend_note = n; v.pend_vel = vel; v.pend_iv = 0; v.pend_uslot = -1; v.gate = true; v.note = n; v.age = ++clock;
}
int Engine::alloc_voice(bool oldest) {   // a free voice (round robin), else steal the oldest (or newest) held one
    const int N = pool();
    for (int k = 1; k <= N; ++k) { int i = (rr + k) % N; if (on(i) && !V[i].gate) { rr = i; return i; } }
    int pick = -1; uint32_t best = oldest ? UINT32_MAX : 0;
    for (int i = 0; i < N; ++i) if (on(i) && V[i].gate && (oldest ? V[i].age < best : V[i].age >= best)) { best = V[i].age; pick = i; }
    return pick;
}

void Engine::note_off(int n) {
    keys[n & 127] = false;
    if (arp_mode) {
        if (sustain_pedal) return;
        arp_held.erase(std::remove(arp_held.begin(), arp_held.end(), n), arp_held.end());
        if (arp_held.empty() && arp_note >= 0) {
            int k = arp_note; arp_note = -1; arp_off_t = -1;
            for (auto& v : V) if (v.gate && (v.note == k || v.pend_note == k)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
        }
        return;
    }
    if (single()) {
#ifndef PRO8_SP16
        bool top = !mono_held.empty() && mono_held.back().first == n;
#endif
        mono_held.erase(std::remove_if(mono_held.begin(), mono_held.end(), [&](auto& h) { return h.first == n; }), mono_held.end());
        if (sustain_pedal) return;
#ifdef PRO8_SP16
        if (!mono_held.empty()) { play_priority_key(-1); return; }
#else
        if (top && !mono_held.empty()) { start_voice(0, mono_held.back().first, mono_held.back().second, 0, false); return; }
        if (!mono_held.empty()) return;
#endif
    }
    else if (P.unison && !poly_uni) {   // UNISON: releasing the sounding key returns to the previous held one
        bool top = !uni_held.empty() && uni_held.back().first == n;
        uni_held.erase(std::remove_if(uni_held.begin(), uni_held.end(), [&](auto& h) { return h.first == n; }), uni_held.end());
        if (sustain_pedal) return;
        if (top && !uni_held.empty()) { uni_play(uni_held.back().first, uni_held.back().second); return; }
        if (!uni_held.empty()) return;
    }
    if (sustain_pedal) return;
    for (auto& v : V)
        if (v.gate && (v.note == n || v.pend_note == n)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
}
void Engine::all_notes_off() {
    for (auto& v : V) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
    for (auto& k : keys) k = false;
    sustain_pedal = false;
    uni_held.clear(); mono_held.clear(); arp_held.clear(); arp_note = -1; arp_off_t = -1;
}
#ifdef PRO8_SP16
void Engine::set_voices(int n) {
    n = std::clamp(n, 1, NV);
    if (n == nvoices) return;
    // Retire stolen notes and release tails before shrinking the active pool.
    choke(-1);
    nvoices = n;
    rr = 0;
}

void Engine::play_priority_key(int pressed) {
    auto target = mono_held.back();
    if (keyPriority != Priority::Last) {
        for (const auto& key : mono_held)
            if (keyPriority == Priority::Low ? key.first < target.first : key.first > target.first)
                target = key;
    }
    auto& v = V[0];
    if (v.gate && v.note == target.first && pressed != target.first) return;
    v.uslot = -1;
    if (!v.gate || keyRetrigger || v.note == target.first) {
        start_voice(0, target.first, target.second, 0, false);
        return;
    }
    // Legato changes pitch without resetting either envelope, oscillator,
    // modulation fade, or per-strike drift.
    v.note = target.first;
    v.vel = target.second;
    v.velocity = v.vel / 127.0;
    v.velocityCurve = p800math::pow(v.velocity, 1.15);
    update_velocity(v);
    v.pitch_target = last_pitch = v.note;
    const double glide = interp(GLIDE_T, P.glide);
    if (glide <= 0) { v.pitch = v.pitch_target; v.glide_rate = 0; }
    else v.glide_rate = (P.glide_mode == 0 ? std::fabs(v.pitch_target - v.pitch) : 12.0) / glide;
}

void Engine::choke(int key) {
    if (key < 0) {
        all_notes_off();
    } else {
        const bool pedal = sustain_pedal;
        sustain_pedal = false;
        if (arp_held.size() == 1 && arp_held.front() == key && arp_note >= 0)
            for (auto& v : V)
                if (v.note == arp_note) v.note = key;
        note_off(key);
        sustain_pedal = pedal;
    }
    for (int i = 0; i < NV; ++i) {
        auto& v = V[i];
        if (key >= 0 && v.note != key && v.pend_note != key) continue;
        const auto noise = v.rs;
        v = Voice{};
        v.rs = noise;
        v.envelopes.fenv.start = 0.0;
        v.envelopes.fenv.under = 0.0;
        v.envelopes.aenv.start = AMP_ATT_START;
    }
}

bool Engine::sounding(int key) const {
    for (int i = 0; i < pool(); ++i) {
        const auto& v = V[i];
        if ((key < 0 || key == v.note || key == v.pend_note) &&
            (v.gate || v.envelopes.aenv.st != Env::Idle || v.steal > 0 || v.envelopes.cv_as >= 1e-6 ||
             std::fabs(v.envelopes.rbp) + std::fabs(v.envelopes.rlp) >= 1e-6)) return true;
    }
    return false;
}

void Engine::reset_runtime() {
    choke(-1);
    sustain_pedal = false;
    bend = wheel = pressure = tuning_expression = 0;
    lfo_ph = lfo_rand = lfo_noise = vib_ph = lfo_pw_sm = 0;
    last_pitch = -1;
    rr = 0; clock = 0; control_frame = 0;
    hp_x = hp_y = lp1_x = lp1_y = bq_z1 = bq_z2 = 0;
    rng.seed(12345);
    for (int i = 0; i < NV; ++i) V[i].rs = 0x9E3779B97F4A7C15ULL * uint64_t(i + 1);
    gauss.reset();
    P = Pt; movingCount = 0; controls_dirty = true;
    transport_start();
}
#endif
void Engine::change_arp_mode(int m) {
    if ((m != 0) == (arp_mode != 0)) { arp_mode = m; return; }   // only the pattern changed
    // switching on: the voices of the held keys stop and the keys become the arpeggio; switching off: the arpeggio stops
    // (before, note-offs went to the other path and those voices sounded forever)
    for (auto& v : V) if (v.gate) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
    arp_note = -1; arp_off_t = -1; arp_held.clear(); mono_held.clear(); uni_held.clear();
    arp_mode = m;
    if (arp_mode) for (int k = 0; k < 128; ++k) if (keys[k]) note_on(k, arp_vel);
}
// pedal up: release the voices whose key is no longer down (mono: back to the last held key, or release)
void Engine::sustain_release() {
    if (arp_mode) {
        arp_held.erase(std::remove_if(arp_held.begin(), arp_held.end(), [&](int k) { return !keys[k & 127]; }), arp_held.end());
        if (arp_held.empty() && arp_note >= 0) {
            int k = arp_note; arp_note = -1; arp_off_t = -1;
            for (auto& v : V) if (v.gate && (v.note == k || v.pend_note == k)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
        }
        return;
    }
    if (single()) {
#ifdef PRO8_SP16
        if (!mono_held.empty()) { play_priority_key(-1); return; }
#else
        if (!mono_held.empty()) { if (V[0].note != mono_held.back().first) start_voice(0, mono_held.back().first, mono_held.back().second, 0, false); return; }
#endif
    }
    else if (P.unison && !poly_uni && !uni_held.empty()) {
        int sounding = -1; for (auto& v : V) if (v.gate) { sounding = v.note; break; }
        if (sounding != uni_held.back().first) uni_play(uni_held.back().first, uni_held.back().second);
        return;
    }
    for (auto& v : V)
        if (v.gate && v.note >= 0 && !keys[v.note & 127]) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
}

void Engine::midi(uint8_t st, uint8_t d1, uint8_t d2) {
    switch (st & 0xF0) {
    case 0x90: note_on(d1, d2); break;
    case 0x80: note_off(d1); break;
    case 0xE0:
        bend = ((d2 << 7 | d1) - 8192) / 8192.0;
#ifdef PRO8_SP16
        invalidate_pitch_targets();
        update_filter_bend();
#endif
        break;
    case 0xD0:
#ifdef PRO8_SP16
        controls_dirty |= pressure != d1;
#endif
        pressure = d1;
        break;
    case 0xB0:
        if (d1 == 1) {
            const double next = d2 / 127.0;
#ifdef PRO8_SP16
            controls_dirty |= wheel != next;
#endif
            wheel = next;
        }
        else if (d1 == 64) { bool down = d2 >= 64; bool was = sustain_pedal; sustain_pedal = down; if (was && !down) sustain_release(); }
        else if (d1 == 123 || d1 == 120) all_notes_off();
        break;
    }
}

static inline double saw_wave(double phase, double inc) {
    return (1.0 - 2.0 * phase) + polyblep(phase, inc);
}

static inline void advance_phase(Osc& o, double inc, double* wrapFraction) {
    o.ph += inc;
    if (o.ph >= 1.0) {
        o.ph -= 1.0;
        if (wrapFraction) *wrapFraction = o.ph / inc;
    }
}

double Engine::osc_sample(Osc& o, double inc, bool saw, bool tri, bool sqr, double duty, double* wrapFraction) {
    double p = o.ph, y = 0;
    if (saw) y += saw_wave(p, inc);                                 // jump +2 at the wrap
    double fhz = inc / dt;   // wave shapers lag the core slightly (fixed time -> phase grows with pitch; m_osc_combo)
    if (tri) { double q = shaper_phase(p, TRI_DLY, fhz), r = 0.5 + tri_skew(fhz); y += TRI_AMP * (q < r ? 1.0 - 2.0 * q / r : -1.0 + 2.0 * (q - r) / (1.0 - r)); }
    if (sqr) {
        const double q = shaper_phase(p, SQR_DLY, fhz);
        const double e = std::min(0.98, duty + EDGE_DLY * fhz);
        const double edge = q - e;
#ifdef PRO8_SP16
        // The calibrated pulse edge lies in (0, 1), so this crosses at most one wrap.
        const double edgePhase = edge < 0.0 ? edge + 1.0 : edge;
#else
        const double edgePhase = wrap01(edge);
#endif
        y += SQR_AMP * ((q < e ? -1.0 : 1.0) - polyblep(q, inc) + polyblep(edgePhase, inc));
    }
    advance_phase(o, inc, wrapFraction);
    return y;
}

inline double Engine::smooth_amplitude(EnvelopeState& v, double ae, bool gate) const {
    v.vca_sm = flush_denorm(v.vca_sm + (ae - v.vca_sm) * vca_c);
    v.cv_amp = flush_denorm(v.cv_amp + (v.vca_sm - v.cv_amp) * cv_step);
    return ring_amplitude(v, slew_amplitude(v), gate);
}

inline double Engine::slew_amplitude(EnvelopeState& v) const {
    double ae = v.cv_amp;
    if (ASLEW_TAU > 0) {
        v.cv_as = flush_denorm(v.cv_as + (ae - v.cv_as) * amp_step);
        const double delta = ae - v.cv_as;
        if (delta > ASLEW_V) v.cv_as = ae - ASLEW_V;
        else if (delta < -ASLEW_V) v.cv_as = ae + ASLEW_V;
        ae = std::max(0.0, v.cv_as);
    }
    return ae;
}

inline double Engine::ring_amplitude(EnvelopeState& v, double ae, bool gate) const {
    if (VCA_RING_K != 0) {   // VCA CV rings slightly after fast moves (m_env_full: dip + bump -35..-50 dB after decay/release, ~0.7 s period); clamped at 0
        const double g = ring_g;
        double hp = (ae - ring_width * v.rbp - v.rlp) / ring_divisor;
        double b = g * hp + v.rbp, l = g * b + v.rlp;
        v.rbp = flush_denorm(g * hp + b); v.rlp = flush_denorm(g * b + l);
        if (std::fabs(v.rbp) + std::fabs(v.rlp - ae) < 1e-7) { v.rbp = 0; v.rlp = ae; }
        if (v.aenv.st != Env::Attack) ae = std::max(0.0, ae + VCA_RING_K * b);   // only after falls (where it was measured); on a slow attack it clamped the VCA shut for the first ~50 ms
        if (v.aenv.st == Env::Idle && !gate && std::fabs(v.rbp) < 1e-6) { v.rbp = 0; v.rlp = 0; }
    }
    return ae;
}

#ifdef PRO8_SP16
bool EnvelopeState::matches(const EnvelopeState& other) const {
    const auto same = [](double a, double b) { return std::memcmp(&a, &b, sizeof a) == 0; };
    const auto sameEnv = [&](const Env& a, const Env& b) {
        return a.st == b.st && same(a.lv, b.lv) && same(a.start, b.start) && same(a.under, b.under);
    };
    return same(rbp, other.rbp) && same(rlp, other.rlp) && same(cv_as, other.cv_as) &&
           same(vca_sm, other.vca_sm) && same(cv_amp, other.cv_amp) &&
           sameEnv(aenv, other.aenv) && sameEnv(fenv, other.fenv);
}

inline Engine::EnvelopeLevels Engine::tick_envelopes(EnvelopeState& state, bool gate) const {
    const double amp = std::max(0.0, state.aenv.tick(controls.ampRates));
    return {smooth_amplitude(state, amp, gate), std::max(0.0, state.fenv.tick(controls.filterRates))};
}

void Engine::render_gated_envelopes(EnvelopeState& envelopes, EnvelopeLevels* output, int count) const {
    auto state = envelopes;
    if (state.aenv.st != Env::Sustain || state.fenv.st != Env::Sustain) {
        for (int j = 0; j < count; ++j) output[j] = tick_envelopes(state, true);
        envelopes = state;
        return;
    }

    state.aenv.lv = controls.ampRates.sustain;
    state.fenv.lv = controls.filterRates.sustain;
    const double target = std::max(0.0, state.aenv.lv);
    const double filter = std::max(0.0, state.fenv.lv);
    // Test the original rounded RC updates. A fixed input within the slew
    // limit stays within it as the one-pole approaches its target.
    const double input = state.cv_amp;
    // Each test includes the denormal flush of the per-sample update it skips.
    const bool stationaryInput = flush_denorm(state.vca_sm + (target - state.vca_sm) * vca_c) == state.vca_sm &&
                                 flush_denorm(input + (state.vca_sm - input) * cv_step) == input;
    if (!stationaryInput || ASLEW_TAU <= 0 || std::fabs(input - state.cv_as) > ASLEW_V) {
        for (int j = 0; j < count; ++j) output[j] = {smooth_amplitude(state, target, true), filter};
    } else if (flush_denorm(state.cv_as + (input - state.cv_as) * amp_step) == state.cv_as &&
               state.rbp == 0.0 && state.rlp == std::max(0.0, state.cv_as)) {
        std::fill_n(output, count, EnvelopeLevels{std::max(0.0, state.cv_as), filter});
    } else {
        for (int j = 0; j < count; ++j)
            output[j] = {ring_amplitude(state, slew_amplitude(state), true), filter};
    }
    envelopes = state;
}
#endif

#ifdef PRO8_SP16
double Engine::tick_voice(Voice& v, int i, double lfoCents, double vib, double lfo_pw) {
#else
double Engine::tick_voice(Voice& v, int i, double lfo, double lnoise, double vib, double lfo_pw) {
#endif
    double steal_gain = 1.0;
    if (v.audio_idle()) {
        // silent voice: the filter envelope keeps running (a longer filter release must finish, as on the unit)
        if (v.envelopes.fenv.st != Env::Idle) {
#ifdef PRO8_SP16
            if (v.envelopes.fenv.st == Env::Release) v.envelopes.fenv.tick(controls.filterRates);
            else v.envelopes.fenv.tick(dt, 1, 1, 0, controls.filterReleaseTime, P.fe_shape);
#else
            double tr0 = v.mc_tr0(P.fe_r + 1e6 * P.fe_speed, [&](double) { return P.fe_speed ? interp(REL_T_SLOW, P.fe_r, true) : interp(REL_T_FAST, P.fe_r, true); });
            v.envelopes.fenv.tick(dt, 1, 1, 0, FENV_T * tr0, P.fe_shape);
#endif
        }
        return 0.0;
    }
    // stolen voice: 5 ms fade, then restart from zero
    if (v.steal > 0) {
        v.steal -= dt; steal_gain = std::max(0.0, v.steal / 0.005);
        if (v.steal <= 0) { int n = v.pend_note, vel = v.pend_vel; v.pend_note = -1; v.steal = 0; v.uslot = v.pend_uslot; if (n >= 0) start_voice(i, n, vel, v.pend_iv, true); else return 0; }
    }
    v.t_on += dt;
    // glide (linear in pitch)
    if (v.pitch != v.pitch_target) {
        double st = v.glide_rate * dt;
        if (v.glide_rate <= 0 || std::fabs(v.pitch_target - v.pitch) <= st) v.pitch = v.pitch_target;
        else v.pitch += v.pitch_target > v.pitch ? st : -st;
    }
#ifdef PRO8_SP16
    if (v.cachedPitch != v.pitch) {
        v.cachedPitch = v.pitch;
        v.pitchCents = (v.pitch - 69.0) * 100.0;
        const auto deviation = [&](int oscillator) {
            const auto* d = OSC_DEV[oscillator][i % NV_HW];
            if (v.pitch <= 69)
                return d[0] + (d[1] - d[0]) * std::clamp((v.pitch - 33) / 36.0, 0.0, 1.0);
            return d[1] + (d[2] - d[1]) * std::clamp((v.pitch - 69) / 24.0, 0.0, 1.0);
        };
        v.oscDeviationA = deviation(0);
        v.oscDeviationB = deviation(1);
        v.pitchCorrection = interp(PITCH_DEV, v.pitch);
        update_keytrack(v);
        update_oscillator_drift(v);
    }
    return synthesize_voice(v, i, lfoCents, vib, lfo_pw, tick_envelopes(v.envelopes, v.gate), steal_gain);
}

double Engine::synthesize_voice(Voice& v, int i, double lfoCents, double vib, double lfo_pw,
                                EnvelopeLevels levels, double steal_gain) {
    const double ae = levels.amp;
#else
    auto TA = [&](Memo& m, double x, int speed) { return m(x + 1e6 * speed, [&](double) { return speed ? interp(ATT_T_SLOW, x, true) : interp(ATT_T_FAST, x, true); }); };
    auto TD = [&](Memo& m, double x, int speed) { return m(x + 1e6 * speed, [&](double) { return speed ? interp(DEC_T_SLOW, x, true) : interp(DEC_T_FAST, x, true); }); };
    auto TR = [&](Memo& m, double x, int speed) { return m(x + 1e6 * speed, [&](double) { return speed ? interp(REL_T_SLOW, x, true) : interp(REL_T_FAST, x, true); }); };
    double ae = std::max(0.0, v.envelopes.aenv.tick(dt, TA(v.mc_ta, P.ae_a, P.ae_speed), TD(v.mc_td, P.ae_d, P.ae_speed), v.mc_sus(P.ae_s, [](double x) { return interp(SUSTAIN, x); }), TR(v.mc_tr, P.ae_r, P.ae_speed), P.ae_shape));
    ae = smooth_amplitude(v.envelopes, ae, v.gate);
#endif
    const double cvRate = cv_step;
#ifdef PRO8_SP16
    const double fe = levels.filter;
    const double md = controls.modDelay;
    const double mdf = md <= 0.0 ? 1.0 : v.t_on < md ? 0.0 : std::min(1.0, (v.t_on - md) / (0.43 * md));
    const double lfo_c = lfoCents * mdf;
    Voice::PitchTargets targets;
    if (controls.dynamicPitch) targets = oscillator_targets(v, i, vib, lfo_c);
    else {
        if (v.cachedSlot != v.uslot) {
            v.staticPitch = oscillator_targets(v, i, 0.0, 0.0);
            v.cachedSlot = v.uslot;
        }
        targets = v.staticPitch;
    }
    double ca = targets.a, cb = targets.b;
#else
    double fe = std::max(0.0, v.envelopes.fenv.tick(dt, FENV_T * TA(v.mc_fta, P.fe_a, P.fe_speed), FENV_T * TD(v.mc_ftd, P.fe_d, P.fe_speed), P.fe_s / 65535.0, FENV_T * TR(v.mc_ftr, P.fe_r, P.fe_speed), P.fe_shape));   // filter env sustain is linear (A-05 pitch check)
    const double md = v.mc_md(P.mod_delay, [](double x) { return interp(MOD_DELAY_S, x); });
    // modulation depth with mod delay
    double mdf = 1.0;
    if (md > 0) mdf = v.t_on < md ? 0.0 : std::min(1.0, (v.t_on - md) / (0.43 * md));
    static const double MW_AMT[4] = {0.03, 0.125, 0.5, 1.0};   // wheel -> LFO amount ranges (measured 0, 1, 3; 2 assumed)
    double lamt = std::min(65535.0, P.lfo_amt + P.lfo_at * pressure / 127.0 + (P.mw_target == 0 ? wheel * MW_AMT[std::min<int>(P.mw_amt, 3)] * 65535.0 : 0.0));
    double lfo_c = 0.5 * v.mc_lpp(lamt, [](double x) { return interp(LFO_PP_CENTS, x); }) * (P.lfo_shape == 4 ? lnoise : lfo) * mdf;  // cents
    // pitch (cents relative to A440 grid)
    double common = (v.pitch - 69.0) * 100.0 + vib + u_tune;
    // base tuning: A440, exact octaves (the unit's own scale error - sharp bass, flat top - is calibration state, not emulated)
    if (P.bend_target == 1) common += bend * (P.pitch_range / 2048.0) * 100.0;
    if (P.unison) {
        double dm = P.detune * 127.0 / 65535.0;   // detune knob in MIDI steps
        int us = v.uslot >= 0 ? v.uslot : i % NV_HW;
        common += DETUNE_SLOPE[us] * dm + DETUNE_OFS[us] * std::min(1.0, dm / 8.0);
    }
#endif
    // PWM by LFO
#ifdef PRO8_SP16
    double da = controls.widthA, db = controls.widthB;
    if (controls.pulseLfo) {
        const double pwl = lfo_pw * mdf * controls.pwmAmount * 0.42;
        da = std::clamp(da + pwl, 0.02, 0.98);
        db = std::clamp(db + pwl, 0.02, 0.98);
    }
#else
    double pwl = (P.lfo_target & 4) ? lfo_pw * mdf * (lamt / 65535.0) * 0.42 : 0.0;
    double da = std::clamp(pw_edge(P.pw_a) + pwl, 0.02, 0.98), db = std::clamp(pw_edge(P.pw_b) + pwl, 0.02, 0.98);
    bool lf = P.lfo_target & 1, la = P.lfo_target & 8, lb = P.lfo_target & 16;
    if (lf && !la && !lb) la = lb = true;
    double ca = common + A_DETUNE + v.mc_fca(P.freq_a + 1e6 * P.freqmode_a, [&](double) { return freq_cents(P.freqmode_a, P.freq_a); }) + ((lf && la) ? lfo_c : 0);
    double cb = common + v.mc_fcb(P.freq_b + 1e6 * P.freqmode_b, [&](double) { return freq_cents(P.freqmode_b, P.freq_b); }) + ((lf && lb) ? lfo_c : 0);
    double fb = P.fine_b - 32768.0; cb += fb > 0 ? fb / 32767.0 * 25.5 : fb / 32768.0 * 22.0;
    if (u_vint > 0) {   // each oscillator's own tuning (measured) + slow drift (Ornstein-Uhlenbeck, ~0.25 c, minutes)
        auto dev = [&](int k) { const double* d = OSC_DEV[k][i % NV_HW]; double n = v.pitch;
            return n <= 69 ? d[0] + (d[1] - d[0]) * std::clamp((n - 33) / 36.0, 0.0, 1.0) : d[1] + (d[2] - d[1]) * std::clamp((n - 69) / 24.0, 0.0, 1.0); };
        const double devA = dev(0), devB = dev(1);
        double dx = 1.0 + 2.0 * u_vx;
        ca += u_vint * u_spread * (devA + dx * v.drift_a) + v.rja; cb += u_vint * u_spread * (devB + dx * v.drift_b) + v.rjb;
    }
#endif
#ifdef PRO8_SP16
    const double fvel = v.filterVelocityGain;
    if (P.pm_freq) ca += controls.polyEnv * fe * fvel;
#else
    const double fvel = 1.0 - (P.filt_vel / 65535.0) * (1.0 - v.vel / 127.0);
    if (P.pm_freq) ca += (P.pm_env - 32768.0) / 1000.0 * 182.0 * fe * fvel;          // filter env -> freq A: firmware (DAC CV)
#endif
    {   // pitch CVs leave the DAC through the S&H RC (723 Hz)
        const double kc = cvRate;
        if (!v.cv_ok) { v.cv_a = ca; v.cv_b = cb; }
        v.cv_a += kc * (ca - v.cv_a); v.cv_b += kc * (cb - v.cv_b); ca = v.cv_a; cb = v.cv_b;
    }
    if (P.pm_freq) {
#ifdef PRO8_SP16
        const double amount = controls.polyPitch;
#else
        const double amount = interp(PM_FREQ_AMT, P.pm_oscb);
#endif
        ca += 1200.0 * pm_src(P, v.b.ph, db, PMA_DC, PMA_AC, PMA_SQ) * amount;
    }
    // VCO range floor (~27.5 Hz on the unit: poly-mod env / free mode cannot go lower)
#ifdef PRO8_SP16
    const auto phaseIncrement = [&](double power) {
        return std::clamp(440.0 * power, VCO_MIN_HZ, 0.45 * sr) * dt;
    };
#if defined(__arm__)
    // On Cortex-A9, evaluating both pitches together shares polynomial constants
    // and avoids repeating the range reduction as each pitch drifts.
    if (ca != v.m_inca.in && cb != v.m_incb.in) {
        const auto a = v.octaveA.reduce(ca / 1200.0);
        const auto b = v.octaveB.reduce(cb / 1200.0);
        v.m_inca = {ca, phaseIncrement(a.scale * p800math::exp2_fraction(a.fraction))};
        v.m_incb = {cb, phaseIncrement(b.scale * p800math::exp2_fraction(b.fraction))};
    } else
#endif
    {
        const auto increment = [&](double cents) { return phaseIncrement(p800math::exp2(cents / 1200.0)); };
        v.m_inca(ca, increment);
        v.m_incb(cb, increment);
    }
    const double inc_a = v.m_inca.out, inc_b = v.m_incb.out;
#else
    double inc_a = std::clamp(440.0 * v.m_inca(ca, [](double c) { return p800math::exp2(c / 1200.0); }), VCO_MIN_HZ, 0.45 * sr) * dt,
           inc_b = std::clamp(440.0 * v.m_incb(cb, [](double c) { return p800math::exp2(c / 1200.0); }), VCO_MIN_HZ, 0.45 * sr) * dt;
#endif
    double fbw = -1.0;
    auto oscillator = [&](Osc& osc, double inc, bool saw, bool tri, bool pulse, double duty, double* wrap) {
#ifdef PRO8_SP16
        if (!tri && !pulse) {
            const double sample = saw ? saw_wave(osc.ph, inc) : 0.0;
            advance_phase(osc, inc, wrap);
            return sample;
        }
#endif
        return osc_sample(osc, inc, saw, tri, pulse, duty, wrap);
    };
    double ob = oscillator(v.b, inc_b, P.saw_b, P.tri_b, P.sqr_b, db, P.sync ? &fbw : nullptr);
    // osc A naked waveform at an arbitrary phase (negative = just after a sync reset: the ramp overshoots)
    auto wave_a = [&](double p) {
        double y = 0;
        if (p < 0) {
            if (P.saw_a) y += 1.0 - 2.0 * p;
            if (P.tri_a) y += TRI_AMP * (1.0 - 2.0 * p / (0.5 + tri_skew(inc_a / dt)));
            if (P.sqr_a) y += -SQR_AMP;
            return y;
        }
        if (P.saw_a) y += 1.0 - 2.0 * p;
        if (P.tri_a) { double r = 0.5 + tri_skew(inc_a / dt); y += TRI_AMP * (p < r ? 1.0 - 2.0 * p / r : -1.0 + 2.0 * (p - r) / (1.0 - r)); }
        if (P.sqr_a) y += SQR_AMP * (p < da ? -1.0 : 1.0);
        return y;
    };
    double oa;
    if (v.a.ph < 0) { oa = wave_a(v.a.ph); v.a.ph += inc_a; }
    else oa = oscillator(v.a, inc_a, P.saw_a, P.tri_a, P.sqr_a, da, nullptr);
    // osc A goes out one sample late so a sync reset can be band-limited on both sides (polyBLEP residuals)
    double oa_out = v.a_prev;
    if (fbw >= 0.0) {
        double t = std::clamp(fbw, 0.0, 1.0);                        // samples since B wrapped
        v.a.ph = -(SYNC_TIME > 0 ? SYNC_TIME * inc_a / dt : SYNC_DELTA) + t * inc_a;
        double nv = wave_a(v.a.ph), J = nv - oa;                      // jump at the reset
        oa_out += J * t * t * 0.5;                                    // residual before the step
        v.a_prev = nv - J * (1 - t) * (1 - t) * 0.5;                  // residual after the step
        if (SYNC_TAU > 0) v.sync_res -= J;                             // finite reset: the jump decays in like an RC discharge
    } else v.a_prev = oa;
    if (SYNC_TAU > 0) { oa_out += v.sync_res; v.sync_res *= p800math::exp(-dt / SYNC_TAU); }
    oa = oa_out;
#ifndef PRO8_SP16
    // VCO high-pitch rolloff: above ~C5 the oscillators lose their top end (m_osc_combo / m_osc_full C6-C7)
    if (OSC_HF_SLOPE > 0) {
        auto hf = [&](double inc) { double fc = OSC_HF_FC * p800math::exp2(-std::max(0.0, p800math::log2(inc / dt / 523.25)) * OSC_HF_SLOPE);
                                    return 1.0 - p800math::exp(-2 * PI * std::min(fc, 0.45 * sr) * dt); };
        double ga = v.m_hfa(inc_a, hf), gb = v.m_hfb(inc_b, hf);
        v.hfa += ga * (oa - v.hfa); v.hfb += gb * (ob - v.hfb); oa = v.hfa; ob = v.hfb;
    }
#endif
    {   // per-VCO coupling capacitor and level-OTA input
        const double kh = mixer_step;
        v.mx_a = flush_later(v.mx_a + kh * (oa - v.mx_a)); oa -= v.mx_a;
        v.mx_b = flush_later(v.mx_b + kh * (ob - v.mx_b)); ob -= v.mx_b;
        if (MIX_OTA_K > 0) {
#ifdef PRO8_SP16
            // The drive is memoryless and preserves polarity. Both coupling capacitors still track the oscillators.
            if (controls.mixA != 0) oa = ftanh(MIX_OTA_K * oa) / MIX_OTA_K;
            if (controls.mixB != 0) ob = ftanh(MIX_OTA_K * ob) / MIX_OTA_K;
#else
            oa = ftanh(MIX_OTA_K * oa) / MIX_OTA_K;
            ob = ftanh(MIX_OTA_K * ob) / MIX_OTA_K;
#endif
        }
    }
#ifdef PRO8_SP16
    double x = controls.mixA * oa + controls.mixB * ob;
    // The divider follows A pitch (including glide, bend and poly-mod).
    // It runs even with A muted, so raising Sub never restarts its phase.
    if (controls.subLevel > 0)
        x += controls.subLevel * (1.0 - 4.0 * std::fabs(v.subPhase - 0.5));
    v.subPhase += 0.5 * inc_a;
    if (v.subPhase >= 1) v.subPhase -= 1;
#else
    double x = mixer_gain(P.vol_a) * oa + mixer_gain(P.vol_b) * ob;
#endif
    if (P.noise) {   // band-limited white noise (HW: flat to 4 kHz, -4.5 dB at 16 kHz) -> one-pole at 11 kHz, rms kept
        v.nz = flush_later(v.nz + noise_c * (v.rnd() - v.nz));
#ifdef PRO8_SP16
        x += controls.noiseLevel * v.nz * noise_norm;
#else
        x += NOISE_FULL * v.mc_ndb(P.noise, [](double n) { return p800math::pow(10.0, interp(NOISE_DB, n) / 20.0); }) * v.nz * noise_norm;
#endif
    }
    x += CIRCUIT_NOISE * v.rnd();
    x += VOICE_NOISE * v.rnd();   // VCO/mixer hiss heard while the VCA is open (m_osc_full: ~-83 dB/bin at 2-12 kHz on the open triangle)
    // cutoff
#ifdef PRO8_SP16
    // The calibrated passband floor is 0 dB throughout the cutoff range.
    double oct = controls.fixedFilterOctaves;
    if (!controls.fixedFilterCV) {
        oct = controls.filterEnv * fe * fvel;
        if (controls.keytrack != 0.0) {
            oct += v.keytrackOctaves;
            oct -= v.keytrackCorrection;
        }
        if (controls.filterLfo) oct += 4.5 * lfo_c / 1200.0;
        if (P.bend_target == 2) oct += controls.filterBend;
        oct += controls.filterPressure;
    }
#else
    x *= v.mc_cfl(P.cutoff, [](double c) { return p800math::pow(10.0, interp(CUTOFF_FLOOR_DB, c) / 20.0); });
    double oct = (P.fenv_amt - 32768.0) / 4096.0 * 1.38 * fe * fvel;
    static const double KT[3] = {0.0, 0.47, 0.945};
    oct += KT[std::min<int>(P.keytrk, 2)] * (v.pitch - (24 + 12 * P.kbd_ref)) / 12.0;
    // the VCOs are retuned to A440 (the unit's scale error PITCH_DEV removed); the keytracked filter moves with them so the
    // filter tone keeps its relation to the note's harmonics (self-oscillating patches lock like on the unit, A-59)
    oct -= KT[std::min<int>(P.keytrk, 2)] * interp(PITCH_DEV, v.pitch) / 1200.0;
    if (P.lfo_target & 2) oct += 4.5 * lfo_c / 1200.0;        // measured: filter swing = 4.3x the pitch swing (m_lfo_dest)
    if (P.bend_target == 2) oct += bend * (P.pitch_range / 2048.0) / 12.0 * 0.93;
    oct += 0.047 * pressure * (P.vcf_at / 32768.0);
#endif
    {   // filter CV (knob + env + keytrack + LFO + bend + AT, all from the DAC): S&H RC, then FSLEW (RC 15 ms; big steps pass
        // through the diodes, the output trails the input by the diode drop), then FSUM adds the audio-rate poly-mod
        double cvf = oct;   // the knob part is constant per patch; only the summed modulation needs the RC/slew
        const double ks = filter_step;
        const double kc = cvRate;
        if (!v.cv_ok) { v.cv_f = cvf; v.cv_fs = cvf; }
#ifdef PRO8_SP16
        if (cvf != v.cv_f || v.cv_f != v.cv_fs)
#endif
        {
            v.cv_f += kc * (cvf - v.cv_f);
            double d = v.cv_f - v.cv_fs;
            v.cv_fs += ks * d;
            d = v.cv_f - v.cv_fs;
            if (d > FSLEW_OCT) v.cv_fs = v.cv_f - FSLEW_OCT;
            else if (d < -FSLEW_OCT) v.cv_fs = v.cv_f + FSLEW_OCT;
        }
        oct = v.cv_fs;
        v.cv_ok = true;
    }
    if (P.pm_filt) {
#ifdef PRO8_SP16
        const double depth = controls.polyFilter;
#else
        const double depth = p800math::pow(P.pm_oscb / 65535.0, 1.25);
#endif
        oct += pm_src(P, v.b.ph, db, PMF_DC, PMF_AC, PMF_SQ) * depth;
    }
    // ---- V3320 (grey-box, docs/GREYBOX_PLAN.md): 4 inverting OTA-C poles; resonance OTA fed from OUT4 (92k) against OUT2 (74k)
    // through C1 2.2 uF (QCOMP: the bass rises ~3 dB at the self-oscillation threshold instead of falling); oscillation at
    // 0.402 wc with loop gain 1.35. Mapping layer: wc from the measured peak table (peak = 0.402 wc), loop gain from the
    // resonance knob (linear, fit on m_filter_full), per-voice spreads as measured.
    // knob -> pole frequency as measured (GB_FC_RAW, compression included); the summed CV (env, keytrack, LFO ...) acts in the
    // uncompressed domain: unwarp the knob value, add the octaves, warp back
#ifdef PRO8_SP16
    const auto& coef = v.filter;
    if (coef.oct != oct || coef.knob != controls.cutoff)
        update_filter(v, i, oct);
    const double Gl = coef.gl, H1 = coef.h1, Gq = coef.gq, ain = coef.ain;
    const double G = coef.g, G2 = coef.g2, A = coef.a;
    const double Gh = resonance_hp, Sq = (1 - Gq) * v.s[4];
    const double K = resonanceGain[i] * coef.kSlope;
#else
    double wk = GB_WC_SCALE * cutoff_hz_tab(P.cutoff, GB_FC_RAW);
    double wc;
    if (GB_WARP_F < 1e8) {
        // relative form: the knob value itself is never altered (also above the compression corner), only the modulation bends
        double r = std::min(0.95, p800math::pow(wk / GB_WARP_F, GB_WARP_N));
        double wl0 = wk / p800math::pow(1.0 - r, 1.0 / GB_WARP_N), wl = wl0 * p800math::exp2(oct);
        auto warp = [](double w) { return w / p800math::pow(1.0 + p800math::pow(w / GB_WARP_F, GB_WARP_N), 1.0 / GB_WARP_N); };
        wc = oct == 0.0 ? wk : wk * warp(wl) / warp(wl0);
    } else wc = wk * p800math::exp2(oct);
    if (u_vx > 0) wc *= v.rjf;
    if (u_vint > 0) wc *= v.m_vint(wc, u_vint, [&](double w, double vt) { return p800math::pow(VOICE_CUTOFF[i % NV_HW], vt) * p800math::exp2(vt * VOICE_CSLOPE[i % NV_HW] * p800math::log2(std::max(w, 1.0) / 1000.0)); });   // u_vint 0..1 scales the traits   // per-voice V/oct offset + scale
    wc = std::clamp(wc, GB_WC_MIN, std::min(GB_WC_MAX, 0.42 * sr));
    double gl = v.m_gl(wc, [&](double w) { return p800math::tan(PI * std::min(w + GB_LEAK_HZ, 0.45 * sr) * dt); }), Gl = gl / (1 + gl), H1 = 1 - Gl;
    const double G = Gl * wc / (wc + GB_LEAK_HZ);   // input gain of a leaky pole (DC gain wc/(wc+leak))
    const double ain = wc / (wc + GB_LEAK_HZ);
    const double Gh = resonance_hp;
    double vm = u_vint > 0 ? 1.0 + u_vint * (VOICE_RES_K[i % NV_HW] - 1.0) : 1.0;   // per-voice loop gain (m_voices_sweep)
    double K = v.mc_rk(P.res, [](double r) { return interp(GB_RES_K, r); }) * vm * RES_SCALE * (GB_KSLOPE != 0 ? v.m_ks(wc, [](double w) { return p800math::pow(w / 1000.0, GB_KSLOPE); }) : 1.0);
    double gq = v.m_gq(wc, [&](double w) { return p800math::tan(PI * std::min(GB_RQ * w, 0.42 * sr) * dt); }), Gq = gq / (1 + gq), Sq = (1 - Gq) * v.s[4];
    double G2 = G * G, G4 = G2 * G2;
    double A = G4 - GB_RHF * G2 - (GB_R - GB_RHF) * Gq * G2;
#endif
    double xin = GB_IN_POL * cell(GB_IN_POL * x, GB_IN_VS);                                   // IN1 gain cell (A+B summed here): one-sided cut-off
    double S1 = H1 * v.s[0], S2 = H1 * v.s[1], S3 = H1 * v.s[2], S4 = H1 * v.s[3];
    // fb = OUT4 - [RHF OUT2 + (R - RHF) LP(OUT2)];  OUT2 = G2 u + (G S1 + S2),  OUT4 = G4 u + (G3 S1 + G2 S2 + G S3 + S4)
    double o2c = G * S1 + S2;
    double B = (G * G2 * S1 + G2 * S2 + G * S3 + S4) - GB_RHF * o2c - (GB_R - GB_RHF) * (Gq * o2c + Sq);
    double c1 = 1 - Gh;                                                       // C1 high-pass (fb - its low-pass state)
    double u = 0, fbh = v.sfb;
    for (int it = 0; it < 2; ++it) {   // resonance OTA tanh: secant gain from the previous estimate, refined once
        double z = fbh / GB_RES_VT, ke = K * (std::fabs(z) < 1e-6 ? 1.0 : ftanh(z) / z);
        u = (xin - ke * c1 * (B - v.spost)) / (1 + ke * c1 * A);
        fbh = c1 * (A * u + B - v.spost);
    }
    u = GB_STG_ONE != 0 ? GB_STG_ONE * cell(GB_STG_ONE * u, GB_STG_VS, GB_STG_E) : GB_STG_VS * ftanh(u / GB_STG_VS);   // stage-1 cell input limit
    double y2 = 0, y = u;
#if defined(PRO8_SP16) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
    for (int st = 0; st < 4; ++st) {   // stages 2-4: each V3320 cell has its own input current limit (GB_STG2; 0 = off)
        if (st > 0 && GB_STG2 > 0) y = GB_STG_ONE != 0 ? GB_STG_ONE * cell(GB_STG_ONE * y, GB_STG2, GB_STG_E) : GB_STG2 * ftanh(y / GB_STG2);
        double vv = (ain * y - v.s[st]) * Gl; double o = vv + v.s[st]; v.s[st] = flush_later(o + vv); y = o; if (st == 1) y2 = y; }
    double y2l; { double vv = (y2 - v.s[4]) * Gq; y2l = vv + v.s[4]; v.s[4] = flush_later(y2l + vv); }
    { double fb = y - GB_RHF * y2 - (GB_R - GB_RHF) * y2l;
      double vv = (fb - v.spost) * Gh; double o = vv + v.spost; v.spost = flush_later(o + vv); v.sfb = flush_later(fb - o); }
#ifndef PRO8_SP16
    if (!std::isfinite(y)) { for (auto& s : v.s) s = 0; v.sfb = v.spost = 0; y = 0; }
#endif
    y *= GB_OUT;
    // VCA (+ aftertouch VCA modulation and bend -> volume)
#ifdef PRO8_SP16
    if (controls.hpBlend > 0) {
        const double g = controls.hpG;
        const double high = (y - (controls.hpK + g) * v.hpBand - v.hpLow) * controls.hpNorm;
        const double band = v.hpBand + g * high;
        v.hpBand = band + g * high;
        v.hpLow += 2 * g * band;
        y += controls.hpBlend * (high - y);
    }
    const double avel = v.ampVelocityGain;
#else
    const double curve = p800math::pow(v.vel / 127.0, 1.15);
    double avel = 1.0 - (P.amp_vel / 65535.0) * (1.0 - curve);
#endif
    double vca = ae * avel * steal_gain;
#ifdef PRO8_SP16
    if (controls.vcaModulation) {
        if (controls.vcaPressure) vca *= controls.vcaPressureGain;
        if (controls.bendVolume) vca *= std::clamp(1.0 + bend, 0.0, 2.0);
    }
#else
    if (P.vca_at > 0 && pressure > 0) vca *= 1.0 + (P.vca_at / 65535.0) * (pressure / 127.0);
    if (P.bend_target == 3) vca *= std::clamp(1.0 + bend, 0.0, 2.0);
#endif
    // lfo_target bit 64 ("VCA" in the community docs): no effect on the unit (m_lfo_dest)
    return y * vca;
}

#ifdef PRO8_SP16
// A non-finite filter output makes the voice sum non-finite, so the sum is tested in place of each voice. A voice
// whose filter failed restarts it from rest and adds silence for this sample, as the per-voice test does.
double Engine::silence_failed_filters(const int* active, int count, const double* outputs) {
    double mix = 0;
    for (int k = 0; k < count; ++k) {
        auto& v = V[active[k]];
        if (std::isfinite(outputs[k])) {
            mix += outputs[k];
            continue;
        }
        for (auto& state : v.s) state = 0;
        v.sfb = v.spost = v.hpBand = v.hpLow = 0;
    }
    return std::isfinite(mix) ? mix : 0.0;
}

// Shrinking the pool clears its retired voices, so only the active pool needs flushing.
void Engine::flush_block_states() {
    for (int i = 0; i < pool(); ++i) {
        auto& v = V[i];
        for (double& state : v.s) state = flush_denorm(state);
        v.spost = flush_denorm(v.spost);
        v.sfb = flush_denorm(v.sfb);
        v.mx_a = flush_denorm(v.mx_a);
        v.mx_b = flush_denorm(v.mx_b);
        v.nz = flush_denorm(v.nz);
        v.hpLow = flush_denorm(v.hpLow);
        v.hpBand = flush_denorm(v.hpBand);
    }
    hp_y = flush_denorm(hp_y);
    lp1_x = flush_denorm(lp1_x);
    lp1_y = flush_denorm(lp1_y);
    bq_z1 = flush_denorm(bq_z1);
    bq_z2 = flush_denorm(bq_z2);
}
#endif

void Engine::render(float* out, int n) {
#ifdef PRO8_SP16
    if (controls_dirty) update_controls();
    // Snapshot rates at the same render boundary as knob smoothing and sample-timed edits.
    const double lhz = lfo_sync ? bpm / 60.0 / LFO_BEATS[lfo_div] :
        lfoRate(P.lfo_freq, P.lfo_range, [](double freq, double fast) {
            return fast ? interp(LFO_HZ_FAST, freq, true) : interp(LFO_HZ_SLOW, freq, true);
        });
    const double vhz = vibratoRate(P.vib_speed, [](double speed) { return interp(VIB_HZ, speed, true); });
    const double nc = lfoNoiseRate, nscale = lfoNoiseScale, hpa = outputHighpass;
#else
    // The desktop calibration API can change these constants between render calls.
    update_voice_rates();
    double lhz = P.lfo_range ? interp(LFO_HZ_FAST, P.lfo_freq, true) : interp(LFO_HZ_SLOW, P.lfo_freq, true);
    if (lfo_sync) lhz = bpm / 60.0 / LFO_BEATS[lfo_div];   // tempo-synced LFO: one cycle per division
    double vhz = interp(VIB_HZ, P.vib_speed, true);
    double nc = 1.0 - p800math::exp(-2 * PI * 40.0 * dt), nscale = 0.36 / 0.577 / std::sqrt(nc / (2 - nc));  // noise LFO: sd 0.36, ~40 Hz wide (m_mod_full)
    double hpa = 1.0 / (1.0 + 2 * PI * OUT_HP_HZ * dt);
#endif
    double gain = cal ? OUT_GAIN_CAL : 0.25;
#ifndef PRO8_SP16
    {   // VCO drift: per oscillator OU process, tau DRIFT_TAU, rms DRIFT_C (recordings/drift: 0.2-0.3 c over hours after warm-up)
        double T = 2.0 * n * dt, a = p800math::exp(-T / DRIFT_TAU), b = DRIFT_C * std::sqrt(1 - a * a);
        for (int i = 0, N = std::max(nvoices, pool()); i < N; ++i) { Voice& v = V[i]; v.drift_a = a * v.drift_a + b * gauss(rng); v.drift_b = a * v.drift_b + b * gauss(rng); }
    }
#endif
#ifdef PRO8_SP16
    bool arpStepped = false;
#endif
    auto shared = [&](int s, double& lfo, double& vib) {   // per-sample global modulation (LFO, vibrato, arpeggio, knob glide)
#ifdef PRO8_SP16
        s = control_frame++;
        if ((s & 63) == 0) {
            for (int i = 0; i < pool(); ++i) {
                auto& v = V[i];
                v.drift_a = drift_a_step * v.drift_a + drift_b_step * gauss(rng);
                v.drift_b = drift_a_step * v.drift_b + drift_b_step * gauss(rng);
                update_oscillator_drift(v);
            }
            // Every 64 frames of the running count, so the result does not depend on how the host splits its calls.
            flush_block_states();
        }
#endif
#ifdef PRO8_SP16
        if (movingCount && (s & 15) == 0) {
            size_t remaining = 0;
            for (size_t k = 0; k < movingCount; ++k) {
                auto field = movingFields[k];
                double& x = P.*field;
                const double target = Pt.*field;
                x += knob_step * (target - x);
                if (std::fabs(target - x) > 0.5) movingFields[remaining++] = field;
                else x = target;
            }
            movingCount = remaining;
            update_controls();
        }
#else
        if (glide_p && (s & 15) == 0) {   // knob glide, every 16 samples: one-pole ~10 ms
            const double kg = 1.0 - p800math::exp(-16.0 * dt / 0.010);
            double* tv[64]; int m = 0; bool more = false;
            this->Pt.each_cont([&](double& x) { tv[m++] = &x; }); m = 0;
            P.each_cont([&](double& x) { double t = *tv[m++]; x += kg * (t - x); if (std::fabs(t - x) > 0.5) more = true; else x = t; });
            glide_p = more;
        }
#endif
        double p = lfo_ph;
        switch (P.lfo_shape) {
        case 0: lfo = p < 0.5 ? 1.0 : -1.0; break;
        case 1: lfo = p < 0.5 ? 4 * p - 1 : 3 - 4 * p; break;
        case 2: lfo = lfo_rand; break;
        case 3: lfo = p800math::sin_phase(2 * PI * p); break;
        case 5: lfo = 2 * p - 1; break;
        default: lfo = 0; break;
        }
#ifdef PRO8_SP16
        // The normalized phase crosses one half-cycle at a time at supported rates.
        const bool secondHalf = lfo_ph >= 0.5;
        lfo_ph += lhz * dt; if (lfo_ph >= 1) lfo_ph -= 1;
        if ((lfo_ph >= 0.5) != secondHalf) lfo_rand = uni(rng);
#else
        double half = p800math::floor(lfo_ph * 2);
        lfo_ph += lhz * dt; if (lfo_ph >= 1) lfo_ph -= 1;
        if (p800math::floor(lfo_ph * 2) != half) lfo_rand = uni(rng);
#endif
#if defined(PRO8_SP16) && defined(__arm__) && defined(__ARM_NEON) && defined(__GLIBCXX__)
        lfo_noise += nc * (rng.bipolar() * nscale - lfo_noise);
#else
        lfo_noise += nc * (uni(rng) * nscale - lfo_noise);
#endif
#ifdef PRO8_SP16
        vib = 0.0;
        if (controls.vibratoDepth != 0.0) {
            const double wave = vib_ph < 0.5 ? 4 * vib_ph - 1 : 3 - 4 * vib_ph;
            vib = wave * 700.0 * controls.vibratoDepth * (P.mw_target == 1 ? wheel : 1.0);
        }
        vib_ph += vhz * dt;
        if (vib_ph >= 1) vib_ph -= 1;
#else
        double vt = vib_ph < 0.5 ? 4 * vib_ph - 1 : 3 - 4 * vib_ph; vib_ph += vhz * dt; if (vib_ph >= 1) vib_ph -= 1;
        vib = vt * 700.0 * (P.vib_amt / 65535.0) * (P.mw_target == 1 ? wheel : 1.0);   // measured 1400 c p-p at max
#endif
        if (arp_mode && !arp_held.empty()) {
            arp_t += dt; double L = arp_step_len();
            if (arp_off_t >= 0 && arp_t >= arp_off_t && arp_note >= 0) {   // gate: the step's note ends at arp_gate of the step
                int k = arp_note; arp_note = -1; arp_off_t = -1;
                for (auto& v : V) if (v.gate && (v.note == k || v.pend_note == k)) { v.gate = false; v.pend_note = -1; v.envelopes.aenv.gate_off(); v.envelopes.fenv.gate_off(); }
            }
            if (arp_t >= L) {
                arp_t -= L;
                arp_step();
                arp_off_t = arp_gate * arp_step_len();
#ifdef PRO8_SP16
                arpStepped = true;
#endif
            }
        }
        lfo_pw_sm += pw_cv_c * ((P.lfo_shape == 4 ? lfo_noise : lfo) - lfo_pw_sm);   // PW CV is shared and smoothed on the unit
    };
    auto output = [&](int s, double mix) {   // DC block, output filters, 2x decimation
#ifndef PRO8_SP16
        if (!std::isfinite(mix)) mix = 0;
#endif
        double y = flush_later(hpa * (hp_y + mix - hp_x)); hp_x = mix; hp_y = y;
        { double o = flush_later(lp1_b * y + lp1_b * lp1_x - lp1_a * lp1_y); lp1_x = y; lp1_y = o; y = o; }
        { double o = bq_b0 * y + bq_z1; bq_z1 = flush_later(bq_b1 * y - bq_a1 * o + bq_z2); bq_z2 = flush_later(bq_b2 * y - bq_a2 * o); y = o; }
        if (!std::isfinite(y)) { hp_x = hp_y = lp1_x = lp1_y = bq_z1 = bq_z2 = 0; y = 0; }
#ifdef PRO8_SP16
        out[s] = static_cast<float>(y * gain);
#else
        dec_buf[dec_pos] = y;
        if (++dec_pos == DEC_HISTORY) dec_pos = 0;
        if (s & 1) {
            double acc = 0; int j = dec_pos;
            for (int k = 0; k < DEC_TAPS; ++k) { acc += dec_h[k] * dec_buf[j]; j = (j + 1) % DEC_TAPS; }
            const double val = acc * gain;
            out[s >> 1] = std::isfinite(val) ? (float)val : 0.0f;
        }
#endif
    };
#ifdef PRO8_SP16
    const int N = pool(), S = n;
#else
    const int N = std::max(nvoices, pool()), S = 2 * n;
#endif
    int act[NV], na = 0;
    const bool arpCanTrigger = arp_mode && !arp_held.empty();
#ifdef PRO8_SP16
    constexpr bool keepSilentArpVoices = false; // Rescan at each arpeggiator step below.
#else
    const bool keepSilentArpVoices = arpCanTrigger;
#endif
    const auto collectVoices = [&] {
        na = 0;
        for (int i = 0; i < NV; ++i) {
            auto& v = V[i];
            // Voices above a lowered polyphony keep sounding until their release ends.
            const bool inPool = i < N && (i >= NV_HW || (mask >> i & 1));
            const bool ringingOut = i >= N && (v.gate || v.envelopes.aenv.st != Env::Idle || v.steal > 0);
            if (!inPool && !ringingOut) continue;
            if (!keepSilentArpVoices && v.audio_idle()) {
                if (v.envelopes.fenv.st == Env::Idle) continue;
#ifdef PRO8_SP16
                if (!arpCanTrigger && !movingCount && v.envelopes.fenv.st == Env::Release) {
                    // The silent voice can finish its filter release up to the next event.
                    for (int s = 0; s < S && v.envelopes.fenv.st == Env::Release; ++s)
                        v.envelopes.fenv.tick(controls.filterRates);
                    continue;
                }
#endif
            }
            act[na++] = i;
        }
    };
    collectVoices();
#ifndef PRO8_SP16
    bool serial = glide_p || (arp_mode && !arp_held.empty());
    int busy = 0; for (int k = 0; k < na; ++k) { const Voice& v = V[act[k]]; if (v.steal > 0) serial = true; if (v.gate || v.envelopes.aenv.st != Env::Idle) ++busy; }
    if (nthreads < 0) nthreads = std::max(0, std::min(3, (int)std::thread::hardware_concurrency() - 1));
    if (serial || nthreads == 0 || busy < 12) {
#else
    {
        // A gated voice with settled pitch can render its envelopes ahead until
        // the next event. Voices with identical histories share one stream.
        constexpr int batchSize = 8;
        EnvelopeLevels envelope[NV][batchSize];
        int source[NV], streamCount = 0;
        const EnvelopeLevels* levels[NV]{};
        int sourceVoice[NV];
        // Batch envelopes on the Cortex-A9. Native preview builds use the scalar voice path.
#if defined(__arm__)
        for (int k = 0; k < na; ++k) {
            const auto& v = V[act[k]];
            if (arpCanTrigger || n == 1 || !v.gate || v.steal > 0 ||
                v.pitch != v.pitch_target || v.cachedPitch != v.pitch) continue;
            int index = 0;
            while (index < streamCount && !v.envelopes.matches(V[source[index]].envelopes))
                ++index;
            if (index == streamCount) source[streamCount++] = act[k];
            levels[k] = envelope[index];
            sourceVoice[k] = source[index];
        }
#endif
        const bool envelopeMoving = movingCount && (P.ae_a != Pt.ae_a || P.ae_d != Pt.ae_d ||
            P.ae_s != Pt.ae_s || P.ae_r != Pt.ae_r || P.fe_a != Pt.fe_a || P.fe_d != Pt.fe_d ||
            P.fe_s != Pt.fe_s || P.fe_r != Pt.fe_r);
        int offset = 0, count = 0;
#endif
        for (int s = 0; s < S; ++s) {
            double lfo, vib; shared(s, lfo, vib);
            double mix = 0;
#ifdef PRO8_SP16
            const double lfoCents = controls.pitchLfoA || controls.pitchLfoB || controls.filterLfo
                ? controls.lfoCents * (P.lfo_shape == 4 ? lfo_noise : lfo) : 0.0;
            if (arpStepped) {
                collectVoices();
                arpStepped = false;
            }
            if (streamCount && offset == count) {
                offset = 0;
                count = std::min(S - s, batchSize);
                // The control smoother advances before the first sample of each 16-sample interval.
                if (envelopeMoving) count = std::min(count, 16 - static_cast<int>((control_frame - 1) & 15));
                for (int i = 0; i < streamCount; ++i)
                    render_gated_envelopes(V[source[i]].envelopes, envelope[i], count);
            }
            double voiceOutput[NV];
            for (int k = 0; k < na; ++k) {
                auto& v = V[act[k]];
                double y;
                if (levels[k]) {
                    v.t_on += dt;
                    y = synthesize_voice(v, act[k], lfoCents, vib, lfo_pw_sm, levels[k][offset], 1.0);
                } else {
                    y = tick_voice(v, act[k], lfoCents, vib, lfo_pw_sm);
                }
                voiceOutput[k] = y;
                mix += y;
            }
            if (!std::isfinite(mix)) mix = silence_failed_filters(act, na, voiceOutput);
            ++offset;
#else
            for (int k = 0; k < na; ++k) mix += tick_voice(V[act[k]], act[k], lfo, lfo_noise, vib, lfo_pw_sm);
#endif
            output(s, mix);
        }
#ifdef PRO8_SP16
        for (int k = 0; k < na; ++k) {
            if (levels[k] && sourceVoice[k] != act[k])
                V[act[k]].envelopes = V[sourceVoice[k]].envelopes;
        }
#else
        return;
#endif
    }
#ifndef PRO8_SP16
    if ((int)sh_lfo.size() < S) { sh_lfo.resize(S); sh_ln.resize(S); sh_vib.resize(S); sh_pw.resize(S); }
    if ((int)vbuf.size() < NV * S) vbuf.resize(NV * S);
    for (int s = 0; s < S; ++s) { double lfo, vib; shared(s, lfo, vib); sh_lfo[s] = lfo; sh_ln[s] = lfo_noise; sh_vib[s] = vib; sh_pw[s] = lfo_pw_sm; }
    if (!pool_) pool_ = new Pool(nthreads);
    const int nw = pool_->nw + 1;
    pool_->run([&](int w) {
        for (int k = w; k < na; k += nw) { double* b = &vbuf[(size_t)k * S]; Voice& v = V[act[k]];
            for (int s = 0; s < S; ++s) b[s] = tick_voice(v, act[k], sh_lfo[s], sh_ln[s], sh_vib[s], sh_pw[s]); }
    });
    for (int s = 0; s < S; ++s) { double mix = 0; for (int k = 0; k < na; ++k) mix += vbuf[(size_t)k * S + s]; output(s, mix); }
#endif
}

}  // namespace p800

#ifndef PRO8_SP16
extern "C" {
void* p800_create(double sr) { return new p800::Engine(sr); }
void p800_destroy(void* e) { delete (p800::Engine*)e; }
int p800_set_patch(void* e, const uint8_t* d, int n) { p800::Patch p; if (!p.parse(d, n)) return 0; ((p800::Engine*)e)->set_patch(p); return 1; }
int p800_set_patch_smooth(void* e, const uint8_t* d, int n) { p800::Patch p; if (!p.parse(d, n)) return 0; ((p800::Engine*)e)->set_patch(p, true); return 1; }
void p800_set_mask(void* e, int m) { ((p800::Engine*)e)->set_voice_mask((uint8_t)m); }
void p800_set_voices(void* e, int n) { ((p800::Engine*)e)->set_voices(n); }
void p800_set_unison_voices(void* e, int n) { ((p800::Engine*)e)->set_unison_voices(n); }
void p800_set_poly_unison(void* e, int on) { ((p800::Engine*)e)->set_poly_unison(on != 0); }
void p800_set_mono(void* e, int on) { ((p800::Engine*)e)->set_mono(on != 0); }
void p800_midi(void* e, int st, int d1, int d2) { ((p800::Engine*)e)->midi((uint8_t)st, (uint8_t)d1, (uint8_t)d2); }
void p800_render(void* e, float* out, int n) { ((p800::Engine*)e)->render(out, n); }
void p800_set_tempo(void* e, double bpm) { ((p800::Engine*)e)->set_tempo(bpm); }
void p800_set_arp(void* e, int mode, int oct, int div) { ((p800::Engine*)e)->set_arp(mode, oct, div); }
void p800_set_lfo_sync(void* e, int on, int div) { ((p800::Engine*)e)->set_lfo_sync(on != 0, div); }
void p800_set_seed(void* e, unsigned s) { ((p800::Engine*)e)->set_seed(s); }
void p800_set_threads(void* e, int n) { ((p800::Engine*)e)->set_threads(n); }
// calibration constants (tools/cmp_*.py); returns 0 for an unknown name
int p800_set_cal(const char* name, double v) {
    using namespace p800;
    static const struct { const char* n; double* p; } T[] = {{"PMF_DC", &PMF_DC}, {"PMF_AC", &PMF_AC}, {"PMF_SQ", &PMF_SQ}, {"PMA_DC", &PMA_DC}, {"PMA_AC", &PMA_AC}, {"PMA_SQ", &PMA_SQ}, {"TRI_SKEW", &TRI_SKEW}, {"VINTAGE", &VINTAGE}, {"VINTAGE_X", &VINTAGE_X}, {"TUNE_C", &TUNE_C}, {"RES_SCALE", &RES_SCALE}, {"FENV_T", &FENV_T}, {"EXP_FALL_TAU", &EXP_FALL_TAU}, {"EXP_FALL_UNDER", &EXP_FALL_UNDER}, {"PW_CV_HZ", &PW_CV_HZ}, {"PM_TRI", &PM_TRI}, {"VCA_RING_F", &VCA_RING_F}, {"VCA_RING_Q", &VCA_RING_Q}, {"VCA_RING_K", &VCA_RING_K}, {"FREE_OFFSET", &FREE_OFFSET}, {"VOICE_NOISE", &VOICE_NOISE}, {"OSC_HF_FC", &OSC_HF_FC}, {"OSC_HF_SLOPE", &OSC_HF_SLOPE}, {"TRI_DLY", &TRI_DLY}, {"SQR_DLY", &SQR_DLY}, {"EDGE_DLY", &EDGE_DLY}, {"A_DETUNE", &A_DETUNE}, {"CIRCUIT_NOISE", &CIRCUIT_NOISE}, {"SYNC_DELTA", &SYNC_DELTA}, {"SYNC_TIME", &SYNC_TIME}, {"SYNC_TAU", &SYNC_TAU}, {"PW_MONO", &PW_MONO}, {"EXP_ATT_TAU", &EXP_ATT_TAU}, {"EXP_ATT_TARGET", &EXP_ATT_TARGET}, {"OUT_LP_HZ", &OUT_LP_HZ}, {"OUT_LP2_HZ", &OUT_LP2_HZ}, {"OUT_LP2_Q", &OUT_LP2_Q}, {"NOISE_LP_HZ", &NOISE_LP_HZ}, {"CV_RC_HZ", &CV_RC_HZ}, {"FSLEW_TAU", &FSLEW_TAU}, {"FSLEW_OCT", &FSLEW_OCT}, {"GB_WARP_F", &GB_WARP_F}, {"GB_WARP_N", &GB_WARP_N}, {"GB_WC_MAX", &GB_WC_MAX}, {"MIX_HP_HZ", &MIX_HP_HZ}, {"MIX_OTA_K", &MIX_OTA_K}, {"DRIFT_TAU", &DRIFT_TAU}, {"DRIFT_C", &DRIFT_C}, {"ASLEW_TAU", &ASLEW_TAU}, {"ASLEW_V", &ASLEW_V}, {"GB_KNOB0", &GB_KNOB0}, {"AMP_ATT_START", &AMP_ATT_START}, {"OSC_SPREAD", &OSC_SPREAD}, {"GB_R", &GB_R}, {"GB_RHF", &GB_RHF}, {"GB_RQ", &GB_RQ}, {"GB_C1_HZ", &GB_C1_HZ}, {"GB_WC_SCALE", &GB_WC_SCALE}, {"GB_RES_VT", &GB_RES_VT}, {"GB_LEAK_HZ", &GB_LEAK_HZ}, {"GB_KSLOPE", &GB_KSLOPE}, {"GB_IN_VS", &GB_IN_VS}, {"GB_IN_POL", &GB_IN_POL}, {"GB_CELL_E", &GB_CELL_E}, {"GB_STG_VS", &GB_STG_VS}, {"GB_STG2", &GB_STG2}, {"GB_STG_ONE", &GB_STG_ONE}, {"GB_STG_E", &GB_STG_E}, {"GB_OUT", &GB_OUT}};
    for (auto& t : T) if (std::string(t.n) == name) { *t.p = v; return 1; }
    return 0;
}
}
#endif
