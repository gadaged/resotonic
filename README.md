# Tonal Resonator

A JUCE-based VST3 audio effect (FL Studio compatible) that acts like a musical equalizer with a memory:
it boosts the frequencies of the notes of a **chord** (built from a selected **scale**) and their
**overtones** — like sympathetic resonance on a piano with the pedal held down — and can then
**squash** the result into rich harmonics.

Feed it white noise, rain, ambience or a drum loop and it starts "singing" the chord you picked.

![screenshot](docs/screenshot.png)

## Signal chain

```
MIDI in ─▶ [FOLLOW: note → scale degree → diatonic chord]
input ─▶ Resonator (3 chord notes × harmonics, boost-only peaking bands)
      ─▶ SQUASH (drive + soft→hard clip + envelope)
      ─▶ Mix ─▶ Output ─▶ meter / spectrum
```

## Features

- **Harmony**: key + octave + 15 scales + 10 chord types (m, maj, dim, aug, sus2, sus4, 7, m7, maj7, Scale).
  The "Scale" chord type builds the chord diatonically from the selected scale.
- **MIDI follow**: with the FOLLOW toggle on, every pressed note is treated as a *degree of the selected
  scale* and the resonator retunes to the diatonic chord of that degree — pressed notes never introduce
  out-of-key notes. Multiple held notes: last-pressed wins, releasing falls back to the previous note.
  No notes held → static tonic chord.
- **Per-note detail**: each of the three chord slots (root / 3rd / 5th) has its own GAIN, FINE detune
  (±50 cents) and WIDTH multiplier.
- **Resonator**: OVERTONES (extra gain for harmonics 2..N), HARMONICS (1..10 per note),
  ROLLOFF (overtone gain slope, 0..24 dB/oct), WIDTH (bandwidth in semitones). Bands only ever
  boost — never notch.
- **SQUASH**: the "press the wave square" stage. SQUASH sets the ceiling the resonant peaks are
  pressed into (small-signal gain stays 1 — only peaks bend), SHAPE morphs soft tanh ↔ hard clip,
  DRIVE pushes more signal into the curve, MAKEUP compensates afterwards. The squash amount is
  modulated by an envelope: SYNC = Free / BPM (retrig on 1/1..1/16T grid, phase-locked to the host
  transport) / Note (retrig on MIDI note-on, automatic fallback to an audio transient detector),
  with ATTACK ("saturation arrives late") and RELEASE ("saturation first, then fades away").
- **Mix** (0–100 % dry/wet), **Output** trim with a stereo RMS+peak meter.
- **GUI**: spectrum analyzer + analytic resonance curves (root/3rd/5th colour-coded) like a classic
  parametric EQ, all controls are rotary knobs (240° sweep), pixel-styled labels. Module power
  switches (Squash / Bitcrush), ALL OCT (resonate across octaves) and INVERT (turn the chord
  bands into notches) toggles. 14 factory presets.

## Parameters

| Section | Parameter | Range | Default |
|---|---|---|---|
| Harmony | Key / Octave / Scale / Chord / Follow | C..B / 1..6 / 15 scales / 10 types / on-off | C / 3 / Major / Minor / off |
| Notes ×3 | Gain | −24..+24 dB | 0 dB (transparent) |
| | Fine | ±50 cents | 0 |
| | Width | ×0.25..×4 | ×1.0 |
| Resonator | Overtones / Harmonics / Rolloff / Width | ±24 dB / 1..10 / 0..24 dB/oct / 0.3..3 st | 0 / 6 / 6 / 1.0 |
| Squash | Drive / Squash / Shape / Makeup | 0..24 dB / 0..36 dB / 0..1 / 0..24 dB | 0 / 0 / 0.3 / 0 |
| | Sync / Rate / Attack / Release / BPM | Free,BPM,Note / 1/1..4/1 (17 divisions) / 1..200 ms / 10..2000 ms / 30..300 | Free / 1/8 / 10 / 150 / 120 |
| Toggles | All Oct / Invert / Squash On / Crush On | on-off | off / off / on / on |
| Bitcrush | Bits / Rate / Mix / Position | 1..16 (16 = off) / 500..48000 Hz / 0..100 % / Pre,Post | 16 / 48000 / 0 / Pre |
| Filter | Type / Freq / Q | Off,LP,HP,BP / 20..20000 Hz / 0.5..8 | Off / 20000 / 0.71 |
| Output | Mix / Output | 0..100 % / ±24 dB | 100 % / 0 |

All v0.1 parameter IDs are unchanged — old sessions and automation lanes keep working
(new parameters load with neutral defaults: Mix 100 %, Squash transparent).

## DSP notes

- Cascaded RBJ peaking biquads (up to 30 bands per channel), coefficients refreshed in sub-block
  chunks (≤128 samples) with log-domain frequency glide and one-pole gain smoothing — click-free
  and independent of host buffer size. Zero allocations on the audio thread.
- Squash runs on 2× oversampled polyphase halfband (disabled at fs ≥ 120 kHz), followed by an
  8 Hz DC blocker; reported latency is compensated by the host.
- Spectrum view: lock-free FIFO → 4096-point FFT on the message thread; band curves are computed
  analytically from the band snapshot (triple-buffered, no locks).

## Building

Requirements: CMake 3.22+, Visual Studio 2022 with the "Desktop development with C++" workload.
JUCE is downloaded automatically by CMake (FetchContent).

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Artefacts:

- VST3: `build\TonalResonator_artefacts\Release\VST3\Tonal Resonator.vst3`
  (also auto-copied to `%LOCALAPPDATA%\Programs\Common\VST3\` by the build)
- Standalone test app: `build\TonalResonator_artefacts\Release\Standalone\Tonal Resonator.exe`

## Using in FL Studio

1. Copy (or point FL's scan path at) the VST3: FL picks up **single-file** `.vst3` from user paths
   and **bundle** `.vst3` from `C:\Program Files\Common Files\VST3`.
2. Open **Options → Manage plugins** → make sure the folder is in the search paths →
   **Find installed plugins** → add **Tonal Resonator** (Effects).

## Roadmap

- Draggable band nodes on the spectrum view
- More envelope shapes for the squash (hold, loop)
- Preset browser with user preset folder

## License

MIT (pick whatever you prefer before publishing).
