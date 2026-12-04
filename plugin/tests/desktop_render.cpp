// SPDX-License-Identifier: GPL-3.0-or-later
// Render deterministic desktop audio for a sample-by-sample comparison between revisions.
#include "p800_engine.h"
#include "p800_fx.h"
#include "basic_patch.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>

namespace {

p800::Patch basicPatch() {
    p800::Patch patch;
    patch.parse(PRO8_BASIC_PATCH, sizeof PRO8_BASIC_PATCH);
    return patch;
}

// Renders blocks of engine and effects output. The event callback runs before each block.
bool play(std::FILE* output, p800::Engine& engine, p800fx::FX& fx, int blocks, int frames,
          const std::function<void(int)>& events) {
    std::array<float, 256> mono{}, left{}, right{};
    for (int block = 0; block < blocks; ++block) {
        events(block);
        engine.render(mono.data(), frames);
        fx.process(mono.data(), left.data(), right.data(), frames);
        if (std::fwrite(left.data(), sizeof(float), frames, output) != size_t(frames) ||
            std::fwrite(right.data(), sizeof(float), frames, output) != size_t(frames)) return false;
    }
    return true;
}

// Many voices, knob glides, sync and all three effects switched on and off.
bool multivoice(std::FILE* output) {
    for (int voices : {8, 16, 32, 64}) {
        p800::Engine engine(44100);
        p800fx::FX fx(44100);
        auto patch = basicPatch();
        patch.cutoff = 26000;
        patch.bend_target = 2;
        engine.set_patch(patch);
        engine.set_voices(voices);
        engine.set_threads(voices > 8 ? 2 : 0);
        engine.set_character(0.8, 0.3, 1.4);
        for (int i = 0; i < voices; ++i) engine.note_on(28 + i, 48 + i);
        const bool ok = play(output, engine, fx, 420, 64, [&](int block) {
            if (block == 40) engine.midi(0xe0, 127, 127);
            if (block == 83) engine.midi(0xe0, 0, 64);
            if (block == 103 || block == 207) {
                patch.cutoff = block == 103 ? 45000 : 21000;
                patch.tri_a = 1; patch.saw_b = 1; patch.sync = 1;
                engine.set_patch(patch, true);
                for (int index : {0, 5, 13}) fx.set(index, 65535);
                fx.set(14, 43692); fx.set(19, 23000);
            }
            if (block == 270) {
                for (int i = 0; i < voices; ++i) engine.note_off(28 + i);
                for (int index : {0, 5, 13}) fx.set(index, 0);
            }
            if (block == 345) { engine.note_on(60, 89); fx.set(13, 65535); }
        });
        if (!ok) return false;
    }
    return true;
}

// Arpeggiator with the sustain pedal, repeated keys and new velocities, then polyphony lowered while voices ring.
bool arpeggiator(std::FILE* output) {
    p800::Engine engine(44100);
    p800fx::FX fx(44100);
    auto patch = basicPatch();
    patch.ae_r = 30000; patch.fe_r = 42000; patch.amp_vel = 52000; patch.filt_vel = 40000;
    engine.set_patch(patch);
    engine.set_threads(0);
    engine.set_tempo(150);
    engine.set_arp(3, 2, 6);
    return play(output, engine, fx, 700, 64, [&](int block) {
        if (block == 2) { engine.note_on(60, 70); engine.note_on(64, 90); engine.note_on(67, 110); }
        if (block == 60) engine.midi(0xb0, 64, 127);
        if (block == 80) { engine.note_off(60); engine.note_off(64); }
        if (block == 95) engine.note_on(64, 30);
        if (block == 110) engine.note_on(67, 127);
        if (block == 140) engine.note_off(67);
        if (block == 150) engine.note_off(64);
        if (block == 200) engine.midi(0xb0, 64, 0);
        if (block == 260) { engine.note_on(48, 100); engine.note_on(55, 100); }
        if (block == 300) engine.set_arp(0, 1, 6);
        if (block == 330) { engine.note_off(48); engine.note_off(55); }
        if (block == 360) { engine.set_voices(16); for (int k = 0; k < 16; ++k) engine.note_on(40 + 2 * k, 90); }
        if (block == 420) { for (int k = 0; k < 16; ++k) engine.note_off(40 + 2 * k); engine.set_voices(8); }
        if (block == 520) engine.midi(0xb0, 123, 0);
    });
}

// Poly unison stealing, aftertouch to the VCA and bend to volume.
bool expression(std::FILE* output) {
    p800::Engine engine(44100);
    p800fx::FX fx(44100);
    auto patch = basicPatch();
    patch.unison = 1; patch.detune = 9000; patch.vca_at = 45000; patch.bend_target = 3;
    for (auto& interval : patch.unison_pattern) interval = 0;
    patch.unison_pattern[0] = 7; patch.unison_pattern[1] = 12;
    engine.set_patch(patch);
    engine.set_threads(0);
    engine.set_unison_voices(4);
    engine.set_poly_unison(true);
    return play(output, engine, fx, 520, 64, [&](int block) {
        if (block == 1) { engine.note_on(48, 100); engine.note_on(52, 80); }
        if (block == 40) engine.note_on(55, 120);                  // steals a stack
        if (block == 70) engine.note_on(59, 60);
        if (block == 90) engine.midi(0xd0, 100, 0);
        if (block == 120) engine.midi(0xe0, 0, 0);
        if (block == 150) engine.midi(0xe0, 127, 127);
        if (block == 180) { engine.midi(0xe0, 0, 64); engine.midi(0xd0, 0, 0); }
        if (block == 210) { engine.note_off(48); engine.note_off(52); engine.note_on(48, 90); }
        if (block == 230) { engine.set_unison_voices(2); for (int key = 50; key < 66; key += 2) engine.note_on(key, 100); }
        if (block == 245) { engine.set_unison_voices(3); for (int key : {67, 70, 74}) engine.note_on(key, 110); }   // stolen voices change slot
        if (block == 260) { engine.set_poly_unison(false); engine.note_on(60, 100); engine.note_on(64, 100); }
        if (block == 300) engine.note_off(64);
        if (block == 340) engine.midi(0xb0, 64, 127);
        if (block == 360) engine.note_off(60);
        if (block == 400) engine.midi(0xb0, 64, 0);
    });
}

// Effect types switched while sounding, size and pre-delay moves, tempo changes, shimmer and a reset.
bool effects(std::FILE* output, double rate) {
    p800::Engine engine(rate);
    p800fx::FX fx(rate);
    auto patch = basicPatch();
    patch.ae_r = 20000;
    engine.set_patch(patch);
    engine.set_threads(0);
    fx.set_tempo(132);
    for (int index : {0, 5, 13}) fx.set(index, 65535);
    return play(output, engine, fx, 900, 128, [&](int block) {
        if (block % 60 == 1) engine.note_on(45 + block % 24, 100);
        if (block % 60 == 20) engine.note_off(45 + (block - 19) % 24);
        if (block == 80) fx.set(6, 43692);                          // delay: ping-pong
        if (block == 140) { fx.set(6, 21846); fx.set(7, 0); fx.set(8, 41000); }   // BBD, free time
        if (block == 170) fx.set(11, 9000);
        if (block == 200) fx.set(14, 0);                            // reverb: plate
        if (block == 230) { fx.set(15, 64000); fx.set(16, 40000); }
        if (block == 260) { fx.set(14, 43692); fx.set(19, 50000); } // cloud with shimmer
        if (block == 300) fx.set(19, 0);
        if (block == 330) { fx.set(1, 43692); fx.set(2, 60000); fx.set(3, 9000); }
        if (block == 360) fx.set(0, 0);
        if (block == 380) fx.set(0, 65535);
        if (block == 420) { fx.set(7, 65535); fx.set_tempo(87); }
        if (block == 450) fx.set(5, 0);
        if (block == 470) { fx.set(6, 0); fx.set(5, 65535); }
        if (block == 520) { fx.set(16, 0); fx.set(15, 2000); }
        if (block == 600) { engine.reset(); fx.reset(); }
        if (block == 640) { for (int index : {0, 5, 13}) fx.set(index, 0); }
        if (block == 700) { fx.set(13, 65535); fx.set(14, 21846); }
        if (block == 760) fx.set_tempo(400);
    });
}

// A chord without effects, then through all three, each followed by silence while the tails decay below the denormal
// range.
bool tails(std::FILE* output) {
    p800::Engine engine(44100);
    p800fx::FX fx(44100);
    auto patch = basicPatch();
    patch.ae_r = 12000;
    engine.set_patch(patch);
    engine.set_threads(0);
    // dry first: the engine's own output filters decay alone
    if (!play(output, engine, fx, 1040, 256, [&](int block) {
        if (block == 0) for (int key : {45, 52, 57, 61}) engine.note_on(key, 110);
        if (block == 20) for (int key : {45, 52, 57, 61}) engine.note_off(key);
    })) return false;
    for (int index : {0, 5, 13}) fx.set(index, 65535);
    fx.set(15, 0); fx.set(10, 20000);
    return play(output, engine, fx, 5168, 256, [&](int block) {
        if (block == 0) for (int key : {45, 52, 57, 61}) engine.note_on(key, 110);
        if (block == 20) for (int key : {45, 52, 57, 61}) engine.note_off(key);
    });
}

// Reverb left alone until its size and pre-delay glides settle, then reset, then a short burst. A settled glide can
// stop one rounding step short of its target, which the reset then moves onto the target.
bool settledReset(std::FILE* output) {
    std::array<float, 64> in{}, left{}, right{};
    uint32_t seed = 1;
    for (double rate : {32000.0, 44100.0, 96000.0})
    for (int type : {0, 21846, 43692})
    for (int size : {9000, 52000}) {
        p800fx::FX fx(rate);
        fx.set(13, 65535); fx.set(14, type); fx.set(15, size); fx.set(16, 20000); fx.set(18, 40000);
        for (int block = 0; block < 1000; ++block) fx.process(in.data(), left.data(), right.data(), 64);
        fx.reset();
        for (int block = 0; block < 100; ++block) {
            for (float& x : in) { seed = seed * 1664525u + 1013904223u; x = block < 10 ? (seed >> 8) / 16777216.0f - 0.5f : 0.f; }
            fx.process(in.data(), left.data(), right.data(), 64);
            if (std::fwrite(left.data(), sizeof(float), 64, output) != 64 ||
                std::fwrite(right.data(), sizeof(float), 64, output) != 64) return false;
        }
        in.fill(0.f);
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    auto* output = std::fopen(argv[1], "wb");
    if (!output) return 1;
    const bool ok = multivoice(output) && arpeggiator(output) && expression(output) &&
                    effects(output, 44100) && effects(output, 32000) && effects(output, 96000) && tails(output) &&
                    settledReset(output);
    return std::fclose(output) == 0 && ok ? 0 : 1;
}
