// SPDX-License-Identifier: GPL-3.0-or-later
#include "parameters.h"
#include "screen.h"

#include "../core/basic_patch.h"
#include "../dsp/p800_engine.h"
#include "../dsp/p800_fx.h"

#include <clap/clap.h>
#include <clap/ext/params.h>
#include <clap/ext/preset-load.h>
#include <clap/ext/remote-controls.h>
#include <clap/ext/state.h>
#include <clap/factory/preset-discovery.h>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <new>

namespace pro8sp16 {
namespace {

// Keep the discovery ID so DriftOS can reopen existing projects.
constexpr char pluginId[] = "com.hdslave.pro8-sp16";
const char* const features[] = {
    CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_STEREO, nullptr
};
const clap_plugin_descriptor_t descriptor{
    CLAP_VERSION, pluginId, "PRO1", "mtzvfilm / hdslave", "https://github.com/hdslave/PRO8-SP16",
    "", "", PRO8_SP16_VERSION, "Mono synth with up to four voices for the SP-16", features
};

struct FactoryPatch {
    const char* key;
    const char* name;
    PatchBytes patch;
    bool hasFx;
    FxValues fx;
};
#include "factory_bank.h"

const PatchBytes initPatch = [] {
    PatchBytes bytes{};
    std::copy_n(PRO8_BASIC_PATCH, bytes.size(), bytes.begin());
    return bytes;
}();
const FxValues initFx = [] {
    FxValues fx{};
    std::copy_n(p800fx::FX_DEFAULT, fx.size(), fx.begin());
    return fx;
}();
const Values defaults = [] {
    // A dry two-oscillator lead. Preserve the original bank and use the
    // ordinary editable parameters for the first sound, including the sub.
    auto init = settingsFor(initPatch, initFx);
    const auto set = [&](Param id, double value) { init[id] = parameters[id].raw(value); };
    set(PulseB, 1);
    set(MixB, 33);
    set(FineB, 12);
    set(Sub, 28);
    set(Cutoff, 38);
    set(Resonance, 26);
    set(EnvAmount, 21);
    set(Keytrack, 1);
    set(FilterSpeed, 0);
    set(FilterDecay, 61);
    set(FilterSustain, 17);
    set(FilterRelease, 41);
    set(AmpSpeed, 0);
    set(AmpRelease, 39);
    set(BendRange, 2);
    return init;
}();

struct Snapshot {
    Values values;
    int preset = -1;
};

// A single main-thread writer publishes whole state/preset loads into a mailbox. The
// audio thread makes one bounded try at reading it and retries on its next call.
struct Settings {
    static_assert(std::atomic<uint32_t>::is_always_lock_free);
    std::array<std::atomic<uint32_t>, ParamCount> published{};
    std::array<std::atomic<uint32_t>, ParamCount> pending{};
    std::atomic<int> publishedPreset{-1};
    std::atomic<int> pendingPreset{-1};
    std::atomic<uint32_t> written{0};
    std::atomic<uint32_t> applied{0};

    Snapshot view() const
    {
        const bool waiting = written.load() != applied.load();
        Snapshot result;
        const auto& source = waiting ? pending : published;
        for (unsigned i = 0; i < ParamCount; ++i)
            result.values[i] = source[i].load(std::memory_order_relaxed);
        result.preset = (waiting ? pendingPreset : publishedPreset).load(std::memory_order_relaxed);
        return result;
    }

    void stage(const Snapshot& snapshot)
    {
        written.fetch_add(1);
        for (unsigned i = 0; i < ParamCount; ++i)
            pending[i].store(snapshot.values[i], std::memory_order_relaxed);
        pendingPreset.store(snapshot.preset, std::memory_order_relaxed);
        written.fetch_add(1);
    }

    uint32_t next(Snapshot& snapshot) const
    {
        const auto version = written.load();
        if (version == applied.load(std::memory_order_relaxed) || (version & 1))
            return 0;
        for (unsigned i = 0; i < ParamCount; ++i)
            snapshot.values[i] = pending[i].load(std::memory_order_relaxed);
        snapshot.preset = pendingPreset.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        return version == written.load(std::memory_order_relaxed) ? version : 0;
    }
};

struct HeldNote {
    clap_event_note_t address{};
    bool used = false;
    bool down = false;
    bool end = false;
};

#if defined(__ARM_NEON)
// Clip the magnitude bits at unity. Integer operations leave subnormals
// and signed zero intact even on ARMv7 NEON, which flushes float lanes.
static inline float32x4_t clipUnity(const float* input) {
    const auto bits = vreinterpretq_u32_f32(vld1q_f32(input));
    const auto sign = vdupq_n_u32(0x80000000u);
    const auto magnitude = vbicq_u32(bits, sign);
    const auto clipped = vminq_u32(magnitude, vdupq_n_u32(0x3f800000u));
    const auto keep = vorrq_u32(sign, vcgtq_u32(magnitude, vdupq_n_u32(0x7f800000u)));
    return vreinterpretq_f32_u32(vbslq_u32(keep, bits, clipped));
}
#endif

struct Plugin {
    explicit Plugin(const clap_host_t* owner) : host(owner)
    {
        apply({defaults, -1});
    }

    clap_plugin_t clap{};
    const clap_host_t* host;
    const clap_host_params_t* hostParams = nullptr;
    const clap_host_remote_controls_t* hostRemote = nullptr;
    const clap_host_preset_load_t* hostPresets = nullptr;
    const sixteen_host_screen_t* hostScreen = nullptr;
    std::atomic<bool> screenOpen{false};
    Screen screen;
    int screenWidth = Screen::width;
    int screenHeight = Screen::height;

