# Resotonic

A JUCE-based VST3 audio effect (FL Studio compatible): a **chord resonator** that boosts the
frequencies of the notes of a chord, a whole **scale**, or all **12 semitones** — plus their
overtones — like sympathetic resonance on a piano with the pedal held down. A built-in
**squash** stage presses the result into rich harmonics, and a pixel-flavoured **bitcrush**
adds retro grit.

Feed it white noise, rain, ambience or a drum loop and it starts "singing" the harmony you picked.

![screenshot](docs/screenshot.png)

## Signal chain

```
Sidechain in ─┐
              ├─▶ FOLLOW (note/pitch → scale degree → diatonic chord)   [Chord target only]
input ────────┴─▶ Resonator (up to 12 slots × harmonics, boost or notch)
              ─▶ SQUASH (drive / bias / soft↔hard clip / envelope)
              ─▶ BitCrush (pre or post) ─▶ Filter ─▶ Mix ─▶ Output ─▶ meter / spectrum
```

## Harmony

- **TARGET**: `Chord` (root / 3rd / 5th / 7th slots with per-note controls),
  `Scale` (every degree of the selected scale resonates), `Chromatic` (all 12 semitones).
- **15 scales**, **9 chord templates** + the **DIATONIC** toggle: when on, chord intervals are
  built from the selected scale instead of the fixed template — chord notes can never fall
  outside the key.
- **FOLLOW (chord source)**: `MIDI` (notes played into the plugin) or `Audio` (built-in pitch
  follower, NSDF/MPM — works on monophonic material and sidechains). In MIDI mode FL needs a
  **MIDI Out** channel routed to the plugin's wrapper input port (see below); the Audio mode
  needs no setup.
- **Per note**: GAIN (−24..+24 dB — positive boosts, negative cuts a notch), FINE (±50 cents),
  SPREAD (width multiplier) and an ALL OCT toggle (harmonic series becomes pure octaves).

## Squash, crush, filter

- **SQUASH**: the resonant peaks are pressed into a ceiling (small-signal gain stays 1 — only
  peaks bend). DRIVE pushes more signal into the curve, SHAPE morphs soft tanh ↔ hard clip,
  BIAS skews it asymmetric (even harmonics, saw-like), MAKEUP compensates the level. The press
  depth is modulated by an envelope: SYNC = `Free` / `BPM` (1/1..1/32, triplets and dots,
  phase-locked to the host transport) / `Note` (retrig on MIDI notes, audio-transient fallback).
- **BitCrush**: bit depth + sample-rate hold, dry/wet, and a PRE/POST switch (before the
  resonator or after the squash).
- **Filter**: LP / HP / BP with frequency and resonance, feeding the resonator.

## GUI

- Spectrum analyzer (with a subtle ghost of the dry input) + analytic resonance curves,
  colour-coded per note. Drag the note handles: vertical = gain, horizontal = fine, wheel = spread.
- Everything is resizable by dragging the corner (0.75×–2.5×), tooltips on every control,
  LED toggles, pixel-style labels. 24 factory presets.
- **Sidechain**: route another track into the plugin's sidechain bus and FOLLOW=Audio will
  track that signal instead of the main input.

## Parameters (48)

| Section | Parameter | Range | Default |
|---|---|---|---|
| Harmony | Key / Octave / Scale / Chord / Diatonic / Target | C..B / 1..6 / 15 / 9 templates / on-off / Chord-Scale-Chromatic | C / 3 / Major / Minor / off / Chord |
| Chord Source | Follow | Off / MIDI / Audio | Off |
| Notes ×4 | Gain / Fine / Spread / All Oct | ±24 dB / ±50 ct / ×0.25..×4 / on-off | 0 dB / 0 / ×1.0 / off |
| Resonator | Overtones / Harmonics / Rolloff / Bandwidth / All Oct | ±24 dB / 1..10 / 0..24 dB/oct / 0.3..3 st / on-off | 0 / 6 / 0 / 1.0 / off |
| Squash | Drive / Squash / Shape / Bias / Makeup | 0..24 dB / 0..36 dB / 0..1 / ±1 / 0..24 dB | 0 / 0 / 0.3 / 0 / 0 |
| | Sync / Rate / Attack / Release | Free,BPM,Note / 4/1..1/16T / 1..200 ms / 10..2000 ms | Free / 1/8 / 10 / 150 |
| Bitcrush | On / Bits / Rate / Mix / Position | on-off / 1..16 (16=off) / 500..48000 Hz / 0..100 % / Pre,Post | on / 16 / 48000 / 0 / Pre |
| Filter | Type / Freq / Res | Off,LP,HP,BP / 20..20000 Hz / 0.5..8 | Off / 20000 / 0.71 |
| Output | Mix / Output | 0..100 % / ±24 dB | 100 % / 0 |

Parameter IDs are stable across versions — host automations keep working. The factory `Default`
preset equals the fresh-plugin state (fully transparent).

## DSP notes

- Cascaded RBJ peaking biquads (up to 40 active bands per channel out of 120 reserved slots),
  coefficients refreshed in ≤128-sample chunks with log-domain frequency glide; only active
  bands are processed; zero allocations on the audio thread.
- Squash runs on 2× oversampled polyphase halfband (off at fs ≥ 120 kHz), fast Padé tanh,
  DC blocker; latency is reported to the host and the internal dry path is aligned.
- Pitch follower: NSDF/MPM with parabolic peak interpolation and an octave guard; float SIMD-
  friendly sums, ±octave lag window while locked.
- Spectrum: lock-free FIFOs (output + dry-input ghost) → 4096-point FFT on the message thread;
  band curves are analytic from the triple-buffered band snapshot.

## Building

Requirements: CMake 3.22+, Visual Studio 2022 with the "Desktop development with C++" workload.
JUCE is downloaded automatically (FetchContent).

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Artefacts:

- VST3: `build\Resotonic_artefacts\Release\VST3\Resotonic.vst3`
  (also auto-copied to `%LOCALAPPDATA%\Programs\Common\VST3\`)
- Standalone app: `build\Resotonic_artefacts\Release\Standalone\Resotonic.exe`
- Offline test suite: `tests\build_and_run.cmd` (bypass transparency, ceiling stability,
  pitch tracking, band layouts, MIDI round-trip — 55+ assertions)

## Using in FL Studio

- The plugin is a standard VST3: **Options → Manage plugins → Find installed plugins** →
  add **Resotonic** (Effects).
- **FOLLOW = MIDI**: an insert effect receives pattern MIDI only via a MIDI Out channel —
  1) add a **MIDI Out** generator to the rack and write notes into it,
  2) open Resotonic's wrapper settings in FL (gear icon on the plugin header) and set
  **Input port** to the same port number as the MIDI Out channel,
  3) play the MIDI Out channel — Resotonic follows the notes. Keyboard playing works when the
  plugin window has focus.
- **Sidechain**: on the mixer, right-click the send-arrow at the bottom of another track →
  *Sidechain to this track* → select Resotonic's track. FOLLOW = Audio then tracks that signal.
- FL picks up single-file `.vst3` from user paths and bundle `.vst3` from
  `C:\Program Files\Common Files\VST3`.

## Roadmap

- Preset A/B and dirty-state marker
- Auto-gain (loudness match) as an option
- User preset folder + browser

## License

MIT (pick whatever you prefer before publishing).
