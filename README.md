# Resotonic

Resotonic is an audio effect that makes sounds ring in a chord, scale, or across all twelve semitones. Try it on a drum loop, a bass, a guitar, or a wash of noise. Layer in bitcrush, shape peaks with Squash, or pulse the output in time with Tremolo.

![Resotonic with the Glass Shimmer preset](docs/screenshot.png)

## Download

[Get Resotonic from Releases](https://github.com/gadaged/resotonic/releases) · [Installation](docs/INSTALL.md)

- **Windows x64** · VST3 and Standalone.
- **macOS Universal Preview** · VST3, AU and Standalone for Apple silicon and Intel.

## Try it

1. Add **Resotonic** to a mixer insert and play audio through it.
2. Start with **Glass Shimmer** for a bright resonant layer, **GB Keys** for digital grit, or **Tremolo Bass** for a tempo-synced pulse.
3. Pick a **Key** and **Chord** in Harmony, then turn up a note’s **Gain**. Use **Target** to switch between chord, scale and chromatic resonance.
4. In Bitcrush, **Notes Only** confines the effect to the resonance layer. **Difference** blends the output of two nearby bitcrush clocks for a beating texture.
5. Use **Save** for your own preset. It will appear under **User**.

**Follow Audio** tracks the pitch of a monophonic input or sidechain. **Follow MIDI** depends on the DAW routing notes to the effect. See the [manual](docs/MANUAL.md#follow--midi-in-fl-studio) for FL Studio routing.

## Build from source

Use Git, CMake 3.22 or later, and a C++ compiler. On Windows use Visual Studio 2022 with **Desktop development with C++**. On macOS use Xcode. CMake fetches JUCE at the pinned version.

```sh
cmake -S . -B build -DRESOTONIC_COPY_PLUGIN=OFF
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Bundles are in `build/Resotonic_artefacts`. See [the changelog](CHANGELOG.md) for version history.

## License

GNU AGPL-3.0. See [LICENSE](LICENSE). The Barlow Semi Condensed menu font uses the [SIL Open Font License](Source/GUI/Fonts/OFL-Barlow.txt).
