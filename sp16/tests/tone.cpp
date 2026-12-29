// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_engine.h"

#include <array>
#include <cmath>
#include <cstdio>

using namespace p800;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

struct Measurement {
    double frequency, rms, peak;
};

// Average complete periods after the attack. Interpolate the crossing so
// rounding to a sample doesn't hide a small keyboard tracking error.
static Measurement measure(Engine& engine, const Patch& patch, int note, int rate) {
    engine.reset_runtime();
    engine.set_patch(patch);
    engine.note_on(note, 100);
    std::array<float, 128> block;
    for (int i = 0; i < rate / 256; ++i) engine.render(block.data(), block.size());
    double first = 0, last = 0, energy = 0, peak = 0, previous = block.back();
    int crossings = 0, n = 0;
    for (int i = 0; i < 96; ++i) {
        engine.render(block.data(), block.size());
        for (double x : block) {
            if (x > 0 && previous <= 0) {
                last = n - x / (x - previous);
                if (!crossings++) first = last;
            }
            previous = x;
            energy += x * x;
            peak = std::max(peak, std::fabs(x));
            ++n;
        }
    }
    return {crossings > 1 ? rate * (crossings - 1.0) / (last - first) : 0, std::sqrt(energy / n), peak};
}

// At 3520 Hz a 100 ms window contains exactly 352 cycles. Measure
// the energy left outside the six in-band harmonics, including hiss.
static bool highTriangle(Engine& engine) {
    engine.set_sample_rate(44100);
    engine.reset_runtime();
    Patch p;
    p.saw_a = 0;
    p.tri_a = 1;
    p.vol_a = 49151;
    engine.set_patch(p);
    engine.note_on(105, 100);
    std::array<float, 4410> audio;
    for (int i = 0; i < 5; ++i) engine.render(audio.data(), audio.size());
    double total = 0, harmonic = 0;
    for (double x : audio) total += x * x;
    for (int h = 1; h <= 6; ++h) {
        const double angle = 2 * p800math::pi * 3520 * h / 44100;
        const double c = std::cos(angle), s = std::sin(angle);
        double re = 0, im = 0;
        for (double x : audio) {
            const double next = c * re - s * im + x;
            im = s * re + c * im;
            re = next;
        }
        harmonic += 2 * (re * re + im * im) / audio.size();
    }
    const double residual = (total - harmonic) / total;
    std::printf("High triangle residual %.1f dB\n", 10 * std::log10(residual));
    return total > 0.1 && residual >= 0 && residual < 0.000032; // below -45 dB
}

// At 44 kHz, B at A4 repeats every 100 samples. With A tuned a fifth
// above it, only hard sync should make the mixed signal repeat that fast.
// This also checks that a muted B keeps driving the sync circuit.
static double cycleError(Engine& engine, bool sync) {
    engine.set_sample_rate(44000);
    engine.reset_runtime();
    Patch p;
    p.freqmode_a = 1;
    p.freq_a = 19.0 * 65536 / 24;
    p.sync = sync;
    p.vol_b = 0;
    engine.set_patch(p);
    engine.note_on(69, 100);
    std::array<float, 2000> audio;
    for (int i = 0; i < 8; ++i) engine.render(audio.data(), audio.size());
    double energy = 0, error = 0;
    for (size_t i = 100; i < audio.size(); ++i) {
        const double delta = audio[i] - audio[i - 100];
        error += delta * delta;
        energy += audio[i] * audio[i];
    }
    return energy > 0.01 ? error / energy : -1;
}

// Hold a bass note while a full-depth LFO carries the pulse past one
// end of the width range. Check the quietest 30 ms as well as the peak.
static double pulseFloor(Engine& engine, bool oscillatorB) {
    engine.set_sample_rate(44100);
    engine.reset_runtime();
    Patch p;
    p.saw_a = 0;
    p.sqr_a = !oscillatorB;
    p.sqr_b = oscillatorB;
    p.vol_a = p.vol_b = 49151;
    p.pw_a = 13107;
    p.pw_b = 52428;
    p.lfo_amt = 65535;
    p.lfo_target = 4;
    engine.set_patch(p);
    engine.note_on(45, 102);
    std::array<float, 1323> window;
    engine.render(window.data(), window.size());
    double low = 1e9, high = 0;
    for (int i = 0; i < 40; ++i) {
        engine.render(window.data(), window.size());
        double energy = 0;
        for (double x : window) energy += x * x;
        low = std::min(low, energy);
        high = std::max(high, energy);
    }
    return high > 0.05 ? std::sqrt(low / high) : 0;
}

int main() {
    Engine engine;
    engine.set_character(0, 0, 0);
    CHECK(highTriangle(engine));
    for (bool b : {false, true}) {
        const double floor = pulseFloor(engine, b);
        CHECK(floor > 0.12 && floor < 0.5);
    }
    // Here duty moves faster than phase. The pulse crosses backwards
    // halfway through the sample. Its correction must span both sides.
    Waveform pulse;
    pulse.set(false, false, true);
    double phase = 0.25, carry = 0;
    const double sample = pulse.tick(phase, 0.125, carry, 0.1875, 0.4375);
    CHECK(std::fabs(sample + 0.125 * pulse.pulse) < 1e-12);
    CHECK(std::fabs(carry + 0.25 * pulse.pulse) < 1e-12);
    CHECK(phase == 0.375);
    Waveform blend;
    blend.set(true, false, true);
    CHECK(blend.saw > 0 && blend.pulse < 0);
    CHECK(cycleError(engine, false) > 1);
    const double synced = cycleError(engine, true);
    CHECK(synced >= 0 && synced < 0.0001);
    for (int rate : {22050, 44100, 48000, 96000}) {
        engine.set_sample_rate(rate);
        Patch p;
        p.vol_a = p.vol_b = 0;
        p.cutoff = 0.4 * 65535;
        p.res = 65535;
        for (int tracking : {0, 1, 2}) {
            p.keytrk = tracking;
            const auto root = measure(engine, p, 60, rate);
            const auto upper = measure(engine, p, tracking == 1 ? 84 : 72, rate);
            const double ratio = tracking ? 2 : 1;
            std::printf("%d Hz, track %d: %.3f -> %.3f Hz, peak %.4f\n",
                        rate, tracking, root.frequency, upper.frequency, upper.peak);
            CHECK(root.rms > 0.01 && upper.rms > 0.01);
            CHECK(root.peak < 0.5 && upper.peak < 0.5);
            CHECK(std::abs(root.frequency - 523.251) < 0.5);
            CHECK(std::abs(1200 * std::log2(upper.frequency / (ratio * root.frequency))) < 1);
        }
        p.res = 0;
        CHECK(measure(engine, p, 60, rate).rms < 0.0001);

        for (bool b : {false, true}) {
            p = Patch{};
            p.saw_a = 0;
            p.sqr_a = !b;
            p.sqr_b = b;
            p.vol_a = p.vol_b = 50000;
            CHECK(measure(engine, p, 69, rate).rms > 0.02);
            for (int width : {0, 65535}) {
                p.pw_a = p.pw_b = width;
                CHECK(measure(engine, p, 69, rate).rms < 0.0001);
            }
        }
        p.pw_b = 32768;
        for (int fine : {0, 32768, 65535}) {
            p.fine_b = fine;
            const auto tone = measure(engine, p, 69, rate);
            const double cents = 1200 * std::log2(tone.frequency / 440);
            CHECK(std::abs(cents - (fine == 0 ? -50 : fine == 65535 ? 50 : 0)) < 1);
        }
    }
}
