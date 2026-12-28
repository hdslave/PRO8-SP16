// SPDX-License-Identifier: GPL-3.0-or-later
#include "screen.h"
#include "canvas.h"
#include "assets/panel_type.h"
#include "plate.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace pro8sp16 {
namespace {
using tpl::Canvas;
using tpl::Rect;
constexpr uint32_t black = 0xff080809, ivory = 0xffeadfcb, muted = 0xffb3aaa0;
constexpr uint32_t glass = 0xff180e10, led = 0xffff493b, redInk = 0xffce392d;
constexpr uint32_t lip = 0xff52504a, divider = 0xff4a2a28;
// The layout sits 9 pixels from the top edge and 10 from the bottom. The name display and the bank keys span the logo
// plate's height (y 9 to 167) and end where the controls end. Every gap is 5 pixels, as between the controls.
constexpr Rect nameWindow{260, 9, 505, 26};

Rect button(unsigned page)
{
    return {260 + int(page % 6) * 85, 40 + int(page / 6) * 44, 80, 39};
}

Rect control(unsigned i)
{
    return {14 + int(i) * 126, 182, 121, 93};
}

struct Type { const panelType::Glyph* glyphs; const uint8_t* mask; int height; };
constexpr Type regular{panelType::legendGlyphs, panelType::legendMask, panelType::legendHeight};
constexpr Type compact{panelType::compactGlyphs, panelType::compactMask, panelType::compactHeight};

const panelType::Glyph& letter(const Type& type, char c)
{
    const int upper = std::toupper(static_cast<unsigned char>(c));
    return type.glyphs[(upper >= 32 && upper < 96 ? upper : '?') - 32];
}

int legendWidth(const char* s, const Type& type = regular)
{
    int width = 0;
    for (; *s; ++s) width += letter(type, *s).advance;
    return width;
}

void legend(Canvas& c, int x, int y, const char* s, uint32_t color, const Type& type = regular)
{
    for (; *s; ++s) {
        const auto& g = letter(type, *s);
        c.mask({x, y, g.width, type.height}, type.mask + g.offset, color);
        x += g.advance;
    }
}

const panelType::Glyph& digit(char ch)
{
    const int index = ch == '+' ? 0 : ch == '-' ? 1 : 2 + ch - '0';
    return panelType::digitGlyphs[index];
}

void digits(Canvas& c, int x, int y, std::string_view number)
{
    for (char ch : number) {
        const auto& g = digit(ch);
        c.mask({x, y, g.width, panelType::digitHeight}, panelType::digitMask + g.offset, led);
        x += g.advance;
    }
}

constexpr int tileSize = 64;
constexpr auto metalGrain()
{
    std::array<uint8_t, tileSize * tileSize> grain{};
    uint32_t noise = 813;
    for (auto& v : grain) {
        noise = noise * 1664525u + 1013904223u;
        v = noise >> 28;
    }
    return grain;
}
constexpr auto grain = metalGrain();
constexpr auto steelPalette()
{
    std::array<uint32_t, 16> p{};
    for (unsigned i = 0; i < p.size(); ++i)
        p[i] = 0xff000000u + (20 + i / 2) * 0x010101u;
    return p;
}
constexpr auto steel = steelPalette();

void screw(Canvas& c, int x, int y)
{
    c.disc(x, y + 1, 3, black);
    c.disc(x, y, 3, 0xff555450);
    c.disc(x, y, 2, 0xff343432);
    c.line(x - 1, y + 1, x + 1, y - 1, black, 1);
}

void chassis(Canvas& c)
{
    for (int y = 0; y < Screen::height; y += tileSize)
        for (int x = 0; x < Screen::width; x += tileSize)
            c.indexed({x, y, tileSize, tileSize}, grain.data(), steel.data());
    c.outline({0, 0, Screen::width, Screen::height}, lip, 1);
    c.indexed({12, 9, plate::width, plate::height}, plate::pixels, plate::palette);
    // Reuse the printed PRO lettering and scope trace. Draw the numeral
    // in the same stencil weight with a chamfered shoulder and foot.
    c.fill({184, 46, 47, 34}, 0xff0d0c0c);
    constexpr uint32_t print = 0xffd8c7aa;
    for (int y = 0; y < 8; ++y)
        c.fill({199 - y, 47 + y, 13 + y, 1}, print);
    c.fill({203, 55, 9, 18}, print);
    c.fill({192, 73, 31, 6}, print);
    c.fill({12, 157, plate::width, 10}, black);
    c.text(52, 158, "1-4 VOICE ANALOG SYNTHESIZER", 1, muted);
    c.line(13, 174, 766, 174, black, 2);
    c.line(13, 176, 766, 176, lip, 1);
    for (int x : {6, Screen::width - 7})
        for (int y : {6, Screen::height - 7})
            screw(c, x, y);
}

// The program slot and the bank number open the name display. Each small label sits on the baseline of its value.
constexpr int readoutWidth = 153;

void readouts(Canvas& c, int x, int preset, unsigned bank)
{
    const int value = nameWindow.y + 6, label = value + 7;
    char slot[16] = "--";
    if (preset >= 0) std::snprintf(slot, sizeof slot, "A%02d", preset);
    char number[4];
    std::snprintf(number, sizeof number, "%02u", bank + 1);
    c.text(x, label, "PROGRAM", 1, muted);
    c.text(x + 47, value, slot, 2, led);
    c.fill({x + 92, nameWindow.y + 5, 1, nameWindow.h - 10}, divider);
    c.text(x + 102, label, "BANK", 1, muted);
    c.text(x + 131, value, number, 2, led);
}

void nameDisplay(Canvas& c, int preset, const char* name, unsigned bank)
{
    const Rect r = nameWindow;
    c.fill(r, black);
    c.fill({r.x+2, r.y+2, r.w-4, r.h-4}, glass);
    readouts(c, r.x + 12, preset, bank);
    const int split = r.x + 12 + readoutWidth + 10;
    c.fill({split, r.y + 5, 1, r.h - 10}, divider);
    c.text(split + 11, r.y + (r.h - 14) / 2, name, 2, led);
    c.fill({r.x, r.y+r.h-1, r.w, 1}, lip);
}

void bankButton(Canvas& c, unsigned bank, bool selected)
{
    const Rect r = button(bank);
    c.fill(r, black);
    c.fill({r.x+1, r.y+1, r.w-2, r.h-3}, selected ? 0xffa62d25 : 0xff302f2e);
    c.fill({r.x+2, r.y+1, r.w-4, 1}, selected ? 0xffef6953 : 0xff585652);
    c.fill({r.x+2, r.y+r.h-4, r.w-4, 1}, selected ? 0xff74221b : 0xff212021);
    // The lamp and the inverted keycap both identify the selected bank.
    c.fill({r.x+4, r.y+6, 3, r.h-14}, selected ? 0xffffae8d : 0xff161617);
    const char* name = pages[bank].name;
    const int x = (r.w + 4 - legendWidth(name)) / 2, y = r.y + 1 + (r.h - 3 - panelType::legendHeight) / 2;
    // A label that would start less than 6 pixels right of the lamp (FILT ENV, AMP ENV, LFO SEND, POLY-MOD, VIBRATO
    // and PRESSURE) is drawn one pixel smaller and 2 pixels further right, which centres its letters between the lamp
    // and the key's right edge. It keeps the baseline of the full-size labels.
    constexpr int lampEnd = 7;
    if (x - lampEnd >= 6)
        legend(c, r.x + x, y, name, ivory);
    else
        legend(c, r.x + (r.w + 8 - legendWidth(name, compact)) / 2, y + 1, name, ivory, compact);
}

void controlModule(Canvas& c, unsigned bank, unsigned i, uint32_t raw)
{
    const Rect r = control(i);
    const auto& p = parameters[pages[bank].knobs[i]];
    c.fill(r, black);
    c.fill({r.x+1, r.y+1, r.w-2, r.h-2}, 0xff2c2c2b);
    c.fill({r.x+1, r.y+1, r.w-2, 1}, lip);
    c.fill({r.x+6, r.y+7, 13, 14}, 0xff161616);
    const char index[2]{char('1' + i), 0};
    c.text(r.x+10, r.y+10, index, 1, muted);
    legend(c, r.x+25, r.y+7, p.shortName, ivory);
    const Rect inset{r.x+5, r.y+26, r.w-10, 47};
    c.fill(inset, black);
    c.fill({inset.x+1, inset.y+2, inset.w-2, inset.h-3}, glass);
    c.fill({inset.x, inset.y+inset.h, inset.w, 1}, lip);

    char value[32]{};
    p.format(raw, value, sizeof value);
    // Keep CLAP's formatting, rendering the numeric part with PRO8's original segment font.
    const size_t numeric = std::strspn(value, "+-0123456789");
    if (numeric && (p.units != Units::Choice || value[numeric] == '\0')) {
        const char* unit = value + numeric;
        while (*unit == ' ') ++unit;
        const int unitWidth = int(std::strlen(unit)) * 6;
        const std::string_view number(value, numeric);
        int numberWidth = 0;
        for (char ch : number) numberWidth += digit(ch).advance;
        const int first = inset.x + (inset.w - numberWidth - (unitWidth ? unitWidth+4 : 0)) / 2;
        digits(c, first, inset.y+10, number);
        c.text(first+numberWidth+4, inset.y+29, unit, 1, led);
    } else {
        const int width = int(std::strlen(value)) * 12 - 2;
        c.text(inset.x + (inset.w - width) / 2, inset.y+16, value, 2, led);
    }

    constexpr unsigned steps = 21;
    const uint32_t limit = p.units == Units::Choice ? uint32_t(p.max) : MaxRaw;
    const unsigned base = p.units == Units::Choice ? unsigned(p.min) : 0;
    const unsigned position = (uint64_t(raw - base) * (steps - 1) + (limit - base) / 2) / (limit - base);
    const unsigned start = p.units == Units::Bipolar ? steps / 2 : 0;
    for (unsigned n = 0; n < steps; ++n) {
        const bool on = n >= std::min(start, position) && n <= std::max(start, position);
        c.fill({r.x + 9 + int(n) * 5, r.y + 80, 3, 4}, on ? redInk : 0xff48423e);
    }
}
} // namespace

