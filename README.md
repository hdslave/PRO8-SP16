# PRO8

> **SP-16 edition:** the stereo CLAP port for hdslaveOS-SP16 has 18 six-knob banks and the original factory patches. See the [SP-16 controls and build guide](sp16/README.md).

**An 8-voice analog polysynth plugin for macOS and Windows — CLAP, VST3 and AU.**

![PRO8](docs/media/pro8.png)

PRO8 is a circuit-level emulation of the Behringer PRO-800, a modern 8-voice poly descended from the Prophet-600.
It was built side by side with a real unit, with every stage of the signal path measured on the hardware and
matched in the code — not designed by ear, not approximated from a manual.

DSP by **mtzvfilm** · ig: [mtzv_film](https://instagram.com/mtzv_film)

### ⬇ [Download PRO8 1.1.1 Beta 1 (work in progress)](https://github.com/hdslave/PRO8-SP16/releases/tag/v1.1.1-beta.1) — SP-16 instrument · macOS universal CLAP, VST3 and AU · Windows x64 VST3 and CLAP

This beta focuses on eight-voice SP-16 performance. Audio comparisons and CPU profiling used Cortex-A9 emulation. Physical SP-16 playback is awaiting verification. [Stable 1.1.0 downloads](https://github.com/hdslave/PRO8-SP16/releases/tag/v1.1.0).

## Sound demos

### 🔊 [Listen in the browser](https://mtzvfilm.github.io/PRO8/)

Rendered straight from the plugin engine with its built-in effects, presets from the PRO8 bank (no external processing):

| | preset | |
|---|---|---|
| ▶ [01 Velvet Horizon](docs/media/audio/01_velvet_horizon_pad.m4a) | pad | detuned saws, chorus I, hall |
| ▶ [02 Cloud Choir](docs/media/audio/02_cloud_choir_pad.m4a) | pad | soft wide pad, chorus II, cloud reverb |
| ▶ [03 Deep Field](docs/media/audio/03_deep_field_ambient.m4a) | ambient | slow-swept texture, tape delay, cloud reverb with shimmer |
| ▶ [04 Glass Rain](docs/media/audio/04_glass_rain_ambient.m4a) | ambient | glassy melody, ping-pong delay, plate |
| ▶ [05 Earth Hum](docs/media/audio/05_earth_hum_drone.m4a) | drone bass | low resonant drone, glide |
| ▶ [06 Chrome Lead](docs/media/audio/06_chrome_lead.m4a) | lead | lead with glide and delayed vibrato, tape delay |
| ▶ [07 Warm Cathedral](docs/media/audio/07_warm_cathedral_pad.m4a) | pad | slow major-seventh chords, chorus I+II, hall |
| ▶ [08 Tape Strings](docs/media/audio/08_tape_strings.m4a) | strings | A minor progression with a top line, chorus I, hall |
| ▶ [09 Glass Garden](docs/media/audio/09_glass_garden.m4a) | bells | pentatonic bell melody, ping-pong delay, plate |
| ▶ [10 Ghost Station](docs/media/audio/10_ghost_station_ambient.m4a) | ambient | slow cluster swells, tape delay, cloud reverb with shimmer |
| ▶ [11 Firefly](docs/media/audio/11_firefly_bass.m4a) | bass | fast saw bass groove, chorus, BBD slapback, plate |
| ▶ [12 Gravity Well](docs/media/audio/12_gravity_well_drone.m4a) | drone | low D with a slow fifth and octave bloom, chorus II, hall |
| ▶ [13 Night Drive](docs/media/audio/13_night_drive_lead.m4a) | lead | synthwave melody, tape delay, hall |
| ▶ [14 Neon Solo](docs/media/audio/14_neon_solo_lead.m4a) | lead | D dorian solo over chords, tape delay, hall |
| ▶ [15 Prism Arp](docs/media/audio/15_prism_arp.m4a) | arpeggio | arpeggiator as played, cutoff and resonance sweep, ping-pong delay |
| ▶ [16 Clockwork](docs/media/audio/16_clockwork_arp.m4a) | arpeggio | arpeggiator up/down, cutoff and resonance sweep, BBD delay, plate |

---

## Measured, not guessed

The engine was calibrated against thousands of raw recordings taken from the hardware through a studio interface,
using automated measurement scripts that drove the unit over MIDI and SysEx and analysed every take:

- **Oscillators** — the 16 VCOs, one by one: waveforms, pulse-width law, sync, hard-sync transients, high-pitch roll-off,
  and the individual tuning offset and long-term drift of each oscillator, logged over 20 hours.
- **Filter** — a grey-box model of the V3320 4-pole OTA ladder: cutoff law over a dense knob × resonance grid,
  self-oscillation onset and pitch on all 8 voices from 80 Hz to 12 kHz (matched within 0.7 CC), the resonance loop,
  input-cell asymmetry and intermodulation.
- **Envelopes and VCA** — attack, decay and release curves in both speed ranges and both shapes, the CV slew of the
  amplifier, velocity and aftertouch laws.
- **Modulation** — LFO rates and shapes, poly-mod at audio rate, vibrato, glide, pitch bend, unison detune fan of
  every voice pair.
- **Voice behaviour** — voice assignment, retriggering of repeated notes, chords, legato.

Whole presets were then compared hardware-vs-plugin by ear and by analysis until the two sat side by side.
The result: the character of the instrument — its slightly different eight voices, its drift, the way the filter
sings — not a generic "analog-style" synth.

## Features

- 8-voice analog engine (up to 64 voices), 2× oversampled, multi-core voice rendering
- Two VCOs per voice with saw / triangle / pulse, sync, poly-mod, noise
- 4-pole resonant filter with self-oscillation, filter and amplifier envelopes
- LFO with six shapes and five destinations, delayed modulation, vibrato
- Unison (2 / 4 / 6 / 8 voices), **poly unison** (every note gets its own stack), mono and poly modes, glide
- Arpeggiator: up, down, up/down, up-then-down, random, as played; 1–3 octaves; straight, dotted, triplet and swing rates
- Tempo sync to the DAW (or its own BPM); tempo-synced LFO
- **Analog character**: VINTAGE (from eight identical voices through the measured instrument to a well-worn one) and
  OSC SPREAD; master tune A = 415–465 Hz
- Effects stored with every preset: BBD chorus (I / II / I+II), delay (tape, BBD, digital ping-pong), reverb (plate,
  hall, cloud with shimmer)
- Preset library: 26 banks × 100 presets, bank and preset import/export as **.syx** (PRO-800 compatible — files load
  on the hardware) and **.fxp / .fxb**
- MIDI CCs follow the PRO-800 MIDI map
- Factory content: a 100-patch PRO8 bank (pads, ambient, drones, leads, arpeggios); your own PRO-800 banks load as .syx

## Installing

Download `PRO8-1.1.1-beta.1.pkg` from [Releases](https://github.com/hdslave/PRO8-SP16/releases/tag/v1.1.1-beta.1). The installer is not signed
with an Apple developer certificate: right-click it → **Open** (or System Settings → Privacy & Security → **Open Anyway**).
The plugins are installed to `/Library/Audio/Plug-Ins`; presets live in `~/Library/Application Support/PRO8/Banks`.

**Windows 10 / 11 (x64):** download `PRO8-1.1.1-beta.1-windows-x64.zip`, copy the folder `PRO8.vst3` to
`C:\Program Files\Common Files\VST3\` and `PRO8.clap` to `C:\Program Files\Common Files\CLAP\`. The panel needs the
Microsoft Edge WebView2 Runtime (part of Windows 10 / 11). Presets live in `%APPDATA%\PRO8\Banks`; projects and
presets move between macOS and Windows.

## Building

### macOS 11+ (Apple Silicon and Intel)

CLAP, VST3 and AU, through [clap-wrapper](https://github.com/free-audio/clap-wrapper):

    brew install cmake ninja
    git clone --branch 1.2.7 --depth 1 https://github.com/free-audio/clap.git plugin/third_party/clap
    git clone --branch v0.18.0 --depth 1 https://github.com/free-audio/clap-wrapper.git plugin/third_party/clap-wrapper
    cmake -S plugin -B plugin/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build plugin/build          # installs to ~/Library/Audio/Plug-Ins
    sh plugin/make_pkg.sh               # plugin/build/PRO8-1.1.1-beta.1.pkg (CLAP + VST3 + AU)

### Windows 10 / 11 (VST3 + CLAP)

Visual Studio 2022 with "Desktop development with C++", CMake and Git; the panel runs in WebView2.

    git clone --branch 1.2.7 --depth 1 https://github.com/free-audio/clap.git plugin/third_party/clap
    git clone --branch v0.18.0 --depth 1 https://github.com/free-audio/clap-wrapper.git plugin/third_party/clap-wrapper
    cmake -S plugin -B plugin/build -G "Visual Studio 17 2022" -A x64
    cmake --build plugin/build --config Release
    powershell -ExecutionPolicy Bypass -File plugin/make_zip_win.ps1   # plugin/build/PRO8-1.1.1-beta.1-windows-x64.zip

## Layout

| path | |
|---|---|
| `dsp/` | voice engine (portable C++17) and effects |
| `core/pro8_core.*` | one synth instance: engine + effects + presets + panel bridge + state (portable C++17) |
| `core/platform_*` | the OS calls of the core (macOS / Windows) |
| `core/ui.html` | the panel |
| `plugin/` | CLAP plugin, VST3 / AU wrapping, panel window (`gui_mac.mm` WKWebView, `gui_win.cpp` WebView2), installers |
| `docs/` | project page (GitHub Pages), screenshot and sound demos |

## License

PRO8 is free software, released under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).
Copyright © 2026 mtzvfilm. Third-party components keep their own licenses: CLAP and clap-wrapper (MIT), VST3 SDK (MIT),
AudioUnitSDK (Apache 2.0, macOS), Microsoft WebView2 SDK loader (BSD 3-Clause, Windows), DSEG font (SIL OFL 1.1,
`core/fonts/DSEG-LICENSE.txt`) — full texts in
[`plugin/resources/THIRD_PARTY_LICENSES.txt`](plugin/resources/THIRD_PARTY_LICENSES.txt), also shipped inside every plugin bundle.

## Disclaimer

PRO8 is an independent project, not affiliated with or endorsed by Behringer / Music Tribe or Sequential. Behringer, PRO-800,
Sequential and Prophet-600 are trademarks of their respective owners; they are named only to describe the instrument that
was measured. No factory presets or firmware of the hardware are distributed with PRO8. VST is a registered trademark of
Steinberg Media Technologies GmbH; Audio Units is a trademark of Apple Inc.; Windows and Microsoft Edge are
trademarks of Microsoft Corporation.
