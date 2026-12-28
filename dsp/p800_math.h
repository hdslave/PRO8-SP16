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
inline double sin_phase(double x) { return std::sin(x); }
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

inline int octave_exponent(double shifted)
{
    const int truncated = static_cast<int>(shifted);
    return truncated - (truncated > shifted);
}

inline double octave_scale(int exponent)
{
    const uint64_t bits = uint64_t(exponent + 1023) << 52;
    double scale;
    std::memcpy(&scale, &bits, sizeof scale);
    return scale;
}

inline double exp2(double x)
{
    if (!(x > -1021.0 && x < 1023.0)) return std::exp2(x);
    const int exponent = octave_exponent(x + 0.5);
    return octave_scale(exponent) * exp2_fraction(x - exponent);
}

// Small pitch changes usually stay in the same octave. Test the same shifted
// value as exp2 so the half-octave boundaries round identically.
class OctaveCache {
    double lower = 0.0, upper = 1.0, scale = 1.0;
public:
    struct Parts { double scale, fraction; };
    Parts reduce(double octaves)
    {
        const double shifted = octaves + 0.5;
        if (!(shifted >= lower && shifted < upper)) {
            if (!(octaves > -1021.0 && octaves < 1023.0)) return {std::exp2(octaves), 0.0};
            const int exponent = octave_exponent(shifted);
            // At the two extreme octaves this interval straddles the libm fallback.
            if (exponent == -1021 || exponent == 1023)
                return {octave_scale(exponent), octaves - exponent};
            lower = exponent;
            upper = exponent + 1;
            scale = octave_scale(exponent);
        }
        return {scale, octaves - lower};
    }
};

// Cutoff calibration and moderate filter modulation usually stay within a quarter octave.
inline double exp2_near_zero(double x)
{
    return std::fabs(x) < 0.25 ? exp2_fraction(x) : p800math::exp2(x);
}

// Positive, normal binary64 input. Filter calibration stays inside this range.
inline double log2_normal(double x)
{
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

inline double log2(double x)
{
    if (!(x >= 0x1p-1022 && std::isfinite(x))) return std::log2(x);
    return log2_normal(x);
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
inline double sin_reduced(double x)
{
    if (x > pi * 0.5) x = pi - x;
    else if (x < -pi * 0.5) x = -pi - x;
    const double s = x * x;
    return x * (1 + s * (-1.0 / 6 + s * (1.0 / 120 + s * (-1.0 / 5040 +
        s * (1.0 / 362880 + s * (-1.0 / 39916800 + s * (1.0 / 6227020800 +
        s * (-1.0 / 1307674368000 + s * (1.0 / 355687428096000)))))))));
}

inline double sin(double x)
{
    if (!(std::fabs(x) <= 4 * pi)) return std::sin(x);
    return sin_reduced(x - 2 * pi * p800math::floor(x / (2 * pi) + 0.5));
}

inline double sin_phase(double x)
{
    if (!(x >= 0.0 && x <= 2.5 * pi)) return p800math::sin(x);
    // The wrapped phase can cross one turn in this range. Keep the same
    // rounding at half a turn as the general range reduction.
    if (x / (2 * pi) + 0.5 >= 1.0) x -= 2 * pi;
    return sin_reduced(x);
}

inline double cos(double x) { return p800math::sin(x + pi * 0.5); }
// Evaluate only on [0, pi/4]. The caller folds larger pole angles.
inline double tan_reduced(double r, bool reciprocal)
{
    const double s = r * r;
    const double sine = r * (1 + s * (-1.0 / 6 + s * (1.0 / 120 + s * (-1.0 / 5040 +
        s * (1.0 / 362880 + s * (-1.0 / 39916800 + s * (1.0 / 6227020800)))))));
    const double cosine = 1 + s * (-1.0 / 2 + s * (1.0 / 24 + s * (-1.0 / 720 +
        s * (1.0 / 40320 + s * (-1.0 / 3628800 + s * (1.0 / 479001600))))));
    return reciprocal ? cosine / sine : sine / cosine;
}

inline double tan_positive(double angle)
{
    const bool reciprocal = angle > pi * 0.25;
    return tan_reduced(reciprocal ? pi * 0.5 - angle : angle, reciprocal);
}

inline double tan(double x)
{
    if (!(std::fabs(x) < pi * 0.5)) return std::tan(x);
    return std::copysign(tan_positive(std::fabs(x)), x);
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
