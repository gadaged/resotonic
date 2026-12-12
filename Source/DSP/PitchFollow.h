#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>

#include "../Parameters.h"

namespace tr
{

//==============================================================================
// Input pitch follower for Follow mode = "Audio": detects the fundamental of
// the (mono) input and publishes its pitch class, which the processor feeds
// into the same diatonic harmonisation as the MIDI path.
//
// Chain (v0.7, McLeod Pitch Method): mono input -> fourth-order lowpass ~1.5 kHz ->
// decimate to ~12 kHz -> NSDF (normalised square difference) over a 1024-sample window
// (at the analysis sample rate) -> FIRST NSDF local maximum >= 0.85 of the global max, scanning
// lags small -> large (high -> low frequencies: the smallest period wins, so
// chord subharmonics cannot be picked) -> parabolic sub-lag refinement -> f0
// -> midi pitch class. While locked with a confident reading, the lag search
// is restricted to +/- 1 octave around the previous f0 (full range only when
// unlocked, low confidence, or the restricted window finds nothing usable).
// The published pitch class changes only on a confirmed
// reading (3 consecutive identical measurements, or the same pc measured for
// >= 150 ms); unstable input (chords) holds the previous lock - no degree
// flutter. A half/double-frequency reading (within +/- 30 cents of an exact
// octave) always needs 5 consecutive confirmations, and every freshly changed
// pitch class is pinned for >= 300 ms - ambiguous material can neither flicker
// an octave up and down nor undo a change instantly (v0.9; v0.11 dropped the
// 2x-confidence bar so genuine octave leaps track for the register follow).
//
// Runs entirely on the audio thread: fixed-size member buffers only, no
// allocations and no locks after prepare().
class PitchFollowEngine
{
public:
    void prepare (double sampleRate, int maxBlockSize);

    // Drop the current lock (call when Follow mode re-enters Audio so a stale
    // note from a previous pass cannot survive the switch).
    void reset() noexcept;

    // Feed the raw input mono downmix (the pre-crush/pre-filter tap).
    // The preview can confirm a clean new pitch during the current lock.
    void process (const float* mono, int numSamples, bool fastLegato = false) noexcept;

    // Pitch class 0..11 of the locked note, -1 while silent or not locked yet.
    int getPitchClass() const noexcept { return activePc; }

    // f0 of the last consistent measurement in Hz (0 while not locked); for
    // diagnostics / offline tests - the published state is the pitch class.
    double getDetectedHz() const noexcept { return activeF0; }

    // NSDF peak (0..1) of the locked reading, 0 while not locked. v0.11: the
    // processor gates the Note-mode envelope retrig on it - polyphonic or
    // noisy input yields confirmed-looking pcs with weak peaks.
    double getConfidence() const noexcept { return activeConf; }

    // MIDI note (rounded) of the locked reading, -1 while not locked. v0.11:
    // lets the chord slots follow the input's register (octave follow).
    int getDetectedMidiNote() const noexcept
    {
        return activeF0 > 0.0
            ? (int) std::lround (69.0 + 12.0 * std::log2 (activeF0 / 440.0)) : -1;
    }

    // v0.12: true when the current pc was reached from a stable lock (the
    // previous pc held >= kCleanChangeSec) or on the first lock; false when it
    // is part of a rapid flip chain (held chords). The Note-mode retrig
    // consumes this so ambiguity cannot machine-gun the envelope.
    bool getChangeIsClean() const noexcept { return cleanChange; }

    // v0.14 poly witness (0..~1): the strongest NSDF local maximum at a lag
    // INCOMMENSURATE with the picked period, relative to the full-range global
    // max, of the CURRENT reading. Musical intervals cross-correlate positively
    // (a third's lag reads ~0.8 even with just a tail of that note in the
    // window), so this alone cannot separate a held chord from a transition -
    // see polyHighSec below.
    double getAmbiguity() const noexcept { return ambigPublish; }

    // v0.14: how long the ambiguity has been continuously >= kAmbigHighLevel.
    // A held chord keeps it high for the whole hold (both notes sound in every
    // window); a real note change is high only for the ~100 ms transition, then
    // the washed-out mono window drops it to ~0. The Note-mode retrig gates on
    // this: a brief high phase is a transition (retrig), a long one is a chord
    // (no retrig).
    double getPolyHighSec() const noexcept { return polyHighSec; }
    // (relative: strongest incommensurate peak / global max - in a balanced
    // chord both are ~equal energy fractions, so the ratio ~1 at flip moments;
    // a mono tone has no incommensurate peaks at all)

    bool isActive() const noexcept { return activePc >= 0; }

private:
    void runDetection (bool fastLegato) noexcept;

    // NSDF core (float sums: plenty for pitch tracking) over lags [lo, hi];
    // fills nsdf[] and returns the global maximum in that range
    float computeNsdf (int lo, int hi) noexcept;

    // MPM peak picker over lags [plo, phi]: first local maximum >= thresh wins,
    // otherwise the global argmax of the scanned range (best effort)
    void pickPeak (int plo, int phi, float thresh, int& peakLag, float& peakVal) noexcept;

