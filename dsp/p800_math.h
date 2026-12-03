// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace p800math {

#ifndef PRO8_SP16
using std::cos;
using std::exp;
using std::exp2;
using std::floor;
using std::log;
using std::log2;
using std::pow;
using std::sin;
using std::tan;
using std::tanh;
#else
// The unit's glibc 2.13 libm evaluates double arithmetic in software. Keep the
// synth's audio-rate functions on the VFP unit with bounded range reductions.
inline double floor(double x)
{
    if (!(x > -0x1p31 && x < 0x1p31)) return std::floor(x);
    const auto integral = static_cast<int32_t>(x);
    return integral - (integral > x);
}

// Same polynomial for a reduced argument whose integer octave is zero.
inline double exp2_fraction(double fraction)
{
    const double t = fraction * 0.6931471805599453094;
    return 1 + t * (1 + t * (1.0 / 2 + t * (1.0 / 6 +
        t * (1.0 / 24 + t * (1.0 / 120 + t * (1.0 / 720 + t * (1.0 / 5040 +
        t * (1.0 / 40320 + t * (1.0 / 362880 + t * (1.0 / 3628800))))))))));
}

inline double exp2(double x)
{
    if (!(x > -1021.0 && x < 1023.0)) return std::exp2(x);
    const double shifted = x + 0.5;
    const int truncated = static_cast<int>(shifted);
    const int exponent = truncated - (truncated > shifted);
    uint64_t raw = uint64_t(exponent + 1023) << 52;
    double scale;
    std::memcpy(&scale, &raw, sizeof scale);
    return scale * exp2_fraction(x - exponent);
}

// Cutoff calibration and moderate filter modulation usually stay within a quarter octave.
inline double exp2_near_zero(double x)
{
    return std::fabs(x) < 0.25 ? exp2_fraction(x) : p800math::exp2(x);
}

inline double log2(double x)
{
    if (!(x >= 0x1p-1022 && std::isfinite(x))) return std::log2(x);
    uint64_t bits;
    std::memcpy(&bits, &x, sizeof bits);
    int exponent = static_cast<int>(bits >> 52) - 1023;
    bits = (bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
    double mantissa;
    std::memcpy(&mantissa, &bits, sizeof mantissa);
    if (mantissa > 1.414213562373095049) {
        mantissa *= 0.5;
        ++exponent;
    }
    const double r = (mantissa - 1.0) / (mantissa + 1.0);
    const double r2 = r * r;
    const double logMantissa = r * (1 + r2 * (1.0 / 3 + r2 * (1.0 / 5 +
        r2 * (1.0 / 7 + r2 * (1.0 / 9 + r2 * (1.0 / 11 + r2 * (1.0 / 13)))))));
    return exponent + 2.885390081777926815 * logMantissa;
}

inline double exp(double x) { return p800math::exp2(x * 1.442695040888963407); }
inline double log(double x) { return p800math::log2(x) * 0.6931471805599453094; }

inline double pow(double base, double exponent)
{
    if (base == 0.0 && exponent > 0.0) return 0.0;
    if (!(base > 0.0 && std::isfinite(base))) return std::pow(base, exponent);
    return p800math::exp2(p800math::log2(base) * exponent);
}

inline constexpr double pi = 3.14159265358979323846;
inline double sin(double x)
{
    if (!(std::fabs(x) <= 4 * pi)) return std::sin(x);
    x -= 2 * pi * p800math::floor(x / (2 * pi) + 0.5);
    if (x > pi * 0.5) x = pi - x;
    else if (x < -pi * 0.5) x = -pi - x;
    const double s = x * x;
    return x * (1 + s * (-1.0 / 6 + s * (1.0 / 120 + s * (-1.0 / 5040 +
        s * (1.0 / 362880 + s * (-1.0 / 39916800 + s * (1.0 / 6227020800 +
        s * (-1.0 / 1307674368000 + s * (1.0 / 355687428096000)))))))));
}

inline double cos(double x) { return p800math::sin(x + pi * 0.5); }
inline double tan(double x)
{
    if (!(std::fabs(x) < pi * 0.5)) return std::tan(x);
    const double angle = std::fabs(x);
    const bool reciprocal = angle > pi * 0.25;
    const double r = reciprocal ? pi * 0.5 - angle : angle;
    const double s = r * r;
    const double sine = r * (1 + s * (-1.0 / 6 + s * (1.0 / 120 + s * (-1.0 / 5040 +
        s * (1.0 / 362880 + s * (-1.0 / 39916800 + s * (1.0 / 6227020800)))))));
    const double cosine = 1 + s * (-1.0 / 2 + s * (1.0 / 24 + s * (-1.0 / 720 +
        s * (1.0 / 40320 + s * (-1.0 / 3628800 + s * (1.0 / 479001600))))));
    return std::copysign(reciprocal ? cosine / sine : sine / cosine, x);
}

inline double tanh(double x)
{
    const double a = std::fabs(x);
    if (a < 1e-4) return x * (1 - x * x / 3);
    const double e = p800math::exp(-2 * a);
    return std::copysign((1 - e) / (1 + e), x);
}
#endif

} // namespace p800math