    p800::Engine engine{44100};
    p800fx::FX fx{44100};
    PatchBytes patch = initPatch;
    Values values = defaults;
    Settings settings;
    std::array<HeldNote, 256> notes{};
    std::array<uint16_t, 128> heldKeys{};
    std::array<float, 64> mono{};
    double hostTempo = 120;
    double sampleRate = 44100;
    double gain = 1.0;
    uint32_t quietFrames = 0;
    uint32_t quietBlockPosition = 0;
    bool quietBlock = true;
    bool sleeping = false;
    bool playing = false;
    bool haveTempo = false;
    uint16_t heldCount = 0;
    uint16_t noteCount = 0;
    uint16_t noteExtent = 0; // One past the last occupied CLAP slot, including pending NOTE_ENDs.
    std::array<uint8_t, 128> keyOrder{};
    std::array<uint8_t, 128> keyVelocity{};
    size_t orderedKeys = 0;
    bool pedal = false;

    void redraw() const
    {
        if (screenOpen.load(std::memory_order_relaxed) && hostScreen)
            hostScreen->request_redraw(host);
    }

    void suggestBank() const
    {
        if (hostRemote && hostRemote->suggest_page)
            hostRemote->suggest_page(host, screen.page());
    }

    bool selectBank(unsigned page)
    {
        if (!screen.select(page)) return false;
        suggestBank();
        redraw();
        return true;
    }

    void applyPatch(bool smooth)
    {
        p800::Patch parsed;
        parsed.parse(patch.data(), patch.size());
        parsed.sub = parameters[Sub].dspValue(values[Sub]);
        parsed.hp_cutoff = parameters[HpCutoff].dspValue(values[HpCutoff]);
        parsed.hp_res = parameters[HpResonance].dspValue(values[HpResonance]);
        if (parsed.unison && std::all_of(std::begin(parsed.unison_pattern), std::end(parsed.unison_pattern),
                                         [](uint8_t v) { return v == 0xff; }))
            std::fill(std::begin(parsed.unison_pattern), std::end(parsed.unison_pattern), 0);
        engine.set_patch(parsed, smooth);
    }

    void updateTempo()
    {
        const double tempo = values[TempoSync] && haveTempo ? hostTempo : parameters[Tempo].value(values[Tempo]);
        engine.set_tempo(tempo);
        fx.set_tempo(tempo);
    }

    void wake()
    {
        quietFrames = 0;
        quietBlockPosition = 0;
        quietBlock = true;
        sleeping = false;
    }

    void forgetKey(int key)
    {
        const auto end = keyOrder.begin() + orderedKeys;
        const auto pos = std::find(keyOrder.begin(), end, key);
        if (pos == end) return;
        std::move(pos + 1, end, pos);
        --orderedKeys;
    }

    void configureVoices(bool replay)
    {
        using p800::Priority;
        const auto mode = values[VoiceMode];
        engine.set_voices(values[Voices]);
        engine.set_unison_voices(2 * (values[UnisonCount] + 1));
        engine.set_poly_unison(mode == 2);
        engine.set_mono(mode == 1 || mode >= 3);
        engine.set_priority(mode == 4 || mode == 6 ? Priority::Low :
                            mode == 5 || mode == 7 ? Priority::High : Priority::Last,
                            mode == 1 || mode >= 6);
        if (!replay) return;
        // A reused CLAP note slot may be older than a note still held.
        // Preserve physical key order when changing the voice budget live.
        engine.choke(-1);
        if (pedal) engine.midi(0xb0, 64, 127);
        for (size_t i = 0; i < orderedKeys; ++i) {
            const int key = keyOrder[i];
            engine.note_on(key, keyVelocity[key]);
        }
    }

    void setFx(Param id)
    {
        const auto& p = parameters[id];
        int raw = p.dspValue(values[id]);
        if (p.storage == Storage::FxChoice)
            raw = p.max == 1 ? raw * 65535 : (raw * 65536 + p.max) / (p.max + 1);
        fx.set(p.index, raw);
    }

    void setOption(Param id)
    {
        switch (id) {
        case Level:
            gain = std::pow(10.0, parameters[Level].value(values[Level]) / 20.0);
            break;
        case Vintage:
        case Spread: {
            const double vintage = values[Vintage] / double(MaxRaw);
            const double spread = 10.0 * values[Spread] / double(MaxRaw);
            const double age = std::max(0.0, 2 * vintage - 1);
            engine.set_character(std::min(1.0, 2 * vintage) + 0.5 * age, age,
                                 spread <= 4 ? spread : 4.0 * std::pow(spread / 4.0, 1.8));
            break;
        }
        case Tune:
            engine.set_master_tune(1200.0 * std::log2(parameters[Tune].value(values[Tune]) / 440.0));
            break;
        case Voices:
        case VoiceMode:
        case UnisonCount:
            configureVoices(true);
            break;
        case ArpMode:
        case ArpOctaves:
        case ArpDivision:
            engine.set_arp(int(values[ArpMode]) - 1, values[ArpOctaves] + 1, values[ArpDivision]);
            break;
        case ArpGate:
            engine.set_arp_gate(parameters[ArpGate].value(values[ArpGate]) / 100.0);
            break;
        case LfoSync:
        case LfoDivision:
            engine.set_lfo_sync(values[LfoSync] != 0, values[LfoDivision]);
            break;
        case Tempo:
        case TempoSync:
            updateTempo();
            break;
        default:
            break;
        }
    }

