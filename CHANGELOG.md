# Changelog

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
