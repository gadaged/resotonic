# Resotonic — manual

Everything the README condenses, in full.

## The 60-second guide

- **HARMONY**: Key + Octave + Scale + Chord template. **TARGET** decides what resonates:
  `Chord` — the 4 chord slots (root / 3rd / 5th / 7th-or-9th, each with its own controls),
  `Scale` — every degree of the scale at once, `Chromatic` — all 12 semitones.
- **FOLLOW**: `Off` — static harmony; `Audio` — the built-in pitch follower retunes the
  chord to whatever you feed in (monophonic material works best; route a track through
  **Sidechain** to follow it instead of the main input); `MIDI` — notes played into the
  plugin. The FOLLOW menu lists only Off / Audio (MIDI requires the routing setup below);
  select MIDI through host automation.
- **NOTES**: one GAIN per chord note. Positive = boost, negative = cut a notch. **AO** per
  note = the harmonic series becomes pure octaves (f, 2f, 4f… up to 10 octaves). On add9
  templates the fourth slot is the NINTH (root + 14 semitones) — fine detune can never
  reach it.
- **Spectrum**: orange curves are the resonance, grey trace is the raw input for
  comparison. Hover a note handle — drag up/down for gain, `Shift`+drag sideways for fine
  detune, mouse wheel for width, right-click for the host automation menu. The shaded area
  is what RESIDUAL removes.
- **RESONATOR**: OVERTONES (extra gain for harmonics 2..N), HARMONICS (1..10 per note),
  ROLLOFF (how fast overtones fade, dB/oct), BANDWIDTH (resonance width in semitones),
  ALL OCT (global octave-series switch) and HS (harmonic spread: every harmonic lands in
  its own octave band — keeps the real overtone colour, kills the mid/high pile-up when
  many notes are active). HS and ALL OCT are mutually exclusive — engaging one switches
  the other off.
- **SQUASH**: presses the resonant peaks into a ceiling — the body of the sound stays, the
  peaks bend into harmonics. DRIVE feeds more signal in, SHAPE morphs soft ↔ hard clip,
  BIAS skews it (saw-like even harmonics), MAKEUP trims the level afterwards. The press
  depth can be enveloped: SYNC `Free` / `BPM` (grid-locked 4/1..1/16T) / `Note` (retrig on
  MIDI notes, pitch changes or audio transients).
- **BITCRUSH**: bit depth + sample-rate hold with dry/wet and a PRE/POST switch (before
  the resonator = the grit sings too; after the squash = clean notes + grit on top). The
  scope shows input vs crushed waveform.
- **FILTER**: an on-switch in the section title + LP / HP / BP *before* the resonator —
  shapes what the resonator "hears" (the switch sits in the title row; the tooltip
  explains the signal position). Clicking the on-switch while the type is still Off
  picks LowPass.
- **AUTO GAIN** (OUTPUT title): matches the effect loudness to the input level — handy
  with deep resonance settings.
- **THEME / ACCENT** (top right): dark or light UI, 12 accent colours. Stored per plugin
  instance with the project.

## Note spelling

Chord note names follow the key: minor-ish scales use the relative major's accidentals, so
C minor shows **C · Eb · G** (not D#). Major-ish scales lean sharp (C major → E, no Fb).
The key row is a NOTE + SIGN pair: the SIGN control (`Auto` / `Sharps` / `Flats`) forces
the spelling when you want an explicit Eb major instead of D# major. In `Auto` a
black-key root keeps its accidental (C#) — it is never collapsed to a natural.

## FOLLOW = MIDI in FL Studio (routing note)

An insert effect does not receive pattern MIDI by default, and FL Studio historically does
not deliver MIDI to VST3 effects over the wrapper **Input port** (the same limitation is
documented for other MIDI-driven VST3 effects). Workarounds, in order of reliability:

1. **Patcher (recommended)**: put a **MIDI Out** generator and Resotonic inside **Patcher**;
   connect MIDI Out → Resotonic's MIDI input node. FX inside Patcher receive MIDI through
   the wrapper input port reliably.
2. **Wrapper ports (FL version dependent)**: MIDI Out with an explicit **Output port = 1**
   (channel 1), Resotonic wrapper → Settings → **Input port = 1**. If this does nothing on
   your FL version, use Patcher.
3. Otherwise use **FOLLOW = Audio** (no setup) or the Sidechain bus.

A hardware keyboard also works while the plugin window has focus (Standalone: through its
MIDI settings).

## Preset families

- **DEFAULT** — `Default`, the transparent starting point (equals the fresh-plugin state).
- **BODIES / TEXTURE / DYNAMIC / SURGICAL** — the classic Resotonic set: from subtle
  warmth (Warm Body) to surgical notches (Notch EQ Key).
- **NOISE** — presets designed for noise/ambience inputs: White Rain, Noise Soprano,
  Chromatic Wash, Noise Bass, plus Noise Organ (pure-resonance organ from any noise),
  Pulse Wash (BPM-pumped chromatic wash), Tuned Room (source untouched + narrow
  pentatonic rings), Bit Storm (crushed chip-choir).
- **CHIPTUNE** — Chip Lead (chromatic chip lead), GB Keys (octave pulse keys), Pixel Kick
  (kick → pitched 8-bit thump).
- **SQUASH** — Brick Wall (hard bus crusher), Soft Tape (warm even-harmonic bite),
  Bass Pump (pitch-change pump for mono bass).

## Parameters

53 automatable parameters. All factory presets carry the full set; `Default` equals the
fresh-plugin state. See the table in [README.md](../README.md#parameters).
