# Resotonic

![CI](https://github.com/gadaged/resotonic/actions/workflows/ci.yml/badge.svg)
![License](https://img.shields.io/badge/license-AGPL--3.0-blue)
![Version](https://img.shields.io/badge/version-0.20.2-orange)
![Platform](https://img.shields.io/badge/platform-Windows%20%2F%20macOS-lightgrey)

![screenshot](docs/screenshot.png)

**Resotonic** is a resonator effect. It places resonant bands at the frequencies of the
harmony you pick: a chord, a scale, or all 12 semitones. Any input fed through those
bands rings the selected notes together with their overtones, so noise, rain, ambience
or drums start playing that harmony. A squash stage presses the result into rich
harmonics, and a bitcrush adds retro grit.

<!-- TODO: record a 15-20 s demo GIF (noise → chord, then FOLLOW=Audio) → docs/demo.gif -->
<!-- ![demo](docs/demo.gif) -->

## Download

Check [**Releases**](../../releases) for Windows VST3 and Standalone builds, and for the
macOS Universal ZIP when it is attached. The macOS ZIP includes VST3, AU and Standalone
for Apple silicon and Intel (macOS 11 or later). A fresh instance passes audio through
with the reported processing latency.

On macOS, install the entire `.vst3` bundle in `~/Library/Audio/Plug-Ins/VST3` or the
`.component` bundle in `~/Library/Audio/Plug-Ins/Components`, then rescan in your DAW.
The current macOS workflow uses ad-hoc signing. Check the release notes for the status
of Developer ID signing and notarization.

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

## DSP notes

- Cascaded RBJ peaking biquads: up to 120 reserved band slots, only the active ones are
  processed. Coefficients are cached and updated on a continuous 128-sample schedule
  with log-domain frequency glide.
- Squash: 2× oversampled polyphase halfband (off at fs ≥ 120 kHz), Padé tanh, DC blocker,
  latency reported to the host, with the wet/dry mix and host bypass time-aligned.
- Pitch follower: NSDF/MPM with parabolic interpolation, octave hysteresis, ±octave lag
  window while locked and anti-alias filtering before decimation to roughly 12 kHz.
  Constant/DC windows are rejected.
- Spectrum: lock-free FIFOs (output + dry-input ghost) → 4096-point FFT, sliding window,
  analytic band curves from a triple-buffered snapshot.

## Presets

**40 factory presets** grouped in the UI by family — Default / Bodies / Texture /
Dynamic / Squash / Surgical / Noise / Chiptune:

<details>
<summary>Full preset list</summary>

Default · Warm Body · Vocal Air · Glass Shimmer · Pentatonic Space · Tape Squash ·
Follow Maj7 · GameBoy Rain · Notch Sculpt · Octave Bloom · Air HP · Low Drone LP ·
Pump 1/16 · Sine To Saw · Formant Voice · Bell Tree · Chip Arp · Bass Eroder · Glass Sky ·
Slow Press · Sidechain Feel · Notch EQ Key · Rain Choir · Bit Drone · White Rain ·
Noise Soprano · Chromatic Wash · Noise Bass · Sine To Square · Kick Tuner · Noise Organ ·
Pulse Wash · Tuned Room · Bit Storm · Chip Lead · GB Keys · Pixel Kick ·
Brick Wall · Soft Tape · Bass Pump

- **Noise family**: pure-resonance organ from any noise (Noise Organ), BPM-pumped
  chromatic wash (Pulse Wash), a "tuned room" that keeps the source and adds narrow
  pentatonic rings (Tuned Room), a crushed chip-choir (Bit Storm).
- **Chiptune family**: chromatic chip lead (Chip Lead), octave-series pulse keys
  (GB Keys), a kick turned into a pitched 8-bit thump (Pixel Kick).
- **Squash-first**: hard bus crusher (Brick Wall), warm even-harmonic tape bite
  (Soft Tape), pitch-change pump for mono bass (Bass Pump).
</details>

## Parameters

53 automatable parameters. FINE detune (±50 cents) and WIDTH (multiplier) per note are
edited on the spectrum handles (right-click a handle for the host automation menu).
The factory `Default` preset equals the fresh-plugin state — fully transparent.

<details>
<summary>Full parameter table</summary>

| Section | Parameter | Range | Default |
|---|---|---|---|
| Harmony | Key NOTE+SIGN / Octave / Scale / Chord / Target | C..B + Auto·Sharps·Flats / 1..6 / 15 scales / 12 templates / Chord-Scale-Chromatic | C / 3 / Major / Minor / Chord |
| Chord Source | Follow | Off / Audio (+ MIDI via routing) | Off |
| Notes ×4 | Gain / All Oct | ±24 dB / on-off | 0 dB / off |
| Resonator | Overtones / Harmonics / Rolloff / Bandwidth / All Oct / Spread | ±24 dB / 1..10 / 0..24 dB/oct / 0.3..3 st / on-off / on-off | 0 / 6 / 0 / 1.0 / off / off |
| Squash | Drive / Squash / Shape / Bias / Makeup | 0..24 dB / 0..36 dB / 0..1 / ±1 / 0..24 dB | 0 / 0 / 0.3 / 0 / 0 |
| | Sync / Rate / Attack / Release | Free,BPM,Note / 4/1..1/16T / 1..200 ms / 10..2000 ms | Free / 1/8 / 10 / 150 |
| Bitcrush | On / Bits / Rate / Mix / Position | on-off / 1..16 (16=off) / 500..48000 Hz / 0..100 % / Pre,Post | on / 16 / 48000 / 100 / Pre |
| Filter | On / Type / Freq / Res | on-off / LP,HP,BP / 20..20000 Hz / 0.5..8 | off / LP / 20000 / 0.71 |
| Output | Mix / Output / Auto Gain | 0..100 % / ±24 dB / on-off | 100 % / 0 / off |
</details>

<details>
<summary>Building from source</summary>

**Windows** requires CMake 3.22 or later and Visual Studio 2022 with Desktop development
with C++. JUCE is downloaded through FetchContent.

```bat
cmake -S . -B build -A x64 -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

VST3 and Standalone are under `build/Resotonic_artefacts/Release`. Windows VST3 copy
is enabled by default. Set `-DRESOTONIC_COPY_PLUGIN=OFF` to keep artifacts in the build tree.

**macOS** requires CMake 3.22 or later and Xcode.

```sh
cmake -S . -B build-macos -G Xcode -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0 \
  '-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DBUILD_TESTING=ON
cmake --build build-macos --config Release
ctest --test-dir build-macos -C Release --output-on-failure
```

The macOS workflow checks both architectures and packages the three bundles. The
integration and test guide also covers release attachment and manual DAW checks.
[Integration and testing guide](INSTALL_AND_TEST_RU.md)
</details>

## Known limitations

- Audio follow works best on monophonic material; dense chords keep the last lock.
- FOLLOW=MIDI: FL Studio does not deliver MIDI to VST3 effects over the wrapper input
  port in many versions — the Patcher workflow is documented in the manual.

## Roadmap

- User preset folder + browser (factory presets are built in for now)
- Preset A/B and dirty-state marker

## License

Released under the **GNU AGPL-3.0** (see `LICENSE`). The plugin is free and open source.
