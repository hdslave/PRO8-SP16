// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <random>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace p800 {

#if defined(__ARM_NEON)
// MT19937 supplies oscillator start phases, drift and the noise LFO. Its usual
// 624-word refill lands in a single audio callback. Twist and temper 16 words
// at a time instead. The order of draws (including Gaussian drift) is unchanged.
class ModulationRng {
    static constexpr unsigned period = 624, lag = 397, batch = 16;
    static_assert(period % batch == 0);
    uint32_t state[period + 1], ready[batch];
    unsigned head, next;

    __attribute__((noinline)) void refill() {
        const auto odd = vdupq_n_u32(0x9908b0dfu);
        const auto top = vdupq_n_u32(0x80000000u);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 1
#endif
        for (unsigned j = 0; j < batch; j += 4) {
            const unsigned i = head + j;
            const unsigned tap = i < period - lag ? i + lag : i - (period - lag);
            const auto bits = vbslq_u32(top, vld1q_u32(state + i), vld1q_u32(state + i + 1));
            const auto mask = vreinterpretq_u32_s32(vshrq_n_s32(
                vreinterpretq_s32_u32(vshlq_n_u32(bits, 31)), 31));
            auto x = veorq_u32(vld1q_u32(state + tap), vshrq_n_u32(bits, 1));
            x = veorq_u32(x, vandq_u32(mask, odd));
            vst1q_u32(state + i, x);
            x = veorq_u32(x, vshrq_n_u32(x, 11));
            x = veorq_u32(x, vandq_u32(vshlq_n_u32(x, 7), vdupq_n_u32(0x9d2c5680u)));
            x = veorq_u32(x, vandq_u32(vshlq_n_u32(x, 15), vdupq_n_u32(0xefc60000u)));
            vst1q_u32(ready + j, veorq_u32(x, vshrq_n_u32(x, 18)));
        }
        // Loads at tap 621 and at i + 1 == 621 both end on the new word 0.
        if (!head) state[period] = state[0];
        head = head + batch == period ? 0 : head + batch;
        next = 0;
    }
public:
    using result_type = uint32_t;
    static constexpr result_type min() { return 0; }
    static constexpr result_type max() { return UINT32_MAX; }
    explicit ModulationRng(uint32_t value) { seed(value); }
    void seed(uint32_t value) {
        state[0] = value;
        for (unsigned i = 1; i < period; ++i) {
            const auto x = state[i - 1];
            state[i] = 1812433253u * (x ^ (x >> 30)) + i;
        }
        head = 0;
        next = batch;
    }
#if defined(__arm__) && defined(__GLIBCXX__)
    // libstdc++ draws the low word first for a binary64 uniform value.
    // Keep the same sum, rounding at 1.0 and [-1,1) mapping. The engine
    // consumes whole pairs here and in the normal distribution.
    double bipolar() {
        const double lo = (*this)();
        const double hi = (*this)();
        const double fraction = (lo + hi * 0x1p32) * 0x1p-64;
        return (fraction < 1.0 ? fraction : 0x1.fffffffffffffp-1) * 2.0 - 1.0;
    }
#endif
    uint32_t operator()() {
        if (next == batch) refill();
        return ready[next++];
    }
};
#else
using ModulationRng = std::mt19937;
#endif

} // namespace p800
