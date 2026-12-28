// SPDX-License-Identifier: GPL-3.0-or-later
#include "../parameters.h"
#include <clap/clap.h>
#include <clap/ext/preset-load.h>
#include <clap/ext/remote-controls.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <vector>

using namespace pro8sp16;
#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

struct State {
    std::vector<uint8_t> data;
    size_t pos = 0;
    clap_ostream_t output{this, [](const clap_ostream_t* stream, const void* src, uint64_t n) -> int64_t {
        auto& bytes = static_cast<State*>(stream->ctx)->data;
        const auto p = static_cast<const uint8_t*>(src);
        n = std::min<uint64_t>(n, 5);
        bytes.insert(bytes.end(), p, p + n);
        return n;
    }};
    clap_istream_t input{this, [](const clap_istream_t* stream, void* dest, uint64_t n) -> int64_t {
        auto& s = *static_cast<State*>(stream->ctx);
        n = std::min<uint64_t>({n, 3, s.data.size() - s.pos});
        if (n) std::memcpy(dest, s.data.data() + s.pos, n);
        s.pos += n;
        return n;
    }};
};

int main(int argc, char** argv) {
    CHECK(argc == 2);
    auto module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(module);
    const auto entry = static_cast<const clap_plugin_entry_t*>(dlsym(module, "clap_entry"));
    CHECK(entry && entry->init(argv[1]));
    const auto factory = static_cast<const clap_plugin_factory_t*>(entry->get_factory(CLAP_PLUGIN_FACTORY_ID));
    CHECK(factory && factory->get_plugin_count(factory) == 1);
    const auto desc = factory->get_plugin_descriptor(factory, 0);
    CHECK(!std::strcmp(desc->name, "PRO1"));
    clap_host_t host{};
    host.clap_version = CLAP_VERSION;
    const auto p = factory->create_plugin(factory, &host, desc->id);
    CHECK(p && p->init(p));
    const auto params = static_cast<const clap_plugin_params_t*>(p->get_extension(p, CLAP_EXT_PARAMS));
    const auto state = static_cast<const clap_plugin_state_t*>(p->get_extension(p, CLAP_EXT_STATE));
    const auto pagesApi = static_cast<const clap_plugin_remote_controls_t*>(p->get_extension(p, CLAP_EXT_REMOTE_CONTROLS));
    const auto presets = static_cast<const clap_plugin_preset_load_t*>(p->get_extension(p, CLAP_EXT_PRESET_LOAD));
    CHECK(params && state && presets && pagesApi && params->count(p) == ParamCount);
    CHECK(pagesApi->count(p) == 18);
    bool visible[ParamCount]{};
    for (int i = 0; i < 18; ++i) {
        clap_remote_controls_page_t page{};
        CHECK(pagesApi->get(p, i, &page));
        for (int j = 0; j < 6; ++j) {
            CHECK(page.param_ids[j] < ParamCount);
            visible[page.param_ids[j]] = true;
        }
        if (i == 5) CHECK(page.param_ids[3] == Voices);
    }
    for (bool shown : visible) CHECK(shown);
    clap_param_info_t info{};
    CHECK(params->get_info(p, Voices, &info));
    CHECK(info.min_value == 1 && info.max_value == 4 && info.default_value == 1);
    CHECK(info.flags & CLAP_PARAM_IS_STEPPED);
    auto read = [&](Param id) { double x; return params->get_value(p, id, &x) ? x : -1.0; };
    auto set = [&](Param id, double value) {
        clap_event_param_value_t e{};
        e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = value;
        clap_input_events_t events{&e, [](const clap_input_events_t*) { return 1u; },
            [](const clap_input_events_t* in, uint32_t) { return static_cast<const clap_event_header_t*>(in->ctx); }};
        params->flush(p, &events, nullptr);
    };
    CHECK(read(Voices) == 1);
    set(Voices, 8);
    CHECK(read(Voices) == 4);
    set(Voices, 0);
    CHECK(read(Voices) == 1);
    for (int limit = 1; limit <= 4; ++limit) {
        set(Voices, limit);
        set(Sub, 32);
        set(HpCutoff, 55);
        set(HpResonance, 42);
        State saved, copy;
        CHECK(state->save(p, &saved.output));
        set(Voices, 5 - limit);
        CHECK(state->load(p, &saved.input));
        CHECK(read(Voices) == limit);
        CHECK(state->save(p, &copy.output) && saved.data == copy.data);
        for (int j = 0; j < 100; ++j) {
            char key[8];
            std::snprintf(key, sizeof key, "a%02d", j);
            CHECK(presets->from_location(p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key));
            CHECK(read(Voices) == limit && read(Sub) == 0 && read(HpCutoff) == 0);
        }
        saved.data[8 + Voices * 4] = 8;
        saved.pos = 0;
        CHECK(!state->load(p, &saved.input));
        saved.data[8 + Voices * 4] = limit;
        saved.data.pop_back();
        saved.pos = 0;
        CHECK(!state->load(p, &saved.input));
    }
    for (int version : {1, 2}) {
        State old;
        CHECK(state->save(p, &old.output));
        old.data[4] = version;
        old.data[6] = 93 + version;
        old.data.resize(8 + old.data[6] * 4);
        old.data[8 + UnisonCount * 4] = 3;
        old.data[8 + VoiceMode * 4] = 0;
        if (version == 2) old.data[8 + Voices * 4] = 0;
        CHECK(state->load(p, &old.input));
        CHECK(read(Voices) == 4 && read(UnisonCount) == 1);
        old.data[8 + VoiceMode * 4] = 1;
        old.data[8 + Unison * 4] = 0;
        old.pos = 0;
        CHECK(state->load(p, &old.input) && read(Voices) == 1);
    }
    p->destroy(p);
    entry->deinit();
    dlclose(module);
}
