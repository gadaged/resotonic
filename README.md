# Tonal Resonator

A JUCE-based VST3 audio effect (FL Studio compatible) that acts like a "musical equalizer":
it boosts the frequencies of the **tonic** and the notes of the **tonic chord** (root, 3rd, 5th)
of the selected key, plus their **overtones** — like sympathetic resonance on a piano with
the pedal held down.

Feed it white noise, rain, ambience or a drum loop and it starts "singing" the chord you picked.

## How it works

For each of the 3 chord notes (root, 3rd, 5th of the selected key) the plugin builds a bank of
narrow peaking EQ bands: one at the note's fundamental frequency `f0` and one at each harmonic
`f0 * h` (h = 2..N). All bands are cascaded biquad filters (RBJ peaking EQ, zero allocations on
the audio thread). Gains, frequencies and Q are smoothed at a fixed wall-clock rate (sub-block
coefficient refresh), so parameter moves are click-free and independent of the host buffer size.

- Note frequencies come from the standard MIDI formula: `f = 440 * 2^((midi - 69) / 12)`
- Bandwidth slider is in semitones, converted to Q via `Q = 1 / (2^(st/24) - 2^(-st/24))`
- Overtones get an additional natural `1/h` amplitude rolloff

## Parameters

| Parameter   | Range        | Default | Meaning                                            |
|-------------|--------------|---------|----------------------------------------------------|
| Key         | C .. B       | C       | Tonic of the key                                   |
| Chord       | Minor/Major  | Minor   | Quality of the tonic triad (minor 3rd vs major 3rd)|
| Octave      | 1 .. 6       | 3       | Register of the root note (C3 = 130.8 Hz)          |
| Root        | -24..+24 dB  | +6 dB   | Boost of the tonic + its overtones                 |
| 3rd         | -24..+24 dB  | +6 dB   | Boost of the 3rd of the chord + its overtones      |
| 5th         | -24..+24 dB  | +6 dB   | Boost of the 5th of the chord + its overtones      |
| Overtones   | -24..+24 dB  | 0 dB    | Extra gain applied to harmonics 2..N               |
| Harmonics   | 1 .. 10      | 6       | How many harmonics per note get boosted            |
| Width       | 0.3 .. 3 st  | 1.0 st  | Bandwidth of each resonant band ("spread" slider)  |
| Output      | -24..+24 dB  | 0 dB    | Output level trim                                  |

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

1. Open FL Studio → **Options → Manage plugins**.
2. Make sure one of the scan paths contains the plugin:
   - `C:\Program Files\Common Files\VST3` (default VST3 location; needs admin to copy), or
   - `%LOCALAPPDATA%\Programs\Common\VST3` (user location — add it with **+ Plugin search paths**).
3. Click **Find installed plugins**, then find **Tonal Resonator** under Effects and add it to a track.

No latency, no side effects on tempo — it is a pure filter chain.

## Roadmap

- **Intelligent diatonic mode** (dialogue variant 5): build the triad on whatever note is played,
  derived from the selected key/scale.
- **Functional harmony mode** (variant 6): map notes to harmonic functions (T/S/D).
- Per-note width and overtone controls; more chord qualities (dim, sus).

## License

MIT (pick whatever you prefer before publishing).
