// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cmath>

namespace p800 {

// The panel has switches instead of a continuous shape knob. The pulse
// starts on the opposite rail to the saw, as in the original PRO1 mixer.
struct Waveform {
    static constexpr double triangleLevel = 1.12;
    double saw = 0, triangle = 0, pulse = 0;

    void set(bool ramp, bool tri, bool square) {
        const int count = ramp + tri + square;
        const double gain = count == 3 ? 0.64 : count == 2 ? (ramp && square ? 0.86 : 0.7071) : 1;
        saw = ramp ? gain : 0;
        triangle = tri ? gain * triangleLevel : 0;
        pulse = square ? -0.71 * gain : 0;
    }

    // Preserve the original travel (about 8 to 92 percent) over the
    // playable range. Taper to silence over the final 32 control steps.
    static double duty(double knob) {
        const double x = knob <= 32768 ? knob / 65536 : 0.5 + (knob - 32768) * (0.5 / 32767);
        const double offset = 0.16 * (0.5 - x);
        return x + offset * std::min(1.0, 2048 * std::min(x, 1 - x));
    }

    // Each discontinuity contributes on both sides of the edge. 'after'
    // is the fraction of this sample left after the event. A step uses
    // polyBLEP, a change in slope uses its integral (polyBLAMP).
private:
    struct Sample {
        double value, next = 0;
        void edge(double after, double jump, double slope) {
            const double before = 1 - after;
            value += after * after * (0.5 * jump + after * slope / 6);
            next += before * before * (-0.5 * jump + before * slope / 6);
        }
    };

    // Intersect phase with the moving duty threshold. Either edge can
    // overtake the other, especially on bass notes with fast modulation.
    void corners(Sample& s, double start, double stop, double w0, double w1,
                 double inc, double duration, double tail) const {
        if (pulse && (start < w0) != (stop < w1)) {
            // Opposite signs guarantee a nonzero divisor, even at an
            // almost stationary edge. Interpolate within this segment.
            const double a = start - w0, b = stop - w1;
            s.edge(tail + duration * (b / (b - a)), a < 0 ? -2 * pulse : 2 * pulse, 0);
        }
        if (triangle && start < 0.5 && stop >= 0.5)
            s.edge(tail + (stop - 0.5) / inc, 0, 8 * inc * triangle);
    }

    // inc <= 0.45, so there is at most one wrap within a sample. Hard
    // sync splits it into segments at the actual reset time.
    double segment(Sample& s, double start, double stop, double w0, double w1,
                   double inc, double widthStep, double duration, double tail) const {
        if (stop >= 1) {
            stop -= 1;
            const double extra = stop / inc;
            const double atWrap = w1 - extra * widthStep;
            corners(s, start, 1, w0, atWrap, inc, duration - extra, tail + extra);
            duration = extra;
            s.edge(tail + extra, 2 * (saw + (atWrap > 0 ? pulse : 0)), -8 * inc * triangle);
            w0 = atWrap;
            start = 0;
        }
        corners(s, start, stop, w0, w1, inc, duration, tail);
        return stop;
    }

    // Keep wrap, sync and corner work out of the ordinary sample path.
#if defined(__arm__) && defined(__ARM_FP) && defined(__GNUC__)
    __attribute__((noinline, pcs("aapcs-vfp")))
#endif
    double edges(double& phase, double inc, double& carry, double w0, double w1,
                 double reset, double value) const {
        Sample s{value};
        const double end = phase + inc;
        if (reset < 0 && end < 1) {
            corners(s, phase, end, w0, w1, inc, 1, 0);
            phase = end;
        } else if (reset < 0) {
            phase = segment(s, phase, end, w0, w1, inc, w1 - w0, 1, 0);
        } else {
            const double step = w1 - w0;
            const double width = w1 - reset * step;
            const double p = segment(s, phase, phase + (1 - reset) * inc, w0, width, inc, step, 1 - reset, reset);
            const double jump = 2 * saw * p + 4 * triangle * std::min(p, 1 - p)
                              + (width > 0 && p >= width ? 2 * pulse : 0);
            s.edge(reset, jump, p >= 0.5 ? -8 * inc * triangle : 0);
            phase = reset * inc;
            corners(s, 0, phase, width, w1, inc, reset, 0);
        }
        carry = s.next;
        return s.value;
    }

public:
#if defined(__arm__) && defined(__GNUC__)
    __attribute__((always_inline))
#endif
    double tick(double& phase, double inc, double& carry, double w0 = 0, double w1 = 0,
                double reset = -1) const {
        const double end = phase + inc;
        double value = carry + saw * (1 - 2 * phase);
        bool crossing = false;
        if (triangle) {
            value += triangle * (4 * std::fabs(phase - 0.5) - 1);
            crossing = phase < 0.5 && end >= 0.5;
        }
        if (pulse) {
            const bool high = phase < w0;
            value += 2 * pulse * (high ? 1 - w0 : -w0);
            crossing |= high != (end < w1);
        }
        if (end >= 1 || reset >= 0 || crossing)
            return edges(phase, inc, carry, w0, w1, reset, value);
        phase = end;
        carry = 0;
        return value;
    }
};

} // namespace p800