    void apply(const Snapshot& snapshot)
    {
        const bool modeChanged = values[Unison] != snapshot.values[Unison] ||
            values[VoiceMode] != snapshot.values[VoiceMode] || values[Voices] != snapshot.values[Voices] ||
            values[UnisonCount] != snapshot.values[UnisonCount];
        values = snapshot.values;
        patch = snapshot.preset < 0 ? initPatch : factoryBank[snapshot.preset].patch;
        for (unsigned i = 0; i < ParamCount; ++i) {
            const auto id = static_cast<Param>(i);
            const auto storage = parameters[i].storage;
            if (storage == Storage::Fx16 || storage == Storage::FxChoice)
                setFx(id);
            else if (storage != Storage::Setting)
                writePatch(patch, id, parameters[i].dspValue(values[i]));
            settings.published[i].store(values[i], std::memory_order_relaxed);
        }
        applyPatch(false);
        for (const Param id : {Level, Vintage, Tune, ArpMode, ArpGate, LfoSync, Tempo})
            setOption(id);
        configureVoices(modeChanged);
        settings.publishedPreset.store(snapshot.preset, std::memory_order_relaxed);
        wake();
    }

    void applyPending()
    {
        Snapshot snapshot;
        if (const auto version = settings.next(snapshot)) {
            apply(snapshot);
            settings.applied.store(version);
            redraw();
        }
    }

    void stage(const Snapshot& snapshot)
    {
        settings.stage(snapshot);
        if (hostParams && hostParams->rescan)
            hostParams->rescan(host, CLAP_PARAM_RESCAN_VALUES);
        if (host->request_process)
            host->request_process(host);
        redraw();
    }

