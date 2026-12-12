#include "ResonatorEngine.h"

namespace tr
{

namespace
{
float clampedAmount (float value, float defaultValue) noexcept
{
    return std::isfinite (value) ? juce::jlimit (0.0f, 1.0f, value) : defaultValue;
}

float smoothAmount (float previous, float target, float alpha) noexcept
{
    return std::abs (previous - target) < 0.0001f ? target : previous + alpha * (target - previous);
}
} // namespace

ResonatorEngine::PlacementTable ResonatorEngine::makePlacementTable (float series, float spread) noexcept
{
    PlacementTable table {};
    for (int i = 0; i < kMaxHarmonics; ++i)
    {
        const auto partial = (float) (i + 1);
        const auto octave = (float) (1 << i);
        int shift = 0;
        for (int h = i + 1; h >= 2; h >>= 1)
            ++shift;

        const float colourRatio = partial / (float) (1 << shift);
        const float spreadColour = series <= 0.0f ? colourRatio
                                 : series >= 1.0f ? 1.0f
                                 : std::pow (colourRatio, 1.0f - series);
        const float fullSpread = octave * spreadColour;
        const float morph = series <= 0.0f ? partial
                          : series >= 1.0f ? octave
                          : partial * std::pow (octave / partial, series);
        const auto blend = [spread, fullSpread] (float from)
        {
            return spread >= 1.0f ? fullSpread : from + (fullSpread - from) * spread;
        };

        const auto index = (size_t) i;
        table[0][0][index] = morph;
        table[1][0][index] = octave;
        table[0][1][index] = blend (morph);
        table[1][1][index] = blend (octave);
    }
    return table;
}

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
    for (auto& a : bandActive)
        a = false;
    for (auto& v : chainIn1)
        v = 0.0f;
    for (auto& v : chainIn2)
        v = 0.0f;
    for (auto& f : glideFreq)
        f = 0.0f;
    for (auto& q : glideQ)
        q = 0.0f;
    for (auto& c : modeCooldown)
        c = 0;
    for (auto& p : activeOctMode)
        p = false;
    for (auto& p : pendingOctMode)
        p = false;
    for (auto& p : perNoteOct)
        p = false;

    for (auto& k : coeffKeys) k = {};
    for (auto& v : activeSpread) v = false;
    for (auto& v : pendingSpread) v = false;
    prevNumSlots = 0;
    prevHarmMax  = 0;
    audioBandTop = samplesToCoeff = activeCount = 0;
    residualSm   = 1.0f;

    // 9 smoothing taus place even deep overtone cuts below the bypass gate.
    modeSwitchSamples = juce::jmax (1, (int) std::ceil (kModeFadeTaus * kSmoothingTauSec * sampleRate));
}

