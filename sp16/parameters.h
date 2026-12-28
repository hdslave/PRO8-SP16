// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace pro8sp16 {

enum Param : uint32_t {
    Cutoff, Resonance, EnvAmount, Noise, Detune, Level,
    PitchA, TuneModeA, WidthA, SawA, TriangleA, PulseA,
    PitchB, TuneModeB, WidthB, SawB, TriangleB, PulseB,
    MixA, MixB, FineB, Sync, Keytrack, FilterVelocity,
    FilterAttack, FilterDecay, FilterSustain, FilterRelease, FilterShape, FilterSpeed,
    AmpAttack, AmpDecay, AmpSustain, AmpRelease, AmpShape, AmpSpeed,
    LfoRate, LfoShape, LfoRange, LfoAmount, LfoDelay, LfoSync,
    RoutePitch, RouteA, RouteB, RoutePulse, RouteFilter, LfoDivision,
    PolyEnv, PolyOsc, PolyPitch, PolyFilter, Glide, GlideMode,
    Vintage, Spread, Tune, VoiceMode, Unison, UnisonCount,
    AmpVelocity, VibratoRate, VibratoDepth, WheelTarget, BendTarget, BendRange,
    PressureFilter, PressureLfo, ArpMode, ArpOctaves, ArpDivision,
    TempoSync, Tempo, ChorusOn, ChorusMode, ChorusRate, ChorusDepth, ChorusMix,
    DelayOn, DelayType, DelaySync, DelayTime, DelayDivision, DelayFeedback, DelayTone, DelayMix,
    ReverbOn, ReverbType, ReverbSize, ReverbPre, ReverbDamp, ReverbMix, ReverbShimmer, ArpGate,
    Voices, Sub, HpCutoff, HpResonance,
    ParamCount
};

enum class Storage { Patch16, Patch8, PatchBit, Fx16, FxChoice, Setting, Tone };
enum class Units { Percent, Bipolar, Choice, Hertz, Bpm, Decibels, Semitones };

struct Parameter {
    const char* name;
    const char* shortName;
    const char* module;
    Storage storage;
    uint8_t index;
    int16_t min;
    int16_t max;
    uint16_t initial;
    Units units;
    const char* const* choices = nullptr;

    uint32_t raw(double value) const;
    int dspValue(uint32_t raw) const;
    double value(uint32_t raw) const;
    bool format(uint32_t raw, char* buffer, uint32_t size) const;
};

struct Page {
    const char* name;
    const char* section;
    std::array<Param, 6> knobs;
};

using Values = std::array<uint32_t, ParamCount>;
inline constexpr uint32_t MaxRaw = UINT32_MAX;
inline constexpr uint32_t DspToRaw = 65537;
using PatchBytes = std::array<uint8_t, 173>;
using FxValues = std::array<uint16_t, 20>;

inline constexpr size_t PageCount = 18;
extern const std::array<Parameter, ParamCount> parameters;
extern const std::array<Page, PageCount> pages;
Values settingsFor(const PatchBytes& patch, const FxValues& fx);
void writePatch(PatchBytes& patch, Param id, int raw);

} // namespace pro8sp16
