// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_engine.h"

#include <array>
#include <cstdio>
#include <cstring>

int main()
{
    p800::Patch patch;
    patch.bend_target = 2; // VCF
    patch.pitch_range = 12 * 2048;
    patch.cutoff = 26000;
    patch.vcf_at = 16384;

    p800::Engine live(44100), refreshed(44100), unbent(44100);
    std::array<float, 64> actual{}, expected{}, neutral{};
    for (auto* synth : {&live, &refreshed, &unbent}) {
        synth->set_voices(4);
        synth->set_patch(patch);
        synth->midi(0xd0, 37, 0);
        for (int key : {48, 52, 55}) synth->note_on(key, 100);
        for (int block = 0; block < 80; ++block) synth->render(actual.data(), actual.size());
    }

    for (int bend : {16383, 0, 8192}) {
        for (auto* synth : {&live, &refreshed})
            synth->midi(0xe0, bend & 127, bend >> 7);
        // Reapplying the same patch recomputes the reference controls without retriggering the chord.
        refreshed.set_patch(patch);
        bool wheelMovedFilter = false;
        for (int block = 0; block < 32; ++block) {
            live.render(actual.data(), actual.size());
            refreshed.render(expected.data(), expected.size());
            unbent.render(neutral.data(), neutral.size());
            if (std::memcmp(actual.data(), expected.data(), sizeof(float) * actual.size()) != 0) {
                std::fprintf(stderr, "Live filter bend %d differs from refreshed controls at block %d\n", bend, block);
                return 1;
            }
            wheelMovedFilter |= actual != neutral;
        }
        if (bend != 8192 && !wheelMovedFilter) {
            std::fprintf(stderr, "Filter bend %d left the chord unchanged\n", bend);
            return 1;
        }
    }
}
