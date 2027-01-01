# PRO1 1.3.0 for the TORAIZ SP-16

**Sound change since 1.2.1** — Back up the installed plug-in and work on a copy of your project.
The same parameter values can sound different, especially with several waveforms selected,
oscillator B detuned, narrow pulses, Poly-Mod or high resonance.
Keep the previous binary for recalls.

PRO1 is a stereo CLAP instrument for [DriftOS](https://github.com/hdslave/DriftOS). It starts with one
voice, a pair of oscillators and an octave-down triangle sub. The 98 parameters share the 18 six-encoder
banks from PRO8. The arpeggiator, chorus, delay, reverb and 100 factory patches are included.

**SP-16 1.2.1 and later** use `com.hdslave.pro1`. Back up projects and presets before upgrading. Open a copy in [DriftOS with project and preset migration](https://github.com/hdslave/DriftOS/commit/551c9fffe91e823f1a82366228bdad1638352390) or a later build. Your earlier user presets remain available. Saving an edit creates a copy under the new ID.

## Install

1. Unzip the PRO1 SP-16 package on your computer. Back up your existing plug-in and projects.
2. Move the old `PRO8.clap` off the stick. Copy `PRO1.clap` and the `PRO1` folder into the existing
   `Plugins` folder at the root of the stick.
3. In DriftOS, make a **PLUGIN** track, choose **PRO1** from **SELECT PLUGIN** and select **OPEN UI**.

## Voice and tone

- **Voice → Voices** (encoder 4) sets the voice limit from 1 to 4. With **Voice Mode** on **Auto**
  and **Unison** off, 1 gives last-note legato. Raise it to play chords. Switching the limit while
  playing starts the keys you still hold again. A new note can steal a voice at the limit.
- **Pressure → Voice Mode** (encoder 6) also offers **Last**, **Low** and **High** for mono priority.
  Play overlapping notes to keep the envelopes running. The **R** versions retrigger the envelopes when
  the selected key changes. A repeat of the selected key retriggers it in either case.
- **Voice → Unison** layers voices. **Stack** requests 2 or 4 within the same budget. Select **Poly Uni**
  in **Voice Mode** for a separate stack per note. For two two-voice stacks, use 4 voices and Stack 2.
- **Mixer → Sub** (encoder 6) blends a triangle one octave below oscillator A. **Filter → HP Cutoff**
  and **HP Res** (encoders 5 and 6) shape a resonant two-pole high-pass after the four-pole low-pass.
  Set **HP Cutoff** to zero to bypass the high-pass. Filter velocity and aftertouch are on **Pressure**.
- **Osc A** and **Osc B** still have three waveform switches. Try **Triangle + Saw** for a blend
  between the two. Adding a waveform now adjusts the blend level. With **Pulse** alone and no
  modulation, **Pulse Width** gives a square at 50% and silence at either end. **Mixer → Osc B Fine** spans
  ±50 cents. For slow beating, start near the center.
- **LFO Send → Pulse Width** moves both pulses. With a nonzero LFO amount the duty cycle stays
  between 2% and 98%, so a deep sweep keeps playing. Try A Pulse alone, Width 31%, Triangle LFO,
  Fast range, Rate 43% and Amount 76%. Add Saw for a hollow blend. Set Amount to zero or disable
  the route to reach silence at the manual width limits.
- **Mixer → Hard Sync** restarts A each time B wraps. Turn up A, lower B and sweep A’s pitch.
  **Poly-Mod → Osc B Amt** uses B’s waveform even with B turned down in the mixer.
- **Filter → Resonance** can make the low-pass sing on its own. Start at low monitor volume.
  Set both oscillator levels, Sub, Noise, Env Amt, Vintage and HP Cutoff to zero. Disable filter
  modulation. Set Cutoff to 40%, Resonance to 100% and Key Track to Full. Play C4, then C5.
  The filter tone rises an octave. On Half, play C4 then C6 for the same rise. At the upper and
  lower frequency limits, the filter stops tracking.

The design follows the [TORAIZ AS-1](https://www.pioneerdj.com/en/product/music-production/toraiz-as-1/)
for oscillator tuning, pulse width and filter tracking. The blend levels, drive and response curves
are PRO1 design choices. Calibration against a physical AS-1 is still open.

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
| | **Mixer** | Osc A Level, Osc B Level, Noise, Osc B Fine, Hard Sync, Sub |
| | **Filter** | Cutoff, Resonance, Env Amt, Key Track, HP Cutoff, HP Res |
| Shape | **Voice** | Vintage, Osc Spread, Master Tune, Voices, Unison, Stack |
| | **Filt Env** | Attack, Decay, Sustain, Release, Curve, Speed |
| | **Amp Env** | Attack, Decay, Sustain, Release, Curve, Speed |
| Motion | **LFO** | Rate, Shape, Range, Amount, Fade In, Sync |
| | **LFO Send** | Pitch, Osc A, Osc B, Pulse Width, Filter, Sync Rate |
| | **Poly-Mod** | Env Amount, Osc B Amt, Osc A Pitch, Filter, Glide, Glide Mode |
| | **Arp** | Pattern, Octaves, Clock Rate, Gate, Tempo Src, Tempo |
| Performance | **Vibrato** | Vib Rate, Vib Depth, Wheel, Fade In, Bend Target, Bend Range |
| | **Pressure** | AT Filter, AT LFO, Amp Velocity, Filter Velocity, Env Amt, Voice Mode |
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

The factory patches keep the current voice limit and start with the sub and high-pass off.
Saved PRO1 states restore all 98 controls, including the voice count. Old PRO8 SP-16 mono states
open with one voice. Other old states open with four, and larger unison stacks are capped at four.
The old quality switch is ignored. The SP-16 engine always runs at the host sample rate. Expect
differences from older oversampled projects and chords that used more than four voices. PRO8 cannot read a project state
saved by PRO1. Keep a copy of the original project if you plan to return to PRO8. The desktop editions use a different format.

If you used a development build with the CPU Mode control, review automation for that control.
Its parameter ID now selects Voices. Remove old CPU Mode automation to keep the selected voice count.

## Play from an external MIDI keyboard

Use DriftOS 0.0.4-alpha or later for MIDI IN on plug-in tracks. Enable the input under
**UTILITY → MIDI → MIDI PORTS** and choose **INSTRUMENT** under **CONTROLLERS**.
Enable **NOTE/CC** in **PROJECT SETTING (MIDI IN)**, then assign the keyboard’s channel
to the PRO1 track in **CHANNEL MAPPING**. Sustain, velocity, pitch bend and pressure are supported.

## Engine and tests

The SP-16 engine allocates four voice slots. It smooths moving controls and skips silent voices.
Both oscillators and the sub correct waveform edges at fractional sample positions. For PWM the
engine tracks the moving pulse edge, including when it overtakes the oscillator on a low note. The four-pole
filter interpolates a shared tuning table prepared at the host rate. It computes feedback every
sample, with a soft limit on the drive. On ARM the modulation generator
spreads its work across small batches to avoid a large refill in one audio block.

The regression tests cover voice allocation, priority, pedal and retrigger behaviour, sub pitch,
high-pass response, old project states, factory recall, filter bend, self-oscillation pitch,
pulse width, deep PWM, hard sync, high triangle harmonics, oscillator tuning and split callbacks. CPU headroom
and live playing on the physical SP-16 remain unverified.

## Build

Use the [sp16plugins SDK](https://github.com/PimpMySP16/sp16plugins), CMake, a C++17 compiler and
Python 3. The build embeds the factory bank from the source tree.

To build for the DriftOS desktop preview, configure a Linux ARM64 build from the repository root. Use a
compiler that runs natively in that environment.

```sh
cmake -S sp16 -B build/sp16-preview -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/path/to/sp16plugins
cmake --build build/sp16-preview
```

DriftOS identifies `PRO1.clap` as `com.hdslave.pro1`. Use a DriftOS build with project ID migration when opening older projects.

Use the SDK's unit toolchain image for the 32-bit ARM build. In that container, mount this source tree at `/work`
and the SDK checkout at `/sdk`. Then run these commands from `/work`.

```sh
cmake -S sp16 -B build/sp16-unit -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/sdk \
  -DCMAKE_TOOLCHAIN_FILE=/sdk/template/cmake/sp16plugins-unit.cmake
cmake --build build/sp16-unit
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot \
  /sdk/build-unit/conformance/sp16plugins-check --unit -j 3 build/sp16-unit/PRO1.clap
```

For the native DSP regression tests, configure the preview build with `-DBUILD_TESTING=ON`, build it, and run
`ctest --test-dir build/sp16-preview --output-on-failure`.

To package the unit binary for the stick, run
`sp16/package.sh /path/to/sp16plugins build/sp16-unit/PRO1.clap build/PRO1-1.3.0-SP-16.zip`.

## License

PRO8's DSP and factory bank are by **mtzvfilm**. The port is released under GPL-3.0-or-later. See the GPL license
in the repository root or in the plug-in documentation folder. The bitmap drawing code from the sp16plugins template
is covered by its [MIT license](LICENSE.sp16plugins). The CLAP and screen headers keep their own MIT notices in
[CLAP-MIT.txt](CLAP-MIT.txt) and [LICENSE.screen](LICENSE.screen).

The panel uses Barlow Condensed by the Barlow Project Authors and DSEG14 Classic by keshikan, from the original PRO8
interface. Both fonts are licensed under the SIL Open Font License 1.1, and the stick package includes both licenses.

TORAIZ, SP-16 and Pioneer DJ are trademarks of their respective owners. PRO1 is an independent project and is not
affiliated with or endorsed by AlphaTheta or Pioneer DJ.
