# Resotonic

Resotonic is an audio effect that boosts frequencies at notes you choose. Put it on a drum loop, a synth or noise, then pick a chord to hear those notes ring out.

## Install

Download and extract the ZIP for your system. [GitHub Releases](https://github.com/gadaged/resotonic/releases/latest)

- **Windows x64.** Copy the entire `Resotonic.vst3` folder to `C:\Program Files\Common Files\VST3`. In FL Studio, go to **Options → Manage plugins → Find installed plugins**, then add **Resotonic** to a mixer slot. To run it without a DAW, open `Standalone\Resotonic.exe`.
- **macOS 11 or later (preview).** Copy `Resotonic.vst3` to `~/Library/Audio/Plug-Ins/VST3` or `Resotonic.component` to `~/Library/Audio/Plug-Ins/Components`. The ZIP also contains a standalone app. Both Apple silicon and Intel are supported by the build. The bundles are ad-hoc signed and are not notarized. [Full installation instructions](docs/INSTALL.md)

## Play something through it

1. Play a drum or noise loop on the track with Resotonic. In the preset menu at the top, choose **Glass Shimmer**. Listen for a pitched ring over the loop.
2. In **Harmony**, pick a **Key** and **Chord**. In **Notes**, raise one **Gain** knob to bring that note forward. Change the key while the loop plays to hear which notes are ringing.
3. On a synth lead, try **GB Keys**. Turn up **Bits** if the distortion is too strong.
4. For a steady pulse on a held bass note, choose **Tremolo Bass**. Lower **Depth** for a gentler pulse.

![Resotonic 0.22.0 with Series and Spread in the Resonator panel](docs/resotonic-0.22.0.png)

Use **Output → Mix** to blend the effect with the original sound. Click **Save** to keep your settings. Saved presets appear under **User**.

For the other controls, sidechain input and MIDI routing, see the [manual](docs/MANUAL.md).

<details>
<summary>Build from source</summary>

Use Git, CMake 3.22 or later, and Visual Studio 2022 with **Desktop development with C++** on Windows or Xcode on macOS. CMake downloads JUCE.

```sh
cmake -S . -B build -DRESOTONIC_COPY_PLUGIN=OFF
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Builds are in `build/Resotonic_artefacts`.

</details>

[Changelog](CHANGELOG.md) · [GNU AGPL-3.0](LICENSE) · [Barlow font license](Source/GUI/Fonts/OFL-Barlow.txt)
