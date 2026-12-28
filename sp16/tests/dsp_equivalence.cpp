// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_engine.h"
#include "p800_fx.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

static bool check_noise()
{
    p800::ModulationRng modulation(12345);
    for (uint32_t seed : {0u, 1u, 12345u, 0xffffffffu}) {
        std::mt19937 reference(seed);
        modulation.seed(seed);
        for (int i = 0; i < 65539; ++i)
            if (modulation() != reference()) return false;
#if defined(__arm__) && defined(__ARM_NEON) && defined(__GLIBCXX__)
        std::uniform_real_distribution<double> bipolar(-1.0, 1.0);
        for (int i = 0; i < 32768; ++i) {
            if (modulation.bipolar() != bipolar(reference)) return false;
            if (!(i % 13) && modulation() != reference()) return false;
        }
#endif
    }
    for (uint64_t seed : {UINT64_C(0), UINT64_C(1), UINT64_MAX, UINT64_C(0x9e3779b97f4a7c15)}) {
        p800::Voice voice;
        uint64_t state = voice.rs = seed;
        for (int i = 0; i < 8192; ++i) {
            state ^= state >> 12;
            state ^= state << 25;
            state ^= state >> 27;
            const uint64_t product = state * UINT64_C(2685821657736338717);
            const double expected = double(product >> 11) * 0x1p-52 - 1.0;
            if (voice.rnd() != expected || voice.rs != state) return false;
        }
    }
    return true;
}

static bool check_phase()
{
    const auto same = [](double angle) {
        const double expected = p800math::sin(angle);
        const double actual = p800math::sin_phase(angle);
        return std::memcmp(&actual, &expected, sizeof actual) == 0;
    };
    const double inf = std::numeric_limits<double>::infinity();
    for (int quarter = -8; quarter <= 12; ++quarter) {
        const double edge = quarter * (p800math::pi / 2);
        if (!same(std::nextafter(edge, -inf)) || !same(edge) || !same(std::nextafter(edge, inf)))
            return false;
    }
    for (int i = 0; i <= 65536; ++i)
        if (!same(2.5 * p800math::pi * i / 65536)) return false;
    return true;
}

// The reverb gains use exp2(LOG2_TEN * x) in place of pow(10, x).
static bool check_pow10()
{
    for (int i = -200000; i <= 2000; ++i) {
        const double exponent = i * 1.0e-5 + (i % 7) * 1.3e-11;
        const double expected = p800math::pow(10.0, exponent);
        const double actual = p800math::exp2(p800fx::LOG2_TEN * exponent);
        if (std::memcmp(&actual, &expected, sizeof actual) != 0) return false;
    }
    return true;
}

static bool check_render_boundaries()
{
    p800::Engine whole(44100), split(44100);
    const auto play = [](p800::Engine& engine) {
        engine.set_voices(4);
        for (int key : {48, 52, 55, 59, 62, 65, 69, 72}) engine.note_on(key, 100);
    };
    play(whole);
    play(split);
    std::array<float, 257> expected{}, actual{};
    for (int block = 0; block < 24; ++block) {
        if (block == 12) {
            whole.reset_runtime();
            split.reset_runtime();
            play(whole);
            play(split);
        }
        whole.render(expected.data(), expected.size());
        for (int pos = 0; pos < int(actual.size());) {
            const int n = std::min(1 + (pos + block) % 11, int(actual.size()) - pos);
            split.render(actual.data() + pos, n);
            pos += n;
        }
        if (std::memcmp(actual.data(), expected.data(), actual.size() * sizeof(float)) != 0) return false;
        if (std::all_of(expected.begin(), expected.end(), [](float x) { return x == 0; })) return false;
    }
    return true;
}

