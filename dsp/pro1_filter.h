// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "p800_math.h"
#include <algorithm>
#include <array>

namespace p800 {

// The pole frequency is also the pitch of the resonating filter. Tabulate
// the prewarped integrator gain once per sample rate, shared by all voices.
// Positions are octaves above MIDI 0, so tracking needs only an addition.
class PoleTable {
    static constexpr int steps = 64;
    static constexpr int last = 12 * steps;
    std::array<float, last + 1> gain;
public:
    void prepare(double rate) {
        for (int i = 0; i <= last; ++i) {
            const double hz = 440.0 * p800math::exp2(double(i) / steps - 69.0 / 12);
            const double g = p800math::tan_positive(p800math::pi * std::min(hz / rate, 0.45));
            gain[i] = static_cast<float>(g / (1 + g));
        }
    }

    double operator()(double octaves) const {
        const double position = octaves * steps;
        if (!(position > 0)) return gain.front();
        if (position >= last) return gain.back();
        const int i = static_cast<int>(position);
        return gain[i] + (position - i) * (gain[i + 1] - gain[i]);
    }
};

struct FourPole {
    double state[4]{};

    double process(double input, double g, double feedback) {
        // At the fourth pole, output = g^4 * drive + history. Solve the
        // linear feedback loop before shaping the drive. No sample delay
        // in the loop, even when poly-mod changes the cutoff every sample.
        double drive = input;
        if (feedback != 0) {
            const double history = (1 - g) * (state[3] + g * (state[2] + g * (state[1] + g * state[0])));
            const double g2 = g * g;
            drive = (input - feedback * history) / (1 + feedback * g2 * g2);
        }

        // A soft knee limits the oscillation above the small-signal threshold
        // of four. Slope (1 - t^2)^2 reaches zero smoothly at either rail.
        const double x = std::clamp(drive, -4.0, 4.0);
        const double t2 = x * x * (1.0 / 16);
        double y = x * (1 + t2 * (-2.0 / 3 + t2 * 0.2));
        for (double& z : state) {
            const double delta = g * (y - z);
            y = z + delta;
            z = y + delta;
        }
        return y;
    }
};

} // namespace p800
