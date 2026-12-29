# Changelog

## 1.3.0 — PRO1 for SP-16 — 2026-12-29

- Blend oscillator waveforms, smooth waveform edges and sync resets, and extend oscillator B fine
  tuning to ±50 cents. Poly-Mod uses B’s waveform.
- Keep the pulse audible through deep LFO sweeps and retain the original pulse polarity in
  saw blends. A pulse alone fades out at the manual width limits with modulation off.
- Compute edge corrections only on samples containing an edge, wrap or sync reset.
- Retune the resonant four-pole low-pass and speed up its envelope response. Full and Half key
  tracking now rise an octave over 12 and 24 keys. Filter gain lookup runs at audio rate.
- These changes affect saved sounds. All parameter IDs, preset keys and the state format are unchanged.
  Desktop PRO8 retains its existing engine.

## 1.2.1 — PRO1 for SP-16 — 2026-12-28

- Use `com.hdslave.pro1` for the instrument and `com.hdslave.pro1.factory` for its bank. The parameter IDs, preset keys and sound format are unchanged. Use DriftOS with project and preset migration for earlier files.

## 1.2.0 — PRO1 for SP-16 — 2026-12-27

- Start with one voice. Use **Voice → Voices** for up to four at the host sample rate.
  The SP-16 build drops the eight-voice and oversampling modes. Desktop PRO8 is unchanged.
- Add legato and retriggering with last, low and high priority, a triangle sub and a resonant
  high-pass. Keep the 18-bank layout, existing parameter IDs and all 100 factory patches.
- Recall PRO8 SP-16 projects through the same CLAP ID. Older polyphonic states use four voices.
  New saves include the selected voice count and tone controls.
- Spread modulation work across ARM callbacks and reduce repeated work on voices, parameter
  events and delay lines. Use smaller envelope batches and process four samples at a time at unity gain.
- Back up older projects before saving. PRO8 cannot read PRO1 states. Keep only one of the two
  plug-ins installed at a time because they share a CLAP ID.

## 1.1.4 — 2026-12-04

This regular release replaces 1.1.3. It changes only the labels of six SP-16 bank keys. The sound is the same as
1.1.3, and the desktop plug-ins differ from 1.1.3 only in their version number.

- The six bank labels that were too wide for their keys (FILT ENV, AMP ENV, LFO SEND, POLY-MOD, VIBRATO and
  PRESSURE) are one pixel smaller and sit further right, centred between the key's lamp and its right edge. In 1.1.3
  they came within 0 to 5 pixels of the lamp. Each now keeps at least 4 clear pixels from the lamp and from the
  key's edge. The lamps and the other twelve keys are unchanged.

## 1.1.3 — 2026-12-04

This regular release replaces 1.1.2. It changes only the SP-16 panel. The sound is the same as 1.1.2, and the
desktop plug-ins differ from 1.1.2 only in their version number.

- The program slot, the bank number and the patch name share one display line above the bank keys, in that order.
  The separate BANK window is gone.
- The bank keys are 39 pixels tall instead of 32, with their labels centred. The display line and the three rows of
  keys span the logo plate's height and end where the six controls end, with 5-pixel gaps throughout.
- The whole layout sits 3 pixels lower, so the space above and below it is even: 9 and 10 pixels instead of 6
  and 13.

## 1.1.2 — 2026-12-04

This regular release replaces 1.1.1. It merges mtzvfilm's PRO8 1.0.4 (engine, effects and plug-in stability
release) into the SP-16 port. The desktop render test matches upstream 1.0.4 bit for bit on macOS. The SP-16 engine
and effects keep their optimizations and match upstream 1.0.4's desktop output to within float rounding (−150 dBFS
or lower), except for the output low-pass corners below.

The SP-16 build keeps the output low-pass corners of 1.1.1. Upstream 1.0.4 caps them at 0.45 of the oversampled
rate, which at 44.1 kHz moves the second low-pass from 41 kHz to 39.69 kHz: 0.025 dB more at 15 kHz and 0.054 dB
more at 20 kHz, with a small phase shift near the top of the band. The desktop plug-ins take that change; the
SP-16 plug-in does not. Both rules give the same corners at 48 and 96 kHz, and the SP-16 output at 8–32 kHz
matches 1.1.1.

Upstream 1.0.4 changes the SP-16 sound in these places:

- A note that starts on a silent voice resets the sample-and-hold CV filters instead of gliding from the voice's
  previous pitch. When the 100 factory patches, which leave the effects off, are played in turn on one instance,
  this is the only difference from 1.1.1: at most −73.6 dBFS, at the start of notes.
- Effects switched on or off fade with an 8 ms time constant, and an effect switched off clears its buffers once it
  is silent. A type change fades the old type out before the new one fades in. The chorus reads one sample later.
  Tape and BBD delay repeats are tone-filtered on both sides, and PingPong repeats are high-passed at 70 Hz on both
  sides. Delay glide no longer depends on the sample rate. Reverb size and pre-delay move smoothly, and the
  pre-delay reads between samples.
