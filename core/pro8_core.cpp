// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// PRO8 core - see pro8_core.h (portable C++17; OS calls go through core/platform.h)
#include "pro8_core.h"
#include "platform.h"
#include "basic_patch.h"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <tuple>

namespace fs = std::filesystem;

namespace pro8 {

// ---------------------------------------------------------------- patch fields (decoded SysEx offsets, docs/MIDI_MAP.md CCs)
struct Field { int off; bool cont; int cc; int ccf; };
static const std::map<std::string, Field> FIELDS = {
    {"freq_a", {5, 1, 8, 80}}, {"vol_a", {7, 1, 9, 81}}, {"pw_a", {9, 1, 10, 82}}, {"freq_b", {11, 1, 11, 83}},
    {"vol_b", {13, 1, 12, 84}}, {"pw_b", {15, 1, 13, 85}}, {"fine_b", {17, 1, 14, 86}}, {"cutoff", {19, 1, 15, 87}},
    {"res", {21, 1, 16, 88}}, {"fenv_amt", {23, 1, 17, 89}}, {"fe_r", {25, 1, 18, 90}}, {"fe_s", {27, 1, 19, 91}},
    {"fe_d", {29, 1, 20, 92}}, {"fe_a", {31, 1, 21, 93}}, {"ae_r", {33, 1, 22, 94}}, {"ae_s", {35, 1, 23, 95}},
    {"ae_d", {37, 1, 24, 100}}, {"ae_a", {39, 1, 25, 101}}, {"pm_env", {41, 1, 26, 102}}, {"pm_oscb", {43, 1, 27, 103}},
    {"lfo_freq", {45, 1, 28, 104}}, {"lfo_amt", {47, 1, 29, 105}}, {"glide", {49, 1, 30, 106}}, {"amp_vel", {51, 1, 31, 107}},
    {"filt_vel", {53, 1, 32, 108}}, {"mod_delay", {76, 1, 33, 109}}, {"vib_speed", {78, 1, -1, -1}}, {"vib_amt", {80, 1, -1, -1}},
    {"detune", {82, 1, -1, -1}}, {"noise", {142, 1, 37, -2}}, {"vca_at", {144, 1, -1, -1}}, {"vcf_at", {146, 1, -1, -1}},
    {"lfo_at", {166, 1, -1, -1}}, {"pitch_range", {171, 1, -1, -1}},
    {"saw_a", {55, 0, -1, -1}}, {"tri_a", {56, 0, -1, -1}}, {"sqr_a", {57, 0, -1, -1}}, {"saw_b", {58, 0, -1, -1}},
    {"tri_b", {59, 0, -1, -1}}, {"sqr_b", {60, 0, -1, -1}}, {"sync", {61, 0, -1, -1}}, {"pm_freq", {62, 0, -1, -1}},
    {"pm_filt", {63, 0, -1, -1}}, {"lfo_shape", {64, 0, -1, -1}}, {"lfo_range", {65, 0, -1, -1}}, {"lfo_target", {66, 0, -1, -1}},
    {"keytrk", {67, 0, -1, -1}}, {"fe_shape", {68, 0, -1, -1}}, {"fe_speed", {69, 0, -1, -1}}, {"ae_shape", {70, 0, -1, -1}},
    {"unison", {71, 0, -1, -1}}, {"bend_target", {72, 0, -1, -1}}, {"freqmode_a", {74, 0, -1, -1}}, {"freqmode_b", {75, 0, -1, -1}},
    {"mw_target", {84, 0, -1, -1}}, {"ae_speed", {148, 0, -1, -1}}, {"glide_mode", {170, 0, -1, -1}}};
static const std::map<std::string, std::pair<int, int>> STEP_CC = {   // stepped parameters with a panel CC: state = val * N / 128
    {"saw_a", {48, 2}}, {"tri_a", {49, 2}}, {"sqr_a", {50, 2}}, {"saw_b", {51, 2}}, {"tri_b", {52, 2}}, {"sqr_b", {53, 2}},
    {"sync", {54, 2}}, {"pm_freq", {55, 2}}, {"pm_filt", {56, 2}}, {"unison", {65, 2}}, {"keytrk", {60, 3}}, {"lfo_shape", {57, 6}}};
static const uint8_t HDR[] = {0xF0, 0x00, 0x20, 0x32, 0x00, 0x01, 0x24, 0x00};

// ---------------------------------------------------------------- SysEx helpers
static std::vector<uint8_t> enc78(const std::vector<uint8_t>& d) {
    std::vector<uint8_t> o;
    for (size_t i = 0; i < d.size(); i += 7) {
        uint8_t msb = 0; size_t n = std::min<size_t>(7, d.size() - i);
        for (size_t j = 0; j < n; ++j) msb |= ((d[i + j] >> 7) & 1) << j;
        o.push_back(msb); for (size_t j = 0; j < n; ++j) o.push_back(d[i + j] & 0x7F);
    }
    return o;
}
static std::vector<uint8_t> dec87(const uint8_t* d, size_t n) {
    std::vector<uint8_t> o;
    for (size_t i = 0; i < n; i += 8) { uint8_t msb = d[i]; for (size_t j = 1; j < 8 && i + j < n; ++j) o.push_back(d[i + j] | (((msb >> (j - 1)) & 1) << 7)); }
    return o;
}
// Patches from older editors/firmware (format 0x6E, or 0x6F written short): 16-byte name, LFO AT, the unit's defaults
static std::vector<uint8_t> normalize_patch(std::vector<uint8_t> d) {
    if (d.size() < 150) return d;
    bool ok = d.size() >= 173 && d[4] == 0x6F;
    for (int k = 150; ok && k < 166; ++k) if (d[k] != 0 && (d[k] < 32 || d[k] > 126)) ok = false;
    if (ok) { d.resize(173); return d; }
    size_t k = 150; while (k < d.size() && k < 166 && d[k] >= 32 && d[k] < 127) ++k;
    size_t j = (k < d.size() && d[k] == 0) ? k + 1 : k;
    int lfo_at = 0; if (j + 1 < d.size() && d[j] < 128 && d[j + 1] < 128 && (d[j] | d[j + 1]) && j + 1 < 168) lfo_at = d[j] | (d[j + 1] << 8);
    std::vector<uint8_t> o(d.begin(), d.begin() + 150);
    for (size_t q = 150; q < 166; ++q) o.push_back(q < k ? d[q] : 0);
    // a short 0x6F dump is zero-filled like the unit does; an old 0x6E dump gets the unit's defaults (reference C4, range 12)
    if (d[4] == 0x6F) { o.push_back(lfo_at & 255); o.push_back(lfo_at >> 8); for (int q = 0; q < 5; ++q) o.push_back(0); }
    else { o.push_back(lfo_at & 255); o.push_back(lfo_at >> 8); o.push_back(0); o.push_back(3); o.push_back(0); o.push_back(0x00); o.push_back(0x60); }
    // the unit plays an old-format LFO amount 2048 lower than the same value in 0x6F (measured 25.11)
    if (d[4] == 0x6E) { int la = o[47] | (o[48] << 8); la = std::max(0, la - 2048); o[47] = la & 255; o[48] = la >> 8; }
    o[4] = 0x6F; return o;
}
static std::string patch_name(const std::vector<uint8_t>& p) {
    std::string nm; for (int i = 150; i < 166 && i < (int)p.size() && p[i] >= 32 && p[i] < 127; ++i) nm += (char)p[i];
    while (!nm.empty() && nm.back() == ' ') nm.pop_back(); return nm;
}
static void set_name(std::vector<uint8_t>& p, const std::string& name) {   // 16 ASCII characters, upper case; others -> '?'
    p.resize(173, 0); std::string c;
    for (unsigned char ch : name) { if ((ch & 0xC0) == 0x80) continue; c += ch >= 32 && ch < 127 ? (char)std::toupper(ch) : '?'; }
    int L = (int)c.size(); for (int i = 0; i < 16; ++i) p[150 + i] = i < L ? (uint8_t)c[i] : 0;
}
static constexpr size_t MaxFileBytes = 16 * 1024 * 1024;
static constexpr size_t MaxStateBytes = 2 * 1024 * 1024;
static double bounded(double v, double lo, double hi, double def) {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
}
static std::string sanitize_filename(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            out += '_';
        else
            out += (char)c;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    return out.empty() ? std::string("patch") : out;
}
static std::string js_str(const std::string& s) { return json_quote(s); }

// ---------------------------------------------------------------- FX block in .syx: F0 7D 'P' '8' 'F' 'X' 01 lo hi <enc78 20 x 16-bit> F7
// 0x7D is the non-commercial manufacturer ID: the PRO-800 ignores it, the file still loads on the unit
static const uint8_t FXHDR[] = {0xF0, 0x7D, 'P', '8', 'F', 'X', 0x01};
static FxVals fx_default() { FxVals v; std::copy(p800fx::FX_DEFAULT, p800fx::FX_DEFAULT + p800fx::FX_N, v.begin()); return v; }
static std::vector<uint8_t> fx_msg(int n, const FxVals& v) {
    std::vector<uint8_t> d; for (auto x : v) { d.push_back(x & 255); d.push_back(x >> 8); }
    std::vector<uint8_t> m(FXHDR, FXHDR + 7); m.push_back(n & 127); m.push_back((n >> 7) & 127);
    auto e = enc78(d); m.insert(m.end(), e.begin(), e.end()); m.push_back(0xF7); return m;
}
static bool fx_parse(const uint8_t* m, size_t len, FxVals& v) {
    if (len < 12 || !std::equal(FXHDR, FXHDR + 7, m)) return false;
    auto d = dec87(m + 9, len - 10); if (d.size() < 2 * p800fx::FX_N) return false;
    for (int k = 0; k < p800fx::FX_N; ++k) v[k] = d[2 * k] | (d[2 * k + 1] << 8); return true;
}
static std::vector<uint8_t> patch_msg(int n, const std::vector<uint8_t>& p) {
    std::vector<uint8_t> m(HDR, HDR + 8); m.push_back(0x78); m.push_back(n & 127); m.push_back((n >> 7) & 127);
    auto e = enc78(p); m.insert(m.end(), e.begin(), e.end()); m.push_back(0xF7); return m;
}
// .fxp / .fxb: the VST preset / bank container with an opaque chunk, plugin ID 'PrO8'
// program chunk: 'P8PS' 01 + 173 patch bytes + 40 FX bytes; bank chunk: 'P8BK' 01 count + count x (slot, 173 + 40)
static void be32(std::vector<uint8_t>& o, uint32_t v) { o.push_back(v >> 24); o.push_back(v >> 16); o.push_back(v >> 8); o.push_back(v); }
static uint32_t rd32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put_prog(std::vector<uint8_t>& c, const std::vector<uint8_t>& p, const FxVals& f) {
    auto q = p; q.resize(173, 0); c.insert(c.end(), q.begin(), q.end()); for (auto x : f) { c.push_back(x & 255); c.push_back(x >> 8); }
}
static void finish_ccnk(std::vector<uint8_t>& o) { uint32_t sz = (uint32_t)o.size() - 8; o[4] = sz >> 24; o[5] = sz >> 16; o[6] = sz >> 8; o[7] = sz; }
static std::vector<std::vector<uint8_t>> parse_syx(const std::vector<uint8_t>& data, std::vector<int>* nums, std::vector<FxVals>* fxs) {
    std::vector<std::vector<uint8_t>> out; if (data.empty()) return out;
    const uint8_t* raw = data.data(); size_t N = data.size();
    for (size_t i = 0; i < N; ++i) if (raw[i] == 0xF0) { size_t j = i; while (j < N && raw[j] != 0xF7) ++j;
        FxVals fv; if (fxs && j < N && !out.empty() && fx_parse(raw + i, j - i + 1, fv)) { (*fxs)[out.size() - 1] = fv; i = j; continue; }
        if (j < N && j - i > 160 && std::equal(HDR, HDR + 8, raw + i) && raw[i + 8] == 0x78 && !(raw[i + 9] == 0x7E && raw[i + 10] == 0x03)) {
            auto dec = dec87(raw + i + 11, j - i - 11);
            if (dec.size() >= 150) {
                if (nums) nums->push_back(raw[i + 9] | (raw[i + 10] << 7));
                out.push_back(normalize_patch(std::move(dec)));
                if (fxs) fxs->push_back(fx_default());
            }
        }
        i = j; }
    return out;
}
static std::vector<uint8_t> make_fxp(const std::vector<uint8_t>& p, const FxVals& f) {
    std::vector<uint8_t> c = {'P', '8', 'P', 'S', 1}; put_prog(c, p, f);
    std::vector<uint8_t> o = {'C', 'c', 'n', 'K'}; be32(o, 0); o.insert(o.end(), {'F', 'P', 'C', 'h'}); be32(o, 1); o.insert(o.end(), {'P', 'r', 'O', '8'});
    be32(o, 1); be32(o, 0); char nm[28] = {0}; std::string n = patch_name(p); memcpy(nm, n.c_str(), std::min<size_t>(27, n.size()));
    o.insert(o.end(), nm, nm + 28); be32(o, (uint32_t)c.size()); o.insert(o.end(), c.begin(), c.end()); finish_ccnk(o);
    return o;
}

// ---------------------------------------------------------------- files (UTF-8 paths)
static fs::path upath(const std::string& s) { return fs::u8path(s); }
static bool file_exists(const std::string& p) { std::error_code ec; return fs::is_regular_file(upath(p), ec); }
static std::vector<uint8_t> read_file(const std::string& p) {
    std::ifstream f(upath(p), std::ios::binary); if (!f) return {};
    std::vector<uint8_t> out;
    char buf[4096];
    while (f.read(buf, sizeof buf) || f.gcount()) {
        const size_t n = (size_t)f.gcount();
        if (n > MaxFileBytes - out.size()) return {};
        out.insert(out.end(), (const uint8_t*)buf, (const uint8_t*)buf + n);
    }
    return f.eof() && !f.bad() ? out : std::vector<uint8_t>{};
}
static bool write_file(const std::string& p, const std::vector<uint8_t>& d) {   // atomic: unique temp file + rename
    static std::atomic<uint64_t> tmpSeq{0};
    fs::path dst = upath(p);
    fs::path tmp = upath(dst.u8string() + ".tmp." + std::to_string(++tmpSeq) + "." + std::to_string((uintptr_t)&d));
    bool ok = false;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (f) {
            f.write((const char*)d.data(), (std::streamsize)d.size());
            f.flush();
            ok = f.good();
        }
    }
    std::error_code ec;
    if (ok) fs::rename(tmp, dst, ec);
    if (!ok || ec) { std::error_code rmEc; fs::remove(tmp, rmEc); return false; }
    return true;
}
static void remove_file(const std::string& p) { std::error_code ec; fs::remove(upath(p), ec); }
static std::string lower_ext(const std::string& p) {
    std::string e = upath(p).extension().u8string(); if (!e.empty() && e[0] == '.') e.erase(0, 1);
    for (auto& c : e) c = (char)std::tolower((unsigned char)c); return e;
}
static double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static std::string fmt(const char* f, ...) {
    char b[512]; va_list ap; va_start(ap, f); std::vsnprintf(b, sizeof b, f, ap); va_end(ap); return b;
}