    static constexpr int   kWindow         = 1024;  // analysis window at ~12 kHz (power of two)
    static constexpr int   kWindowMask     = kWindow - 1;
    int decimFactor = 4;
    int detectInterval = 256;  // scaled with sample rate in prepare()
    static constexpr float kConfidenceGate = 0.5f;  // NSDF peak floor for a usable measurement
    static constexpr float kPeakThreshold  = 0.85f; // MPM: first peak >= 0.85 * global max wins
    static constexpr double kOctaveCents   = 30.0;  // "one octave away" tolerance
    static constexpr int   kOctaveConfirmHits = 5;  // consecutive readings an octave jump needs
    static constexpr double kCleanChangeSec = 0.4;  // a change is "clean" when the previous pc held this long
    static constexpr double kCandidateSlideCents = 25.0; // a sliding candidate (transition mixture) never confirms
    static constexpr double kAmbigCents    = 70.0;  // commensurability tolerance for the poly witness (v0.14)
    static constexpr double kAmbigHighLevel = 0.60; // ambiguity >= this counts as "poly" (v0.14)
    static constexpr double kAmbigPolyLowLevel = 0.45; // hysteresis: chord beating dips must not re-arm the gate
    static constexpr double kPolyHighBlockSec = 0.25; // poly high longer than this = held chord (v0.14)
    static constexpr double kCandidateHoldSec = 0.150; // slow-path confirmation time
    static constexpr double kPcHoldSec     = 0.300; // a changed pc is pinned for at least this long
    static constexpr float kSilenceRms     = 0.002f;
    static constexpr float kLpCutoffHz     = 1500.0f;

    double fs = 48000.0;
    int    lagMin = 12, lagMax = 218;   // NSDF lag range (55..1000 Hz at analysis rate)

    // Fourth-order Butterworth anti-alias lowpass (two second-order sections).
    // Double precision avoids loss of accuracy at high host sample rates.
    struct AntiAliasSection
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
        double z1 = 0.0, z2 = 0.0;
        double process (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    AntiAliasSection antiAlias[2];
    int   decimPhase = 0;               // base-sample phase inside the decimation group

    float window[kWindow] = {};         // ring of decimated samples
    int   windowPos  = 0;               // oldest slot (next write)
    int   windowFill = 0;               // decimated samples stored so far

    // detection scratch (linear copy of the ring + NSDF sums), member arrays
    // so the audio thread never touches the stack hard nor allocates
    float  linBuf[kWindow]      = {};
    float  cumSq[kWindow + 1]   = {};   // prefix sums of squares (NSDF denominators)
    float  nsdf[kWindow]        = {};

    int   baseCount = 0;                // base samples since the last detection

    int    activePc      = -1;          // locked pitch class (-1 = none)
    int    candidatePc   = -1;          // pitch class waiting for confirmation
    int    candidateHits = 0;           // consecutive measurements agreeing with candidatePc
    double candidateSec  = 0.0;         // total time candidatePc has been the measurement
    double pcHoldSec     = 0.0;         // the locked pc cannot change again for this long
    double silenceSec    = 0.0;         // consecutive unusable-reading duration
    double activeF0      = 0.0;         // f0 of the last consistent measurement (octave guard)
    double activeConf    = 0.0;         // its NSDF confidence
    double lockSinceSec  = 0.0;         // how long the current pc has been locked (v0.12)
    bool   cleanChange   = true;        // last confirmed change came off a stable lock (v0.12)
    double candidateF0   = 0.0;         // f0 anchor of the candidate run (slide detection, v0.12)
    double ambigPublish  = 0.0;         // poly witness of the current reading (v0.14)
    double polyHighSec   = 0.0;         // continuous ambiguity-high duration (v0.14)
};

//==============================================================================
// Shared Follow-mode harmony mapping (MIDI and Audio paths): pitch class
// relative to the key root -> semitone offsets for the resonator slots.
// Disabled slots (triads: no 7th) get -1. Returns the quantised scale degree
// for the GUI's FollowInfo.
inline int followPcToSemitones (int pc, int scaleIdx, int chordIdx, int outSemis[kMaxNotes]) noexcept
{
    const int degree = quantizePcToDegree (scaleIdx, pc);
    int degs[kMaxNotes];
    diatonicChordDegrees (degree, kChords[chordIdx].is7th, degs);
    for (int n = 0; n < kMaxNotes; ++n)
        outSemis[n] = degs[n] < 0 ? -1 : degreeToSemitone (scaleIdx, degs[n]);
    return degree;
}

// v0.11 audio-follow register: semitone shift of the chord-slot base towards
// the detected octave, clamped to +/-1 octave around the OCTAVE knob so the
// resonance cannot run away with a high or low input.
inline int followOctaveShiftSemitones (int detMidiNote, int baseOctave) noexcept
{
    const int detOct = detMidiNote / 12 - 1;   // MIDI 60 (C4) -> octave 4
    return 12 * (detOct > baseOctave + 1 ? 1
               : (detOct < baseOctave - 1 ? -1 : detOct - baseOctave));
}

} // namespace tr
