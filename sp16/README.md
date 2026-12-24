# PRO8 for the TORAIZ SP-16

![PRO8 on the SP-16: the Filter bank, rendered by the unit plug-in at the screen's native 780 × 285](../docs/media/sp16/pro8-sp16-filter.png)

PRO8 1.1.4 brings mtzvfilm's two-oscillator analog polysynth to the SP-16 as a stereo CLAP instrument for
[DriftOS](https://github.com/hdslave/DriftOS). It runs the same calibrated engine as the desktop
PRO8, with eight voices per instance, the four-pole resonant filter, 2× oversampling and the arpeggiator. The
effects are the BBD chorus, a tape, BBD or ping-pong delay, and a plate, hall or cloud reverb. All 100 PRO8 factory
patches are included.

The SP-16 edition adds its own touchscreen panel. Its 94 parameters are arranged in 18 banks of six. Each bank maps
directly to the SP-16's six encoders. The plug-in follows the sp16plugins 0.2 draft and uses six-encoder
remote-control pages and the SP-16 screen extensions, versions 2 and 1.

## Install

1. Download the SP-16 ZIP from the [latest release](https://github.com/hdslave/PRO8-SP16/releases/latest) and unzip it on
   your computer.
2. On the USB stick you start DriftOS from, open the `Plugins` folder (make it at the root of the stick if there is
   none) and drag `PRO8.clap` and the `PRO8` folder into it. If the computer asks, replace the older copies of these two.
   This guide and the licenses are in `PRO8/docs/`. In the 1.1.4 ZIP and earlier ones, `PRO8.clap` is inside a `Plugins`
   folder: copy only that file, because on a Mac **Replace** would delete your other plug-ins.
3. In DriftOS, make a **PLUGIN** track, choose **PRO8** from **SELECT PLUGIN**, then select **OPEN UI**.

## Play and edit

Tap a bank to assign its six parameters to the six encoders. The host's knob strip at the bottom of the screen
follows the active bank, and a knob turned on the unit updates the panel's display for that knob. Turn the big
selector to step through the banks, and press it to return to **Play**.

The red key with the lit lamp marks the active bank. The line above the keys shows **PROGRAM**, the factory slot,
then **BANK**, the active bank's number, then the patch name. The six red displays sit above the six encoders, in
the same order. Bipolar controls such as **Env Amt** grow their meter left or right from the center.

| Group | Bank | Encoders 1–6 |
| --- | --- | --- |
| Sound | **Play** | Cutoff, Resonance, Env Amt, Noise, Detune, Level |
| | **Osc A** | Pitch, Tune Mode, Pulse Width, Saw, Triangle, Pulse |
| | **Osc B** | Pitch, Tune Mode, Pulse Width, Saw, Triangle, Pulse |
| | **Mixer** | Osc A Level, Osc B Level, Noise, Osc B Fine, Hard Sync, Level |
| | **Filter** | Cutoff, Resonance, Env Amt, Key Track, Velocity, AT Filter |
| Shape | **Voice** | Vintage, Osc Spread, Master Tune, Voice Mode, Unison, Stack |
| | **Filt Env** | Attack, Decay, Sustain, Release, Curve, Speed |
| | **Amp Env** | Attack, Decay, Sustain, Release, Curve, Speed |
| Motion | **LFO** | Rate, Shape, Range, Amount, Fade In, Sync |
| | **LFO Send** | Pitch, Osc A, Osc B, Pulse Width, Filter, Sync Rate |
| | **Poly-Mod** | Env Amount, Osc B Amt, Osc A Pitch, Filter, Glide, Glide Mode |
| | **Arp** | Pattern, Octaves, Clock Rate, Gate, Tempo Src, Tempo |
| Performance | **Vibrato** | Vib Rate, Vib Depth, Wheel, Fade In, Bend Target, Bend Range |
| | **Pressure** | AT Filter, AT LFO, Amp Velocity, Filter Velocity, Env Amt, LFO Amount |
| Effects | **Chorus** | Enable, Mode, Rate, Depth, Mix, Delay Mix |
| | **Delay** | Enable, Type, Sync, Time, Sync Rate, Feedback |
| | **Reverb** | Enable, Type, Size, Pre-Delay, Damping, Mix |
| | **FX Mix** | Chorus Mix, Delay Mix, Delay Tone, Delay Feedback, Reverb Mix, Shimmer |

Where a short panel label repeats, the table gives the control's full name. The three **MIX** displays on
**FX Mix** set the chorus, delay and reverb levels, and the two **VELOCITY** displays on **Pressure** set amp and
filter velocity. Some controls appear in more than one bank, so related settings stay together. For example,
**Cutoff** is on both **Play** and **Filter**.

When **Tempo Src** is set to **Host**, the project tempo drives the arpeggiator and the synced LFO and delay. All
three effects are off in the init patch. Enable each one in its own bank and set its level in **FX Mix**.

## Presets and projects

Select **PRESETS** in the track menu to browse the 100 factory patches or save your own in the shared preset
library. Projects keep the sound through CLAP state.

The SP-16 edition uses its own plug-in ID and state format, so its projects and presets do not load in the desktop
plug-ins. It has no bank import or export. The eight-voice budget is shared by every note in one instance.
**Poly Uni** splits the eight voices among the stacks. **Unison** must also be on in the **Voice** bank.

## Play from an external MIDI keyboard

PRO8 plays up to eight notes at once from an external keyboard. Each note keeps its own velocity and release.
A ninth note steals a voice. The sustain pedal and pitch bend work too.

This requires [DriftOS 0.0.4-alpha](https://github.com/hdslave/DriftOS/releases/tag/v0.0.4-alpha) or later, which
plays PLUGIN tracks from MIDI IN. Then:

1. Enable the keyboard's input under **UTILITY → MIDI → MIDI PORTS**, and choose the **INSTRUMENT** role under
   **CONTROLLERS**.
2. Under **PROJECT SETTING (MIDI IN)**, enable **NOTE/CC**.
3. In **CHANNEL MAPPING**, assign the keyboard's transmit channel to the PRO8 track.
4. For eight independent notes, set **Voice Mode** to **Poly** and turn **Unison** off in the **Voice** bank.

## How it fits the SP-16

The port keeps the sound of the desktop engine. It does not lower the oscillator, filter or effects rates.
Instead, it removes repeated work:

- Coefficients that depend on the patch, envelope rates and effects settings are computed when a control moves,
  not once per sample.
- Voices share pitch, LFO and filter-modulation work when the result is identical. Voices whose envelope
  histories match share their envelope samples.
- Silent voices finish their filter releases without running the rest of the voice. The arpeggiator skips silent
  voices between steps but keeps rendering release tails.
- The 2× oversampling decimator computes four adjacent output samples together. Controls are smoothed only while
  they are moving.

- Denormals are flushed from the oscillator, filter and output states every 64 frames instead of on every sample,
  and a non-finite filter output is caught in the voice sum instead of in each voice.

Each optimization was kept only if the renders matched the unoptimized build sample for sample. The one exception
is the 64-frame denormal flush, which changes release tails only more than 600 dB below full scale.

1.1.2 added upstream PRO8 1.0.4's effect gating, delay tone filtering and reverb smoothing, which cost CPU. An
eight-note chord with filter LFO, chorus, delay and reverb uses 5.5–6.2% more instructions per audio callback than
1.1.1, and 7.0–7.8% fewer than 1.1.0. With four sample-timed parameter edits per callback, it uses 8.8–9.4% more
than 1.1.1 and 2.9–3.6% fewer than 1.1.0. These figures cover three effects-mode combinations, measured with QEMU's
Cortex-A9 emulation at 44.1 kHz and 64 frames per callback. The [changelog](../CHANGELOG.md) lists the changes in
each release.

### What was tested

- The unit plug-in passes all 43 sp16plugins conformance checks under Cortex-A9 emulation. Its regression tests
  include a released chord that must fall to exact silence, without subnormal output, whatever the callback sizes.
- Its engine and effects match upstream PRO8 1.0.4's desktop output to within float rounding, except that the
  output low-pass corners stay at 1.1.1's. Without effects, the 100 factory patches differ from 1.1.1 by at most
  −73.6 dBFS, at the start of notes, because upstream now resets the pitch filters of a voice that starts from
  silence. The effects sound different where the [changelog](../CHANGELOG.md) says they do.
- 1.1.4 changes only six bank labels. Its unit and Linux ARM64 builds match the 1.1.3 release builds bit for bit
  across all 100 factory patches, all 27 effects-mode combinations at 44.1, 48 and 96 kHz, sample-timed parameter
  sweeps, resets, long releases, split callbacks, and a long eight-voice keyboard sequence with steals, retriggers
  and envelope edits.
- A DriftOS host test plays eight distinct pitches, independent releases, ninth-note stealing, sustain,
  pitch bend and panic through the Linux ARM64 build. Its capture matches 1.1.1, 1.1.2 and 1.1.3 byte for byte.
- The panel's 18 bank keys and all 108 encoder assignments are checked against the plug-in's remote-control pages.
  Every key's four corners select that key, and taps on the preset line or between keys select nothing. Every key's
  label keeps at least 4 clear pixels from its lamp and from the key's edge. Each partial redraw matches a full
  redraw, at the native size and scaled.
- In the DriftOS desktop preview (`0066b26`), the Linux ARM64 build loads on a PLUGIN track, loads a factory
  preset, opens its panel, shows the selected bank in its readout and drives the host's knob strip.

The unit plug-in was tested under emulation, and the Linux ARM64 build through the DriftOS host test. CPU
headroom on a physical SP-16 has not been measured for this release.

## Build

The SDK checkout used for this build is [sp16plugins at 52f165b](https://github.com/hdslave/sp16plugins/commit/52f165b).
The build also requires CMake, a C++17 compiler, and Python 3, which embeds the factory bank from the source tree.

To build for the DriftOS desktop preview, configure a Linux ARM64 build from the repository root. Use a
compiler that runs natively in that environment.

```sh
cmake -S sp16 -B build/sp16-preview -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/path/to/sp16plugins
cmake --build build/sp16-preview
```

Use the SDK's unit toolchain image for the 32-bit ARM build. In that container, mount this source tree at `/work`
and the SDK checkout at `/sdk`. Then run these commands from `/work`.

```sh
cmake -S sp16 -B build/sp16-unit -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/sdk \
  -DCMAKE_TOOLCHAIN_FILE=/sdk/template/cmake/sp16plugins-unit.cmake
cmake --build build/sp16-unit
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot \
  /sdk/build-unit/conformance/sp16plugins-check --unit -j 3 build/sp16-unit/PRO8.clap
```

For the native DSP regression tests, configure the preview build with `-DBUILD_TESTING=ON`, build it, and run
`ctest --test-dir build/sp16-preview --output-on-failure`.

To package the unit binary for the stick, run
`sp16/package.sh /path/to/sp16plugins build/sp16-unit/PRO8.clap build/PRO8-1.1.4-SP-16.zip`.

The release also includes two preview packages. `PRO8-1.1.4-sp16-linux-arm64-preview.zip` runs in the
DriftOS desktop preview. `PRO8-1.1.4-sp16-macos-preview.zip` runs in the SDK's SP-16 screen host on a Mac.
To use PRO8 in a Mac DAW, install the desktop edition.

## License

PRO8's DSP and factory bank are by **mtzvfilm**. The port is released under GPL-3.0-or-later. See the GPL license
in the repository root or in the plug-in documentation folder. The bitmap drawing code from the sp16plugins template
is covered by its [MIT license](LICENSE.sp16plugins). The CLAP and screen headers keep their own MIT notices in
[CLAP-MIT.txt](CLAP-MIT.txt) and [LICENSE.screen](LICENSE.screen).

The panel uses Barlow Condensed by the Barlow Project Authors and DSEG14 Classic by keshikan, from the original PRO8
interface. Both fonts are licensed under the SIL Open Font License 1.1, and the stick package includes both licenses.

TORAIZ, SP-16 and Pioneer DJ are trademarks of their respective owners. PRO8 is an independent project and is not
affiliated with or endorsed by AlphaTheta or Pioneer DJ.
