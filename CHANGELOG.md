# Changelog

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