void ResonatorEngine::process (juce::AudioBuffer<float>& buffer, const ControlSnapshot& cs,
                               SnapshotPublisher& pub, bool publish, juce::AudioBuffer<float>* resonantLayer)
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    float* layerData[2] {};
    if (resonantLayer != nullptr)
        for (int ch = 0; ch < numChannels; ++ch)
            layerData[ch] = resonantLayer->getWritePointer (ch);

    const float nyquistLimit = (float) currentSampleRate * kNyquistGate;
    // v0.12 residual: 1 = off; 0 = everything the chain passes at unity is
    // muted and only the resonant excess (boost minus unity) remains. Smoothed
    // per sample below: it is the one control that multiplies the whole dry
    // remainder, so a block-rate step is audible zipper on sustains.
    const float residualT = juce::jlimit (0.0f, 1.0f, cs.residual);
    const float residual = std::isfinite (residualT) ? residualT : 1.0f;
    const float aRes = 1.0f - std::exp (-1.0f / (kSmoothingTauSec * (float) currentSampleRate));

    // slot layout (clamped defensively: the snapshot comes from the processor,
    // but the engine must stay safe for any input)
    const int numSlots = juce::jlimit (1, kMaxSlots, cs.numSlots);
    const int harmMax  = juce::jlimit (1, kMaxHarmonics,
                                       juce::jmin (cs.numHarmonics, kMaxBands / numSlots));
    const int targetTop = numSlots * kMaxHarmonics;   // stable slot*kMaxHarmonics layout

    // A layout change (Target mode switch, harmonics knob) retunes the band
    // frequencies in one step: a GLOBAL cooldown silences every slot while the
    // banks re-target, same trick as the octave-series switch below.
    const bool firstBlock = prevNumSlots == 0;
    const float series = clampedAmount (cs.series, 0.0f);
    const float spreadAmount = clampedAmount (cs.spreadAmount, 1.0f);
    if (firstBlock)
    {
        seriesSm = series;
        spreadAmountSm = spreadAmount;
        placement = makePlacementTable (seriesSm, spreadAmountSm);
    }
    if (! firstBlock && (numSlots != prevNumSlots || harmMax != prevHarmMax))
        for (int n = 0; n < kMaxSlots; ++n)
            modeCooldown[n] = modeSwitchSamples;
    prevNumSlots = numSlots;
    prevHarmMax  = harmMax;

    // effective octave-series mode per slot: the global switch ORs in the
    // per-note toggles (read once per block, cheap). A mode change triggers a
    // short per-slot cooldown: the bands fade to silence, the frequencies jump
    // while inaudible, then the bands fade back in at the new positions.
    bool effAllOct[kMaxSlots];
    for (int n = 0; n < kMaxSlots; ++n)
    {
        effAllOct[n] = allOct || perNoteOct[n];
        if (firstBlock)
        {
            activeOctMode[n] = pendingOctMode[n] = effAllOct[n];
            activeSpread[n] = pendingSpread[n] = harmSpread;
        }
        else if (effAllOct[n] != pendingOctMode[n] || harmSpread != pendingSpread[n])
        {
            // new switch target (mode toggles while still cooling re-arm nothing
            // unless the cooldown already ran out): fade the slot out first
            pendingOctMode[n] = effAllOct[n];
            pendingSpread[n] = harmSpread;
            if (modeCooldown[n] <= 0)
                modeCooldown[n] = modeSwitchSamples;
        }
    }

    // growing chain: bands re-entering the layout must start clean (invariant:
    // anything above audioBandTop is passthrough, it faded out before leaving)
    if (audioBandTop < targetTop)
    {
        for (int b = audioBandTop; b < targetTop; ++b)
        {
            bandGainDb[b] = 0.0f;
            bandActive[b] = false;
            for (int ch = 0; ch < 2; ++ch)
                bands[ch][b].setPassthrough();
        }
        audioBandTop = targetTop;
    }

    float* channelData[2] = { buffer.getWritePointer (0),
                              numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    int start = 0;
    while (start < numSamples)
    {
        if (samplesToCoeff == 0)
        {
            samplesToCoeff = kCoeffUpdateBlock;
            const float alpha = 1.0f - std::exp (-(float) kCoeffUpdateBlock / (kSmoothingTauSec * (float) currentSampleRate));
            const int chainSlots = audioBandTop / kMaxHarmonics;
            if (seriesSm != series || spreadAmountSm != spreadAmount)
            {
                seriesSm = smoothAmount (seriesSm, series, alpha);
                spreadAmountSm = smoothAmount (spreadAmountSm, spreadAmount, alpha);
                placement = makePlacementTable (seriesSm, spreadAmountSm);
            }

            // glide slot base frequencies in the log domain (musically even).
            // A disabled slot (slotFreqs <= 0, or already outside the layout)
            // freezes its last frequency: the bands fade out through the normal
            // gain gate, never gliding to 0 Hz.
            for (int n = 0; n < chainSlots; ++n)
            {
                const float target = n < numSlots ? cs.slotFreqs[n] : 0.0f;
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
            // the per-slot width multiplier applies on top of the global width
            for (int n = 0; n < chainSlots; ++n)
            {
                const float mult = n < numSlots ? cs.slotWidthMults[n] : 1.0f;
                const float st = cs.widthSt * mult;
                const float targetQ = juce::jlimit (1.5f, 40.0f,
                    1.0f / (std::pow (2.0f, st / 24.0f) - std::pow (2.0f, -st / 24.0f)));

                if (glideQ[n] <= 0.0f)
                    glideQ[n] = targetQ;
                else if (std::abs (glideQ[n] - targetQ) > 0.001f)
                    glideQ[n] += alpha * (targetQ - glideQ[n]);
                else
                    glideQ[n] = targetQ;
            }

            // --- update band coefficients + collect the active band list ---
            activeCount = 0;
            Biquad::Coeffs co;

            bool beyondTargetQuiet = true;
            int band = 0;
            for (int n = 0; n < chainSlots; ++n)
            {
                // disabled slot (7th of a triad, or already outside the layout):
                // all of its bands converge to passthrough and the slot is
                // published as inactive; the check happens BEFORE the frequency
                // math so a 0 Hz slot can never produce a filter
                const bool slotOff = n >= numSlots || cs.slotFreqs[n] <= 0.0f;
                const bool modeSwitching = modeCooldown[n] > 0;
                if (! modeSwitching)
                {
                    activeOctMode[n] = pendingOctMode[n];
                    activeSpread[n] = pendingSpread[n];
                }   // cooldown expired: jump while inaudible
                // while fading out, the bands still sound at their PRE-switch positions
                const auto& ratios = placement[activeOctMode[n]][activeSpread[n]];
                for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
                {
                    const float freq = glideFreq[n] * ratios[(size_t) (h - 1)];

                    // negative gains are notches by design (parameters guarantee the
                    // range): NO clamping here, a Biquad peaking cut of any depth is
                    // a valid filter
                    float target = 0.0f;
                    if (! slotOff && ! modeSwitching && glideFreq[n] > 0.0f
                            && h <= harmMax && freq < nyquistLimit)
                        target = cs.slotGainsDb[n]
                                 + (h > 1 ? cs.overtonesDb - cs.rolloffDbOct * std::log2 ((float) h) : 0.0f);

                    float g = bandGainDb[band] + alpha * (target - bandGainDb[band]);
                    if (std::abs (g - target) < 0.001f || (std::abs (g) < 0.01f && std::abs (target) < 0.01f))
                        g = target;
                    bandGainDb[band] = g;

                    if (band >= targetTop && std::abs (g) > kGateEpsDb)
                        beyondTargetQuiet = false;

                    // Gate near 0 dB: an idle band converges to identity and is bypassed
                    // within 0.1 dB of passthrough - no clicks on either transition.
                    // Magnitude check: negative gains (notches) must still build a filter.
                    if (std::abs (g) > kGateEpsDb)
                    {
                        // coefficients derived ONCE per band, applied to both channel
                        // instances (the channels' filter memories stay separate)
                        auto& key = coeffKeys[band];
                        if (! bandActive[band] || key.freq != freq || key.q != glideQ[n] || key.gain != g)
                        {
                            Biquad::computePeaking ((float) currentSampleRate, freq, glideQ[n], g, co);
                            bands[0][band].setCoefficients (co);
                            bands[1][band].setCoefficients (co);
                            key = { freq, glideQ[n], g };
                        }

                        // re-entering band: seed the filter memory with the signal
                        // history at its chain position (the previous active band's
                        // output, or the chain input) - exactly what running it as
                        // passthrough would have left there, so re-entry never clicks
                        if (! bandActive[band])
                        {
                            for (int ch = 0; ch < 2; ++ch)
                            {
                                if (activeCount > 0)
                                {
                                    const Biquad& prev = bands[ch][activeIdx[activeCount - 1]];
                                    bands[ch][band].seedPassthroughHistory (prev.lastOut1(), prev.lastOut2());
                                }
                                else
                                {
                                    bands[ch][band].seedPassthroughHistory (chainIn1[ch], chainIn2[ch]);
                                }
                            }
                            bandActive[band] = true;
                        }

                        activeIdx[activeCount++] = band;
                    }
                    else
                    {
                        bands[0][band].setPassthrough();
                        bands[1][band].setPassthrough();
                        bandActive[band] = false;
                    }
                }
            }

            // shrinking chain: only once every band above the layout has fully
            // converged to passthrough (they faded out while still in the chain)
            if (audioBandTop > targetTop && beyondTargetQuiet)
            {
                for (int b = targetTop; b < audioBandTop; ++b)
                    for (int ch = 0; ch < 2; ++ch)
                        bands[ch][b].setPassthrough();
                audioBandTop = targetTop;
            }
        }

        const int chunk = juce::jmin (samplesToCoeff, numSamples - start);
        samplesToCoeff -= chunk;
        for (int n = 0; n < kMaxSlots; ++n)
            if (modeCooldown[n] > 0)
                modeCooldown[n] = juce::jmax (0, modeCooldown[n] - chunk);

        // --- audio: samples outer / channels inner. Gated bands are
        // passthrough by construction, so only the active list is processed;
        // chainIn keeps the chain-input history that re-entering bands seed
        // their filter memory from (see the coefficient update above). ---
        for (int i = start; i < start + chunk; ++i)
        {
            residualSm += aRes * (residual - residualSm);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float xin = channelData[ch][i];
                chainIn2[ch] = chainIn1[ch];
                chainIn1[ch] = xin;
                auto& chain = bands[ch];
                float x = xin;
                for (int a = 0; a < activeCount; ++a)
                    x = chain[activeIdx[a]].process (x);
                if (auto* layer = layerData[ch])
                    layer[i] = x - xin;
                // residual duck: peaking filters only shape their band regions,
                // so (chain_out - chain_in) is the resonant excess and
                // chain_in is the un-shaped remainder: out = excess + r * rest
                channelData[ch][i] = x + (residualSm - 1.0f) * xin;
            }
        }

        start += chunk;
    }

    if (! publish) return;

    // Publish the band layout after the final segment.
    Snapshot snap;
    snap.sampleRate = currentSampleRate;
    for (int n = 0; n < kMaxNotes; ++n)
        snap.noteFreqs[n] = n < numSlots ? cs.slotFreqs[n] : 0.0f;

    int band = 0;
    for (int n = 0; n < kMaxSlots; ++n)
    {
        const bool slotOff = n >= numSlots || cs.slotFreqs[n] <= 0.0f;
        // same effective mode as the coefficient update (pre-switch while fading)
        const auto& ratios = placement[activeOctMode[n]][activeSpread[n]];

        for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
        {
            auto& bs = snap.bands[band];
            if (n >= numSlots)
            {
                bs.freq = 0.0f;              // outside the layout: publish silence
                bs.gainDb = 0.0f;
                bs.q = 1.0f;
                bs.role = n;
                bs.active = false;
                continue;
            }
            // actual band frequency, same formula as the coefficient update
            bs.freq   = slotOff ? 0.0f : glideFreq[n] * ratios[(size_t) (h - 1)];
            bs.gainDb = bandGainDb[band];
            bs.q      = glideQ[n];
            bs.role   = n;
            bs.active = ! slotOff && std::abs (bandGainDb[band]) > kGateEpsDb;
        }
    }

    pub.publish (snap);
}