// ---------------------------------------------------------------- library (shared by all instances)
// Shared preset data is initialized on first use by any plug-in instance.
static std::mutex& lib_mutex() { static std::mutex m; return m; }
static std::map<int, std::vector<uint8_t>>& lib_patches() { static std::map<int, std::vector<uint8_t>> m; return m; }   // bank * 100 + slot -> patch
static std::map<int, FxVals>& lib_fx() { static std::map<int, FxVals> m; return m; }
#define libm lib_mutex()
#define bankfile lib_patches()
#define bankfx lib_fx()
static std::string lib_dir() {
    std::string d = platform::banks_dir(); std::error_code ec; fs::create_directories(upath(d), ec); return d;
}
static std::string bank_path(int b) { return (upath(lib_dir()) / fmt("%c.syx", 'A' + b)).u8string(); }
static std::vector<uint8_t> bank_data(int b, int numbase) {
    std::vector<uint8_t> d;
    for (int i = 0; i < 100; ++i) { auto it = bankfile.find(b * 100 + i); if (it == bankfile.end()) continue;
        auto m = patch_msg(numbase + i, it->second); d.insert(d.end(), m.begin(), m.end());
        auto f = bankfx.find(b * 100 + i); if (f != bankfx.end()) { auto fm = fx_msg(numbase + i, f->second); d.insert(d.end(), fm.begin(), fm.end()); } }
    return d;
}
static void save_bank(int b) { auto d = bank_data(b, 0); if (!d.empty()) write_file(bank_path(b), d); else remove_file(bank_path(b)); }
static std::vector<uint8_t> make_fxb(int b) {
    std::vector<uint8_t> c = {'P', '8', 'B', 'K', 1, 0}; int cnt = 0;
    for (int i = 0; i < 100; ++i) { auto it = bankfile.find(b * 100 + i); if (it == bankfile.end()) continue; ++cnt; c.push_back(i);
        auto f = bankfx.find(b * 100 + i); put_prog(c, it->second, f != bankfx.end() ? f->second : fx_default()); }
    c[5] = cnt;
    std::vector<uint8_t> o = {'C', 'c', 'n', 'K'}; be32(o, 0); o.insert(o.end(), {'F', 'B', 'C', 'h'}); be32(o, 2); o.insert(o.end(), {'P', 'r', 'O', '8'});
    be32(o, 1); be32(o, cnt); for (int i = 0; i < 4; ++i) be32(o, 0); o.insert(o.end(), 112, 0);   // current program + future[124]
    be32(o, (uint32_t)c.size()); o.insert(o.end(), c.begin(), c.end()); finish_ccnk(o);
    return o;
}
static std::vector<std::tuple<int, std::vector<uint8_t>, FxVals>> read_fx_file(const std::vector<uint8_t>& d) {
    std::vector<std::tuple<int, std::vector<uint8_t>, FxVals>> out; if (d.size() < 60) return out;
    const uint8_t* q = d.data(); size_t N = d.size();
    if (memcmp(q, "CcnK", 4) || memcmp(q + 16, "PrO8", 4)) return out;
    size_t off = !memcmp(q + 8, "FPCh", 4) ? 56 : !memcmp(q + 8, "FBCh", 4) ? 156 : 0; if (!off || off + 4 > N) return out;
    uint32_t cs = rd32(q + off); const uint8_t* c = q + off + 4; if (off + 4 + cs > N || cs < 5) return out;
    const size_t PL = 173 + 2 * p800fx::FX_N;
    auto prog = [&](const uint8_t* x) { std::vector<uint8_t> p(x, x + 173); FxVals f; for (int k = 0; k < p800fx::FX_N; ++k) f[k] = x[173 + 2 * k] | (x[174 + 2 * k] << 8); return std::make_pair(p, f); };
    if (!memcmp(c, "P8PS", 4) && cs >= 5 + PL) { auto [p, f] = prog(c + 5); out.push_back({-1, p, f}); }
    if (!memcmp(c, "P8BK", 4) && cs >= 6) { int cnt = c[5]; for (int k = 0; k < cnt && 6 + k * (PL + 1) + PL + 1 <= cs; ++k) { const uint8_t* x = c + 6 + k * (PL + 1); auto [p, f] = prog(x + 1); out.push_back({x[0], p, f}); } }
    return out;
}
static int import_bank(const std::vector<uint8_t>& data, int b) {
    std::vector<int> nums; std::vector<FxVals> fxs; auto ps = parse_syx(data, &nums, &fxs); if (ps.empty()) return 0;
    for (int i = 0; i < 100; ++i) { bankfile.erase(b * 100 + i); bankfx.erase(b * 100 + i); }
    std::set<int> u; for (int n : nums) u.insert(n % 100); bool byNum = u.size() == nums.size();
    for (size_t k = 0; k < ps.size() && k < 100; ++k) { auto p = ps[k]; p.resize(173, 0); int n = b * 100 + (byNum ? nums[k] % 100 : (int)k); bankfile[n] = p; bankfx[n] = fxs[k]; }
    save_bank(b); return (int)std::min<size_t>(ps.size(), 100);
}
void library_init(const SeedFn& seed) {
    std::lock_guard<std::mutex> l(libm);
    static bool done = false; if (done) return; done = true;
    bool any = false;
    for (int b = 0; b < 26; ++b) if (file_exists(bank_path(b))) any = true;
    if (!any && seed)   // first start: the seed banks shipped with the plugin
        for (int b = 0; b < 26; ++b) { std::vector<uint8_t> d; if (seed(b, d) && !d.empty()) write_file(bank_path(b), d); }
    for (int b = 0; b < 26; ++b) if (file_exists(bank_path(b))) {
        std::vector<int> nums; std::vector<FxVals> fxs; auto ps = parse_syx(read_file(bank_path(b)), &nums, &fxs);
        for (size_t k = 0; k < ps.size(); ++k) { auto p = ps[k]; p.resize(173, 0); bankfile[b * 100 + nums[k] % 100] = p; bankfx[b * 100 + nums[k] % 100] = fxs[k]; } }
}
static bool pref(const char* k, double& v) { return platform::pref_get(k, v); }
static void save_pref(const char* k, double v) { platform::pref_set(k, v); }

