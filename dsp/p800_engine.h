// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO-800 behavioural DSP engine (portable C++17, no dependencies). Model spec: docs/MODEL.md
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <random>
#include <vector>
#include "p800_patch.h"
#ifdef PRO8_SP16
#include "p800_math.h"
#include "modulation_rng.h"
#endif

namespace p800 {

#ifdef PRO8_SP16
constexpr int NV_HW = 4;
constexpr int NV = NV_HW;
enum class Priority { Last, Low, High };
#else
constexpr int NV_HW = 8;
constexpr int NV = 64;          // Extra desktop voices repeat the measured eight voices' traits.
#endif

constexpr double ATT_START_LV = -0.045;   // = ATT_START in p800_tables.h

struct Env {
    enum Stage { Idle, Attack, Decay, Sustain, Release } st = Idle;
    double lv = 0, start = ATT_START_LV;   // VCA: measured start offset; filter env: 0
    double under = -1;                      // exp fall: target below the end level (<0: global VCA value)
    void gate_on(bool from_zero) { if (from_zero || lv <= 0) lv = start; st = Attack; }
    void gate_off() { if (st != Idle) st = Release; }
    // T* = full-scale segment times (s); exp: exponential segments
    double tick(double dt, double Ta, double Td, double S, double Tr, bool exp);
#ifdef PRO8_SP16
    struct Rates {
        double attack, decay, sustain, release;
        bool exponential;
        double attackTarget, decayTarget, releaseTarget, decayEnd, releaseEnd;
    };
    double tick(const Rates& rates) {
        switch (st) {
        case Idle:
            lv = 0;
            break;
        case Attack:
            if (rates.exponential) lv += (rates.attackTarget - lv) * rates.attack;
            else lv += rates.attack;
            if (lv >= 1.0) { lv = 1.0; st = Decay; }
            break;
        case Decay:
            if (rates.exponential) {
                lv = rates.decayTarget + (lv - rates.decayTarget) * rates.decay;
            } else {
                lv -= rates.decay;
            }
            if (lv <= rates.decayEnd) {
                lv = rates.sustain;
                st = Sustain;
            }
            break;
        case Sustain:
            lv = rates.sustain;
            break;
        case Release:
            if (rates.exponential) {
                lv = rates.releaseTarget + (lv - rates.releaseTarget) * rates.release;
            } else {
                lv -= rates.release;
            }
            if (lv <= rates.releaseEnd) { lv = 0; st = Idle; }
            break;
        }
        return lv;
    }
#endif
};

struct Osc {
    double ph = 0;          // 0..1, saw = 1-2ph (jumps up at wrap), recorded polarity
};

// exact memo: f(x) is recomputed only when x changes (bit-identical results, saves the transcendental calls on steady values)
struct Memo { double in = std::nan(""), out = 0; template <class F> double operator()(double x, F f) { if (x != in) { in = x; out = f(x); } return out; } };
struct Memo2 { double a = std::nan(""), b = 0, out = 0; template <class F> double operator()(double x, double y, F f) { if (x != a || y != b) { a = x; b = y; out = f(x, y); } return out; } };

struct EnvelopeState {
    Env aenv, fenv;
    double vca_sm = 0, cv_amp = 0, cv_as = 0; // VCA control, sample-and-hold and slew
    double rbp = 0, rlp = 0;                  // VCA control ringing
#ifdef PRO8_SP16
    bool matches(const EnvelopeState& other) const;
#endif
};

struct Voice {
    EnvelopeState envelopes;
    int note = -1, vel = 0; bool gate = false; uint32_t age = 0;
#ifdef PRO8_SP16
#if defined(__arm__)
    p800math::OctaveCache octaveA, octaveB;
#endif
    double velocityCurve = 0, velocity = 0, ampVelocityGain = 1, filterVelocityGain = 1;
    double cachedPitch = std::nan(""), pitchCents = 0, oscDeviationA = 0, oscDeviationB = 0, pitchCorrection = 0;
    double keytrackOctaves = 0, keytrackCorrection = 0;
    struct FilterCoefficients {
        double oct = std::nan(""), knob = 0, hz = std::nan("");
        double gl = 0, gq = 0, h1 = 0, ain = 0, g = 0, g2 = 0, a = 0, kSlope = 0;
    } filter;
#endif
    double pitch = 0, pitch_target = 0, glide_rate = 0;   // in semitones (MIDI note units)
    Osc a, b;
    double t_on = 0;                                    // time since note on (mod delay)
#ifdef PRO8_SP16
    double s[5] = {}, sfb = 0, spost = 0;  // four poles and the feedback shelf
#else
    double s[8] = {}, sfb = 0, spost = 0;
#endif
    double steal = 0;                                   // >0: fast fade before a stolen voice restarts
    int pend_note = -1, pend_vel = 0;
    double interval = 0;                                // unison chord interval (semitones)
    int uslot = -1, pend_uslot = -1; double pend_iv = 0; // unison slot (detune fan position), pending slot/interval on steal
    double rja = 0, rjb = 0, rjf = 1;
#ifdef PRO8_SP16
    double subPhase = 0, hpBand = 0, hpLow = 0;
    double vintageA = 0, vintageB = 0;
    struct PitchTargets { double a, b; } staticPitch{};
    static constexpr int uncachedSlot = -2; // -1 is the default unison slot
    int cachedSlot = uncachedSlot;
#endif
    Memo m_inca, m_incb;
    Memo2 m_vint;
#ifndef PRO8_SP16
    Memo m_hfa, m_hfb;
    Memo m_gl, m_gq, m_ks, m_vc;
    Memo2 m_warp;
    Memo mc_ta, mc_td, mc_tr, mc_fta, mc_ftd, mc_ftr, mc_sus, mc_md, mc_lpp, mc_fca, mc_fcb, mc_ndb, mc_cfl, mc_rk, mc_tr0;   // patch-derived (exact memos)
#endif
    uint64_t rs = 1;                                    // own noise generator (xorshift64*): voices share no state -> render on several cores
    double rnd() {
#if defined(PRO8_SP16) && defined(__arm__)
        // Each cross-word shift fits the ARM barrel shifter on a 32-bit XOR.
        auto lo = static_cast<uint32_t>(rs);
        auto hi = static_cast<uint32_t>(rs >> 32);
        lo = (lo ^ (lo >> 12)) ^ (hi << 20);
        hi ^= hi >> 12;
        hi = (hi ^ (hi << 25)) ^ (lo >> 7);
        lo ^= lo << 25;
        lo = (lo ^ (lo >> 27)) ^ (hi << 5);
        hi ^= hi >> 27;
        rs = (uint64_t(hi) << 32) | lo;
#else
        rs ^= rs >> 12; rs ^= rs << 25; rs ^= rs >> 27;
#endif
        const uint64_t product = rs * 2685821657736338717ULL;
#ifdef PRO8_SP16
        // Discard the same eleven low bits before combining the two native words.
        const double value = double(uint32_t(product >> 32)) * 0x1p32 + double(uint32_t(product) & 0xfffff800U);
        return value * 0x1p-63 - 1.0;
#else
        return double(product >> 11) * (2.0 / 9007199254740992.0) - 1.0;
#endif
    }
    double nz = 0;                                      // noise source low-pass state
#ifndef PRO8_SP16
    double hfa = 0, hfb = 0;                            // VCO high-pitch rolloff states
#endif
    double sync_res = 0;                                // decaying remainder of a sync reset jump
    double a_prev = 0;                                  // osc A one-sample delay (band-limited sync reset)
    double cv_a = 0, cv_b = 0, cv_f = 0, cv_fs = 0;     // grey-box CV path: S&H RC (723 Hz) on pitch A/B and filter CV, FSLEW state
    bool cv_ok = false;
    double mx_a = 0, mx_b = 0;
    double drift_a = 0, drift_b = 0;
    bool audio_idle() const {
        return envelopes.aenv.st == Env::Idle && !gate && steal <= 0 &&
               std::fabs(envelopes.rbp) + std::fabs(envelopes.rlp) < 1e-6 && envelopes.cv_as < 1e-6;
    }
#ifndef PRO8_SP16
    double xprev = 0;                                   // filter input of the previous sample (2x oversampling)
    double sync_hold = 0;                               // A held at its start after a sync reset (s)
#endif
};

class Engine {
public:
    explicit Engine(double sr = 48000.0);
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;
    void set_sample_rate(double sr);
    void reset();
    // smooth = a knob move: continuous values glide (~10 ms, like turning a pot), switches change at once; else (program
    // change) everything is instant
    void set_patch(const Patch& p, bool smooth = false) {
#ifdef PRO8_SP16
        Pt = p;
        movingCount = 0;
        if (smooth) {
            Patch next = p; // switches take effect now; keep the current position of moving knobs
            for (auto field : Patch::continuousFields) {
                if (P.*field == p.*field) continue;
                next.*field = P.*field;
                movingFields[movingCount++] = field;
            }
            P = next;
        } else {
            P = p;
        }
        controls_dirty = true;
#else
        if (!smooth) { P = p; Pt = p; glide_p = false; }
        else { Patch keep = P; P = p; double* d[64]; int n = 0; keep.each_cont([&](double& x) { d[n++] = &x; }); n = 0;
               P.each_cont([&](double& x) { x = *d[n++]; }); Pt = p; glide_p = true; }
#endif
        change_arp_mode(arp_ui_mode >= 0 ? arp_ui_mode : p.arp);
    }
    const Patch& patch() const { return P; }
    void set_voice_mask(uint8_t m) { mask = m; }        // Kill Voices (bit = voice enabled, voices 1-8)
    // the three below stop the notes only when the value really changes (the host calls them with every settings update)
#ifdef PRO8_SP16
    bool controls_moving() const { return movingCount != 0; }
    void set_voices(int n);
    void set_priority(Priority priority, bool retrigger) {
        keyPriority = priority;
        keyRetrigger = retrigger;
    }
#else
    void set_voices(int n) { n = std::clamp(n, 1, NV); if (n == nvoices) return; all_notes_off(); nvoices = n; rr = 0; }   // polyphony 8/16/32/64
#endif
    void set_unison_voices(int n) { uni_n = std::clamp(n, 1, NV_HW); }
    void set_poly_unison(bool on) { if (on == poly_uni) return; all_notes_off(); poly_uni = on; }                     // unison stacks per note, playable polyphonically
    void set_mono(bool on) { if (on == mono) return; all_notes_off(); mono = on; mono_held.clear(); }              // MONO: one voice, last-note priority
    int alloc_voice(bool oldest);
    int pool() const {
#ifdef PRO8_SP16
        return nvoices;
#else
        return poly_uni && P.unison ? std::min(NV, std::max(nvoices, uni_n * 8)) : nvoices;
#endif
    }
    bool on(int i) const { return i < pool() && (i >= NV_HW || (mask >> i & 1)); }
    void set_calibrated_output(bool on) { cal = on; }   // level = Scarlett dBFS of the recordings
    void set_seed(uint32_t s) { rng.seed(s); for (int i = 0; i < NV; ++i) V[i].rs = 0x9E3779B97F4A7C15ULL * (uint64_t)(i + 1) ^ s; }
    void set_threads(int n); // worker threads for the voices (0 = all on the calling thread)
    // user settings, per engine (several plugin instances): character amount, extra vintage, oscillator spread, master tune (cents)
    void set_character(double vint, double vint_x, double spread);
    void set_master_tune(double cents) {
#ifdef PRO8_SP16
        if (u_tune != cents) invalidate_pitch_targets();
#endif
        u_tune = cents;
    }
    void midi(uint8_t st, uint8_t d1, uint8_t d2);
    void note_on(int n, int v);
    void note_on_poly(int n, int v);
    void note_off(int n);
    void all_notes_off();
    void render(float* out, int n);                     // mono
#ifdef PRO8_SP16
    void choke(int key);
    void reset_runtime();
    bool sounding(int key = -1) const;
    void set_arp_gate(double gate) { arp_gate = gate; }
    void set_tuning_expression(double semitones) {
        const double cents = semitones * 100;
        if (tuning_expression != cents) invalidate_pitch_targets();
        tuning_expression = cents;
    }
#endif

private:
#if defined(PRO8_SP16) && defined(__arm__) && defined(__ARM_FP) && defined(__GNUC__)
    // Pass per-sample doubles directly in VFP registers between the private
    // voice routines. The host and library entry points keep the unit ABI.
#define P800_VOICE_CALL __attribute__((pcs("aapcs-vfp")))
#else
#define P800_VOICE_CALL
#endif
    double slew_amplitude(EnvelopeState& v) const;
    double ring_amplitude(EnvelopeState& v, double level, bool gate) const;
    double smooth_amplitude(EnvelopeState& v, double level, bool gate) const;
#ifdef PRO8_SP16
    struct EnvelopeLevels { double amp, filter; };
    void render_gated_envelopes(EnvelopeState& envelopes, EnvelopeLevels* output, int count) const;
    EnvelopeLevels tick_envelopes(EnvelopeState& state, bool gate) const;
    P800_VOICE_CALL double tick_voice(Voice& v, int idx, double lfoCents, double vib, double lfo_pw);
    P800_VOICE_CALL double synthesize_voice(Voice& v, int idx, double lfoCents, double vib, double lfo_pw,
                            EnvelopeLevels levels, double steal_gain);
#else
    double tick_voice(Voice& v, int idx, double lfo, double lfo_noise, double vib, double lfo_pw);
    struct Pool; Pool* pool_ = nullptr; int nthreads = -1;   // voice workers (multi-core)
    std::vector<double> sh_lfo, sh_ln, sh_vib, sh_pw, vbuf;   // per-block shared modulation and per-voice output
#endif
    P800_VOICE_CALL double osc_sample(Osc& o, double inc, bool saw, bool tri, bool sqr, double duty, double* wrapFraction = nullptr);
    void start_voice(int i, int note, int vel, double interval, bool from_zero);
    double sr, dt, out_sr = 48000, noise_c = 1, noise_norm = 1, vca_c = 1, pw_cv_c = 1, lfo_pw_sm = 0;
#ifndef PRO8_SP16
    static constexpr int DEC_TAPS = 95;
    double dec_h[DEC_TAPS] = {0};
    static constexpr int DEC_HISTORY = DEC_TAPS;
    double dec_buf[DEC_HISTORY] = {0};
    int dec_pos = 0;
#endif
    double lp1_b = 1, lp1_a = 0, lp1_x = 0, lp1_y = 0, bq_b0 = 1, bq_b1 = 0, bq_b2 = 0, bq_a1 = 0, bq_a2 = 0, bq_z1 = 0, bq_z2 = 0;
    void update_voice_rates();
    double cv_step = 0, amp_step = 0, filter_step = 0, mixer_step = 0, ring_g = 0;
    double resonance_hp = 0, ring_width = 0, ring_divisor = 1;
    Patch P, Pt;                                      // current (gliding) and target patch
#ifndef PRO8_SP16
    bool glide_p = false;
#else
    std::array<Patch::ContinuousField, std::size(Patch::continuousFields)> movingFields{};
    size_t movingCount = 0;
    uint32_t control_frame = 0;
    double lfoNoiseRate = 0, lfoNoiseScale = 0, outputHighpass = 0;
    Memo2 lfoRate;
    Memo vibratoRate;
    double drift_a_step = 0, drift_b_step = 0, knob_step = 0;
    double tuning_expression = 0;
    struct PatchControls {
        std::array<double, 7> ampInputs{}, filterInputs{};
        Env::Rates ampRates, filterRates;
        double filterReleaseTime;
        double subLevel, hpG, hpK, hpNorm, hpBlend;
        double widthA, widthB, pitchA, pitchB, fineB, mixA, mixB, resonance, modDelay;
        double vibratoDepth, pwmAmount, lfoCents, ampVelocity, filterVelocity, filterEnv, cutoff, warp;
        double cutoffKnob = std::nan("");
        double polyEnv, polyPitch, polyFilter, noiseLevel, keytrack, filterBend, filterPressure;
        int keyReference;
        double fixedFilterOctaves;
        bool pitchLfoA, pitchLfoB, pulseLfo, filterLfo, dynamicPitch, fixedFilterCV;
        double vcaPressureGain;
        bool vcaPressure, bendVolume, vcaModulation;
    } controls{};
    struct VoiceCharacter {
        double cutoffScale = 1.0, cutoffSlope = 0.0, resonance = 1.0;
    } character[NV_HW];
    double resonanceGain[NV_HW]{};
    void update_resonance_gain();
    double tuningSpread = 0.0, driftSpread = 1.0;
    Memo2 oscPitchA, oscPitchB, sharedWarp;
    bool controls_dirty = true;
    void update_controls();
    void update_filter_bend();
    void update_velocity(Voice& voice) const;
    void update_keytrack(Voice& voice) const;
    P800_VOICE_CALL void update_filter(Voice& voice, int index, double oct);
    P800_VOICE_CALL Voice::PitchTargets oscillator_targets(const Voice& v, int index, double vibrato, double lfoCents) const;
    void invalidate_pitch_targets() { for (auto& voice : V) voice.cachedSlot = Voice::uncachedSlot; }
    void update_oscillator_drift(Voice& voice) const;
    void flush_block_states();
    double silence_failed_filters(const int* active, int count, const double* outputs);
#endif
#undef P800_VOICE_CALL
    double last_pitch = -1;                          // last note played (glide start for a voice without history)
    Voice V[NV];
    uint8_t mask = 0xFF;
    double u_vint = 0, u_vx = 0, u_spread = 1, u_tune = 0;
#ifdef PRO8_SP16
    Priority keyPriority = Priority::Last;
    bool keyRetrigger = false;
    void play_priority_key(int pressed);
    bool single() const { return nvoices == 1 || (mono && !P.unison); }
    int nvoices = 1;
#else
    bool single() const { return mono && !P.unison; }
    int nvoices = NV_HW;
#endif
    int uni_n = NV_HW;
    bool poly_uni = false, mono = false;
    std::vector<std::pair<int, int>> mono_held;
    bool cal = true;
    int rr = 0; uint32_t clock = 0;
    double lfo_ph = 0, lfo_rand = 0, lfo_noise = 0, vib_ph = 0;
    double bend = 0, wheel = 0, pressure = 0;
    double hp_x = 0, hp_y = 0;
    bool sustain_pedal = false;
    bool keys[128] = {};                             // keys physically down (sustain: released voices of keys that are up)
    void sustain_release();
    std::vector<std::pair<int, int>> uni_held;      // UNISON (not poly): held keys, last-note priority like MONO
    void uni_play(int n, int vel);
    // arpeggiator. Patch byte 149: 1 up, 2 down, 3 up/down, 4 up then down, 5 random, 6 as played (PRO-800 manual + m_arp).
    // User settings (not in the patch, like the OB-6): mode override, 1-3 octaves, clock division of the tempo, gate.
    int arp_mode = 0; std::vector<int> arp_held; int arp_pos = 0, arp_note = -1, arp_vel = 100; double arp_t = 0, arp_off_t = -1;
    int arp_ui_mode = -1, arp_oct = 1, arp_div = 6; double arp_gate = 0.5, bpm = 120.0; long arp_stepno = 0;
    bool lfo_sync = false; int lfo_div = 4;
    void arp_step();
    double arp_step_len() const;
public:
    void set_tempo(double b) { bpm = b < 20 ? 20 : (b > 300 ? 300 : b); }
    void transport_start() { arp_t = 0; arp_pos = 0; arp_stepno = 0; lfo_ph = 0; }   // DAW start: arpeggio and synced LFO from the downbeat
    void set_arp(int mode, int oct, int div) { arp_ui_mode = mode; arp_oct = oct < 1 ? 1 : (oct > 3 ? 3 : oct); arp_div = div < 0 ? 0 : (div > 9 ? 9 : div); change_arp_mode(mode >= 0 ? mode : P.arp); }
    void change_arp_mode(int m);   // arpeggiator on <-> off while playing: no hanging notes, the keys still down carry on
    void set_lfo_sync(bool on, int div) { lfo_sync = on; lfo_div = div < 0 ? 0 : (div > 10 ? 10 : div); }
private:
#ifdef PRO8_SP16
    ModulationRng rng{12345};
#else
    std::mt19937 rng{12345};
#endif
    std::uniform_real_distribution<double> uni{-1.0, 1.0};
    std::normal_distribution<double> gauss{0.0, 1.0};
};

}  // namespace p800

// C API (ctypes / plugin hosts)
extern "C" {
void* p800_create(double sr);
void p800_destroy(void* e);
int p800_set_patch(void* e, const uint8_t* decoded, int n);
void p800_set_tempo(void* e, double bpm);                    // tempo for the arpeggiator / synced LFO (app BPM or DAW host)
void p800_set_arp(void* e, int mode, int oct, int div);     // mode -1 = from the patch, 0 off, 1..6; oct 1-3; div 0..9 (HALF..32nd)
void p800_set_lfo_sync(void* e, int on, int div);          // div 0..10 (4 bars .. 32nd)
int p800_set_patch_smooth(void* e, const uint8_t* decoded, int n);   // knob move: continuous values glide
void p800_set_mask(void* e, int mask);
void p800_set_voices(void* e, int n);
void p800_set_unison_voices(void* e, int n);
void p800_set_poly_unison(void* e, int on);
void p800_set_mono(void* e, int on);
void p800_midi(void* e, int st, int d1, int d2);
void p800_render(void* e, float* out, int n);
void p800_set_seed(void* e, unsigned seed);
void p800_set_threads(void* e, int n);
int p800_set_cal(const char* name, double v);
}
