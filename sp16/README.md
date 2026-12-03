# PRO8 for the TORAIZ SP-16

**PRO8 1.1.1 Beta 2 is a work in progress.** The unit build has been tested under Cortex-A9 emulation. Playback and CPU headroom on a physical SP-16 still need verification.

PRO8 ports mtzvfilm's two-oscillator analog polysynth to hdslaveOS-SP16 as a stereo CLAP instrument. The port uses the sp16plugins 0.2 draft, with six-encoder remote-control banks and the SP-16 screen extensions versions 2 and 1.

## Play and edit

In hdslaveOS-SP16, make a **PLUGIN** track, choose **PRO8** from **SELECT PLUGIN**, then select **OPEN UI**. Tap any bank to assign its six parameters to the six knobs. Turn the big selector to cycle through banks and press it to return to Play. The host's bottom strip follows the active bank.

For an external keyboard, use a host with [plug-in track MIDI routing](https://github.com/hdslave/hdslaveOS-SP16/commit/189e3222ad9ba73e7b19ea0843a14595e66d8a96). Enable the input under **MIDI PORTS**, choose **INSTRUMENT** under **CONTROLLERS**, and enable **NOTE/CC** under **UTILITY → MIDI → PROJECT SETTING (MIDI IN)**. Assign the keyboard channel to the instrument track in **CHANNEL MAPPING**. Eight notes can sound together.

The red key marks the active bank. The two-digit **BANK** window follows the selector, and **PROGRAM** shows the factory slot and patch name. The six red displays line up with the encoders. For bipolar controls the meter grows left or right from its center.

| Play | Shape and motion | Expression and effects |
| --- | --- | --- |
| Play | Filt Env | Vibrato |
| Osc A | Amp Env | Pressure |
| Osc B | LFO | Chorus |
| Mixer | LFO Send | Delay |
| Filter | Poly-Mod | Reverb |
| Voice | Arp | FX Mix |

The Arp bank includes pattern, octaves, rate, gate length and tempo source. Host tempo drives the arpeggiator and synced LFO and delay when **Tempo Src** is set to **Host**. The effects are off in the init patch. Enable each in its bank and set its mix in **FX Mix**.

Select **PRESETS** in the track menu to browse the 100 original factory patches or save a new patch in the shared preset library. Projects keep their sound through CLAP state. The SP-16 edition uses its own plug-in ID and state format and has no desktop bank import/export panel. Its eight-voice budget is shared by all notes in one instance. Poly Unison divides those voices among the stacks, and unison needs to be enabled in the **Voice** bank for it to take effect.

## Build

The SDK checkout used for this build is [sp16plugins at 52f165b](https://github.com/hdslave/sp16plugins/commit/52f165b). The build also requires CMake, a C++17 compiler, and Python 3 to embed the original factory bank from the source tree.

From the repository root, configure a Linux ARM64 build for the hdslaveOS-SP16 desktop preview. The compiler must be native to that environment.

```sh
cmake -S sp16 -B build/sp16-preview -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/path/to/sp16plugins
cmake --build build/sp16-preview
```

Use the SDK's unit toolchain image for the 32-bit ARM build. In that container, mount this source tree at `/work` and the SDK checkout at `/sdk`, then run from `/work`.

```sh
cmake -S sp16 -B build/sp16-unit -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DSP16PLUGINS_SDK=/sdk \
  -DCMAKE_TOOLCHAIN_FILE=/sdk/template/cmake/sp16plugins-unit.cmake
cmake --build build/sp16-unit
qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot \
  /sdk/build-unit/conformance/sp16plugins-check --unit -j 3 build/sp16-unit/PRO8.clap
```

For the native DSP regression test, configure the preview build with `-DBUILD_TESTING=ON`, build it and run `ctest --test-dir build/sp16-preview --output-on-failure`.

Unzip the SP-16 package at the stick root. It places `PRO8.clap` in `Plugins/` and documentation in `PluginDocs/PRO8-docs/`. To create the package from the unit binary, run `sp16/package.sh build/sp16-unit/PRO8.clap build/PRO8-1.1.1-beta.2-sp16.zip`.

## License

PRO8 DSP and factory bank by **mtzvfilm**. The port is released under GPL-3.0-or-later. See the GPL license in the repository root or the plug-in documentation folder. The bitmap drawing code from the sp16plugins template is covered by its [MIT license](LICENSE.sp16plugins). The CLAP and screen headers keep their own MIT notices in [CLAP-MIT.txt](CLAP-MIT.txt) and [LICENSE.screen](LICENSE.screen).

The panel uses Barlow Condensed by the Barlow Project Authors and the original PRO8 interface's DSEG14 Classic by keshikan. Both fonts use the SIL Open Font License 1.1. The stick package includes both font licenses.

## SP-16 performance

**1.1.1 Beta 2 (work in progress).** Held voices can share envelope samples when their histories match exactly. The arpeggiator checks which voices are active whenever it advances a step. Each oscillator, filter and effects processor still runs at its original rate. At 44.1 kHz and 64 frames per callback, eight notes with filter LFO, chorus, delay and reverb used about 7.2% fewer Cortex-A9 guest instructions than Beta 1 when struck together, and 2.5% fewer when played separately. With four sample-timed parameter edits per callback, the reductions were about 5.7% and 1.4%, respectively. These tests covered three effects-mode combinations under QEMU. The arpeggiated factory preset A88 Firefly used 8.8% fewer instructions in a separate test. Physical SP-16 CPU headroom remains unmeasured.

The SP-16 build retains the calibrated oscillators, four-pole filter, 2× oversampling and the original stereo effects. It keeps audio-rate math in native floating point and caches patch-dependent coefficients. It uses the same circuit model and a fixed eight-voice budget per instance. The ARM conformance and instruction-count checks run under QEMU. Sustained eight-voice playback with effects still needs a physical SP-16 timing check.

Version 0.1.1 caches envelope rates, voice calibration and effects coefficients and writes the dry mono signal to both output channels after applying gain once. In Cortex-A9 emulation at 44.1 kHz, average instructions per 64-frame block with eight notes fell 22% dry, 21% with all three effects, and 19% with those effects and four sample-timed parameter changes per block, compared with 0.1.0.

Version 0.1.4 reuses static oscillator pitch targets and shares identical filter modulation calculations across voices. In a 128-block comparison with 0.1.3 at 44.1 kHz, eight sustained notes used 13.3% fewer guest instructions dry, 17.9% fewer with filter LFO, chorus, delay and reverb, and 15.3% fewer with four additional sample-timed parameter edits per block. Across six factory patches, average block cost fell by 2.5% to 16.0%. Resetting a dry instance also avoids clearing unused effect buffers.

Version 0.1.5 reuses filter coefficients and note velocity gains, shares more of the LFO calculation across voices and smooths only controls that are moving. In the same 128-block comparison against 0.1.4, eight sustained notes used 10.8% fewer guest instructions dry, 5.7% fewer with the filter LFO and all three effects, and 4.3% fewer with four additional sample-timed parameter edits per block. Across six factory patches, average block cost fell by 2.8% to 3.7%. The two unit builds produced bit-identical audio for all 100 factory presets and all 27 tested effects-mode combinations.

Version 0.1.6 skips settled filter-control calculations and uses the existing filter polynomial directly for small tuning shifts. Once a voice is silent, its filter envelope can finish its release independently. Compared with 0.1.5, eight sustained notes used 3.82% fewer Cortex-A9 guest instructions dry, 1.95% fewer with filter LFO and all three effects, and 3.85% fewer with four additional parameter edits per block. With one note held and seven silent voices finishing long filter releases, average block cost fell by 37.3%. The unit builds produced bit-identical audio for all 100 factory presets, all 27 tested effects-mode combinations and the release-and-retrigger test.

Version 1.1.0 restores live MIDI pitch-wheel response on patches that route bend to the filter with the filter envelope amount, keyboard tracking and filter LFO modulation at zero.

PRO8 1.1.1 Beta 1 reuses oscillator octave scales and envelope targets, computes resonance gain when the controls change, and evaluates four adjacent outputs of the 95-tap decimation filter together. With eight held notes at 44.1 kHz and 64 frames per block, the unit build used 6.26% fewer Cortex-A9 guest instructions than 1.1.0 dry, 5.95% fewer with filter LFO, chorus, delay and reverb, and 6.81% fewer with those effects and four sample-timed parameter edits per block. Across six factory patches, the reduction was 5.07–6.76%. These measurements used QEMU. Physical SP-16 callback time remains unmeasured.

The beta unit download is `PRO8-1.1.1-beta.2-sp16.zip`. The Linux ARM64 preview package runs in the hdslaveOS-SP16 desktop preview. The macOS SDK preview runs in the SP-16 screen host. For a Mac DAW, use the desktop installer.
