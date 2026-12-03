// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_engine.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

static bool check_noise()
{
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

static bool check_render_boundaries()
{
    p800::Engine whole(44100), split(44100);
    const auto play = [](p800::Engine& engine) {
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

int main()
{
    if (!check_noise()) { std::fputs("Voice noise sequence changed\n", stderr); return 1; }
    if (!check_phase()) { std::fputs("Modulation phase reduction changed\n", stderr); return 1; }
    if (!check_render_boundaries()) { std::fputs("FIR output differs across render boundaries\n", stderr); return 1; }
}