// After a release the output reaches exact silence without passing through subnormal floats, and the tail is the
// same however the host splits its calls.
static bool check_silent_tail()
{
    p800::Engine whole(44100), split(44100);
    whole.set_voices(4);
    split.set_voices(4);
    constexpr std::array keys{45, 52, 57, 61};
    for (auto* engine : {&whole, &split})
        for (int key : keys) engine->note_on(key, 110);
    std::array<float, 256> expected{}, actual{};
    int silentBlocks = 0;
    for (int block = 0; block < 12000 && silentBlocks < 400; ++block) {
        if (block == 20)
            for (auto* engine : {&whole, &split})
                for (int key : keys) engine->note_off(key);
        whole.render(expected.data(), expected.size());
        for (int pos = 0; pos < int(actual.size());) {
            const int n = std::min(1 + (pos + block) % 13, int(actual.size()) - pos);
            split.render(actual.data() + pos, n);
            pos += n;
        }
        if (std::memcmp(actual.data(), expected.data(), actual.size() * sizeof(float)) != 0) {
            std::fprintf(stderr, "Tail differs across render boundaries in block %d\n", block);
            return false;
        }
        for (float x : expected) {
            if (x != 0 && std::fabs(x) < std::numeric_limits<float>::min()) {
                std::fprintf(stderr, "Subnormal output in block %d\n", block);
                return false;
            }
        }
        silentBlocks = std::all_of(expected.begin(), expected.end(), [](float x) { return x == 0; }) ? silentBlocks + 1 : 0;
    }
    if (silentBlocks < 400) {
        std::fputs("The tail did not reach silence\n", stderr);
        return false;
    }
    return true;
}

// Single-frame calls use the scalar path. Compare every output while voices
// move into and out of a shared envelope and the host changes the patch.
static bool check_polyphonic_envelopes()
{
    p800::Engine block(44100), scalar(44100);
    block.set_voices(4);
    scalar.set_voices(4);
    std::array<float, 193> actual{}, expected{};
    constexpr std::array keys{45, 48, 52, 55, 59, 62, 65, 69};
    for (int span = 0; span < 190; ++span) {
        for (auto* engine : {&block, &scalar}) {
            if (span == 0 || span == 34) {
                if (span == 34) engine->reset_runtime();
                for (int key : keys) engine->note_on(key, 35 + key);
            }
            if (span == 5 || span == 42) {
                auto patch = engine->patch();
                patch.ae_s = 32000; patch.fe_s = 41000;
                patch.fenv_amt = 45000; patch.filt_vel = 25000;
                engine->set_patch(patch, true);
            }
            if (span == 13 || span == 21) {
                engine->note_off(keys[3]);
                if (span == 21) engine->note_on(keys[3], 42);
            }
            if (span == 48) engine->set_voice_mask(0xb6);
            if (span == 51) engine->set_voice_mask(0xff);
            if (span == 54) engine->note_on(74, 113); // steal with the chord held
            if (span == 64) engine->all_notes_off();
            if (span == 90) {
                engine->reset_runtime();
                engine->set_arp(1, 2, 9);
                for (int key : keys) engine->note_on(key, 80);
            }
            if (span >= 66 && span < 74) engine->note_on(keys[span - 66], 90);
        }
        const int frames = 113 + (span * 11) % 81;
        block.render(actual.data(), frames);
        for (int i = 0; i < frames; ++i) scalar.render(&expected[i], 1);
        if (std::memcmp(actual.data(), expected.data(), frames * sizeof(float)) != 0) {
            std::fprintf(stderr, "Envelope mismatch in span %d\n", span);
            return false;
        }
    }
    return true;
}

int main()
{
    if (!check_noise()) { std::fputs("Voice noise sequence changed\n", stderr); return 1; }
    if (!check_phase()) { std::fputs("Modulation phase reduction changed\n", stderr); return 1; }
    if (!check_pow10()) { std::fputs("Reverb gain power of ten changed\n", stderr); return 1; }
    if (!check_polyphonic_envelopes()) return 1;
    if (!check_render_boundaries()) { std::fputs("Voice output differs across render boundaries\n", stderr); return 1; }
    if (!check_silent_tail()) return 1;
}
