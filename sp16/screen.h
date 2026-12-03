// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "parameters.h"

#include <array>
#include <vector>
#include <sixteen/screen-v1.h>
#include <sixteen/screen.h>

namespace pro8sp16 {

class Screen {
public:
    static constexpr int width = 780;
    static constexpr int height = 285;
    unsigned page() const { return selected; }
    bool select(unsigned next);
    int pageAt(int x, int y, int width, int height) const;
    void invalidate() { painted = false; }
    uint32_t render(const sixteen_screen_surface_t& surface, bool force, sixteen_screen_rect_t& dirty,
                    const Values& values, int preset, const char* presetName);

private:
    std::array<uint32_t, 6> visible{};
    unsigned selected = 0;
    unsigned lastPage = 0;
    int lastPreset = -2;
    unsigned lastWidth = 0, lastHeight = 0;
    std::vector<uint32_t> nativeScratch;
    bool painted = false;
};

} // namespace pro8sp16
