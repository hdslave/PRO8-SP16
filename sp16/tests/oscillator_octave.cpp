// SPDX-License-Identifier: GPL-3.0-or-later
#include "p800_math.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>

int main()
{
    p800math::OctaveCache cache;
    const auto check = [&](double x) {
        const auto parts = cache.reduce(x);
        const double result = parts.scale * p800math::exp2_fraction(parts.fraction);
        if (result == p800math::exp2(x)) return true;
        std::fprintf(stderr, "Cached pitch differs at %.17g octaves\n", x);
        return false;
    };
    const double inf = std::numeric_limits<double>::infinity();
    // Cross each boundary in both directions and revisit it with a warm cache.
    for (int octave = -16; octave <= 16; ++octave) {
        const double edge = octave + 0.5;
        const double below = std::nextafter(edge, -inf);
        const double above = std::nextafter(edge, inf);
        for (double x : {edge - 0.3, below, edge, above, edge, below, edge + 0.4})
            if (!check(x)) return 1;
    }
    for (double x : {-1020.75, -1021.1, -1021.0, 0.0, 1022.75, 1023.0, 1023.1, 0.1, -inf, inf, -0.1})
        if (!check(x)) return 1;
}
