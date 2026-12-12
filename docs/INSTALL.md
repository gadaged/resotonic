# Install Resotonic

Extract the download before installing. Close your DAW while copying plugins. If an earlier Resotonic bundle is installed, keep a backup outside the plugin scan folders before replacing it.

## Windows x64

- Copy the entire `Resotonic.vst3` bundle to `C:\Program Files\Common Files\VST3`.
- In FL Studio, open **Options → Manage plugins → Find installed plugins**. Add **Resotonic** to a mixer insert.
- To run without a DAW, open `Standalone\Resotonic.exe` and select your audio devices. Resotonic needs an audio input to produce an effect.

## macOS Universal

- For VST3, copy `Resotonic.vst3` to `~/Library/Audio/Plug-Ins/VST3`.
- For Audio Unit, copy `Resotonic.component` to `~/Library/Audio/Plug-Ins/Components`.
- For Standalone, move `Resotonic.app` to Applications.
- Rescan plugins in your DAW after copying. The Universal preview is built for macOS 11 or later. Its bundles are ad-hoc signed and are not notarized. macOS or your DAW may block them. Consult the release notes for tested versions.

## User presets

Resotonic saves your presets under `Documents/Resotonic/Presets`. They appear under **User** in the preset menu.
