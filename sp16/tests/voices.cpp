// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_engine.h"

#include <array>
#include <cmath>
#include <cstdio>

using namespace p800;
static_assert(NV == 4);

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

static double energy(Engine& synth, int blocks) {
    std::array<float, 64> samples;
    double sum = 0;
    for (int i = 0; i < blocks; ++i) {
        synth.render(samples.data(), samples.size());
        for (float sample : samples) sum += sample * sample;
    }
    return sum;
}

int main() {
    Engine synth(44100);
    CHECK(synth.pool() == 1);
    synth.set_voices(99);
    CHECK(synth.pool() == 4);
    for (int n = 4; n >= 1; --n) {
        synth.set_voices(n);
        CHECK(synth.pool() == n);
        CHECK(!synth.sounding());
        for (int k = 0; k < n; ++k) synth.note_on(48 + k, 98);
        CHECK(energy(synth, 24) > 0);
        for (int k = 0; k < n; ++k) CHECK(synth.sounding(48 + k));
        synth.note_on(74, 110);
        CHECK(energy(synth, 8) > 0);
        CHECK(synth.sounding(74));
        int sounding = 0;
        for (int key = 0; key < 128; ++key) sounding += synth.sounding(key);
        CHECK(sounding == n);
    }
    synth.set_voices(0);
    CHECK(synth.pool() == 1);
    for (auto mode : {Priority::Last, Priority::Low, Priority::High}) {
        synth.reset_runtime();
        synth.set_priority(mode, false);
        synth.note_on(60, 96);
        synth.note_on(55, 96);
        synth.note_on(69, 96);
        synth.note_on(62, 96);
        const int key = mode == Priority::Low ? 55 : mode == Priority::High ? 69 : 62;
        CHECK(synth.sounding(key));
        synth.midi(0xb0, 64, 127);
        synth.note_off(key);
        CHECK(synth.sounding(key));
        synth.midi(0xb0, 64, 0);
        CHECK(synth.sounding(key == 55 ? 60 : key == 69 ? 62 : 69));
        synth.choke(-1);
        CHECK(!synth.sounding());
    }

    Patch p;
    p.ae_d = 16000;
    p.ae_s = 0;
    p.ae_speed = 0;
    for (bool retrigger : {false, true}) {
        synth.reset_runtime();
        synth.set_priority(Priority::Last, retrigger);
        synth.set_patch(p);
        synth.note_on(60, 100);
        CHECK(energy(synth, 400) > 0);
        synth.note_on(72, 100);
        CHECK((energy(synth, 16) > 1e-4) == retrigger);
        synth.note_off(72);
        CHECK(synth.sounding(60));
    }

    // A unison patch must still honour the one-voice selector. With four
    // available, two stacks of two share the pool and steal as pairs.
    p = Patch{};
    p.unison = 1;
    synth.reset_runtime();
    synth.set_patch(p);
    synth.set_priority(Priority::Last, false);
    synth.set_unison_voices(8);
    synth.note_on(60, 98);
    synth.note_on(67, 98);
    CHECK(!synth.sounding(60) && synth.sounding(67));
    synth.note_off(67);
    CHECK(synth.sounding(60));
    synth.set_voices(4);
    synth.set_poly_unison(true);
    synth.set_unison_voices(2);
    synth.note_on(48, 96);
    synth.note_on(55, 96);
    CHECK(energy(synth, 32) > 0);
    CHECK(synth.sounding(48) && synth.sounding(55));
    synth.note_on(64, 96);
    CHECK(energy(synth, 8) > 0);
    CHECK(!synth.sounding(48) && synth.sounding(55) && synth.sounding(64));
    synth.set_voices(1);
    CHECK(!synth.sounding());
    synth.set_poly_unison(false);

    // Isolate the divider. A4 gives a 220 Hz fundamental with both mixer
    // levels zero. A high-pass sweep must then remove most of that energy.
    p = Patch{};
    p.vol_a = p.vol_b = 0;
    p.sub = 50000;
    synth.set_character(0, 0, 0);
    synth.set_master_tune(0);
    for (int rate : {22050, 44100, 48000, 96000}) {
        synth.reset_runtime();
        synth.set_sample_rate(rate);
        p.hp_cutoff = p.hp_res = 0;
        synth.set_patch(p);
        synth.note_on(69, 100);
        energy(synth, 128);
        std::array<float, 64> audio;
        int crossings = 0;
        bool armed = false;
        const int blocks = rate / 128;
        for (int block = 0; block < blocks; ++block) {
            synth.render(audio.data(), audio.size());
            for (float sample : audio) {
                if (sample < -0.001f) armed = true;
                if (sample > 0.001f && armed) { ++crossings; armed = false; }
            }
        }
        CHECK(std::abs(crossings - 110) <= 2);
        const auto low = energy(synth, 64);
        p.hp_cutoff = 55000;
        synth.set_patch(p, true);
        energy(synth, 256);
        CHECK(energy(synth, 64) < low * 0.01);
        p.hp_res = p.hp_cutoff = 65535;
        synth.set_patch(p, true);
        CHECK(std::isfinite(energy(synth, 256)));
    }
}
