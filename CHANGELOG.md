# Changelog

All notable changes to Resotonic. The project follows semver-ish `MAJOR.MINOR.PATCH`
where MINOR bumps are feature releases (the `VERSION` file drives `project()`).

## [0.18.0] — 2026-11-12

### Added
- **Harmonic Spread (HS)**: RESONATOR switch that keeps the real harmonic series
  (non-chord partials included) but re-places every harmonic `h` into its own
  octave band `f·2^(h-1)·r(h)` — partials of different notes can no longer stack
  into one mid/high gain bump. Overrides ALL OCT when both are on.
- **Auto Gain**: OUTPUT toggle matching the wet-path loudness to the dry input
  (per-sample ~500 ms ramp, ±24 dB guard, holds on silence).
- Chord templates **Dim7**, **add9**, **m add9** (the ninth occupies the 4th slot;
  `fine`'s ±50 ct can never reach it). The hidden diatonic "Scale" entry moved to
  the trailing index — legacy `chord=9` states keep migrating to Minor.
- 11 new factory presets (41 total): noise family **Noise Organ / Pulse Wash /
  Tuned Room / Bit Storm**, chiptune family **Chip Lead / GB Keys / Pixel Kick /
  Pixel Drums**, squash-first **Brick Wall / Soft Tape / Bass Pump**.
- `tests/preset_check.ps1` — offline audit of all presets (41 × 51 params).
- `VERSION`-driven project versioning; GitHub Actions CI (build + offline tests
  + preset check); AGPL-3.0 license; `.gitattributes`.

### Fixed
- Two full audit passes (22 fixes), including:
  - Squash: BPM-phase chunk offset (pump fired twice per period on buffers
    > 4096 samples).
  - PitchFollow: anti-alias cutoff clamped under the decimated Nyquist on low
    sample rates; DC-window false lock (NSDF ≡ 1.0); stale pin after >1 s silence.
  - ResonatorEngine: octave-mode frequency jumped at FULL gain (click) — now a
    sample-based silence cooldown with jump-while-inaudible semantics.
  - Processor: mono main bus + sidechain no longer feeds the sidechain channel
    into the engines as a right channel; NaN host-automation sanitiser (one NaN
    poisoned band gains permanently); lying-host block-size clamp.
  - Editor: chord combo mapping corrupted every chord from Sus2 upward
    (9 items vs 10 choices); level-meter hold units (ms vs s — clip LED never
    lit); host context menu position (editor-relative, was screen-relative);
    node right-click opens the host automation menu; `#` pixel glyph (C# rendered
    as C); theme/accent persisted per-user (sticky across projects).
  - Presets: Follow Maj7 / Pentatonic Space / Chip Arp shipped with the UI-hidden
    MIDI follow (dead); residual re-balanced in the noise family; dead `drive`
    knobs resolved.

## [0.17.0] and earlier

See `git log` — the project pre-dates this changelog.
