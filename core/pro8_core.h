// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO8 core: one synth instance (voice engine + effects + edit buffer + settings) and the shared preset library.
// Portable C++17; the OS-specific bits are in core/platform.h. Used by the plugin (plugin/src/pro8_clap.cpp);
// the panel (core/ui.html) talks to it through handle() (JSON messages from the web view) and the js callback
// (JavaScript to evaluate in the web view).
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "../dsp/p800_engine.h"
#include "../dsp/p800_fx.h"
#include "json.h"

namespace pro8 {

using FxVals = std::array<uint16_t, p800fx::FX_N>;

class Core {
public:
    explicit Core(bool plugin);
    ~Core();
    // web view bridge
    std::function<void(const std::string&)> js;    // legacy direct field; prefer set_js() for thread-safe updates
    void set_js(std::function<void(const std::string&)> fn);
    void handle(const Json& m);                    // a message from the panel (UI thread)
    void handle_json(const std::string& m);
    void ui_ready();                               // push the whole state to a freshly loaded panel
    // audio (render thread)
    void set_sample_rate(double sr);
    void reset();
    void all_notes_off();
    void render(float* L, float* R, int n);        // stereo out, engine + effects + volume
    void note(int n, int vel, bool on);
    void midi(uint8_t st, uint8_t d1, uint8_t d2); // CCs follow the PRO-800 MIDI map, the rest goes to the engine
    static bool is_panel_cc(int cc);               // a CC that moves the panel (edit buffer + UI: main thread); others are audio-thread safe
    void midi_clock(double seconds = 0);           // 0xF8 from a DAW (standalone SYNC TO DAW); 0 = now
    void midi_start();                             // 0xFA
    bool set_host_tempo(double bpm, bool playing_started);   // plugin: audio thread; returns true when UI BPM display needs refresh
    void push_host_bpm();                                    // plugin: main thread UI update after set_host_tempo()
    bool poll_cc_ui();                                       // plugin: audio thread; returns true when throttled CC UI needs trailing sync
    void flush_cc_ui();                                      // plugin: main thread UI sync after CC burst
    // plugin state (patch, FX, program, settings, arpeggiator) as JSON
    std::string get_state();
    bool set_state(const std::string& d);
    std::mutex m;                                  // guards engine / FX against the render thread
private:
    bool plugin;
    p800::Engine eng; p800fx::FX fx;
    std::vector<uint8_t> patch; int prog = 0; FxVals fxcur;
    std::mutex control_m, js_m;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
    std::atomic<double> gain{1.0}, bpm{120.0};
    double ui_bpm = 120;
    std::atomic<bool> daw_sync{false};
    struct Settings { double vint = 0.5, spread = 1.5, tune = 440; int voices = 8, uni = 8; bool polyuni = false, mono = false; } st;
    struct Arp { int mode = -1, oct = 1, div = 6, lfos = 0, lfod = 4; } arp;
    std::vector<float> mono;
    double clk_last = 0, clk_avg = 0, clk_win[48] = {}, last_cc_ui = 0;
    int clk_n = 0, clk_wn = 0, clk_wi = 0, clk_jump = 0;
    std::atomic<double> clk_shown{-1.0};
    std::atomic<bool> cc_ui_dirty{false};
    std::atomic<int64_t> cc_ui_ms{0};
    void eval_js(const std::string& code);
    void apply_engine(bool knob = false);
    void apply_fx();
    void apply_settings();
    bool load_prog(int n);
    void push_patch();
    void push_fx();
    void push_settings();
    bool panel_cc(int cc, int val);
    void send_list();
};

// preset library: banks A..Z x 100 slots, one .syx per bank in platform::banks_dir()
// first start (no bank files yet): seed(bank 0..25, bytes) supplies the factory banks shipped with the plugin
using SeedFn = std::function<bool(int bank, std::vector<uint8_t>& data)>;
void library_init(const SeedFn& seed);

}  // namespace pro8
