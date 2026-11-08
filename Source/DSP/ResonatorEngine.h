#pragma once

#include "../Parameters.h"
#include "Biquad.h"

namespace tr
{

//==============================================================================
// Resonator bank: 4 chord notes (a note with noteFreqs <= 0 is disabled and
// its bands converge to passthrough) x up to N harmonics of peaking biquads
// in series. Coefficients are re-derived in chunks of <= kCoeffUpdateBlock
// samples so that gain/freq/Q smoothing runs at a roughly constant wall-clock
// rate regardless of the host buffer size (no zipper).
class ResonatorEngine
{
public:
    void prepare (double sampleRate);

    // Mode switches (raw parameter values, read once per block). Toggling a
    // note's octave-series mode moves its band frequencies by whole ratios in
    // one step; the engine covers that with a short per-note silence cooldown
    // (see modeCooldown), so the switch itself never clicks.
    // allOct is global; perNoteAllOct enables the octave series per note slot,
    // the effective mode of note n is globalAllOct || perNoteAllOct[n].
    void setMode (bool globalAllOctOn, const bool perNoteAllOct[kMaxNotes]) noexcept
    {
        allOct = globalAllOctOn;
        for (int n = 0; n < kMaxNotes; ++n)
            perNoteOct[n] = perNoteAllOct[n];
    }

    void process (juce::AudioBuffer<float>& buffer, const ControlSnapshot& cs, SnapshotPublisher& pub);

private:
    Biquad bands[2][kMaxBands];        // [channel][band], processed in series
    float  bandGainDb[kMaxBands] = {};
    float  glideFreq[kMaxNotes]  = {}; // smoothed note base frequencies (log-domain glide)
    float  glideQ[kMaxNotes]     = {}; // smoothed per-note Q (per-note width multipliers)
    // octave-series mode switching: brief silence cooldown around the switch
    int    modeCooldown[kMaxNotes]     = {};   // chunks left to hold the note silent
    bool   prevEffAllOct[kMaxNotes]    = {};   // last block's effective mode
    static constexpr int kModeCooldownChunks = 32;
    double currentSampleRate     = 44100.0;
    bool   allOct = false;             // harmonic h sits at f * 2^(h-1) instead of f * h (all notes)
    bool   perNoteOct[kMaxNotes] = {};// same, per note slot (global switch ORs in)
};

} // namespace tr
