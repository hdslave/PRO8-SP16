// SPDX-License-Identifier: GPL-3.0-or-later
// Fingerprints from the first PRO1 voice build, before the DSP optimizations.
// Render through the public CLAP API so this also pins the initial patch,
// control scaling, event timing and legato behaviour.
#include "../parameters.h"
#include <clap/clap.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>

using namespace pro8sp16;

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

enum Scene { Lead, Legato, HighPass, Chord, Steal };

struct Events {
    clap_event_note_t notes[4]{};
    clap_event_param_value_t edits[2]{};
    const clap_event_header_t* list[6]{};
    uint32_t count = 0, keys = 0, knobs = 0;

    void note(int key, int time = 0, bool on = true) {
        auto& e = notes[keys++];
        e.header = {sizeof e, uint32_t(time), CLAP_CORE_EVENT_SPACE_ID,
                    uint16_t(on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
        e.note_id = -1;
        e.key = key;
        e.velocity = on ? 0.8 : 0;
        list[count++] = &e.header;
    }
    void edit(Param id, double value) {
        auto& e = edits[knobs++];
        e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = value;
        list[count++] = &e.header;
    }
};

static int render(const clap_plugin_factory_t* factory, Scene scene, uint64_t& hash) {
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    const auto p = factory->create_plugin(factory, &host, factory->get_plugin_descriptor(factory, 0)->id);
    CHECK(p && p->init(p) && p->activate(p, 44100, 1, 512) && p->start_processing(p));
    float left[64], right[64];
    float* channels[]{left, right};
    clap_audio_buffer_t audio{};
    audio.data32 = channels;
    audio.channel_count = 2;
    clap_event_transport_t transport{};
    transport.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_IS_PLAYING;
    transport.tempo = 120;
    clap_process_t block{};
    block.transport = &transport;
    block.frames_count = 64;
    block.audio_outputs = &audio;
    block.audio_outputs_count = 1;
    clap_output_events_t output{nullptr, [](const clap_output_events_t*, const clap_event_header_t*) { return true; }};
    block.out_events = &output;
    hash = 1469598103934665603ULL;
    float peak = 0;
    for (int i = 0; i < 145; ++i) {
        Events events;
        if (i == 0) {
            if (scene == Chord || scene == Steal) events.edit(Voices, 4);
            if (scene == HighPass) {
                events.edit(HpCutoff, 23);
                events.edit(HpResonance, 46);
            }
            events.note(45);
            if (scene == Chord || scene == Steal)
                for (int key : {52, 57, 64}) events.note(key);
        }
        if (scene == Legato) {
            if (i == 32) events.note(57, 7);
            if (i == 64) events.note(57, 15, false);
            if (i == 89) events.note(52, 17);
            if (i == 90) events.note(52, 3, false);
        }
        if (scene == Steal && (i == 80 || i == 81))
            for (int k = 0; k < 4; ++k) events.note(48 + 3 * k + i - 80, 7 + 3 * k);
        if (i == 103) events.note(-1, 0, false);
        clap_input_events_t input{&events,
            [](const clap_input_events_t* e) { return static_cast<const Events*>(e->ctx)->count; },
            [](const clap_input_events_t* e, uint32_t j) { return static_cast<const Events*>(e->ctx)->list[j]; }};
        block.in_events = &input;
        CHECK(p->process(p, &block) != CLAP_PROCESS_ERROR);
        for (unsigned j = 0; j < block.frames_count; ++j) {
            for (float* channel : channels) {
                CHECK(std::isfinite(channel[j]));
                peak = std::max(peak, std::abs(channel[j]));
                uint32_t bits;
                std::memcpy(&bits, &channel[j], sizeof bits);
                for (unsigned b = 0; b < 32; b += 8) {
                    hash ^= (bits >> b) & 255;
                    hash *= 1099511628211ULL;
                }
            }
        }
    }
    p->stop_processing(p);
    p->deactivate(p);
    p->destroy(p);
    CHECK(peak > 0.001f);
    return 0;
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    auto module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(module);
    const auto entry = static_cast<const clap_plugin_entry_t*>(dlsym(module, "clap_entry"));
    CHECK(entry && entry->init(argv[1]));
    const auto factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    CHECK(factory && factory->get_plugin_count(factory) == 1);
    for (auto scene : {Lead, Legato, HighPass, Chord, Steal}) {
        uint64_t hash;
        CHECK(!render(factory, scene, hash));
        std::printf("scene %d  %016llx\n", int(scene), static_cast<unsigned long long>(hash));
        // Different standard libraries supply different initial oscillator phases.
#if defined(__arm__) && defined(__linux__) && __GNUC__ == 11
        constexpr uint64_t reference[]{0x0b3cd1bfdba5001f, 0xe6af41780e31e567, 0xedf98d3bc15ed54b,
                                       0x89eec27286c7e827, 0xbc5266c7d534bd7f};
        CHECK(hash == reference[scene]);
#elif defined(__APPLE__) && defined(__aarch64__) && defined(__clang__)
        constexpr uint64_t reference[]{0x30419cef37915de3, 0x60ddea9f6717ddeb, 0xe0566bd45e482a5b,
                                       0x5ee1cf1514f38c5f, 0x735348a873a1577f};
        CHECK(hash == reference[scene]);
#else
        uint64_t repeat;
        CHECK(!render(factory, scene, repeat) && hash == repeat);
#endif
    }
    entry->deinit();
    dlclose(module);
}