    bool edit(clap_id id, double value, const clap_output_events_t* output = nullptr, uint32_t time = 0)
    {
        if (id >= ParamCount || !std::isfinite(value)) return false;
        const auto& param = parameters[id];
        const auto raw = param.raw(value);
        if (raw == values[id]) return false;
        values[id] = raw;
        settings.published[id].store(raw, std::memory_order_relaxed);
        if (param.storage == Storage::Setting)
            setOption(static_cast<Param>(id));
        else if (param.storage == Storage::Fx16 || param.storage == Storage::FxChoice)
            setFx(static_cast<Param>(id));
        else {
            writePatch(patch, static_cast<Param>(id), param.dspValue(raw));
            applyPatch(true);
            if (id == Unison) configureVoices(true);
        }
        if (output && output->try_push) {
            const clap_event_param_value_t event{
                {sizeof(event), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
                id, nullptr, -1, -1, -1, -1, param.value(raw)
            };
            output->try_push(output, &event.header);
        }
        wake();
        redraw();
        return true;
    }

    void reset()
    {
        engine.reset_runtime();
        fx.reset_runtime();
        std::fill_n(notes.begin(), noteExtent, HeldNote{});
        heldKeys.fill(0);
        heldCount = noteCount = noteExtent = 0;
        orderedKeys = 0;
        pedal = false;
        wake();
        haveTempo = playing = false;
        updateTempo();
    }

    static int velocityOf(const clap_event_note_t& event)
    {
        return std::max(1L, std::lround(std::clamp(event.velocity, 0.0, 1.0) * 127));
    }

    void transport(const clap_event_transport_t& transport)
    {
        const bool wasPlaying = playing;
        playing = (transport.flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        haveTempo = (transport.flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite(transport.tempo) && transport.tempo > 0;
        if (haveTempo) hostTempo = std::clamp(transport.tempo, 20.0, 300.0);
        updateTempo();
        if (playing && !wasPlaying && values[TempoSync])
            engine.transport_start();
    }

    void noteOn(const clap_event_note_t& event)
    {
        if (event.port_index != 0 || event.key < 0 || event.key >= 128 ||
            event.channel < 0 || event.channel > 15 || !std::isfinite(event.velocity))
            return;
        for (auto& note : notes) {
            if (note.used) continue;
            note = {event, true, true, false};
            noteExtent = std::max(noteExtent, uint16_t(&note - notes.data() + 1));
            ++heldKeys[event.key];
            ++heldCount;
            ++noteCount;
            // The original voice allocator retriggers an already-held pitch. Keep each
            // CLAP note's gate separately so one release cannot cut another's sustain.
            forgetKey(event.key);
            keyOrder[orderedKeys++] = event.key;
            keyVelocity[event.key] = velocityOf(event);
            engine.note_on(event.key, keyVelocity[event.key]);
            wake();
            return;
        }
    }

    void noteOff(const clap_event_note_t& event, bool choke)
    {
        if (event.port_index == -1 && event.channel == -1 && event.key == -1 && event.note_id == -1) {
            for (unsigned i = 0; i < noteExtent; ++i) {
                auto& note = notes[i];
                note.down = false;
                note.end = choke;
            }
            heldKeys.fill(0);
            heldCount = 0;
            orderedKeys = 0;
            pedal = false;
            if (choke) engine.choke(-1);
            else engine.all_notes_off();
            return;
        }
        for (unsigned i = 0; i < noteExtent; ++i) {
            auto& note = notes[i];
            const auto& n = note.address;
            if (!note.used || (event.port_index != -1 && event.port_index != n.port_index) ||
                (event.channel != -1 && event.channel != n.channel) || (event.key != -1 && event.key != n.key) ||
                (event.note_id != -1 && event.note_id != n.note_id) || (!note.down && !choke))
                continue;
            if (note.down) {
                if (--heldKeys[n.key] == 0) forgetKey(n.key);
                --heldCount;
            }
            note.down = false;
            if (heldKeys[n.key]) {
                note.end = true;
            } else if (choke) {
                engine.choke(n.key);
                note.end = true;
            } else {
                engine.note_off(n.key);
            }
        }
    }

    void sendNoteEnds(const clap_output_events_t* output, uint32_t time)
    {
        if (noteCount == heldCount) return;
        for (unsigned i = 0; i < noteExtent; ++i) {
            auto& note = notes[i];
            if (!note.used || note.down || (!note.end && engine.sounding(note.address.key))) continue;
            auto ended = note.address;
            ended.header = {sizeof(ended), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_END, 0};
            if (ended.note_id == -1 || !output || !output->try_push || output->try_push(output, &ended.header)) {
                note.used = false;
                --noteCount;
            }
        }
        while (noteExtent && !notes[noteExtent - 1].used) --noteExtent;
    }

    void midi(const clap_event_midi_t& midi, const clap_output_events_t* output)
    {
        if (midi.port_index != 0) return;
        const auto status = midi.data[0] & 0xf0;
        const int key = midi.data[1] & 127;
        const int value = midi.data[2] & 127;
        clap_event_note_t note{midi.header, -1, 0, int16_t(midi.data[0] & 15), int16_t(key), value / 127.0};
        if (status == 0x90 && value) noteOn(note);
        else if (status == 0x90 || status == 0x80) noteOff(note, false);
        else if (status == 0xb0 && (key == 120 || key == 123)) {
            note.channel = note.key = -1;
            noteOff(note, key == 120);
        } else if (status == 0xb0) {
            if (key >= 8 && key <= 33) {
                constexpr Param cc[] = {
                    PitchA, MixA, WidthA, PitchB, MixB, WidthB, FineB, Cutoff, Resonance, EnvAmount,
                    FilterRelease, FilterSustain, FilterDecay, FilterAttack, AmpRelease, AmpSustain,
                    AmpDecay, AmpAttack, PolyEnv, PolyOsc, LfoRate, LfoAmount, Glide, AmpVelocity,
                    FilterVelocity, LfoDelay
                };
                const Param id = cc[key - 8];
                edit(id, parameters[id].value(std::llround(value * double(MaxRaw) / 127.0)), output, midi.header.time);
            } else {
                if (key == 64) pedal = value >= 64;
                engine.midi(status, key, value);
            }
        } else {
            engine.midi(status, key, value);
        }
    }

    void event(const clap_event_header_t& header, const clap_output_events_t* output)
    {
        if (header.space_id != CLAP_CORE_EVENT_SPACE_ID) return;
        switch (header.type) {
        case CLAP_EVENT_NOTE_ON:
            if (header.size >= sizeof(clap_event_note_t)) noteOn(reinterpret_cast<const clap_event_note_t&>(header));
            break;
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE:
            if (header.size >= sizeof(clap_event_note_t))
                noteOff(reinterpret_cast<const clap_event_note_t&>(header), header.type == CLAP_EVENT_NOTE_CHOKE);
            break;
        case CLAP_EVENT_MIDI:
            if (header.size >= sizeof(clap_event_midi_t)) midi(reinterpret_cast<const clap_event_midi_t&>(header), output);
            break;
        case CLAP_EVENT_PARAM_VALUE:
            if (header.size >= sizeof(clap_event_param_value_t)) {
                const auto& p = reinterpret_cast<const clap_event_param_value_t&>(header);
                if (p.note_id == -1 && p.port_index == -1 && p.channel == -1 && p.key == -1)
                    edit(p.param_id, p.value);
            }
            break;
        case CLAP_EVENT_TRANSPORT:
            if (header.size >= sizeof(clap_event_transport_t)) transport(reinterpret_cast<const clap_event_transport_t&>(header));
            break;
        case CLAP_EVENT_NOTE_EXPRESSION:
            if (header.size >= sizeof(clap_event_note_expression_t)) {
                const auto& e = reinterpret_cast<const clap_event_note_expression_t&>(header);
                if (!std::isfinite(e.value) || e.key != -1 || e.note_id != -1 || e.port_index > 0) break;
                if (e.expression_id == CLAP_NOTE_EXPRESSION_PRESSURE)
                    engine.midi(0xd0, std::lround(std::clamp(e.value, 0.0, 1.0) * 127), 0);
                else if (e.expression_id == CLAP_NOTE_EXPRESSION_TUNING)
                    engine.set_tuning_expression(std::clamp(e.value, -120.0, 120.0));
            }
            break;
        default:
            break;
        }
    }

    void render(float* left, float* right, uint32_t frames)
    {
        // A fixed quietness window keeps sleep decisions independent of host block splits.
        // The delay line can stay silent for 2.5 seconds between repeats.
        while (frames) {
            if (sleeping) {
                std::fill_n(left, frames, 0.0f);
                std::fill_n(right, frames, 0.0f);
                return;
            }
            const auto chunk = std::min<uint32_t>(frames, mono.size() - quietBlockPosition);
            // An effect switched off fades for 8 ms and then clears its buffers; until then the effects still run.
            const bool wet = !fx.bypassed();
            if (wet) {
                engine.render(mono.data(), chunk);
                fx.process(mono.data(), left, right, chunk);
                uint32_t i = 0;
#if defined(__ARM_NEON)
                if (gain == 1.0) {
                    for (; i + 4 <= chunk; i += 4) {
                        vst1q_f32(left + i, clipUnity(left + i));
                        vst1q_f32(right + i, clipUnity(right + i));
                    }
                }
#endif
                for (; i < chunk; ++i) {
                    left[i] = std::clamp(float(left[i] * gain), -1.0f, 1.0f);
                    right[i] = std::clamp(float(right[i] * gain), -1.0f, 1.0f);
                }
            } else {
                engine.render(left, chunk);
                uint32_t i = 0;
#if defined(__ARM_NEON)
                if (gain == 1.0) {
                    for (; i + 4 <= chunk; i += 4) {
                        const auto samples = clipUnity(left + i);
                        vst1q_f32(left + i, samples);
                        vst1q_f32(right + i, samples);
                    }
                }
#endif
                for (; i < chunk; ++i) {
                    const auto sample = std::clamp(float(left[i] * gain), -1.0f, 1.0f);
                    left[i] = right[i] = sample;
                }
            }
            if (quietBlock) {
                // One audible sample keeps the whole 64-frame window awake.
                for (uint32_t i = 0; i < chunk; ++i) {
                    const float peak = wet ? std::max(std::fabs(left[i]), std::fabs(right[i])) : std::fabs(left[i]);
                    if (!(peak <= 1e-9f)) {
                        quietBlock = false;
                        break;
                    }
                }
            }
            frames -= chunk;
            left += chunk;
            right += chunk;
            quietBlockPosition += chunk;
            if (quietBlockPosition == mono.size()) {
                quietFrames = quietBlock && !heldCount && !engine.sounding() ? quietFrames + mono.size() : 0;
                quietBlock = true;
                quietBlockPosition = 0;
                sleeping = quietFrames >= (wet ? static_cast<uint32_t>(sampleRate * 3) : 256u);
            }
        }
    }
};

Plugin& self(const clap_plugin_t* plugin) { return *static_cast<Plugin*>(plugin->plugin_data); }
Plugin& self(const void* plugin) { return self(static_cast<const clap_plugin_t*>(plugin)); }

const clap_plugin_audio_ports_t audioPorts{
    [](const clap_plugin_t*, bool input) -> uint32_t { return input ? 0 : 1; },
    [](const clap_plugin_t*, uint32_t index, bool input, clap_audio_port_info_t* info) {
        if (input || index != 0 || !info) return false;
        *info = {};
        std::snprintf(info->name, sizeof info->name, "Stereo Out");
        info->channel_count = 2;
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = CLAP_INVALID_ID;
        return true;
    }
};

const clap_plugin_note_ports_t notePorts{
    [](const clap_plugin_t*, bool input) -> uint32_t { return input ? 1 : 0; },
    [](const clap_plugin_t*, uint32_t index, bool input, clap_note_port_info_t* info) {
        if (!input || index != 0 || !info) return false;
        *info = {};
        std::snprintf(info->name, sizeof info->name, "Notes");
        info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
        info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
        return true;
    }
};

const clap_plugin_params_t params{
    [](const clap_plugin_t*) -> uint32_t { return ParamCount; },
    [](const clap_plugin_t*, uint32_t index, clap_param_info_t* info) {
        if (index >= ParamCount || !info) return false;
        const auto& p = parameters[index];
        *info = {};
        info->id = index;
        info->flags = CLAP_PARAM_IS_AUTOMATABLE | CLAP_PARAM_REQUIRES_PROCESS;
        if (p.units == Units::Choice) info->flags |= CLAP_PARAM_IS_STEPPED;
        if (p.choices) info->flags |= CLAP_PARAM_IS_ENUM;
        info->min_value = p.min;
        info->max_value = p.max;
        info->default_value = p.value(defaults[index]);
        std::snprintf(info->name, sizeof info->name, "%s", p.name);
        std::snprintf(info->module, sizeof info->module, "%s", p.module);
        return true;
    },
    [](const clap_plugin_t* p, clap_id id, double* value) {
        if (id >= ParamCount || !value) return false;
        const auto& settings = self(p).settings;
        const bool waiting = settings.written.load() != settings.applied.load();
        *value = parameters[id].value((waiting ? settings.pending : settings.published)[id].load());
        return true;
    },
    [](const clap_plugin_t*, clap_id id, double value, char* text, uint32_t size) {
        return id < ParamCount && std::isfinite(value) && parameters[id].format(parameters[id].raw(value), text, size);
    },
    [](const clap_plugin_t*, clap_id id, const char* text, double* value) {
        if (id >= ParamCount || !text || !value) return false;
        const auto& param = parameters[id];
        if (param.choices) {
            for (int i = 0; i <= param.max; ++i) {
                if (std::strcmp(param.choices[i], text) != 0) continue;
                *value = i;
                return true;
            }
        }
        char* end;
        const double parsed = std::strtod(text, &end);
        if (end == text || !std::isfinite(parsed) || parsed < param.min || parsed > param.max) return false;
        while (*end == ' ') ++end;
        const char* suffix = "";
        switch (param.units) {
        case Units::Percent:
        case Units::Bipolar: suffix = "%"; break;
        case Units::Bpm: suffix = "BPM"; break;
        case Units::Hertz: suffix = "Hz"; break;
        case Units::Decibels: suffix = "dB"; break;
        case Units::Semitones: suffix = "st"; break;
        case Units::Choice: break;
        }
        if (*end && std::strcmp(end, suffix) != 0) return false;
        *value = param.value(param.raw(parsed));
        return true;
    },
    [](const clap_plugin_t* p, const clap_input_events_t* input, const clap_output_events_t*) {
        auto& plugin = self(p);
        plugin.applyPending();
        const auto count = input ? input->size(input) : 0;
        for (uint32_t i = 0; i < count; ++i) {
            const auto* event = input->get(input, i);
            if (event && event->type == CLAP_EVENT_PARAM_VALUE) plugin.event(*event, nullptr);
        }
    }
};

const clap_plugin_remote_controls_t remoteControls{
    [](const clap_plugin_t*) -> uint32_t { return pages.size(); },
    [](const clap_plugin_t*, uint32_t index, clap_remote_controls_page_t* page) {
        if (index >= pages.size() || !page) return false;
        *page = {};
        page->page_id = index;
        std::snprintf(page->section_name, sizeof page->section_name, "%s", pages[index].section);
        std::snprintf(page->page_name, sizeof page->page_name, "%s", pages[index].name);
        std::fill(std::begin(page->param_ids), std::end(page->param_ids), CLAP_INVALID_ID);
        std::copy(pages[index].knobs.begin(), pages[index].knobs.end(), page->param_ids);
        return true;
    }
};

template<typename Stream, typename Transfer, typename Byte>
bool transfer(const Stream* stream, Transfer call, Byte* data, size_t remaining)
{
    while (remaining) {
        const auto count = call(stream, data, remaining);
        if (count <= 0 || uint64_t(count) > remaining) return false;
        data += count;
        remaining -= count;
    }
    return true;
}

// v1 stored the original 94 controls. v2 added the Full/Fast switch.
constexpr unsigned legacyParams = 94;
static_assert(Voices == legacyParams);
constexpr size_t stateBytes = 8 + ParamCount * 4;
const clap_plugin_state_t state{
    [](const clap_plugin_t* p, const clap_ostream_t* stream) {
        if (!stream || !stream->write) return false;
        const auto snapshot = self(p).settings.view();
        std::array<uint8_t, stateBytes> bytes{'P', '8', 'S', 'P', 3, uint8_t(snapshot.preset + 1),
                                              uint8_t(ParamCount & 255), uint8_t(ParamCount >> 8)};
        for (unsigned i = 0; i < ParamCount; ++i)
            for (unsigned byte = 0; byte < 4; ++byte)
                bytes[8 + i * 4 + byte] = snapshot.values[i] >> (byte * 8);
        return transfer(stream, stream->write, bytes.data(), bytes.size());
    },
    [](const clap_plugin_t* p, const clap_istream_t* stream) {
        if (!stream || !stream->read) return false;
        std::array<uint8_t, stateBytes> bytes;
        if (!transfer(stream, stream->read, bytes.data(), 8) || std::memcmp(bytes.data(), "P8SP", 4) ||
            bytes[5] > std::size(factoryBank)) return false;
        const unsigned count = unsigned(bytes[6]) | (unsigned(bytes[7]) << 8);
        const bool legacy = (bytes[4] == 1 && count == legacyParams) ||
                            (bytes[4] == 2 && count == legacyParams + 1);
        if (!legacy && (bytes[4] != 3 || count != ParamCount)) return false;
        if (!transfer(stream, stream->read, bytes.data() + 8, count * 4)) return false;
        uint8_t extra;
        if (stream->read(stream, &extra, 1) != 0) return false;
        Snapshot snapshot{};
        snapshot.preset = int(bytes[5]) - 1;
        for (unsigned i = 0; i < count; ++i) {
            uint32_t value = 0;
            for (unsigned byte = 0; byte < 4; ++byte)
                value |= uint32_t(bytes[8 + i * 4 + byte]) << (byte * 8);
            if (legacy) {
                if (i == Voices) {
                    if (value > 1) return false;
                    continue;
                }
                if (i == VoiceMode && value > 2) return false;
                if (i == UnisonCount) {
                    if (value > 3) return false;
                    value = std::min(value, 1u);
                }
            }
            const auto& param = parameters[i];
            if (param.units == Units::Choice && (value < unsigned(param.min) || value > unsigned(param.max)))
                return false;
            snapshot.values[i] = value;
        }
        if (legacy)
            snapshot.values[Voices] = snapshot.values[VoiceMode] == 1 && !snapshot.values[Unison] ? 1 : 4;
        self(p).stage(snapshot);
        return true;
    }
};

const clap_plugin_preset_load_t presetLoad{
    [](const clap_plugin_t* p, uint32_t kind, const char* location, const char* key) {
        if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location || !key) return false;
        for (unsigned i = 0; i < std::size(factoryBank); ++i) {
            const auto& preset = factoryBank[i];
            if (std::strcmp(key, preset.key) != 0) continue;
            auto& plugin = self(p);
            auto values = settingsFor(preset.patch, preset.hasFx ? preset.fx : initFx);
            values[Voices] = plugin.settings.view().values[Voices];
            plugin.stage({values, int(i)});
            if (plugin.hostPresets && plugin.hostPresets->loaded)
                plugin.hostPresets->loaded(plugin.host, kind, location, key);
            return true;
        }
        return false;
    }
};

void openScreen(Plugin& plugin, int width, int height)
{
    plugin.screenWidth = width;
    plugin.screenHeight = height;
    plugin.screen.invalidate();
    plugin.screenOpen.store(true);
    plugin.suggestBank();
    plugin.redraw();
}

void closeScreen(const void* p)
{
    self(p).screenOpen.store(false);
}

uint32_t renderScreen(Plugin& plugin, const sixteen_screen_surface_t& surface, bool force,
                      sixteen_screen_rect_t& dirty)
{
    const auto snapshot = plugin.settings.view();
    return plugin.screen.render(surface, force, dirty, snapshot.values, snapshot.preset,
                                snapshot.preset < 0 ? "Init" : factoryBank[snapshot.preset].name);
}

bool touchScreen(const void* p, int32_t phase, int32_t x, int32_t y)
{
    if (phase != SIXTEEN_TOUCH_DOWN) return false;
    auto& plugin = self(p);
    const int page = plugin.screen.pageAt(x, y, plugin.screenWidth, plugin.screenHeight);
    if (page < 0) return false;
    plugin.selectBank(page);
    return true;
}

bool turnSelector(const void* p, int32_t delta)
{
    if (!delta) return false;
    auto& plugin = self(p);
    const int count = pages.size();
    plugin.selectBank((int(plugin.screen.page()) + delta % count + count) % count);
    return true;
}

bool pushSelector(const void* p)
{
    self(p).selectBank(0);
    return true;
}

const sixteen_plugin_screen_t screenV2{
    sizeof(sixteen_plugin_screen_t), SIXTEEN_SCREEN_VERSION,
    [](const void*, uint16_t* width, uint16_t* height) {
        *width = Screen::width;
        *height = Screen::height;
        return true;
    },
    [](const void* p, uint16_t w, uint16_t h) { openScreen(self(p), w, h); },
    closeScreen,
    [](const void* p, const sixteen_screen_surface_t* surface, bool force, sixteen_screen_rect_t* dirty,
       uint32_t maxDirty) -> uint32_t {
        if (!surface || !surface->pixels || !dirty || maxDirty == 0 ||
            surface->width == 0 || surface->height == 0 || surface->stride < surface->width)
            return 0;
        return renderScreen(self(p), *surface, force, *dirty);
    },
    touchScreen, turnSelector, pushSelector
};

const sixteen_plugin_screen_v1_t screenV1{
    [](const void* p) { openScreen(self(p), Screen::width, Screen::height); },
    closeScreen,
    [](const void* p, const sixteen_screen_surface_v1_t* surface, bool force) {
        if (!surface || !surface->pixels || surface->width == 0 ||
            surface->height == 0 || surface->stride < surface->width)
            return false;
        sixteen_screen_surface_t s{sizeof(s), SIXTEEN_SCREEN_VERSION, surface->pixels,
                                    surface->width, surface->height, surface->stride, 0, surface->now_ms};
        sixteen_screen_rect_t dirty;
        return renderScreen(self(p), s, force, dirty) != 0;
    },
    touchScreen, turnSelector, pushSelector,
    [](const void* p, uint32_t* ids, char* name) {
        if (!ids || !name) return false;
        const auto& page = pages[self(p).screen.page()];
        std::snprintf(name, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE, "%s", page.name);
        std::copy(page.knobs.begin(), page.knobs.end(), ids);
        return true;
    }
};

bool init(const clap_plugin_t* p)
{
    auto& plugin = self(p);
    const auto* host = plugin.host;
    if (!host->get_extension) return true;
    plugin.hostParams = static_cast<const clap_host_params_t*>(host->get_extension(host, CLAP_EXT_PARAMS));
    plugin.hostRemote = static_cast<const clap_host_remote_controls_t*>(host->get_extension(host, CLAP_EXT_REMOTE_CONTROLS));
    if (!plugin.hostRemote)
        plugin.hostRemote = static_cast<const clap_host_remote_controls_t*>(host->get_extension(host, CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    plugin.hostPresets = static_cast<const clap_host_preset_load_t*>(host->get_extension(host, CLAP_EXT_PRESET_LOAD));
    if (!plugin.hostPresets)
        plugin.hostPresets = static_cast<const clap_host_preset_load_t*>(host->get_extension(host, CLAP_EXT_PRESET_LOAD_COMPAT));
    const auto* screen = static_cast<const sixteen_host_screen_t*>(host->get_extension(host, SIXTEEN_EXT_SCREEN_HOST));
    if (screen && screen->version == SIXTEEN_SCREEN_VERSION && screen->struct_size >= sizeof(*screen) && screen->request_redraw)
        plugin.hostScreen = screen;
    return true;
}

clap_process_status process(const clap_plugin_t* p, const clap_process_t* process)
{
    auto& plugin = self(p);
    if (!process || process->audio_outputs_count != 1 || !process->audio_outputs) return CLAP_PROCESS_ERROR;
    auto& audio = process->audio_outputs[0];
    if (audio.channel_count < 2 || !audio.data32 || !audio.data32[0] || !audio.data32[1]) return CLAP_PROCESS_ERROR;
    audio.constant_mask = 0;
    plugin.applyPending();
    if (process->transport) plugin.transport(*process->transport);

    uint32_t pos = 0;
    const auto* input = process->in_events;
    const auto* output = process->out_events;
    const auto frames = process->frames_count;
    const auto count = input ? input->size(input) : 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto* e = input->get(input, i);
        if (!e || e->time >= frames) continue;
        // Repeating a value needs no render boundary once the controls are
        // settled. During a glide the LFO rate is sampled at that boundary.
        if (e->type == CLAP_EVENT_PARAM_VALUE && e->space_id == CLAP_CORE_EVENT_SPACE_ID &&
            e->size >= sizeof(clap_event_param_value_t) && !plugin.engine.controls_moving()) {
            const auto& edit = *reinterpret_cast<const clap_event_param_value_t*>(e);
            if (edit.param_id < ParamCount && std::isfinite(edit.value) &&
                parameters[edit.param_id].raw(edit.value) == plugin.values[edit.param_id]) continue;
        }
        if (e->time > pos) {
            plugin.render(audio.data32[0] + pos, audio.data32[1] + pos, e->time - pos);
            pos = e->time;
        }
        plugin.event(*e, output);
    }
    if (pos < frames)
        plugin.render(audio.data32[0] + pos, audio.data32[1] + pos, frames - pos);
    if (frames)
        plugin.sendNoteEnds(output, frames - 1);
    return plugin.sleeping && !plugin.noteCount ? CLAP_PROCESS_SLEEP : CLAP_PROCESS_CONTINUE;
}

const void* extension(const clap_plugin_t*, const char* id)
{
    if (!id) return nullptr;
    if (!std::strcmp(id, CLAP_EXT_AUDIO_PORTS)) return &audioPorts;
    if (!std::strcmp(id, CLAP_EXT_NOTE_PORTS)) return &notePorts;
    if (!std::strcmp(id, CLAP_EXT_PARAMS)) return &params;
    if (!std::strcmp(id, CLAP_EXT_STATE)) return &state;
    if (!std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS) || !std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT)) return &remoteControls;
    if (!std::strcmp(id, CLAP_EXT_PRESET_LOAD) || !std::strcmp(id, CLAP_EXT_PRESET_LOAD_COMPAT)) return &presetLoad;
    if (!std::strcmp(id, SIXTEEN_EXT_SCREEN)) return &screenV2;
    if (!std::strcmp(id, SIXTEEN_EXT_SCREEN_V1)) return &screenV1;
    return nullptr;
}

const clap_plugin_factory_t pluginFactory{
    [](const clap_plugin_factory_t*) -> uint32_t { return 1; },
    [](const clap_plugin_factory_t*, uint32_t index) -> const clap_plugin_descriptor_t* {
        return index == 0 ? &descriptor : nullptr;
    },
    [](const clap_plugin_factory_t*, const clap_host_t* host, const char* id) -> const clap_plugin_t* {
        if (!host || !id || std::strcmp(id, pluginId) || !clap_version_is_compatible(host->clap_version))
            return nullptr;
        try {
            auto* plugin = new Plugin(host);
            plugin->clap = {
                &descriptor, plugin, init,
                [](const clap_plugin_t* p) { delete &self(p); },
                [](const clap_plugin_t* p, double rate, uint32_t minFrames, uint32_t maxFrames) {
                    if (!std::isfinite(rate) || rate < 22050 || rate > 384000 || !minFrames || minFrames > maxFrames)
                        return false;
                    auto& plugin = self(p);
                    try {
                        plugin.engine.set_sample_rate(rate);
                        plugin.fx.set_sample_rate(rate);
                    } catch (...) {
                        return false;
                    }
                    plugin.sampleRate = rate;
                    plugin.applyPending();
                    plugin.reset();
                    return true;
                },
                [](const clap_plugin_t*) {},
                [](const clap_plugin_t*) { return true; },
                [](const clap_plugin_t*) {},
                [](const clap_plugin_t* p) { self(p).reset(); },
                process, extension, [](const clap_plugin_t*) {}
            };
            return &plugin->clap;
        } catch (...) {
            return nullptr;
        }
    }
};

struct Provider {
    clap_preset_discovery_provider_t clap;
    const clap_preset_discovery_indexer_t* indexer;
};

const clap_preset_discovery_provider_descriptor_t providerDesc{
    CLAP_VERSION, "com.hdslave.pro8-sp16.factory", "PRO1 Factory Bank A", "mtzvfilm"
};

const clap_preset_discovery_factory_t presetFactory{
    [](const clap_preset_discovery_factory_t*) -> uint32_t { return 1; },
    [](const clap_preset_discovery_factory_t*, uint32_t index) -> const clap_preset_discovery_provider_descriptor_t* {
        return index == 0 ? &providerDesc : nullptr;
    },
    [](const clap_preset_discovery_factory_t*, const clap_preset_discovery_indexer_t* indexer,
       const char* id) -> const clap_preset_discovery_provider_t* {
        if (!indexer || !id || std::strcmp(id, providerDesc.id)) return nullptr;
        auto* provider = new (std::nothrow) Provider{};
        if (!provider) return nullptr;
        provider->indexer = indexer;
        provider->clap = {
            &providerDesc, provider,
            [](const clap_preset_discovery_provider_t* p) {
                const auto* idx = static_cast<Provider*>(p->provider_data)->indexer;
                const clap_preset_discovery_location_t location{
                    CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory Bank A", CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr
                };
                return idx->declare_location(idx, &location);
            },
            [](const clap_preset_discovery_provider_t* p) { delete static_cast<Provider*>(p->provider_data); },
            [](const clap_preset_discovery_provider_t*, uint32_t kind, const char* location,
               const clap_preset_discovery_metadata_receiver_t* receiver) {
                if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN || location || !receiver) return false;
                const clap_universal_plugin_id_t plugin{"clap", pluginId};
                for (const auto& preset : factoryBank) {
                    if (!receiver->begin_preset(receiver, preset.name, preset.key)) break;
                    receiver->add_plugin_id(receiver, &plugin);
                    receiver->set_flags(receiver, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
                }
                return true;
            },
            [](const clap_preset_discovery_provider_t*, const char*) -> const void* { return nullptr; }
        };
        return &provider->clap;
    }
};

} // namespace
} // namespace pro8sp16

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry{
    CLAP_VERSION,
    [](const char*) { return true; },
    [] {},
    [](const char* id) -> const void* {
        if (!id) return nullptr;
        if (!std::strcmp(id, CLAP_PLUGIN_FACTORY_ID)) return &pro8sp16::pluginFactory;
        if (!std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID) || !std::strcmp(id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT))
            return &pro8sp16::presetFactory;
        return nullptr;
    }
};