bool Screen::select(unsigned next)
{
    if (next >= pages.size() || next == selected) return false;
    selected = next;
    return true;
}

int Screen::pageAt(int x, int y, int canvasWidth, int canvasHeight) const
{
    if (canvasWidth <= 0 || canvasHeight <= 0 || x < 0 || y < 0 || x >= canvasWidth || y >= canvasHeight)
        return -1;
    x = x * width / canvasWidth;
    y = y * height / canvasHeight;
    for (unsigned bank = 0; bank < pages.size(); ++bank)
        if (button(bank).contains(x, y)) return bank;
    return -1;
}

uint32_t Screen::render(const sixteen_screen_surface_t& surface, bool force, sixteen_screen_rect_t& dirty,
                        const Values& values, int preset, const char* presetName)
{
    std::array<uint32_t, 6> current;
    for (unsigned i = 0; i < current.size(); ++i)
        current[i] = values[pages[selected].knobs[i]];
    const bool full = force || !painted || surface.width != lastWidth || surface.height != lastHeight;
    const bool bankChanged = selected != lastPage;
    if (!full && !bankChanged && preset == lastPreset && current == visible) return 0;

    const bool native = surface.width == width && surface.height == height;
    if (!native && nativeScratch.empty()) nativeScratch.resize(width * height);
    Canvas c(native ? surface.pixels : nativeScratch.data(), width, height, native ? surface.stride : width);
    Rect damage{};
    if (full) {
        chassis(c);
        damage = {0, 0, width, height};
    }
    if (full || preset != lastPreset || bankChanged) {
        nameDisplay(c, preset, presetName, selected);
        damage = damage.unite(nameWindow);
    }
    if (full || bankChanged) {
        for (unsigned b = 0; b < pages.size(); ++b) {
            if (!full && b != selected && b != lastPage) continue;
            bankButton(c, b, b == selected);
            damage = damage.unite(button(b));
        }
    }
    for (unsigned i = 0; i < current.size(); ++i) {
        if (!full && !bankChanged && current[i] == visible[i]) continue;
        controlModule(c, selected, i, current[i]);
        damage = damage.unite(control(i));
    }
    if (!native) {
        // Invert the nearest-neighbour mapping to copy exactly the damaged destination pixels.
        auto edge = [](int coordinate, int output, int input) { return (coordinate * output + input - 1) / input; };
        const int x0 = edge(damage.x, surface.width, width);
        const int x1 = edge(damage.x + damage.w, surface.width, width);
        const int y0 = edge(damage.y, surface.height, height);
        const int y1 = edge(damage.y + damage.h, surface.height, height);
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                surface.pixels[y * size_t(surface.stride) + x] =
                    nativeScratch[(y * height / surface.height) * width + x * width / surface.width];
        damage = {x0, y0, x1 - x0, y1 - y0};
    }

    dirty = {int16_t(damage.x), int16_t(damage.y), uint16_t(damage.w), uint16_t(damage.h)};
    lastWidth = surface.width;
    lastHeight = surface.height;
    lastPage = selected;
    lastPreset = preset;
    visible = current;
    painted = true;
    return !damage.empty();
}
} // namespace pro8sp16
