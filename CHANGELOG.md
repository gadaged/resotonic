# Changelog

All notable changes to Resotonic. The project follows semver-ish `MAJOR.MINOR.PATCH`
where MINOR bumps are feature releases (the `VERSION` file drives `project()`).

## [0.22.0]

- Added tempo-synced Tremolo and three presets for bass, lead and drums.
- Added Bitcrush Difference, Notes Only and Follow.
- Improved Follow Audio on short monophonic notes. Follow MIDI has an incoming-note indicator.
- Show double accidentals in chord names, including Bbb in C Dim7.
- Place the transfer curve beneath the Squash controls.
- Adjust Series and Spread in the Resonator panel. The preset picker and parameter menus use an embedded font.

## [0.21.0]

- Save and recall your own presets from the Preset menu.
- Series and Spread Amount shape overtone placement in the Resonator.
- Knob readouts use a stronger value style.

## [0.20.2]

- **Host and transport**. Oversized blocks are processed in prepared-size segments.
  Non-finite input samples are replaced with silence. Sidechain inputs stay unchanged.
  MIDI Note On/Off is tracked per channel and applied at event positions. Host bypass
  preserves reported latency, and preparing the plugin clears previous delay contents.
- **Filter and editor**. Automation gives the same result with the editor open or
  closed. Fresh instances and factory presets use an explicit selectable filter type.
  Existing states keep their stored Off value. Changing filter type blends the two
  responses, and the key display no longer changes host parameters.
- **DSP**. Pitch Follow uses anti-alias decimation across supported rates. Harmonic
  Spread starts in the selected layout and fades through retunes. Auto Gain compares
  delay-aligned power over time. BitCrush fades when toggled or moved between positions.
- **Spectrum**. Audio snapshots use a single-writer mailbox and bypass predictions
  stay in the editor thread. Meter peaks are measured over whole host blocks.
  The analyzer drains enough samples for continuous display at 192 kHz.
- **Builds and tests**. Added CTest targets for the existing suites and regression
  checks. Added a Universal macOS build and release ZIP workflow for VST3, AU and
  Standalone.

## [0.20.1] — 2026-11-24

Bugfix release (the VERSION bump makes hosts rescan the plugin).

- **Factory presets**: 11 filter-based presets (Air HP, Low Drone LP, Warm Body, Vocal
  Air, Formant Voice, Rain Choir, Glass Sky, Noise Soprano, Kick Tuner, Noise Bass,
  Bass Eroder) loaded with the filter silently off — every factory preset now stores the
  full parameter set and loads exactly as designed. Noise Bass also drops a dead drive
  value.
- **Legacy states**: sessions saved by an older version with the filter enabled keep it
  enabled after the upgrade (explicitly stored Off states are untouched).
- **Legacy chord migration**: the v0.8 "chord 9 = Scale" remap now fires only for states
  saved before v0.9 — since v0.18 index 9 is a real chord (Dim7), and a current Dim7
  selection no longer silently resets to Minor on reload.
- **Filter combo**: the type dropdown could desync from the parameter (choosing LowPass
  wrote Off, LP presets displayed HighPass) — the combo is mapped manually and exactly.
- **Key row**: black-key roots no longer display as naturals in the `Auto` spelling.
- **BitCrush**: jumping to a transparent setting (16 bit / full rate) no longer clicks —
  the shortcut is decided on the smoothed values.
- **Squash / transport**: NaN playhead positions count as "no playhead" (no retrig
  machine-gun); `prepareToPlay (0, 0)` and other degenerate host calls are guarded;
  residual smoothing is per-sample, so mono and stereo render identically.
- **Threading**: publish sequence numbers are wrap-safe (32-bit unsigned), harmony mode /
  harmonic spread / sample rate cross-thread values are atomic, and predicted spectrum
  snapshots use the same Nyquist gate as the audio path.
- **GUI**: the spectrum grid renders at native scale on HiDPI/Retina displays (it was
  baked into a 1x bitmap); the key and filter-type controls are correct the moment the
  window opens.
- **Tests**: new offline regression pack (case RV, 14 scenarios: preset round-trips
  against the real plugin binary data, legacy migration, oversized blocks, mono≡stereo
  equality, 44.1/96/192 kHz matrix, filter shapes, sidechain, NaN playhead, full state
  round-trip, crush transparency convergence, parameter churn); `preset_check.ps1` grows
  to 53 checks per preset including filter consistency.

## [0.20.0] — 2026-11-21

First public release.

- **RESONATOR**: up to 120 peaking bands locked to the chosen harmony — the chord
  slots, every scale degree, or all 12 semitones; 10 overtones per note with a
  rolloff, per-note octave mode, harmonic spread.
- **FOLLOW**: built-in pitch follower retunes the harmony to the input audio
  (sidechain bus supported).
- **SQUASH**: 2x oversampled clipper with BPM/note-synced pump envelope.
- **BITCRUSH / FILTER**: retro grit and tone shaping, pre or post the resonator.
- 40 factory presets in 8 families, 53 automatable parameters, dark/light themes
  with 12 accents. VST3 + Standalone, Windows.