// ---------------------------------------------------------------- instance
Core::Core(bool plug) : plugin(plug), eng(48000), fx(48000) {
    mono.reserve(4096);
    patch.assign(PRO8_BASIC_PATCH, PRO8_BASIC_PATCH + 173); fxcur = fx_default();
    eng.set_calibrated_output(true);
    double v;   // new instances start from the last settings used
    if (pref("vintage", v)) st.vint = bounded(v, 0.0, 1.0, 0.5);
    if (pref("spread", v)) st.spread = bounded(v, 0.0, 10.0, 1.5);
    if (pref("tune", v)) st.tune = bounded(v, 415.0, 465.0, 440.0);
    if (pref("voices", v)) st.voices = (int)bounded(v, 1.0, (double)p800::NV, 8.0);
    if (pref("univoices", v)) st.uni = (int)bounded(v, 1.0, (double)p800::NV_HW, 8.0);
    st.polyuni = pref("polyuni", v) && v != 0; st.mono = pref("mono", v) && v != 0;
    daw_sync.store(plugin ? (pref("hostsync", v) ? v != 0 : true) : (pref("dawsync", v) && v != 0), std::memory_order_relaxed);
    apply_settings(); apply_engine(); apply_fx();
    {
        std::lock_guard<std::mutex> l(libm);
        if (bankfile.count(0)) { patch = bankfile[0]; patch.resize(173, 0); prog = 0; if (bankfx.count(0)) fxcur = bankfx[0]; }
    }
    apply_engine(); apply_fx();
}
Core::~Core() {
    if (alive) alive->store(false, std::memory_order_release);
}
void Core::set_js(std::function<void(const std::string&)> fn) {
    std::lock_guard<std::mutex> l(js_m);
    js = std::move(fn);
}
void Core::eval_js(const std::string& code) {
    std::function<void(const std::string&)> cb;
    { std::lock_guard<std::mutex> l(js_m); cb = js; }
    if (cb) cb(code);
}
void Core::handle_json(const std::string& msg) {
    if (msg.size() <= 2 * MaxStateBytes) handle(Json::parse(msg));
}
void Core::apply_engine(bool knob) { p800::Patch p; p.parse(patch.data(), patch.size()); std::lock_guard<std::mutex> l(m); eng.set_patch(p, knob); }
void Core::apply_fx() { std::lock_guard<std::mutex> l(m); for (int k = 0; k < p800fx::FX_N; ++k) fx.set(k, fxcur[k]); }
void Core::apply_settings() {
    // VINTAGE slider 0..1: 0..0.5 brings in the measured traits of the eight voices (0.5 = the instrument as measured);
    // above 0.5 the traits grow by up to 50 % plus random per-note detune / cutoff scatter / stronger drift.
    // OSC SPREAD 0..10: up to 4 = x the measured spread, above 4 it grows faster (10 -> ~21x).
    double e = std::max(0.0, 2 * st.vint - 1), sp = st.spread <= 4 ? st.spread : 4.0 * std::pow(st.spread / 4.0, 1.8);
    const double curBpm = bpm.load(std::memory_order_relaxed);
    std::lock_guard<std::mutex> l(m);
    eng.set_character(std::min(1.0, 2 * st.vint) + 0.5 * e, e, sp); eng.set_master_tune(1200.0 * std::log2(st.tune / 440.0));
    eng.set_voices(st.voices); eng.set_unison_voices(st.uni); eng.set_poly_unison(st.polyuni); eng.set_mono(st.mono);
    eng.set_arp(arp.mode, arp.oct, arp.div); eng.set_lfo_sync(arp.lfos != 0, arp.lfod); eng.set_tempo(curBpm); fx.set_tempo(curBpm);
}
void Core::set_sample_rate(double sr) {
    std::lock_guard<std::mutex> l(m);
    if (mono.capacity() < 4096) mono.reserve(4096);
    eng.set_sample_rate(sr); fx.set_sample_rate(sr);
}
void Core::reset() { std::lock_guard<std::mutex> l(m); eng.reset(); fx.reset(); }
void Core::all_notes_off() { std::lock_guard<std::mutex> l(m); eng.all_notes_off(); }
void Core::render(float* L, float* R, int n) {
    if (n <= 0) return;
    std::lock_guard<std::mutex> l(m);
    if (fx.bypassed()) {   // all effects off and faded out: the effects would copy the engine output to both sides
        eng.render(L, n);
        const double g = gain.load(std::memory_order_relaxed);
        bool invalid = false;
        for (int i = 0; i < n; ++i) {
            const float v = (float)(L[i] * g);
            if (std::isfinite(v)) L[i] = R[i] = std::clamp(v, -1.0f, 1.0f);
            else { L[i] = R[i] = 0.0f; invalid = true; }
        }
        if (invalid) { eng.reset(); fx.reset(); }
        return;
    }
    if ((int)mono.size() < n) mono.resize(n);
    eng.render(mono.data(), n); fx.process(mono.data(), L, R, n);
    const double g = gain.load(std::memory_order_relaxed);
    bool invalid = false;
    for (int i = 0; i < n; ++i) {
        const float lv = (float)(L[i] * g), rv = (float)(R[i] * g);
        if (std::isfinite(lv) && std::isfinite(rv)) { L[i] = std::clamp(lv, -1.0f, 1.0f); R[i] = std::clamp(rv, -1.0f, 1.0f); }
        else { L[i] = R[i] = 0.0f; invalid = true; }
    }
    if (invalid) { eng.reset(); fx.reset(); }
}
void Core::note(int n, int v, bool on) { std::lock_guard<std::mutex> l(m); if (on) eng.note_on(n, v); else eng.note_off(n); }
bool Core::is_panel_cc(int cc) {
    if (cc == 74 || cc == 75 || cc == 76) return true;
    for (auto& [k, f] : FIELDS) if (f.cc == cc) return true;
    for (auto& [k, sc] : STEP_CC) if (sc.first == cc) return true;
    return false;
}
bool Core::panel_cc(int cc, int val) {   // CCs of the PRO-800 MIDI map move the patch like its panel
    bool hit = false, shouldPush = false;
    {
        std::lock_guard<std::mutex> cl(control_m);
        for (auto& [k, f] : FIELDS) if (f.cc == cc) { int v = (int)std::lround(val * 65535.0 / 127.0); patch[f.off] = v & 255; patch[f.off + 1] = v >> 8; hit = true; }
        for (auto& [k, sc] : STEP_CC) if (sc.first == cc) {
            const uint8_t sv = (uint8_t)std::min(sc.second - 1, val * sc.second / 128);
            patch[FIELDS.at(k).off] = sv;
            if (k == "unison" && sv) {
                bool allff = true; for (int i = 87; i < 94; ++i) allff &= patch[i] == 0xFF;
                if (allff) for (int i = 87; i < 94; ++i) patch[i] = 0;
            }
            hit = true;
        }
        if (cc == 74 || cc == 75 || cc == 76) { int bit = cc == 74 ? 1 : cc == 75 ? 2 : 4; uint8_t& t = patch[FIELDS.at("lfo_target").off]; t = val >= 64 ? (t | bit) : (t & ~bit); hit = true; }
        if (!hit) return false;
        apply_engine(true);
        double now = now_s();
        if (now - last_cc_ui > 0.03) {
            last_cc_ui = now;
            cc_ui_ms.store(now_ms(), std::memory_order_relaxed);
            cc_ui_dirty.store(false, std::memory_order_relaxed);
            shouldPush = true;
        } else {
            cc_ui_dirty.store(true, std::memory_order_release);
        }
    }
    if (shouldPush) push_patch();   // ~30 ms UI refresh, outside locks
    return true;
}
bool Core::poll_cc_ui() {
    if (!cc_ui_dirty.load(std::memory_order_relaxed)) return false;
    return now_ms() - cc_ui_ms.load(std::memory_order_relaxed) >= 35;
}
void Core::flush_cc_ui() {
    if (cc_ui_dirty.exchange(false, std::memory_order_acq_rel)) {
        { std::lock_guard<std::mutex> cl(control_m); last_cc_ui = now_s(); }
        cc_ui_ms.store(now_ms(), std::memory_order_relaxed);
        push_patch();
    }
}
void Core::midi(uint8_t st_, uint8_t d1, uint8_t d2) {
    uint8_t s = st_ & 0xF0;
    d1 &= 0x7F; d2 &= 0x7F;
    if (s == 0x90 || s == 0x80) { note(d1, d2, s == 0x90 && d2 > 0); return; }
    if (s == 0xB0 && panel_cc(d1, d2)) return;
    std::lock_guard<std::mutex> l(m); eng.midi(s, d1, d2);
}
void Core::midi_start() {
    if (!daw_sync.load(std::memory_order_relaxed)) return;
    { std::lock_guard<std::mutex> cl(control_m); clk_n = 0; clk_last = 0; }
    std::lock_guard<std::mutex> l(m); eng.transport_start();
}
void Core::midi_clock(double ts) {   // tempo = mean tick interval over 2 beats; a step (3 ticks > 4 % off) restarts the window
    double shownBpm = -1;
    {
        std::lock_guard<std::mutex> cl(control_m);
        double t = ts > 0 ? ts : now_s();
        if (clk_n == 0) { clk_wn = 0; clk_wi = 0; clk_jump = 0; }
        if (clk_last > 0) {
            double d = t - clk_last;
            if (d > 0.25) clk_n = 0;
            else if (d > 0) {
                if (clk_wn >= 12 && std::fabs(d - clk_avg) > 0.04 * clk_avg) { if (++clk_jump >= 3) { clk_wn = 0; clk_wi = 0; clk_jump = 0; } } else clk_jump = 0;
                clk_win[clk_wi] = d; clk_wi = (clk_wi + 1) % 48; clk_wn = std::min(clk_wn + 1, 48); ++clk_n;
                double sum = 0; for (int k = 0; k < clk_wn; ++k) sum += clk_win[k]; clk_avg = sum / clk_wn;
                if (clk_wn >= 12 && clk_jump == 0 && daw_sync.load(std::memory_order_relaxed)) {
                    double b = std::clamp(60.0 / (24.0 * clk_avg), 20.0, 300.0);
                    if (std::fabs(b - bpm.load(std::memory_order_relaxed)) > 0.02) {
                        bpm.store(b, std::memory_order_relaxed);
                        std::lock_guard<std::mutex> l(m); eng.set_tempo(b); fx.set_tempo(b);
                    }
                    if (std::fabs(b - clk_shown.load(std::memory_order_relaxed)) > 0.6) {
                        shownBpm = std::round(b);
                        clk_shown.store(shownBpm, std::memory_order_relaxed);
                    }
                }
            }
        }
        clk_last = t;
    }
    if (shownBpm > 0) eval_js(fmt("setBpm(%.0f, 1)", shownBpm));
}
bool Core::set_host_tempo(double b, bool started) {   // plugin: called from the audio thread with the host transport (no allocations / JS calls)
    if (!daw_sync.load(std::memory_order_relaxed)) return false;   // SYNC TO DAW off: the panel's own BPM
    bool uiDirty = false;
    std::lock_guard<std::mutex> l(m);
    if (std::isfinite(b) && b > 0) {
        b = std::clamp(b, 20.0, 300.0);
        if (std::fabs(b - bpm.load(std::memory_order_relaxed)) > 0.001) {
            bpm.store(b, std::memory_order_relaxed);
            eng.set_tempo(b); fx.set_tempo(b);
        }
        const double prevShown = clk_shown.load(std::memory_order_relaxed);
        if (prevShown < 0 || std::fabs(b - prevShown) > 0.6) {
            clk_shown.store(std::round(b), std::memory_order_relaxed);
            uiDirty = true;
        }
    }
    if (started) eng.transport_start();
    return uiDirty;
}
void Core::push_host_bpm() {
    if (!daw_sync.load(std::memory_order_relaxed)) return;
    const double shown = clk_shown.load(std::memory_order_relaxed);
    if (shown > 0) eval_js(fmt("setBpm(%.0f, 1)", shown));
}
bool Core::load_prog(int n) {
    std::vector<uint8_t> loadedPatch;
    FxVals loadedFx;
    {
        std::lock_guard<std::mutex> l(libm);
        auto it = bankfile.find(n); if (it == bankfile.end()) return false;
        loadedPatch = it->second; loadedPatch.resize(173, 0);
        auto f = bankfx.find(n); loadedFx = f != bankfx.end() ? f->second : fx_default();
    }
    {
        std::lock_guard<std::mutex> cl(control_m);
        patch = std::move(loadedPatch); prog = n; fxcur = loadedFx;
        apply_engine(); apply_fx();
    }
    push_patch(); push_fx();
    return true;
}
void Core::push_patch() {
    cc_ui_dirty.store(false, std::memory_order_relaxed);
    std::string s = "setPatch({";
    {
        std::lock_guard<std::mutex> cl(control_m);
        for (auto& [k, f] : FIELDS) s += fmt("%s:%d,", k.c_str(), f.cont ? (patch[f.off] | (patch[f.off + 1] << 8)) : patch[f.off]);
        s += "}, " + js_str(patch_name(patch)) + fmt(", %d)", prog);
    }
    eval_js(s);
}
void Core::push_fx() {
    std::string q = "setFx({";
    {
        std::lock_guard<std::mutex> cl(control_m);
        for (int k = 0; k < p800fx::FX_N; ++k) q += fmt("%s:%d,", p800fx::FX_KEYS[k], fxcur[k]);
    }
    q += "})"; eval_js(q);
}
void Core::push_settings() {
    std::string s1, s2, s3, s4;
    {
        std::lock_guard<std::mutex> cl(control_m);
        const bool ds = daw_sync.load(std::memory_order_relaxed);
        const double curBpm = bpm.load(std::memory_order_relaxed);
        const double curGain = gain.load(std::memory_order_relaxed);
        s1 = fmt("setSettings({vint:%d, spread:%d, poly:%d, uni:%d, polyuni:%d, tune:%d, mono:%d, dawsync:%d})",
            (int)std::lround(100 * st.vint), (int)std::lround(100 * st.spread), st.voices, st.uni, (int)st.polyuni, (int)std::lround(10 * st.tune), (int)st.mono, (int)ds);
        s2 = fmt("setArp({mode:%d, oct:%d, div:%d, lfos:%d, lfod:%d, bpm:%d})", arp.mode, arp.oct, arp.div, arp.lfos, arp.lfod, (int)std::lround(ui_bpm));
        s3 = ds ? (plugin ? fmt("setBpm(%.0f, 1)", curBpm) : std::string("setBpm(null, 1)")) : fmt("setBpm(%.0f, 0)", ui_bpm);
        int vol = (int)std::lround(std::clamp((20.0 * std::log10(std::max(curGain, 1e-6)) + 24.0) / 36.0, 0.0, 1.0) * 65535.0);
        s4 = fmt("set('__vol', %d, true)", vol);
    }
    eval_js(s1); eval_js(s2); eval_js(s3); eval_js(s4);
}
void Core::send_list() {
    std::string s = "setPresets([";
    { std::lock_guard<std::mutex> l(libm); for (auto& [n, d] : bankfile) s += fmt("[%d,", n) + js_str(patch_name(d)) + "],"; }
    s += "])"; eval_js(s);
}
void Core::ui_ready() {
    if (plugin) eval_js("setHost('plugin')");
    send_list(); push_settings(); push_patch(); push_fx();
}
void Core::handle(const Json& msg) {
    const std::string& t = msg["t"].str();
    if (t == "param") {
        const std::string& k = msg["k"].str(); int v = msg["v"].i();
        if (k == "__vol") {
            v = std::clamp(v, 0, 65535);
            gain.store(std::pow(10.0, (v / 65535.0 * 36.0 - 24.0) / 20.0), std::memory_order_relaxed);
            return;   // 43690 = 0 dB
        }
        std::lock_guard<std::mutex> cl(control_m);
        if (k == "__mono") { st.mono = v != 0; save_pref("mono", st.mono); apply_settings(); return; }
        if (k == "__polyuni") { st.polyuni = v != 0; save_pref("polyuni", st.polyuni); apply_settings(); return; }
        auto it = FIELDS.find(k); if (it == FIELDS.end()) return; const Field& f = it->second;
        if (f.cont) { v = std::clamp(v, 0, 65535); patch[f.off] = v & 255; patch[f.off + 1] = v >> 8; }
        else patch[f.off] = (uint8_t)std::clamp(v, 0, 255);
        if (k == "unison" && v) { bool allff = true; for (int i = 87; i < 94; ++i) allff &= patch[i] == 0xFF; if (allff) for (int i = 87; i < 94; ++i) patch[i] = 0; }
        apply_engine(true);
    } else if (t == "note") {
        note(std::clamp(msg["n"].i(), 0, 127), std::clamp(msg["v"].i(), 0, 127), msg["on"].i() != 0);
    } else if (t == "prog") {   // arrows: filled slots only; +-100 = next / previous bank with presets
        int target, dd = msg["d"].i();
        { std::lock_guard<std::mutex> cl(control_m); target = prog; }
        bool found = false;
        { std::lock_guard<std::mutex> l(libm);
          if (!bankfile.empty()) {
            if (std::abs(dd) >= 100) {
                for (int k = 1; k <= 26; ++k) { int b = ((target / 100 + (dd > 0 ? k : -k)) % 26 + 26) % 26;
                    auto it = bankfile.lower_bound(b * 100); if (it != bankfile.end() && it->first < b * 100 + 100) { target = it->first; found = true; break; } }
            } else { auto it = bankfile.find(target); if (it == bankfile.end()) it = bankfile.lower_bound(target); if (it == bankfile.end()) it = bankfile.begin();
                else if (dd > 0) { ++it; if (it == bankfile.end()) it = bankfile.begin(); } else { if (it == bankfile.begin()) it = bankfile.end(); --it; }
                target = it->first; found = true; } } }
        if (found && load_prog(target)) eval_js(fmt("setProg(%d)", target));
    } else if (t == "progset") {
        int n = msg["n"].i();
        if (n >= 0 && n < 2600 && load_prog(n)) eval_js(fmt("setProg(%d)", n));
    } else if (t == "presets") {
        send_list();
    } else if (t == "init" || t == "new") {
        bool resetFx = (t == "new");
        {
            std::lock_guard<std::mutex> cl(control_m);
            patch.assign(PRO8_BASIC_PATCH, PRO8_BASIC_PATCH + 173);
            if (resetFx) { set_name(patch, "INIT"); fxcur = fx_default(); apply_fx(); }
            apply_engine();
        }
        if (resetFx) push_fx();
        push_patch();
    } else if (t == "save") {
        int n = msg["n"].i(); if (n < 0 || n >= 2600) return;
        std::vector<uint8_t> savedPatch; FxVals savedFx;
        {
            std::lock_guard<std::mutex> cl(control_m);
            set_name(patch, msg["name"].str()); prog = n;
            savedPatch = patch; savedFx = fxcur;
        }
        { std::lock_guard<std::mutex> l(libm); bankfile[n] = savedPatch; bankfx[n] = savedFx; save_bank(n / 100); }
        send_list(); push_patch();
    } else if (t == "delete") {
        int n = msg["n"].i(); if (n < 0 || n >= 2600) return;
        { std::lock_guard<std::mutex> l(libm); bankfile.erase(n); bankfx.erase(n); save_bank(n / 100); }
        send_list();
    } else if (t == "pimport") {   // .syx (first patch + its FX block) or .fxp into the edit buffer
        const auto coreAlive = alive;
        std::string f = platform::pick_open({"syx", "fxp"});
        if (!coreAlive->load(std::memory_order_acquire) || f.empty()) return;
        auto d = read_file(f);
        std::vector<uint8_t> importedPatch; FxVals importedFx;
        if (lower_ext(f) == "fxp") {
            auto r = read_fx_file(d); if (r.empty()) { eval_js("toast('NOT A PRO8 PRESET')"); return; }
            importedPatch = normalize_patch(std::get<1>(r[0])); importedFx = std::get<2>(r[0]);
        } else {
            std::vector<FxVals> fxs; auto ps = parse_syx(d, nullptr, &fxs); if (ps.empty()) { eval_js("toast('NO PATCH IN FILE')"); return; }
            importedPatch = ps[0]; importedFx = fxs[0];
        }
        importedPatch.resize(173, 0);
        { std::lock_guard<std::mutex> cl(control_m); patch = std::move(importedPatch); fxcur = importedFx; apply_engine(); apply_fx(); }
        push_patch(); push_fx();
    } else if (t == "pexport") {
        const auto coreAlive = alive;
        std::vector<uint8_t> expPatch; FxVals expFx; int expProg = 0;
        { std::lock_guard<std::mutex> cl(control_m); expPatch = patch; expFx = fxcur; expProg = prog; }
        std::string nm = sanitize_filename(patch_name(expPatch));
        std::string f = platform::pick_save(nm + ".syx", {"syx", "fxp"});
        if (!coreAlive->load(std::memory_order_acquire) || f.empty()) return;
        if (lower_ext(f) == "fxp") { write_file(f, make_fxp(expPatch, expFx)); return; }
        int n = expProg >= 0 && expProg < 400 ? expProg : 0;
        auto out = patch_msg(n, expPatch); auto fm = fx_msg(n, expFx); out.insert(out.end(), fm.begin(), fm.end());
        write_file(f, out);
    } else if (t == "bankimport") {
        const auto coreAlive = alive;
        int b = msg["b"].i(); if (b < 0 || b >= 26) return;
        std::string f = platform::pick_open({"syx", "fxb"});
        if (!coreAlive->load(std::memory_order_acquire) || f.empty()) return;
        auto d = read_file(f); int k = 0;
        { std::lock_guard<std::mutex> l(libm);
          if (lower_ext(f) == "fxb") {
            auto r = read_fx_file(d);
            if (!r.empty()) { for (int i = 0; i < 100; ++i) { bankfile.erase(b * 100 + i); bankfx.erase(b * 100 + i); }
                for (auto& [slot, p, fv] : r) { int n = b * 100 + (slot < 0 ? k : slot % 100); auto q = normalize_patch(p); q.resize(173, 0); bankfile[n] = q; bankfx[n] = fv; ++k; }
                save_bank(b); }
          } else k = import_bank(d, b); }
        send_list(); eval_js(fmt("toast('BANK %c: %d PATCHES')", 'A' + b, k));
    } else if (t == "bankexport") {
        const auto coreAlive = alive;
        int b = msg["b"].i(); if (b < 0 || b >= 26) return;
        std::string f = platform::pick_save(fmt("PRO8 bank %c.syx", 'A' + b), {"syx", "fxb"});
        if (!coreAlive->load(std::memory_order_acquire) || f.empty()) return;
        std::vector<uint8_t> out;
        { std::lock_guard<std::mutex> l(libm); out = lower_ext(f) == "fxb" ? make_fxb(b) : bank_data(b, b < 4 ? b * 100 : 0); }
        write_file(f, out);
    } else if (t == "fx") {
        int k = msg["k"].i(), v = msg["v"].i(); if (k < 0 || k >= p800fx::FX_N) return;
        const uint16_t clamped = (uint16_t)std::clamp(v, 0, 65535);
        std::lock_guard<std::mutex> cl(control_m);
        fxcur[k] = clamped;
        std::lock_guard<std::mutex> l(m); fx.set(k, clamped);
    } else if (t == "tempo") {
        double v = bounded(msg["v"].num(120.0), 20.0, 300.0, 120.0);
        std::lock_guard<std::mutex> cl(control_m);
        ui_bpm = v;
        if (daw_sync.load(std::memory_order_relaxed)) return;
        bpm.store(v, std::memory_order_relaxed);
        std::lock_guard<std::mutex> l(m); eng.set_tempo(v); fx.set_tempo(v);
    } else if (t == "dawsync") {
        const bool on = msg["on"].i() != 0;
        double curUiBpm = 120.0;
        {
            std::lock_guard<std::mutex> cl(control_m);
            daw_sync.store(on, std::memory_order_relaxed);
            clk_n = 0; clk_shown.store(-1.0, std::memory_order_relaxed);
            curUiBpm = ui_bpm;
            save_pref(plugin ? "hostsync" : "dawsync", on);
            if (!on) {
                bpm.store(curUiBpm, std::memory_order_relaxed);
                std::lock_guard<std::mutex> l(m); eng.set_tempo(curUiBpm); fx.set_tempo(curUiBpm);
            }
        }
        if (!on) eval_js(fmt("setBpm(%.0f, 0)", curUiBpm));
        else eval_js("setBpm(null, 1)");
    } else if (t == "arp") {
        std::lock_guard<std::mutex> cl(control_m);
        arp.mode = std::clamp(msg["mode"].i(-1), -1, 6);
        arp.oct = std::clamp(msg["oct"].i(1), 1, 3);
        arp.div = std::clamp(msg["div"].i(6), 0, 9);
        std::lock_guard<std::mutex> l(m); eng.set_arp(arp.mode, arp.oct, arp.div);
    } else if (t == "lfosync") {
        std::lock_guard<std::mutex> cl(control_m);
        arp.lfos = msg["on"].i() != 0 ? 1 : 0;
        arp.lfod = std::clamp(msg["div"].i(4), 0, 10);
        std::lock_guard<std::mutex> l(m); eng.set_lfo_sync(arp.lfos != 0, arp.lfod);
    } else if (t == "spread") {
        std::lock_guard<std::mutex> cl(control_m);
        st.spread = bounded(msg["v"].num(1.5), 0.0, 10.0, 1.5); save_pref("spread", st.spread); apply_settings();
    } else if (t == "vintage") {
        std::lock_guard<std::mutex> cl(control_m);
        st.vint = bounded(msg["v"].num(0.5), 0.0, 1.0, 0.5); save_pref("vintage", st.vint); apply_settings();
    } else if (t == "tune") {
        std::lock_guard<std::mutex> cl(control_m);
        st.tune = bounded(msg["hz"].num(440.0), 415.0, 465.0, 440.0); save_pref("tune", st.tune); apply_settings();
    } else if (t == "voices") {
        std::lock_guard<std::mutex> cl(control_m);
        st.voices = std::clamp(msg["n"].i(8), 1, p800::NV); save_pref("voices", st.voices); apply_settings();
    } else if (t == "univoices") {
        std::lock_guard<std::mutex> cl(control_m);
        st.uni = std::clamp(msg["n"].i(8), 1, p800::NV_HW); save_pref("univoices", st.uni); apply_settings();
    } else if (t == "panic") { all_notes_off();
    } else if (t == "ready") { ui_ready(); }
}
// ---------------------------------------------------------------- plugin state (JSON, same format as 1.0.x)
std::string Core::get_state() {
    std::lock_guard<std::mutex> cl(control_m);
    std::string f; for (size_t k = 0; k < fxcur.size(); ++k) f += (k ? "," : "") + std::to_string(fxcur[k]);
    auto B = [](bool b) { return std::string(b ? "true" : "false"); };
    return "{\"v\":1,\"prog\":" + std::to_string(prog) + ",\"patch\":" + json_quote(base64_encode(patch)) + ",\"fx\":[" + f + "]"
        + ",\"vint\":" + json_num(st.vint) + ",\"spread\":" + json_num(st.spread) + ",\"tune\":" + json_num(st.tune)
        + ",\"voices\":" + std::to_string(st.voices) + ",\"uni\":" + std::to_string(st.uni) + ",\"polyuni\":" + B(st.polyuni) + ",\"mono\":" + B(st.mono)
        + fmt(",\"arp\":[%d,%d,%d,%d,%d]", arp.mode, arp.oct, arp.div, arp.lfos, arp.lfod)
        + ",\"gain\":" + json_num(gain.load(std::memory_order_relaxed)) + ",\"sync\":" + B(daw_sync.load(std::memory_order_relaxed)) + ",\"bpm\":" + json_num(ui_bpm) + "}";
}
bool Core::set_state(const std::string& data) {
    if (data.size() > MaxStateBytes) return false;
    Json d = Json::parse(data); if (d.type != Json::Obj) return false;
    auto p = base64_decode(d["patch"].str()); if (p.size() < 150) return false;
    {
        std::lock_guard<std::mutex> cl(control_m);
        patch = normalize_patch(p); patch.resize(173, 0);
        prog = std::clamp(d["prog"].i(0), 0, 2599);
        const Json& f = d["fx"];
        for (int k = 0; k < p800fx::FX_N && k < (int)f.a.size(); ++k) fxcur[k] = (uint16_t)std::clamp(f.a[k].i(), 0, 65535);
        st.vint = bounded(d["vint"].num(0.5), 0.0, 1.0, 0.5);
        st.spread = bounded(d["spread"].num(1.5), 0.0, 10.0, 1.5);
        st.tune = bounded(d["tune"].num(440.0), 415.0, 465.0, 440.0);
        st.voices = std::clamp(d["voices"].i(8), 1, p800::NV);
        st.uni = std::clamp(d["uni"].i(8), 1, p800::NV_HW);
        st.polyuni = d["polyuni"].truthy();
        st.mono = d["mono"].truthy();
        const Json& a = d["arp"];
        if (a.a.size() == 5) {
            arp.mode = std::clamp(a.a[0].i(-1), -1, 6);
            arp.oct = std::clamp(a.a[1].i(1), 1, 3);
            arp.div = std::clamp(a.a[2].i(6), 0, 9);
            arp.lfos = a.a[3].i() != 0 ? 1 : 0;
            arp.lfod = std::clamp(a.a[4].i(4), 0, 10);
        }
        if (d.has("gain")) gain.store(bounded(d["gain"].num(1.0), 0.05, 4.0, 1.0), std::memory_order_relaxed);
        if (d.has("sync")) daw_sync.store(d["sync"].truthy(), std::memory_order_relaxed);
        if (d.has("bpm")) {
            ui_bpm = bounded(d["bpm"].num(120.0), 20.0, 300.0, 120.0);
            if (!daw_sync.load(std::memory_order_relaxed)) bpm.store(ui_bpm, std::memory_order_relaxed);
        }
        apply_engine(); apply_fx(); apply_settings();
    }
    ui_ready();
    return true;
}

}  // namespace pro8
