# Resotonic

A JUCE-based VST3 effect (FL Studio compatible) that makes any sound **sing in key**: it
resonates the notes of a chord, a whole scale, or all 12 semitones — plus their overtones —
like sympathetic resonance on a piano with the pedal held down. A built-in **squash** stage
presses the result into rich harmonics, and a pixel-flavoured **bitcrush** adds retro grit.

Feed it white noise, rain, ambience, drums — and it sings the harmony you picked.

![screenshot](docs/screenshot.png)

## Quick start (FL Studio)

1. **Options → Manage plugins → Find installed plugins** → add **Resotonic** (Effects).
2. Put it on a mixer track. Fresh instance is fully transparent.
3. Feed it something: white noise, a pad, rain, drums. Raise the **NOTES → GAIN** knobs —
   the sound starts singing the chord shown in the spectrum.
4. Play with **TARGET** (`Chord` / `Scale` / `Chromatic`) and the **SQUASH** section.

## The 60-second guide

- **HARMONY**: Key + Octave + Scale + Chord template. **TARGET** decides what resonates:
  `Chord` — the 4 chord slots (root / 3rd / 5th / 7th, each with its own controls),
  `Scale` — every degree of the scale at once, `Chromatic` — all 12 semitones.
- **FOLLOW**: `Off` — static harmony; `Audio` — the built-in pitch follower
  retunes the chord to whatever you feed in (monophonic material works best; route a track
  through **Sidechain** to follow it instead of the main input); `MIDI` — notes played into
  the plugin (see routing note below).
- **NOTES**: one GAIN per chord note. Positive = boost, negative = cut a notch. **AO** per
  note = the harmonic series becomes pure octaves (f, 2f, 4f… up to 10 octaves).
- **Spectrum**: orange curves are the resonance, grey trace is the raw input for comparison.
  Hover to reveal note handles — drag up/down for gain, `Shift`+drag sideways for fine
  detune, mouse wheel for spread.
- **RESONATOR**: OVERTONES (extra gain for harmonics 2..N), HARMONICS (1..10 per note),
  ROLLOFF (how fast overtones fade, dB/oct), BANDWIDTH (resonance width in semitones),
  ALL OCT (global octave-series switch) and HS (harmonic spread: every harmonic lands in
  its own octave band — keeps the real overtone colour, kills the mid/high pile-up when
  many notes are active).
- **SQUASH**: presses the resonant peaks into a ceiling — the body of the sound stays, the
  peaks bend into harmonics. DRIVE feeds more signal in, SHAPE morphs soft ↔ hard clip,
  BIAS skews it (saw-like even harmonics), MAKEUP trims the level afterwards. The press
  depth can be enveloped: SYNC `Free` / `BPM` (grid-locked 4/1..1/16T) / `Note` (retrig on
  MIDI notes, pitch changes or audio transients).
- **BITCRUSH**: bit depth + sample-rate hold with dry/wet and a PRE/POST switch (before the
  resonator = the grit sings too; after the squash = clean notes + grit on top). The scope
  shows input vs crushed waveform.
- **FILTER**: LP / HP / BP *before* the resonator — shapes what the resonator "hears"
  (marked PRE-RES in the UI).
- **THEME / ACCENT** (top right): dark or light UI, 9 accent colours. Saved with the project.

## FOLLOW = MIDI in FL Studio (routing note)

An insert effect does not receive pattern MIDI by default. To drive FOLLOW = MIDI:

1. Add a **MIDI Out** generator to the rack and draw notes into it.
2. Open Resotonic's wrapper settings in FL (gear icon on the plugin header) and set
   **Input port** to the same port number as that MIDI Out channel (both default to 0).
3. Play the MIDI Out channel — Resotonic follows the notes. A hardware keyboard also works
   while the plugin window has focus.

Alternatively use FOLLOW = Audio (no setup) or the Sidechain bus.

## Parameters (47)

| Section | Parameter | Range | Default |
|---|---|---|---|
| Harmony | Key / Octave / Scale / Chord / Target | C..B / 1..6 / 15 scales / 12 templates / Chord-Scale-Chromatic | C / 3 / Major / Minor / Chord |
| Chord Source | Follow | Off / Audio (+ MIDI via routing) | Off |
| Notes ×4 | Gain / All Oct | ±24 dB / on-off | 0 dB / off |
| Resonator | Overtones / Harmonics / Rolloff / Bandwidth / All Oct / Spread | ±24 dB / 1..10 / 0..24 dB/oct / 0.3..3 st / on-off / on-off | 0 / 6 / 0 / 1.0 / off / off |
| Squash | Drive / Squash / Shape / Bias / Makeup | 0..24 dB / 0..36 dB / 0..1 / ±1 / 0..24 dB | 0 / 0 / 0.3 / 0 / 0 |
| | Sync / Rate / Attack / Release | Free,BPM,Note / 4/1..1/16T / 1..200 ms / 10..2000 ms | Free / 1/8 / 10 / 150 |
| Bitcrush | On / Bits / Rate / Mix / Position | on-off / 1..16 (16=off) / 500..48000 Hz / 0..100 % / Pre,Post | off / 16 / 48000 / 0 / Pre |
| Filter | Type / Freq / Res | Off,LP,HP,BP / 20..20000 Hz / 0.5..8 | Off / 20000 / 0.71 |
| Output | Mix / Output / Auto Gain | 0..100 % / ±24 dB / on-off | 100 % / 0 / off |

