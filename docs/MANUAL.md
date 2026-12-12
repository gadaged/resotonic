# Resotonic manual

[Install Resotonic](INSTALL.md) and add it as an effect on an audio track. The **Default** preset starts with a transparent signal path. Play a loop, select a chord in **Harmony**, and turn up one or more **Gain** knobs in **Notes**.

## Harmony and resonance

- **Target** sets which notes ring. **Chord** uses the chord slots, **Scale** uses its scale degrees, and **Chromatic** uses all twelve semitones.
- Choose the key letter and accidental in **Harmony**. Chord names use interval spelling. For example, C Dim7 shows C, Eb, Gb and Bbb.
- Each **Notes** gain knob boosts or cuts that note’s band. **AO** shifts the note’s overtones to octaves. On a spectrum handle, drag for gain, Shift-drag for fine pitch, or scroll for width. Right-click a handle to choose a parameter for automation.
- In **Resonator**, **Overtones** sets the gain of the upper harmonics, **Harmonics** sets their count, and **Rolloff** sets how quickly they fade. **Residual** reduces the portion outside the resonance. Turn **Series** to move the harmonic series toward octaves. Enable **HS** to use **Spread**, which sets how far the harmonics move into separate octave bands.

## Effects and output

- **Filter** shapes the input to the resonator.
- **Bitcrush** has bit depth, sample-and-hold rate and wet/dry mix. Choose **Pre** or **Post**. **Notes Only** confines the effect to the resonant layer. **Difference** blends two nearby sample clocks for a beating texture, and **Follow** retunes the clock with the harmony root.
- **Squash** adds saturation. Drive pushes the signal into it, Shape changes the clipping curve, Bias changes its symmetry, and Makeup trims the output. The transfer curve is below the section. **Sync** can be **Free**, **BPM** or **Note**. The Note mode can respond to incoming MIDI notes, followed pitch changes or transients.
- **Tremolo** modulates amplitude at the selected beat division. Start with **Tremolo Bass** or **Tremolo Lead** and adjust Depth.
- **Output** sets the global mix and level. **Auto** compensates for some of the loudness change from the effect.

## Follow audio

Set **Follow** to **Audio** with a clear monophonic signal. If the sidechain bus is connected, Follow uses its input. On a dense chord the follower can hold its last detected pitch. Fast passages can move faster than the detector settles.

## Follow — MIDI in FL Studio

Resotonic needs the host to send MIDI events to the effect. The **MIDI** indicator lights when notes arrive. Pattern notes routed to an instrument alone do not reach a mixer effect.

1. In a mixer **Patcher** that contains Resotonic, expose the wrapper’s Events output on **From FL Studio** and the effect’s Events input on the Resotonic node. Connect the event pins and leave the audio connected.
2. Use **MIDI Out** on the matching port and set **Follow** to **MIDI**. Start playback with audio feeding the effect, then check the MIDI indicator. Port routing to VST3 effects can differ by FL Studio version. If the indicator stays off, check event routing or use Audio Follow. [FL Studio Patcher manual](https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Patcher.htm)

## Presets

Try **Glass Shimmer** for a bright resonant layer, **Tape Squash** for saturated percussion or bass, and **GB Keys** for digital grit. Noise and air presets can also add texture to a synth, recording or drum loop.

Select **Save** to name your own preset. It appears under **User** in the preset menu. Resotonic stores these presets in your Documents folder under `Resotonic/Presets`.
