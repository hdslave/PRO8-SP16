// SPDX-License-Identifier: GPL-3.0-or-later
// Render deterministic desktop audio for a sample-by-sample comparison between revisions.
#include "p800_engine.h"
#include "p800_fx.h"
#include "basic_patch.h"
#include <array>
#include <cstdio>

int main(int argc, char** argv) {
    if (argc != 2) return 1;
    auto* output = std::fopen(argv[1], "wb");
    if (!output) return 1;
    for (int voices : {8, 16, 32, 64}) {
        p800::Engine engine(44100);
        p800fx::FX fx(44100);
        p800::Patch patch;
        patch.parse(PRO8_BASIC_PATCH, sizeof PRO8_BASIC_PATCH);
        patch.cutoff = 26000;
        patch.bend_target = 2;
        engine.set_patch(patch);
        engine.set_voices(voices);
        engine.set_threads(voices > 8 ? 2 : 0);
        engine.set_character(0.8, 0.3, 1.4);
        for (int i = 0; i < voices; ++i) engine.note_on(28 + i, 48 + i);
        std::array<float, 64> mono{}, left{}, right{};
        for (int block = 0; block < 420; ++block) {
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
            engine.render(mono.data(), mono.size());
            fx.process(mono.data(), left.data(), right.data(), mono.size());
            if (std::fwrite(left.data(), sizeof(float), left.size(), output) != left.size() ||
                std::fwrite(right.data(), sizeof(float), right.size(), output) != right.size()) return 1;
        }
    }
    return std::fclose(output) == 0 ? 0 : 1;
}
