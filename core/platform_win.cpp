// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 mtzvfilm. PRO8 - https://github.com/mtzvfilm/PRO8
// core/platform.h for Windows: %APPDATA%\PRO8\Banks, common file dialogs, settings in %APPDATA%\PRO8\settings.json
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include "platform.h"
#include "json.h"

namespace fs = std::filesystem;

namespace pro8::platform {

static std::wstring wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n); return w;
}
static std::string utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr); return s;
}
static fs::path app_dir() {   // %APPDATA%\PRO8
    PWSTR p = nullptr; fs::path d;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p)) && p && *p) d = fs::path(p) / L"PRO8";
    CoTaskMemFree(p);
    if (!d.empty()) { std::error_code ec; fs::create_directories(d, ec); }
    return d;
}
std::string banks_dir() {
    const fs::path d = app_dir();
    return d.empty() ? "" : utf8((d / L"Banks").wstring());
}
static HWND dialog_owner() {
    HWND owner = GetActiveWindow();
    if (!owner) {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg && GetWindowThreadProcessId(fg, &pid) && pid == GetCurrentProcessId()) owner = fg;
    }
    return owner;
}

// filter string: "PRO8 files (*.syx;*.fxp)\0*.syx;*.fxp\0SYX (*.syx)\0*.syx\0...\0\0"
static std::wstring filter(const std::vector<std::string>& exts) {
    std::wstring all, f;
    for (auto& e : exts) { if (!all.empty()) all += L";"; all += L"*." + wide(e); }
    f += L"PRO8 files (" + all + L")"; f.push_back(0); f += all; f.push_back(0);
    for (auto& e : exts) { std::wstring x = L"*." + wide(e); f += x; f.push_back(0); f += x; f.push_back(0); }
    f.push_back(0); return f;
}
std::string pick_open(const std::vector<std::string>& exts) {
    wchar_t buf[MAX_PATH * 4] = {0}; std::wstring flt = filter(exts);
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = dialog_owner(); o.lpstrFilter = flt.c_str();
    o.lpstrFile = buf; o.nMaxFile = (DWORD)(sizeof buf / sizeof buf[0]); o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetOpenFileNameW(&o) ? utf8(buf) : "";
}
std::string pick_save(const std::string& name, const std::vector<std::string>& exts) {
    wchar_t buf[MAX_PATH * 4] = {0}; std::wstring n = wide(name); wcsncpy_s(buf, n.c_str(), _TRUNCATE);
    std::wstring flt = filter(exts), def = exts.empty() ? L"" : wide(exts[0]);
    OPENFILENAMEW o = {}; o.lStructSize = sizeof o; o.hwndOwner = dialog_owner(); o.lpstrFilter = flt.c_str();
    o.nFilterIndex = 1; o.lpstrDefExt = def.c_str();
    o.lpstrFile = buf; o.nMaxFile = (DWORD)(sizeof buf / sizeof buf[0]); o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    return GetSaveFileNameW(&o) ? utf8(buf) : "";
}

// settings: a flat JSON object of numbers
static std::mutex& pm() { static std::mutex m; return m; }
static std::map<std::string, double>& pmap() {
    static std::map<std::string, double> m; static bool loaded = false;
    if (!loaded) {
        loaded = true;
        const fs::path dir = app_dir();
        if (!dir.empty()) {
            std::ifstream f(dir / L"settings.json", std::ios::binary);
            std::string raw;
            char chunk[4096];
            constexpr size_t Limit = 2 * 1024 * 1024;
            bool ok = true;
            while (f.read(chunk, sizeof chunk) || f.gcount()) {
                const size_t n = (size_t)f.gcount();
                if (n > Limit - raw.size()) { ok = false; break; }
                raw.append(chunk, n);
            }
            if (ok && f.eof() && !f.bad()) {
                Json j = Json::parse(raw);
                for (auto& [k, v] : j.o) if (v.type == Json::Num || v.type == Json::Bool) m[k] = v.num();
            }
        }
    }
    return m;
}
bool pref_get(const char* key, double& v) {
    if (!key) return false;
    std::lock_guard<std::mutex> l(pm()); auto& m = pmap(); auto it = m.find(key); if (it == m.end()) return false; v = it->second; return true;
}
void pref_set(const char* key, double v) {
    if (!key) return;
    std::lock_guard<std::mutex> l(pm()); auto& m = pmap(); m[key] = v;
    const fs::path dir = app_dir();
    if (dir.empty()) return;
    std::string s = "{"; bool first = true;
    for (auto& [k, x] : m) { if (!first) s += ","; first = false; s += json_quote(k) + ":" + json_num(x); }
    s += "}";
    static std::atomic<uint64_t> tmpSeq{0};
    fs::path dst = dir / L"settings.json";
    fs::path tmp = dir / (L"settings.json.tmp." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(++tmpSeq));
    bool ok = false;
    { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); f << s; f.flush(); ok = f.good(); }
    std::error_code ec;
    if (ok) fs::rename(tmp, dst, ec);
    if (!ok || ec) { std::error_code rmEc; fs::remove(tmp, rmEc); }
}

}  // namespace pro8::platform