- The arpeggiator takes the velocity of each new note, and the sustain pedal holds arpeggiated keys. Repeated keys
  were already ignored on SP-16.
- Voices above a lowered polyphony ring out. Denormals are flushed. A non-finite filter or output value is replaced
  with silence and the filter state behind it is cleared; the desktop plug-ins also reset the engine and effects.
- Aftertouch to the VCA and pitch bend to volume are active in the engine, but the SP-16 panel does not expose them
  and no factory patch uses them.

Other changes:

- On SP-16 the merge costs more CPU than 1.1.1. An eight-note chord with filter LFO, chorus, delay and reverb uses
  5.5–6.2% more instructions per 64-frame callback in Cortex-A9 emulation at 44.1 kHz. With four sample-timed
  parameter edits per callback it uses 8.8–9.4% more. It still uses fewer instructions than 1.1.0: 7.0–7.8% fewer
  without parameter edits and 2.9–3.6% fewer with them. Most of the increase is upstream's new effect gating, tone
  filtering and reverb smoothing. To keep the rest down, the SP-16 engine flushes denormals from its oscillator,
  filter and output states every 64 frames instead of on every sample, tests the voice sum for a non-finite filter
  output instead of each voice, and caches the aftertouch and bend-to-volume conditions. In every build the effects
  skip gate and glide updates once these have settled. The effects keep upstream's per-sample flush, which ends
  their feedback tails. Compared with upstream's per-sample flush and checks, the SP-16 output changes only in
  release tails, more than 600 dB below full scale, and the desktop render matches upstream 1.0.4 bit for bit. CPU
  headroom on a physical SP-16 has not been measured.
- The SP-16 tests check that a released chord falls to exact silence without subnormal output, and that the tail
  does not depend on the callback sizes.
- The SP-16 plug-in runs the effects until their fade-out has finished, so an effect switched off no longer keeps
  its old tail.
- The desktop plug-ins take upstream's panel fixes (fine Shift-drag, Delete disabled on empty slots), its lock-free
  panel and tempo updates, its macOS class isolation, its note-choke and reset handling, and its safer preset and
  settings files. Upstream 1.0.4 refuses to activate below 8 kHz or above 768 kHz. These plug-ins accept any finite
  rate above 0 Hz, as 1.1.1 did, so they still pass the CLAP and VST3 validators' sample-rate tests, which run from
  1.2 kHz to 1.2 MHz, with finite output and no subnormals.
- The desktop render test now covers the arpeggiator, poly-unison stealing, aftertouch, effect switching at three
  sample rates, silent tails, and an effects reset after the reverb has settled. The Windows build compares its
  output with upstream 1.0.4.

## 1.1.1 — 2026-12-04

This regular release replaces 1.1.0. It contains the SP-16 optimizations from Beta 1 and Beta 2 and does not
change the sound.

- On SP-16, an eight-note chord with filter LFO, chorus, delay and reverb uses 12.4–12.6% fewer instructions per
  64-frame callback than 1.1.0 in Cortex-A9 emulation at 44.1 kHz. With four sample-timed parameter edits per
  callback, it uses 11.3–11.5% fewer. CPU headroom on a physical SP-16 has not been measured.
- Voices with matching envelope histories share envelope samples. Oscillator octave scales, envelope targets and
  resonance gain are computed when the controls change, and the decimation filter computes four adjacent outputs
  together. The arpeggiator skips silent voices between steps and keeps rendering release tails.
- The SP-16 unit and Linux ARM64 builds match 1.1.0 and Beta 2 bit for bit across all 100 factory patches and all
  27 effects-mode combinations. The desktop render matches Beta 2 byte for byte.
- The README and SP-16 guide now cover the SP-16 port, including panel images rendered by the unit plug-in, the
  full 18-bank encoder map, external keyboard setup, and what was tested where.

## 1.1.1 Beta 2 — 2026-12-03 (work in progress)

- On SP-16, held voices with matching envelope histories share calculations. Staggered notes, voice stealing, and parameter automation retain their own timing.
- With eight notes, filter LFO, chorus, delay, and reverb, the emulated Cortex-A9 used 7.2% fewer instructions per callback than Beta 1 for a simultaneous chord and 2.5% fewer for separately played notes. Physical SP-16 headroom still needs testing.
- The arpeggiator skips silent voices between steps while continuing to render release tails. Factory preset A88 Firefly used 8.8% fewer instructions in the same emulator.
- Added a sample-by-sample regression check for held chords, voice masks, steals, envelope edits, and arpeggiator transitions.

## 1.1.1 Beta 1 — 2026-12-03 (work in progress)

- Reduced eight-voice SP-16 processing cost by 5.95–6.81% across dry, effects, and automation benchmarks against 1.1.0 in Cortex-A9 emulation. Physical SP-16 performance is awaiting verification.
- Added regression tests for pitch boundaries, deterministic voice noise, modulation phase and uneven audio callback sizes.

## 1.1.0 — 2026-12-03

