# PRO1 for SP-16

**A mono synth for [DriftOS](https://github.com/hdslave/DriftOS) with up to four voices.**

[**Download PRO1 1.3.0 for SP-16**](https://github.com/hdslave/PRO8-SP16/releases/download/v1.3.0/PRO1-1.3.0-SP-16.zip) · [Install and play](sp16/README.md#install) · [Release notes and checksum](https://github.com/hdslave/PRO8-SP16/releases/tag/v1.3.0)

![PRO1 starts with one voice on the Voice page](docs/media/sp16/pro1-voice.png)

PRO1 opens on a dry, two-oscillator lead. Hold a note and play another to slide between pitches with
the same envelope. Let go of the top note to return to the held key. Adjust **Glide** on **Poly-Mod**
to set the travel time. For chords, turn **Voice → Voices** (encoder 4) up to 2, 3 or 4.

The mono design takes its cues from the TORAIZ AS-1. Oscillator A has a triangle sub one octave down.
A resonant four-pole low-pass feeds a two-pole resonant high-pass.

**Sound changes in 1.3.0** — The new oscillators and low-pass change the sound of existing projects.
Keep [1.2.1](https://github.com/hdslave/PRO8-SP16/releases/tag/v1.2.1) for exact recalls.
The [tone guide](sp16/README.md#voice-and-tone)
explains how the existing controls respond and how to play the resonating filter.
The design draws on the [AS-1 specifications](https://www.pioneerdj.com/en/product/music-production/toraiz-as-1/).
It has not been calibrated against a physical AS-1.

| Mixer | Filter |
| --- | --- |
| ![Mixer bank](docs/media/sp16/pro1-mixer.png) | ![Filter bank](docs/media/sp16/pro1-filter.png) |
| Turn **Sub** up for weight under the fundamental. | Raise **HP Cutoff** to thin the low end, then add **HP Res** to emphasize the edge. |

The 18 PRO8 banks keep their six-encoder layout, including Poly-Mod, the arpeggiator, chorus, delay and
reverb. All 100 factory patches follow the voice count you choose. The [SP-16 guide](sp16/README.md)
covers priority, unison, MIDI, old projects and installation.

**Upgrading from PRO8** — Back up your projects and move `PRO8.clap` off the stick before installing
PRO1.

**SP-16 1.2.1 and later** use `com.hdslave.pro1`. Back up projects and presets before upgrading. Open a copy in [DriftOS with project and preset migration](https://github.com/hdslave/DriftOS/commit/551c9fffe91e823f1a82366228bdad1638352390) or a later build. Your earlier user presets remain available. Saving an edit creates a copy under the new ID.
Hardware testing is pending.

DSP by **mtzvfilm** · [mtzv_film](https://instagram.com/mtzv_film) · SP-16 port by **hdslave**

## The desktop editions

The macOS and Windows plug-ins are the original PRO8 desktop instrument. They have up to 64 voices, the WebView
panel, the 26-bank preset library and `.syx`, `.fxp` and `.fxb` import and export. The PRO1 voice limit applies only to the SP-16 build.

![PRO8 1.1.4 desktop panel on macOS](docs/media/pro8.png)

### Sound demos

#### 🔊 [Listen in the browser](https://mtzvfilm.github.io/PRO8/)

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

### Measured, not guessed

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

### Features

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

### Desktop downloads

See [mtzvfilm’s original PRO8 releases](https://github.com/mtzvfilm/PRO8/releases) for macOS and Windows.
This repository packages PRO1 for SP-16. The desktop build still uses the root `VERSION` file.

### Building the desktop plug-ins

#### macOS 11+ (Apple Silicon and Intel)

CLAP, VST3 and AU, through [clap-wrapper](https://github.com/free-audio/clap-wrapper):

    brew install cmake ninja
    git clone --branch 1.2.7 --depth 1 https://github.com/free-audio/clap.git plugin/third_party/clap
    git clone --branch v0.18.0 --depth 1 https://github.com/free-audio/clap-wrapper.git plugin/third_party/clap-wrapper
    cmake -S plugin -B plugin/build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build plugin/build          # installs to ~/Library/Audio/Plug-Ins
    sh plugin/make_pkg.sh               # plugin/build/PRO8-1.1.4.pkg (CLAP + VST3 + AU)

#### Windows 10 / 11 (VST3 + CLAP)

Visual Studio 2022 with "Desktop development with C++", CMake and Git; the panel runs in WebView2.

    git clone --branch 1.2.7 --depth 1 https://github.com/free-audio/clap.git plugin/third_party/clap
    git clone --branch v0.18.0 --depth 1 https://github.com/free-audio/clap-wrapper.git plugin/third_party/clap-wrapper
    cmake -S plugin -B plugin/build -G "Visual Studio 17 2022" -A x64
    cmake --build plugin/build --config Release
    powershell -ExecutionPolicy Bypass -File plugin/make_zip_win.ps1   # plugin/build/PRO8-1.1.4-windows-x64.zip

## Layout

| path | |
|---|---|
| `dsp/` | voice engine (portable C++17) and effects |
| `core/pro8_core.*` | one synth instance: engine + effects + presets + panel bridge + state (portable C++17) |
| `core/platform_*` | the OS calls of the core (macOS / Windows) |
| `core/ui.html` | the panel |
| `plugin/` | CLAP plugin, VST3 / AU wrapping, panel window (`gui_mac.mm` WKWebView, `gui_win.cpp` WebView2), installers |
| `sp16/` | the SP-16 edition: CLAP instrument, 18-bank panel, parameter map, stick packaging, DSP regression tests and the [SP-16 guide](sp16/README.md) |
| `docs/` | project page, screenshots (`docs/media/sp16/` for the SP-16 panel) and sound demos |

## License

PRO8 is free software, released under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).
Copyright © 2026 mtzvfilm. Third-party components keep their own licenses: CLAP and clap-wrapper (MIT), VST3 SDK (MIT),
AudioUnitSDK (Apache 2.0, macOS), Microsoft WebView2 SDK loader (BSD 3-Clause, Windows), DSEG font (SIL OFL 1.1,
`core/fonts/DSEG-LICENSE.txt`) — full texts in
[`plugin/resources/THIRD_PARTY_LICENSES.txt`](plugin/resources/THIRD_PARTY_LICENSES.txt), also shipped inside every plugin bundle.

The SP-16 edition is released under GPL-3.0-or-later. It also uses the sp16plugins template's bitmap drawing code
and the CLAP and SP-16 screen headers (MIT), and the Barlow Condensed and DSEG14 Classic fonts (SIL OFL 1.1). The
stick package includes all of these licenses. See the [SP-16 guide](sp16/README.md#license).

## Disclaimer

PRO8 is an independent project, not affiliated with or endorsed by Behringer / Music Tribe or Sequential. Behringer, PRO-800,
Sequential and Prophet-600 are trademarks of their respective owners; they are named only to describe the instrument that
was measured. No factory presets or firmware of the hardware are distributed with PRO8. VST is a registered trademark of
Steinberg Media Technologies GmbH; Audio Units is a trademark of Apple Inc.; Windows and Microsoft Edge are
trademarks of Microsoft Corporation. TORAIZ, SP-16 and Pioneer DJ are trademarks of their respective owners; the SP-16
edition is an independent project, not affiliated with or endorsed by AlphaTheta or Pioneer DJ.