//==============================================================================
// v0.20: parameter-only layout snapshot for the GUI. When the host bypasses
// the plugin the audio thread stops running (no processBlock -> no snapshots)
// and the display would freeze; the editor publishes this predicted layout
// instead - band positions and target gains straight from the ControlSnapshot,
// no audio involved. Same placement formulas as the coefficient update.
Snapshot ResonatorEngine::makePredictedSnapshot (const ControlSnapshot& cs, double sampleRate,
                                                 bool allOct, const bool perNote[kMaxNotes], bool spread)
{
    Snapshot snap;
    snap.sampleRate = sampleRate;
    for (int n = 0; n < kMaxNotes; ++n)
        snap.noteFreqs[n] = n < cs.numSlots ? cs.slotFreqs[n] : 0.0f;

    const float nyq = kNyquistGate * (float) sampleRate;
    const auto targetPlacement = makePlacementTable (clampedAmount (cs.series, 0.0f),
                                                     clampedAmount (cs.spreadAmount, 1.0f));
    const int harmMax = juce::jlimit (1, kMaxHarmonics,
                                      juce::jmin (cs.numHarmonics, kMaxBands / juce::jlimit (1, kMaxSlots, cs.numSlots)));
    int band = 0;
    for (int n = 0; n < kMaxSlots; ++n)
    {
        const bool slotOff = n >= cs.numSlots || cs.slotFreqs[n] <= 0.0f;
        const bool octMode = allOct || (n < kMaxNotes && perNote[n]);
        const auto& ratios = targetPlacement[octMode][spread];
        // the Q the coefficients would use (the same formula as the coefficient
        // update) - a guessed flat q = 1.0 rendered the predicted bands as
        // wide low hills instead of the real narrow peaks
        const float st = cs.widthSt * cs.slotWidthMults[n];
        const float slotQ = juce::jlimit (1.5f, 40.0f,
            1.0f / (std::pow (2.0f, st / 24.0f) - std::pow (2.0f, -st / 24.0f)));
        for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
        {
            auto& bs = snap.bands[band];
            const float freq = cs.slotFreqs[n] * ratios[(size_t) (h - 1)];
            float targetGain = 0.0f;
            if (! slotOff && h <= harmMax && freq < nyq)
                targetGain = cs.slotGainsDb[n]
                             + (h > 1 ? cs.overtonesDb - cs.rolloffDbOct * std::log2 ((float) h) : 0.0f);
            bs.freq   = slotOff || freq >= nyq ? 0.0f : freq;
            bs.gainDb = targetGain;
            bs.q      = slotQ;
            bs.role   = n;
            bs.active = ! slotOff && std::abs (targetGain) > kGateEpsDb;
        }
    }
    return snap;
}

} // namespace tr