- Added the hdslaveOS-SP16 instrument with eight-voice track MIDI, 100 factory patches and 18 six-knob pages on the black-metal and red digital panel. Filter-only pitch bend follows the wheel even when the other filter modulation sources are off.
- Reduced per-voice DSP calculations on desktop and SP-16. Desktop rendering also skips fully idle voices and takes a direct stereo output path with all effects bypassed. Existing desktop projects retain their plug-in IDs and polyphony settings.
- Desktop plug-in scans can read the descriptor without touching the user preset directory. The first instrument instance still loads the same factory and user banks.
- Fixed non-finite desktop output at low host sample rates by keeping the output filters below the internal Nyquist frequency.

## 1.0.4 — 2026-12-04

Engine, effects and plugin stability release.

- DSP: `AT VCA` (aftertouch to amplifier) and `BEND -> VOL` are now active
- Fix (DSP): output low-pass filters stay stable at lower sample rates (e.g. 32 kHz)
- Fix (DSP): arpeggiator with sustain pedal no longer leaves hanging notes after releasing keys and pedal; arpeggio stepping and multi-core voice dispatch are now allocation-free on the audio thread
- Fix (DSP): smoother voice stealing in unison/poly-unison, clean release tail when lowering polyphony, denormal flushing and NaN/Inf protection
- Effects: click-free on/off gating and buffer clearing on bypass/mode switch, symmetric L/R delay tone filtering, sample-rate-independent delay glide, smoothed reverb size and pre-delay
- Plugin: panel MIDI CCs and host BPM display updates are dispatched lock-free to the main thread on both macOS and Windows (fixes a potential use-after-free on macOS); added `CLAP_EVENT_NOTE_CHOKE` and direct `reset()` handling
- Fix (macOS): versioned Objective-C WebView/bridge classes to avoid class collisions when multiple versions are loaded in a host
- Fix (Panel): `Shift`-drag on knobs now gives fine control instead of coarse; disabled Delete on empty preset slots
- Core: locale-independent JSON parser/writer, safer atomic preset/settings file writes, and lifetime guards around modal file dialogs

## 1.0.3 — 2026-11-27

- Fix (macOS, Audio Unit): the panel stayed black in Logic, Ableton Live and other AU hosts. The AU wrapper starts the
  plugin before all of its globals exist, and the path to the panel (ui.html) was wiped; the seed banks were not
  copied on the first start for the same reason (they are now). CLAP and VST3 were not affected
- Panel: lighter UI code, the unused computer-keyboard note handling is removed (in a DAW the host plays the
  computer keyboard; text fields still tell the host when you type)

## 1.0.2 — 2026-11-26

Windows version (VST3 + CLAP) and engine fixes.

- Core and plugin code split into portable C++17 and a small OS layer (macOS / Windows); no change to the sound
- Windows: VST3 + CLAP build with the panel in WebView2, presets in %APPDATA%\PRO8
- Fix: notes held by the sustain pedal (CC 64) are now released when the pedal goes up (they hung until the same
  key was played again); keys still down keep sounding, mono returns to the last held key
- Fix: switching the arpeggiator on with keys held left those notes sounding forever (also on a preset change)
- Fix: moving VINTAGE, OSC SPREAD or TUNE (or any settings update) cut all sounding notes
- Fix: MIDI CCs that are not panel knobs (sustain, mod wheel, all notes off) were applied later on the main thread,
  out of order with the notes and wrong in offline bounces; they now act sample-accurately
- Fix: the panel's output volume slider showed 0 dB after reopening a project (the level itself was restored)
- Fix: preset names from imported .syx files are shown as text (a name with < > broke the preset list)
- UNISON: last-note priority like MONO; releasing the sounding key returns to the previous held key (also after the
  sustain pedal); arpeggiator notes no longer count as held keys in MONO / UNISON
- Third-party licenses: Microsoft WebView2 SDK loader (BSD 3-Clause, Windows build only) added
- 10 new sound demos on the project page
- macOS: otherwise the same plugin as 1.0.1 (file dialogs on the current API); projects and presets load unchanged

## 1.0.1 — 2026-11-26

Licensing cleanup.

- The PRO-800 factory bank is no longer shipped: the PRO8 bank is now bank A and loads by default
  (your own PRO-800 banks still import as .syx)
- License texts (GPL-3.0 and third-party: CLAP, clap-wrapper, VST3 SDK, AudioUnitSDK, DSEG font) shipped in every
  plugin bundle and shown in the installer
- SPDX license headers in the sources, trademark disclaimer extended (README, project page)

## 1.0.0 — 2026-11-26

First public release.

- 8-voice (up to 64) analog engine calibrated on a hardware PRO-800
- CLAP, VST3 and AU for macOS (universal)
- Effects, preset library (26 banks, .syx / .fxp / .fxb), arpeggiator, DAW tempo sync, poly unison, VINTAGE / OSC SPREAD, master tune
- Factory content: PRO-800 factory bank (A) and the PRO8 bank (B)
