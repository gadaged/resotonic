# Resotonic

<!-- TODO: after creating the repo, replace USERNAME with the account name -->
![CI](https://github.com/USERNAME/Resotonic/actions/workflows/ci.yml/badge.svg)
![License](https://img.shields.io/badge/license-AGPL--3.0-blue)
![Version](https://img.shields.io/badge/version-0.18.0-orange)
![Platform](https://img.shields.io/badge/platform-Windows%20VST3%20%2B%20Standalone-lightgrey)

![screenshot](docs/screenshot.png)

**Resotonic** resonates the notes of a chord, a whole scale, or all 12 semitones — plus
their overtones — like sympathetic resonance on a piano with the pedal held down. Feed it
white noise, rain, ambience, drums — and it sings the harmony you picked. A squash stage
presses the result into rich harmonics; a pixel-flavoured bitcrush adds retro grit.

<!-- TODO: record a 15-20 s demo GIF (noise → chord, then FOLLOW=Audio) → docs/demo.gif -->
<!-- ![demo](docs/demo.gif) -->

## Download

Windows VST3 + Standalone, free: grab the latest build from
[**Releases**](../../releases). A fresh instance is fully transparent.

## Signal flow

```
IN ──► BITCRUSH (pre) ──► FILTER ──► RESONATOR ──► SQUASH ──► BITCRUSH (post) ──► MIX ──► OUT
                        (pre-res)   (up to 120      (2x oversampled
                                     peaking bands)  clipper + pump)
```

## Quick start (FL Studio)

1. **Options → Manage plugins → Find installed plugins** → add **Resotonic** (Effects).
2. Put it on a mixer track. Fresh instance is fully transparent.
3. Feed it something: white noise, a pad, rain, drums. Raise the **NOTES → GAIN** knobs —
   the sound starts singing the chord shown in the spectrum.
4. Play with **TARGET** (`Chord` / `Scale` / `Chromatic`) and the **SQUASH** section.

## In one minute

- **HARMONY**: Key + Octave + Scale + Chord template; **TARGET** = what resonates: the
  4 chord slots, every scale degree, or all 12 semitones.
- **FOLLOW**: `Audio` — the pitch follower retunes the harmony to the input (monophonic
  works best; Sidechain bus supported). `MIDI` exists too — FL Studio routing in the
  [manual](docs/MANUAL.md#follow--midi-in-fl-studio).
- **NOTES**: per-note GAIN + AO (harmonics become pure octaves); edit FINE detune and
  WIDTH on the spectrum handles (drag / Shift+drag / wheel / right-click = automation).
- **RESONATOR**: OVERTONES / HARMONICS / ROLLOFF / BANDWIDTH / ALL OCT / HS (harmonic
  spread — every harmonic in its own octave band).
- **SQUASH**: the press into harmonics; SYNC `Free` / `BPM` / `Note`.
- **BITCRUSH / FILTER**: grit before or after the resonator; tone shaping pre-res.
- Full manual: [docs/MANUAL.md](docs/MANUAL.md)

## Automation ideas

1. TARGET Chord ↔ Scale — the chord "blooms" into the full scale
2. BIAS ±1 — saturation timbre from warm to saw-like on drops
3. SHAPE 0→1 over a long section — the wave gradually turns to stone
4. SYNC=Note + SQUASH — the press breathes with every bass note
5. FILTER FREQ down before a drop ("into the bathroom"), back up after
6. KEY (root) — transpose the resonance across song sections
7. MIX 30↔100 — parallel resonance swells

## DSP notes

- Cascaded RBJ peaking biquads: up to 120 reserved band slots, only the active ones are
  processed (≤120 worst case, ~4 % of one core measured); coefficients refresh in
  ≤128-sample chunks with log-domain frequency glide. Zero allocations on the audio thread.
- Squash: 2× oversampled polyphase halfband (off at fs ≥ 120 kHz), Padé tanh, DC blocker,
  latency reported to the host and the internal dry path aligned.
- Pitch follower: NSDF/MPM with parabolic interpolation, octave hysteresis, ±octave lag
  window while locked; constant/DC windows are rejected outright.
- Spectrum: lock-free FIFOs (output + dry-input ghost) → 4096-point FFT, sliding window,
  analytic band curves from a triple-buffered snapshot.

## Presets

**41 factory presets** grouped in the UI by family — noise / chiptune / squash-first /
bodies-and-keys / dynamic / surgical:

<details>
<summary>Full preset list</summary>

Default · Warm Body · Vocal Air · Glass Shimmer · Pentatonic Space · Tape Squash ·
Follow Maj7 · GameBoy Rain · Notch Sculpt · Octave Bloom · Air HP · Low Drone LP ·
Pump 1/16 · Sine To Saw · Formant Voice · Bell Tree · Chip Arp · Bass Eroder · Glass Sky ·
Slow Press · Sidechain Feel · Notch EQ Key · Rain Choir · Bit Drone · White Rain ·
Noise Soprano · Chromatic Wash · Noise Bass · Sine To Square · Kick Tuner · Noise Organ ·
Pulse Wash · Tuned Room · Bit Storm · Chip Lead · GB Keys · Pixel Kick · Pixel Drums ·
Brick Wall · Soft Tape · Bass Pump

- **Noise family**: pure-resonance organ from any noise (Noise Organ), BPM-pumped
  chromatic wash (Pulse Wash), a "tuned room" that keeps the source and adds narrow
  pentatonic rings (Tuned Room), a crushed chip-choir (Bit Storm).
- **Chiptune family**: chromatic chip lead (Chip Lead), octave-series pulse keys
  (GB Keys), a kick turned into a pitched 8-bit thump (Pixel Kick), drums turned into
  melodic clicks (Pixel Drums).
- **Squash-first**: hard bus crusher (Brick Wall), warm even-harmonic tape bite
  (Soft Tape), pitch-change pump for mono bass (Bass Pump).
</details>

## Parameters

51 automatable parameters. FINE detune (±50 cents) and WIDTH (multiplier) per note are
edited on the spectrum handles (right-click a handle for the host automation menu).
The factory `Default` preset equals the fresh-plugin state — fully transparent.

<details>
<summary>Full parameter table</summary>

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
</details>

<details>
<summary>Building from source</summary>

Requirements: CMake 3.22+, Visual Studio 2022 with the "Desktop development with C++"
workload. JUCE is downloaded automatically (FetchContent).

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

Artefacts: `build\Resotonic_artefacts\Release\VST3\Resotonic.vst3` (auto-copied to
`%LOCALAPPDATA%\Programs\Common\VST3\`), Standalone exe next to it, offline test suite in
`tests\build_and_run.cmd` (25 case groups, 100+ assertions) and `tests\preset_check.ps1`
(41 presets × 51 params). CI builds and runs both on every push (GitHub Actions,
`windows-latest`).
</details>

## Known limitations

- Audio follow works best on monophonic material; dense chords keep the last lock.
- At 192 kHz the low-f0 detection floor rises to ~94 Hz (fixed analysis window).
- FOLLOW=MIDI: FL Studio does not deliver MIDI to VST3 effects over the wrapper input
  port in many versions — the Patcher workflow is documented in the manual.

## Roadmap

- User preset folder + browser (factory presets are built in for now)
- Preset A/B and dirty-state marker

## License

Released under the **GNU AGPL-3.0** (see `LICENSE`). The plugin is free and open source —
if it earns a spot in your tracks, donations are appreciated:

> 💛 Support: <!-- TODO: вставь свою ссылку (Boosty / CloudTips / крипта) -->
> [donate link coming soon]
