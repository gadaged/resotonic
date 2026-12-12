#pragma once

#include "../Parameters.h"
#include "Biquad.h"

namespace tr
{

//==============================================================================
// Resonator bank: up to kMaxSlots slots (a slot with slotFreqs <= 0 is disabled
// and its bands converge to passthrough) x up to N harmonics of peaking biquads
// in series. The band index is slot * kMaxHarmonics + (h - 1), independent of
// the target mode, so a slot keeps its band group when the layout changes
// (Chord <-> Scale <-> Chromatic). Coefficients are re-derived in chunks of
// <= kCoeffUpdateBlock samples so that gain/freq/Q smoothing runs at a roughly
// constant wall-clock rate regardless of the host buffer size (no zipper).
//
// The series chain covers bands [0, audioBandTop) with audioBandTop a multiple
// of kMaxHarmonics: when the slot layout shrinks, the leaving bands fade to
// passthrough (their targets are forced to 0 dB) and only then drop out of the
// chain, so a mode switch never clicks.
//
// Per chunk the engine also collects the ACTIVE bands (|gain| > kGateEpsDb)
// into an index list and the audio loop only calls process() on those - gated
// bands are passthrough by construction, so skipping them is output-identical.
// A re-entering band's filter state is re-warmed from the previous active
// band's output history (or the chain input history), exactly what running it
// as passthrough would have left there.
class ResonatorEngine
{
public:
    void prepare (double sampleRate);

    // Mode switches (raw parameter values, read once per block). Toggling a
    // note's octave-series mode moves its band frequencies by whole ratios in
    // one step; the engine covers that with a short per-slot silence cooldown
    // (see modeCooldown), so the switch itself never clicks.
    // allOct is global; perNoteAllOct enables the octave series per chord note
    // slot, the effective mode of slot n (n < kMaxNotes) is
    // globalAllOct || perNoteAllOct[n]. Wider targets (Scale / Chromatic) have
    // no per-note toggles, the global switch applies to every slot.
    void setMode (bool globalAllOctOn, const bool perNoteAllOct[kMaxNotes]) noexcept
    {
        allOct = globalAllOctOn;
        for (int n = 0; n < kMaxNotes; ++n)
            perNoteOct[n] = perNoteAllOct[n];
    }

    // v0.18 harmonic spread: keeps the real harmonic series (including the
    // non-chord partials) but re-places every harmonic h into its own octave
    // band, so partials of different notes can never stack inside one octave
    // region (no mid/high gain bump). Overrides the AO mapping when both are
    // on (AO's octave series is the spread series with the ratio flattened).
    void setHarmonicSpread (bool on) noexcept { harmSpread = on; }

    void process (juce::AudioBuffer<float>& buffer, const ControlSnapshot& cs, SnapshotPublisher& pub,
                  bool publish = true, juce::AudioBuffer<float>* resonantLayer = nullptr);

    // Pure parameter-only layout: safe to call from the message thread.
    static Snapshot makePredictedSnapshot (const ControlSnapshot& cs, double sampleRate,
                                           bool allOct, const bool perNote[kMaxNotes], bool spread);

private:
    Biquad bands[2][kMaxBands];        // [channel][band], processed in series
    float  bandGainDb[kMaxBands] = {};
    struct CoeffKey { float freq = -1.0f, q = 0.0f, gain = 0.0f; };
    CoeffKey coeffKeys[kMaxBands] {};
    bool activeSpread[kMaxSlots] {}, pendingSpread[kMaxSlots] {};
    bool   bandActive[kMaxBands] = {}; // band is in the current chunk's active list
    float  chainIn1[2] = {};           // last two chain-input samples per channel: keeps
    float  chainIn2[2] = {};           // a re-entering first band's state warm (no click)
    float  glideFreq[kMaxSlots]  = {}; // smoothed slot base frequencies (log-domain glide)
    float  glideQ[kMaxSlots]     = {}; // smoothed per-slot Q (per-slot width multipliers)
    float  residualSm = 1.0f;          // smoothed residual mix (block-rate steps would zipper)
    // octave-series mode switching / layout changes: brief silence cooldown.
    // The bands sound at activeOctMode while fading out; when the cooldown
    // expires, pendingOctMode is adopted in one step (jump while inaudible).
    int    modeCooldown[kMaxSlots]     = {};   // samples left to hold the slot faded out
    bool   activeOctMode[kMaxSlots]    = {};   // mode the bands currently sound at
    bool   pendingOctMode[kMaxSlots]   = {};   // mode to adopt once the cooldown expires
    int    modeSwitchSamples = 0;              // cooldown length (9 smoothing taus, from fs)
    int    prevNumSlots = 0;                   // last block's layout (global cooldown trigger)
    int    prevHarmMax  = 0;
    int    samplesToCoeff = 0;
    int    activeIdx[kMaxBands] {};
    int    activeCount = 0;
    int    audioBandTop = 0;                   // bands [0, audioBandTop) are in the series chain
    static constexpr float kModeFadeTaus = 9.0f;   // fadeout length in smoothing taus
    double currentSampleRate     = 44100.0;
    bool   allOct = false;             // harmonic h sits at f * 2^(h-1) instead of f * h (all slots)
    bool   perNoteOct[kMaxSlots] = {};// same, per chord note slot (global switch ORs in)
    bool   harmSpread = false;         // v0.18: every harmonic into its own octave band

    using HarmonicRatios = std::array<float, kMaxHarmonics>;
    using PlacementTable = std::array<std::array<HarmonicRatios, 2>, 2>;
    static PlacementTable makePlacementTable (float series, float spread) noexcept;

    PlacementTable placement {};
    float seriesSm = 0.0f;
    float spreadAmountSm = 1.0f;
};

} // namespace tr
