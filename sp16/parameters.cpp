// SPDX-License-Identifier: GPL-3.0-or-later
#include "parameters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pro8sp16 {
namespace {
using S = Storage;
using U = Units;

const char* const onOff[] = {"Off", "On"};
const char* const tuneModes[] = {"Free", "Semi", "Oct"};
const char* const keytracks[] = {"Off", "Half", "Full"};
const char* const curves[] = {"Lin", "Exp"};
const char* const speeds[] = {"Fast", "Slow"};
const char* const lfoShapes[] = {"Pulse", "Triangle", "S&H", "Sine", "Noise", "Saw"};
const char* const lfoRanges[] = {"Slow", "Fast"};
const char* const lfoDivs[] = {"4 bars", "2 bars", "1 bar", "1/2", "1/4", "1/8 D", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"};
const char* const glideModes[] = {"Time", "Rate"};
const char* const tempoSources[] = {"Internal", "Host"};
const char* const voices[] = {"Auto", "Last R", "Poly Uni", "Last", "Low", "High", "Low R", "High R"};
const char* const stacks[] = {"2", "4"};
const char* const wheel[] = {"LFO", "Vib"};
const char* const bend[] = {"Off", "VCO", "VCF"};
const char* const arpModes[] = {"Patch", "Off", "Up", "Down", "Up/Down", "Up>Down", "Random", "Played"};
const char* const octaves[] = {"1", "2", "3"};
const char* const arpDivs[] = {"1/2", "1/4", "1/8 D", "1/8", "1/8 S", "1/8 T", "1/16", "1/16 S", "1/16 T", "1/32"};
const char* const chorus[] = {"I", "II", "I+II"};
const char* const delays[] = {"Tape", "BBD", "PingPong"};
const char* const delayDivs[] = {"1/2", "1/4 D", "1/4", "1/8 D", "1/4 T", "1/8", "1/8 T", "1/16 D", "1/16", "1/16 T", "1/32"};
const char* const reverbs[] = {"Plate", "Hall", "Cloud"};

constexpr Parameter continuous(const char* name, const char* shortName, const char* module, uint8_t offset,
                               S storage = S::Patch16, U units = U::Percent, int min = 0, int max = 100,
                               int initial = 0)
{
    return {name, shortName, module, storage, offset, static_cast<int16_t>(min), static_cast<int16_t>(max),
            static_cast<uint16_t>(initial), units};
}

template<size_t N>
constexpr Parameter choice(const char* name, const char* shortName, const char* module,
                           uint8_t index, const char* const (&choices)[N], S storage = S::Patch8, int initial = 0)
{
    return {name, shortName, module, storage, index, 0, static_cast<int16_t>(N - 1),
            static_cast<uint16_t>(initial), U::Choice, choices};
}
} // namespace

const std::array<Parameter, ParamCount> parameters {{
    continuous("Cutoff", "Cutoff", "Filter", 19),
    continuous("Resonance", "Resonance", "Filter", 21),
    continuous("Envelope Amount", "Env Amt", "Filter", 23, S::Patch16, U::Bipolar, -100),
    continuous("Noise Level", "Noise", "Mixer", 142),
    continuous("Unison Detune", "Detune", "Voice", 82),
    continuous("Output Level", "Level", "Mixer", 0, S::Setting, U::Decibels, -24, 12, 43690),

    continuous("Osc A Pitch", "Pitch", "Osc A", 5),
    choice("Osc A Tune Mode", "Tune Mode", "Osc A", 74, tuneModes),
    continuous("Osc A Pulse Width", "Pulse Width", "Osc A", 9),
    choice("Osc A Saw", "Saw", "Osc A", 55, onOff),
    choice("Osc A Triangle", "Triangle", "Osc A", 56, onOff),
    choice("Osc A Pulse", "Pulse", "Osc A", 57, onOff),
    continuous("Osc B Pitch", "Pitch", "Osc B", 11),
    choice("Osc B Tune Mode", "Tune Mode", "Osc B", 75, tuneModes),
    continuous("Osc B Pulse Width", "Pulse Width", "Osc B", 15),
    choice("Osc B Saw", "Saw", "Osc B", 58, onOff),
    choice("Osc B Triangle", "Triangle", "Osc B", 59, onOff),
    choice("Osc B Pulse", "Pulse", "Osc B", 60, onOff),

    continuous("Osc A Level", "Osc A Level", "Mixer", 7),
    continuous("Osc B Level", "Osc B Level", "Mixer", 13),
    continuous("Osc B Fine Tune", "Osc B Fine", "Osc B", 17, S::Patch16, U::Bipolar, -100),
    choice("Hard Sync", "Hard Sync", "Mixer", 61, onOff),
    choice("Keyboard Tracking", "Key Track", "Filter", 67, keytracks),
    continuous("Filter Velocity", "Velocity", "Filter", 53),

    continuous("Filter Attack", "Attack", "Filter Env", 31),
    continuous("Filter Decay", "Decay", "Filter Env", 29),
    continuous("Filter Sustain", "Sustain", "Filter Env", 27),
    continuous("Filter Release", "Release", "Filter Env", 25),
    choice("Filter Envelope Curve", "Curve", "Filter Env", 68, curves),
    choice("Filter Envelope Speed", "Speed", "Filter Env", 69, speeds),
    continuous("Amp Attack", "Attack", "Amp Env", 39),
    continuous("Amp Decay", "Decay", "Amp Env", 37),
    continuous("Amp Sustain", "Sustain", "Amp Env", 35),
    continuous("Amp Release", "Release", "Amp Env", 33),
    choice("Amp Envelope Curve", "Curve", "Amp Env", 70, curves),
    choice("Amp Envelope Speed", "Speed", "Amp Env", 148, speeds),

    continuous("LFO Rate", "Rate", "LFO", 45),
    choice("LFO Shape", "Shape", "LFO", 64, lfoShapes),
    choice("LFO Range", "Range", "LFO", 65, lfoRanges),
    continuous("LFO Amount", "Amount", "LFO", 47),
    continuous("LFO Fade In", "Fade In", "LFO", 76),
    choice("LFO Sync", "Sync", "LFO", 0, onOff, S::Setting),
    choice("LFO to Pitch", "Pitch", "LFO Routes", 1, onOff, S::PatchBit),
    choice("LFO to Osc A", "Osc A", "LFO Routes", 8, onOff, S::PatchBit),
    choice("LFO to Osc B", "Osc B", "LFO Routes", 16, onOff, S::PatchBit),
    choice("LFO to Pulse Width", "Pulse Width", "LFO Routes", 4, onOff, S::PatchBit),
    choice("LFO to Filter", "Filter", "LFO Routes", 2, onOff, S::PatchBit),
    choice("LFO Clock Division", "Sync Rate", "LFO Routes", 0, lfoDivs, S::Setting, 4),

    continuous("Poly-Mod Envelope", "Env Amount", "Poly-Mod", 41, S::Patch16, U::Bipolar, -100),
    continuous("Poly-Mod Osc B", "Osc B Amt", "Poly-Mod", 43),
    choice("Poly-Mod to Osc A", "Osc A Pitch", "Poly-Mod", 62, onOff),
    choice("Poly-Mod to Filter", "Filter", "Poly-Mod", 63, onOff),
    continuous("Glide", "Glide", "Voice", 49),
    choice("Glide Mode", "Glide Mode", "Voice", 170, glideModes),

    continuous("Vintage", "Vintage", "Voice", 0, S::Setting, U::Percent, 0, 100, 32768),
    continuous("Oscillator Spread", "Osc Spread", "Voice", 0, S::Setting, U::Percent, 0, 100, 9830),
    continuous("Master Tune", "Master Tune", "Voice", 0, S::Setting, U::Hertz, 415, 465, 32768),
    choice("Voice Mode", "Voice Mode", "Voice", 0, voices, S::Setting),
    choice("Unison", "Unison", "Voice", 71, onOff),
    choice("Unison Voices", "Stack", "Voice", 0, stacks, S::Setting, 1),

    continuous("Amp Velocity", "Velocity", "Expression", 51),
    continuous("Vibrato Rate", "Vib Rate", "Expression", 78),
    continuous("Vibrato Depth", "Vib Depth", "Expression", 80),
    choice("Mod Wheel Target", "Wheel", "Expression", 84, wheel),
    choice("Pitch Bend Target", "Bend Target", "Expression", 72, bend),
    continuous("Pitch Bend Range", "Bend Range", "Expression", 171, S::Patch16, U::Semitones, 0, 32),

    continuous("Aftertouch to Filter", "AT Filter", "Expression", 146),
    continuous("Aftertouch to LFO", "AT LFO", "Expression", 166),
    choice("Arp Mode", "Pattern", "Arp", 0, arpModes, S::Setting),
    choice("Arp Octaves", "Octaves", "Arp", 0, octaves, S::Setting),
    choice("Arp Division", "Clock Rate", "Arp", 0, arpDivs, S::Setting, 6),
    choice("Tempo Source", "Tempo Src", "Arp", 0, tempoSources, S::Setting, 1),
    continuous("Internal Tempo", "Tempo", "Arp", 0, S::Setting, U::Bpm, 20, 300, 23405),

    choice("Chorus Enable", "Enable", "Chorus", 0, onOff, S::FxChoice),
    choice("Chorus Mode", "Mode", "Chorus", 1, chorus, S::FxChoice),
    continuous("Chorus Rate", "Rate", "Chorus", 2, S::Fx16),
    continuous("Chorus Depth", "Depth", "Chorus", 3, S::Fx16),
    continuous("Chorus Mix", "Mix", "Chorus", 4, S::Fx16),
    choice("Delay Enable", "Enable", "Delay", 5, onOff, S::FxChoice),
    choice("Delay Type", "Type", "Delay", 6, delays, S::FxChoice),
    choice("Delay Sync", "Sync", "Delay", 7, onOff, S::FxChoice),
    continuous("Delay Time", "Time", "Delay", 8, S::Fx16),
    choice("Delay Division", "Sync Rate", "Delay", 9, delayDivs, S::FxChoice),
    continuous("Delay Feedback", "Feedback", "Delay", 10, S::Fx16),
    continuous("Delay Tone", "Tone", "Delay", 11, S::Fx16),
    continuous("Delay Mix", "Mix", "Delay", 12, S::Fx16),
    choice("Reverb Enable", "Enable", "Reverb", 13, onOff, S::FxChoice),
    choice("Reverb Type", "Type", "Reverb", 14, reverbs, S::FxChoice),
    continuous("Reverb Size", "Size", "Reverb", 15, S::Fx16),
    continuous("Reverb Pre-Delay", "Pre-Delay", "Reverb", 16, S::Fx16),
    continuous("Reverb Damping", "Damping", "Reverb", 17, S::Fx16),
    continuous("Reverb Mix", "Mix", "Reverb", 18, S::Fx16),
    continuous("Reverb Shimmer", "Shimmer", "Reverb", 19, S::Fx16),
    continuous("Arp Gate", "Gate", "Arp", 0, S::Setting, U::Percent, 5, 95, 32768),
    {"Voices", "Voices", "Voice", S::Setting, 0, 1, 4, 1, U::Choice, nullptr},
    continuous("Sub Level", "Sub", "Mixer", 0, S::Tone),
    continuous("High-pass Cutoff", "HP Cutoff", "Filter", 0, S::Tone),
    continuous("High-pass Resonance", "HP Res", "Filter", 0, S::Tone),
}};

const std::array<Page, PageCount> pages {{
    {"Play", "Sound", {Cutoff, Resonance, EnvAmount, Noise, Detune, Level}},
    {"Osc A", "Sound", {PitchA, TuneModeA, WidthA, SawA, TriangleA, PulseA}},
    {"Osc B", "Sound", {PitchB, TuneModeB, WidthB, SawB, TriangleB, PulseB}},
    {"Mixer", "Sound", {MixA, MixB, Noise, FineB, Sync, Sub}},
    {"Filter", "Sound", {Cutoff, Resonance, EnvAmount, Keytrack, HpCutoff, HpResonance}},
    {"Voice", "Shape", {Vintage, Spread, Tune, Voices, Unison, UnisonCount}},
    {"Filt Env", "Shape", {FilterAttack, FilterDecay, FilterSustain, FilterRelease, FilterShape, FilterSpeed}},
    {"Amp Env", "Shape", {AmpAttack, AmpDecay, AmpSustain, AmpRelease, AmpShape, AmpSpeed}},
    {"LFO", "Motion", {LfoRate, LfoShape, LfoRange, LfoAmount, LfoDelay, LfoSync}},
    {"LFO Send", "Motion", {RoutePitch, RouteA, RouteB, RoutePulse, RouteFilter, LfoDivision}},
    {"Poly-Mod", "Motion", {PolyEnv, PolyOsc, PolyPitch, PolyFilter, Glide, GlideMode}},
    {"Arp", "Motion", {ArpMode, ArpOctaves, ArpDivision, ArpGate, TempoSync, Tempo}},
    {"Vibrato", "Performance", {VibratoRate, VibratoDepth, WheelTarget, LfoDelay, BendTarget, BendRange}},
    {"Pressure", "Performance", {PressureFilter, PressureLfo, AmpVelocity, FilterVelocity, EnvAmount, VoiceMode}},
    {"Chorus", "Play & FX", {ChorusOn, ChorusMode, ChorusRate, ChorusDepth, ChorusMix, DelayMix}},
    {"Delay", "Play & FX", {DelayOn, DelayType, DelaySync, DelayTime, DelayDivision, DelayFeedback}},
    {"Reverb", "Play & FX", {ReverbOn, ReverbType, ReverbSize, ReverbPre, ReverbDamp, ReverbMix}},
    {"FX Mix", "Play & FX", {ChorusMix, DelayMix, DelayTone, DelayFeedback, ReverbMix, ReverbShimmer}},
}};

const char* unit(Units units)
{
    switch (units) {
    case U::Percent: return "%";
    case U::Bipolar: return "%";
    case U::Hertz: return " Hz";
    case U::Bpm: return " BPM";
    case U::Decibels: return " dB";
    case U::Semitones: return " st";
    case U::Choice: return "";
    }
    return "";
}

uint32_t Parameter::raw(double input) const
{
    const double clamped = std::clamp(input, double(min), double(max));
    // The result is nonnegative and bounded. Compare the fraction rather
    // than adding 0.5, which can round a value just below a half up twice.
    const double scaled = units == U::Choice ? clamped : (clamped - min) * MaxRaw / (max - min);
    const auto integer = static_cast<uint32_t>(scaled);
    return integer + (scaled - integer >= 0.5);
}

int Parameter::dspValue(uint32_t raw) const
{
    if (units == U::Choice) return int(raw);
    // raw = high * 65537 + low - high. The divisor is odd, so no ties.
    const int high = int(raw >> 16);
    const int remainder = int(raw & 65535) - high;
    return high + (remainder > 32768) - (remainder < -32768);
}

double Parameter::value(uint32_t raw) const
{
    return units == U::Choice ? raw : min + (max - min) * (raw / double(MaxRaw));
}

bool Parameter::format(uint32_t raw, char* buffer, uint32_t size) const
{
    if (!buffer || size == 0)
        return false;
    if (units == U::Choice && !choices)
        std::snprintf(buffer, size, "%u", unsigned(raw));
    else if (units == U::Choice)
        std::snprintf(buffer, size, "%s", choices[raw]);
    else {
        const int rounded = std::lround(value(raw));
        std::snprintf(buffer, size, "%s%d%s", units == U::Bipolar && rounded > 0 ? "+" : "", rounded, unit(units));
    }
    return true;
}

Values settingsFor(const PatchBytes& patch, const FxValues& fx)
{
    Values values{};
    for (size_t id = 0; id < parameters.size(); ++id) {
        const auto& p = parameters[id];
        int v = 0;
        switch (p.storage) {
        case S::Patch16: v = patch[p.index] | (patch[p.index + 1] << 8); break;
        case S::Patch8:
            v = (id == TuneModeA || id == TuneModeB || id == BendTarget) && patch[p.index] == 3
                ? 0 : std::min<int>(patch[p.index], p.max);
            break;
        case S::PatchBit: v = (patch[66] & p.index) != 0; break;
        case S::Fx16: v = fx[p.index]; break;
        case S::FxChoice: v = (fx[p.index] * (p.max + 1)) >> 16; break;
        case S::Tone:
        case S::Setting: v = static_cast<uint16_t>(p.initial); break;
        }
        values[id] = p.units == U::Choice ? uint32_t(v) : uint32_t(v) * DspToRaw;
    }
    return values;
}

void writePatch(PatchBytes& patch, Param id, int raw)
{
    const auto& p = parameters[id];
    switch (p.storage) {
    case S::Patch16:
        patch[p.index + 1] = raw >> 8;
        [[fallthrough]];
    case S::Patch8:
        patch[p.index] = raw & 255;
        break;
    case S::PatchBit:
        patch[66] = raw ? patch[66] | p.index : patch[66] & ~p.index;
        break;
    default:
        break;
    }
}

} // namespace pro8sp16
