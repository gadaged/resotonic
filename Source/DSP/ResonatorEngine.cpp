#include "ResonatorEngine.h"

namespace tr
{

// allOct multipliers: harmonic h sits at f * 2^(h-1) (index 0 = fundamental)
namespace { constexpr float kOctMult[kMaxHarmonics] =
    { 1.0f, 2.0f, 4.0f, 8.0f, 16.0f, 32.0f, 64.0f, 128.0f, 256.0f, 512.0f }; }

void ResonatorEngine::prepare (double sampleRate)
{
    currentSampleRate = sampleRate;

    for (int ch = 0; ch < 2; ++ch)
        for (int b = 0; b < kMaxBands; ++b)
        {
            bands[ch][b].reset();
            bands[ch][b].setPassthrough();
        }

    for (auto& g : bandGainDb)
        g = 0.0f;
    for (auto& f : glideFreq)
        f = 0.0f;
    for (auto& q : glideQ)
        q = 0.0f;
    for (auto& c : modeCooldown)
        c = 0;
    for (auto& p : prevEffAllOct)
        p = false;
}

void ResonatorEngine::process (juce::AudioBuffer<float>& buffer, const ControlSnapshot& cs,
                               SnapshotPublisher& pub)
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const float nyquistLimit = (float) currentSampleRate * kNyquistGate;

    // effective octave-series mode per note: the global switch ORs in the
    // per-note toggles (read once per block, cheap). A mode change triggers a
    // short per-note cooldown: the bands fade to silence, the frequencies jump
    // while inaudible, then the bands fade back in at the new positions.
    bool effAllOct[kMaxNotes];
    for (int n = 0; n < kMaxNotes; ++n)
    {
        effAllOct[n] = allOct || perNoteOct[n];
        if (effAllOct[n] != prevEffAllOct[n])
            modeCooldown[n] = kModeCooldownChunks;
        prevEffAllOct[n] = effAllOct[n];
    }

    float* channelData[2] = { buffer.getWritePointer (0),
                              numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    int start = 0;
    while (start < numSamples)
    {
        const int chunk  = juce::jmin (kCoeffUpdateBlock, numSamples - start);
        const float alpha = 1.0f - std::exp (-(float) chunk / (kSmoothingTauSec * (float) currentSampleRate));

        // glide note base frequencies in the log domain (musically even).
        // A disabled slot (noteFreqs <= 0) freezes its last frequency: the
        // bands fade out through the normal gain gate, never gliding to 0 Hz.
        for (int n = 0; n < kMaxNotes; ++n)
        {
            const float target = cs.noteFreqs[n];
            float f = glideFreq[n];
            if (target > 0.0f)
            {
                if (f <= 0.0f)
                    f = target;                                         // first run after prepare
                else if (std::abs (f - target) > 0.01f)
                    f *= std::pow (target / f, alpha);
                else
                    f = target;
            }
            glideFreq[n] = f;
        }

        // Q from bandwidth in semitones: BW(f0) = f0 * (2^(st/24) - 2^(-st/24)),
        // the per-note width multiplier applies on top of the global width
        for (int n = 0; n < kMaxNotes; ++n)
        {
            const float st = cs.widthSt * cs.widthMults[n];
            const float targetQ = juce::jlimit (1.5f, 40.0f,
                1.0f / (std::pow (2.0f, st / 24.0f) - std::pow (2.0f, -st / 24.0f)));

            if (glideQ[n] <= 0.0f)
                glideQ[n] = targetQ;
            else if (std::abs (glideQ[n] - targetQ) > 0.001f)
                glideQ[n] += alpha * (targetQ - glideQ[n]);
            else
                glideQ[n] = targetQ;
        }

        // --- update band coefficients ---
        int band = 0;
        for (int n = 0; n < kMaxNotes; ++n)
        {
            // disabled slot (7th of a triad): all of its bands converge to
            // passthrough and the note is published as inactive; the check
            // happens BEFORE the frequency math so a 0 Hz note can never
            // produce a filter
            const bool slotOff = cs.noteFreqs[n] <= 0.0f;
            const bool modeSwitching = modeCooldown[n] > 0;

            for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
            {
                // allOct: the overtone series becomes pure octaves; the rolloff
                // formula is untouched (log2(h) dB then equals exactly -N dB/oct)
                const float freq = glideFreq[n] * (effAllOct[n] ? kOctMult[h - 1] : (float) h);

                // negative gains are notches by design (parameters guarantee the
                // range): NO clamping here, a Biquad peaking cut of any depth is
                // a valid filter
                const float targetDb = (slotOff || modeSwitching) ? 0.0f
                                     : cs.noteGainsDb[n]
                                       + (h > 1 ? cs.overtonesDb - cs.rolloffDbOct * std::log2 ((float) h) : 0.0f);
                float target = 0.0f;
                if (! slotOff && glideFreq[n] > 0.0f && h <= cs.numHarmonics && freq < nyquistLimit)
                    target = targetDb;

                float g = bandGainDb[band] + alpha * (target - bandGainDb[band]);
                if (std::abs (g) < 0.01f && std::abs (target) < 0.01f)
                    g = target;
                bandGainDb[band] = g;

                // Gate near 0 dB: an idle band converges to identity and is bypassed
                // within 0.1 dB of passthrough - no clicks on either transition.
                // Magnitude check: negative gains (notches) must still build a filter.
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (std::abs (g) > kGateEpsDb) bands[ch][band].setPeaking ((float) currentSampleRate, freq, glideQ[n], g);
                    else                           bands[ch][band].setPassthrough();
                }
            }

            if (modeCooldown[n] > 0)
                --modeCooldown[n];
        }

        // --- audio: samples outer / channels inner ---
        for (int i = start; i < start + chunk; ++i)
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                float x = channelData[ch][i];
                auto& chain = bands[ch];
                for (int b = 0; b < kMaxBands; ++b)
                    x = chain[b].process (x);
                channelData[ch][i] = x;
            }
        }

        start += chunk;
    }

    // --- publish the band layout to the GUI once per block ---
    Snapshot snap;
    snap.sampleRate = currentSampleRate;
    for (int n = 0; n < kMaxNotes; ++n)
        snap.noteFreqs[n] = cs.noteFreqs[n];

    int band = 0;
    for (int n = 0; n < kMaxNotes; ++n)
    {
        const bool slotOff = cs.noteFreqs[n] <= 0.0f;

        for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
        {
            auto& bs = snap.bands[band];
            // actual band frequency, same formula as the coefficient update
            bs.freq   = slotOff ? 0.0f
                                : glideFreq[n] * (effAllOct[n] ? kOctMult[h - 1] : (float) h);
            bs.gainDb = bandGainDb[band];
            bs.q      = glideQ[n];
            bs.role   = n;
            bs.active = ! slotOff && std::abs (bandGainDb[band]) > kGateEpsDb;
        }
    }

    pub.publish (snap);
}

} // namespace tr