FINE detune (±50 cents) and SPREAD (width multiplier) per note are edited on the spectrum
handles (right-click a handle for the host automation menu); all 51 parameters are
automatable. The factory `Default` preset equals the fresh-plugin state — fully transparent.

## Presets (41)

Default · Warm Body · Vocal Air · Glass Shimmer · Pentatonic Space · Tape Squash · Follow Maj7 ·
GameBoy Rain · Notch Sculpt · Octave Bloom · Air HP · Low Drone LP · Pump 1/16 · Sine To Saw ·
Formant Voice · Bell Tree · Chip Arp · Bass Eroder · Glass Sky · Slow Press · Sidechain Feel ·
Notch EQ Key · Rain Choir · Bit Drone ·
White Rain · Noise Soprano · Chromatic Wash · Noise Bass · Sine To Square · Kick Tuner ·
**Noise Organ · Pulse Wash · Tuned Room · Bit Storm ·
Chip Lead · GB Keys · Pixel Kick · Pixel Drums ·
Brick Wall · Soft Tape · Bass Pump**

Noise family: pure-resonance organ from any noise (Noise Organ), BPM-pumped chromatic wash
(Pulse Wash), a "tuned room" that keeps the source and adds narrow pentatonic rings (Tuned
Room), a crushed chip-choir (Bit Storm). Chiptune family: chromatic chip lead (Chip Lead),
octave-series pulse keys (GB Keys), a kick turned into a pitched 8-bit thump (Pixel Kick),
drums turned into melodic clicks (Pixel Drums). Squash-first: hard bus crusher (Brick
Wall), warm even-harmonic tape bite (Soft Tape), pitch-change pump for mono bass (Bass
Pump).

## Automation ideas

1. TARGET Chord ↔ Scale — the chord "blooms" into the full scale
2. BIAS ±1 — saturation timbre from warm to saw-like on drops
3. SHAPE 0→1 over a long section — the wave gradually turns to stone
4. SYNC=Note + SQUASH — the press breathes with every bass note
5. FINE ±20 cents slow sweep — chorus-like detune of the resonance
6. FILTER FREQ down before a drop ("into the bathroom"), back up after
7. ROLLOFF 0↔12 — overtones ignite and fade
8. CRUSH MIX 0→80 on a fill — digital collapse at the end of a phrase
9. KEY (root) — transpose the resonance across song sections
10. MIX 30↔100 — parallel resonance swells

## DSP notes

- Cascaded RBJ peaking biquads: up to 120 reserved band slots, only the active ones are
  processed (≤120 worst case, ~4 % of one core measured); coefficients refresh in
  ≤128-sample chunks with log-domain frequency glide. Zero allocations on the audio thread.
- Squash: 2× oversampled polyphase halfband (off at fs ≥ 120 kHz), Padé tanh, DC blocker,
  latency reported to the host and the internal dry path aligned.
- Pitch follower: NSDF/MPM with parabolic interpolation, octave hysteresis, ±octave lag
  window while locked.
- Spectrum: lock-free FIFOs (output + dry-input ghost) → 4096-point FFT, sliding window,
  analytic band curves from a triple-buffered snapshot.

## Building

Requirements: CMake 3.22+, Visual Studio 2022 with the "Desktop development with C++"
workload. JUCE is downloaded automatically (FetchContent).

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Artefacts: `build\Resotonic_artefacts\Release\VST3\Resotonic.vst3` (auto-copied to
`%LOCALAPPDATA%\Programs\Common\VST3\`), Standalone exe next to it, offline test suite in
`tests\build_and_run.cmd` (24 case groups, 98 assertions) and `tests\preset_check.ps1`
(34 presets × 51 params). CI builds and runs both on every push (GitHub Actions,
`windows-latest`).

## Roadmap

- User preset folder + browser (factory presets are built in for now)
- Preset A/B and dirty-state marker
- Auto-gain (loudness match) as an option

## License

Released under the **GNU AGPL-3.0** (see `LICENSE`). The plugin is free and open source —
if it earns a spot in your tracks, donations are appreciated:

> 💛 Support: <!-- TODO: вставь свою ссылку (Boosty / Patreon / ЮMoney) -->
> [donate link coming soon]
