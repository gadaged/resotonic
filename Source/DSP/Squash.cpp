#include "Squash.h"

namespace tr
{

namespace
{
    // Padé tanh (juce::dsp::FastMathApproximations); its error only grows past
    // the documented +/-5 range, so beyond that the exact limit value is used
    inline float fastTanh (float x) noexcept
    {
        return std::abs (x) > 5.0f ? (x > 0.0f ? 1.0f : -1.0f)
                                   : juce::dsp::FastMathApproximations::tanh (x);
    }

    // soft/hard clip curve: shape crossfades tanh soft clip into the hard
    // ceiling. Near-pure settings take the single branch (sh < 0.001 pure
    // soft, sh > 0.999 pure clamp) instead of evaluating both halves.
    inline float squashCurve (float v, float tc, float sh) noexcept
    {
        if (sh < 0.001f)
            return tc * fastTanh (v / tc);
        if (sh > 0.999f)
            return juce::jlimit (-tc, tc, v);
        return (1.0f - sh) * (tc * fastTanh (v / tc)) + sh * juce::jlimit (-tc, tc, v);
    }
}

void SquashEngine::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate;
    workBlock = juce::jlimit (16, kMaxWorkBlock, maxBlockSize > 0 ? maxBlockSize : kMaxWorkBlock);
    osEnabled = sampleRate < 120000.0;

    // AudioBuffer::setSize takes (channels, samples) - the arguments were
    // swapped in v0.2, which overlapped both channel regions and corrupted
    // every buffer that passed through the engine
    workBuffer.setSize (2, workBlock * 2, false, false, true);
    workBuffer.clear();

    oversampler.initProcessing ((size_t) workBlock);
    reportedLatency = osEnabled ? (int) std::ceil (oversampler.getLatencyInSamples()) : 0;
    dryDelayLen = juce::jlimit (0, kDelayCap, reportedLatency);
    const float fsF = (float) fs;
    aDepth = 1.0f - std::exp (-1.0f / (0.0015f * fsF));
    aCtrl  = 1.0f - std::exp (-1.0f / (kSmoothingTauSec * fsF));
    aFastAtt = 1.0f - std::exp (-1.0f / (0.001f * fsF));
    aFastRel = 1.0f - std::exp (-1.0f / (0.030f * fsF));
    aSlow    = 1.0f - std::exp (-1.0f / (0.150f * fsF));
    aRefUp   = 1.0f - std::exp (-1.0f / (0.015f * fsF));
    dcR = 1.0f - juce::MathConstants<float>::twoPi * 8.0f / fsF;
    refractoryLen = (int) (0.100f * fsF);
    fallbackAfter = (int) (2.0 * fs);

    reset();
}

void SquashEngine::reset() noexcept
{
    oversampler.reset();
    delayPos = 0;
    for (auto& channel : dryDelay)
        std::fill_n (channel, kDelayCap, 0.0f);
    wetDormant = false;
    envV = 0.0f; phase = phaseIdle; attackLeft = 0;
    amtSm = 0.0f; driveGainSm = 1.0f; shapeSm = shapeT; biasSm = biasT; makeupSm = 1.0f;
    fastEnv = slowEnv = prevFast = 0.0f;
    samplesSinceNote = 1 << 30; refractory = 0;
    fbArmed = true; fbDisarmSec = 0.0f;
    freePos = 0.0; lastPeriodIdx = -1;
    dcX1[0] = dcX1[1] = dcY1[0] = dcY1[1] = 0.0f;

    grDb.store (0.0f, std::memory_order_relaxed);
    env.store (0.0f, std::memory_order_relaxed);
    t.store (1.0f, std::memory_order_relaxed);
    shape.store (shapeT, std::memory_order_relaxed);
    driveGain.store (1.0f, std::memory_order_relaxed);
}

void SquashEngine::setParams (float driveDb, float squashDb, float shapeVal, float biasVal,
                              float makeupDb, int syncIdx, int rateIdx,
                              float attackMs, float releaseMs, bool on)
{
    driveDbT = driveDb;
    squashDbT = squashDb;
    shapeT = shapeVal;
    biasT = juce::jlimit (-1.0f, 1.0f, biasVal);
    makeupDbT = makeupDb;
    syncIdxT = syncIdx;
    rateIdxT = juce::jlimit (0, 16, rateIdx);
    attackMsT = attackMs;
    releaseMsT = releaseMs;
    onT = on;
}

void SquashEngine::process (juce::AudioBuffer<float>& buffer, bool noteOnHit, bool pitchChanged,
                            double bpm, double ppqPosition, bool playheadValid)
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const float fsF = (float) fs;

    const float aAtt = 1.0f - std::exp (-1.0f / (juce::jmax (1.0f, attackMsT) * 0.001f * fsF));
    const float aRel = 1.0f - std::exp (-1.0f / (juce::jmax (1.0f, releaseMsT) * 0.001f * fsF));
    const int attackSamples = juce::jmax (1, (int) (juce::jmax (1.0f, attackMsT) * 0.001f * fsF));

    const bool hostTempo = playheadValid && bpm >= 20.0 && bpm <= 1000.0;
    // no bpm parameter since v0.5: without a valid playhead the phase
    // free-runs at a fixed 120 BPM fallback
    const double effBpm = hostTempo ? bpm : 120.0;
    const double secPerBeat = 60.0 / effBpm;
    // without a valid playhead the phase still free-runs, at the parameter tempo
    const double periodSamples = juce::jmax (1.0, (double) kRateBeats[rateIdxT] * secPerBeat * fs);
    const double songPosStart = ppqPosition * secPerBeat * fs;

    const float driveTarget  = std::pow (10.0f, driveDbT / 20.0f);
    // when bypassed, makeup must not sneak in: "Squash Off" has to be transparent
    const float makeupTarget = onT ? std::pow (10.0f, makeupDbT / 20.0f) : 1.0f;

    if (noteOnHit)
    {
        samplesSinceNote = 0;
        fbArmed = true; fbDisarmSec = 0.0f;   // fresh fallback after MIDI
    }

    int start = 0;
    while (start < numSamples)
    {
        const int chunk = juce::jmin (workBlock, numSamples - start);

        // input copy (mono is duplicated to both internal channels)
        for (int ch = 0; ch < 2; ++ch)
        {
            const int src = juce::jmin (ch, numChannels - 1);
            juce::FloatVectorOperations::copy (workBuffer.getWritePointer (ch),
                                               buffer.getReadPointer (src) + start, chunk);
        }

        float* dryL = workBuffer.getWritePointer (0);
        float* dryR = workBuffer.getWritePointer (1);
        float* wetL = workBuffer.getWritePointer (0, workBlock);
        float* wetR = workBuffer.getWritePointer (1, workBlock);

        // --- pass A: envelope, transient detector, control smoothing (base rate) ---
        for (int i = 0; i < chunk; ++i)
        {
            const float xabs = juce::jmax (std::abs (dryL[i]), std::abs (dryR[i]));
            fastEnv += (xabs > fastEnv ? aFastAtt : aFastRel) * (xabs - fastEnv);
            // slowEnv is the reference the gate compares against: the recent
            // level of the PEAK ENVELOPE (not the raw |signal| mean - that left
            // every sustained tone at fast/slow ~ 1.5-1.7 and either deafened
            // the detector or self-triggered on pads). Asymmetric follower:
            // fast (15 ms) attack upward so a transient's own tail never reads
            // as a rise, slow (150 ms) release downward so the reference sags
            // between transients and the next onset stands out again.
            slowEnv += (fastEnv > slowEnv ? aRefUp : aSlow) * (fastEnv - slowEnv);
            // clamp instead of free-running increment: no overflow on long sessions
            if (samplesSinceNote < fallbackAfter)
                ++samplesSinceNote;
            if (refractory > 0)
                --refractory;

            if (syncIdxT == 0)
            {
                envV = 1.0f;   // Free: full depth all the time
            }
            else
            {
                if (phase == phaseIdle && envV > 0.001f)
                    phase = phaseRelease;   // e.g. mode switched away from Free

                bool retrig = false;
                if (syncIdxT == 1)
                {
                    const double pos = playheadValid ? songPosStart + start + i
                                                     : freePos + start + i;
                    const long long idx = (long long) std::floor (pos / periodSamples);
                    if (idx != lastPeriodIdx) { lastPeriodIdx = idx; retrig = true; }
                }
                else
                {
                    // v0.10: MIDI note-on OR a detected pitch-class change
                    // retrig; both flags are block-level, so at most one retrig
                    // per block (a note change and its attack merge into one)
                    if (i == 0 && start == 0 && (noteOnHit || pitchChanged))   // one retrig per block, not per chunk
                        retrig = true;
                    // No MIDI note-on for >= 2 s: fall back to a transient
                    // detector so the pump also works on pure audio material.
                    // A trigger needs a rising edge over the recent average of
                    // the peak envelope (+ refractory). After a trigger the
                    // detector DISARMS until the peak envelope has settled back
                    // near its average (or a 400 ms timeout passes): without
                    // that hysteresis the still-ramping average re-classifies
                    // the transient's own tail as an onset, and the refractory
                    // of that spurious hit then swallows the next real one.
                    if (samplesSinceNote >= fallbackAfter)
                    {
                        if (fbArmed)
                        {
                            if (refractory == 0 && fastEnv > 0.03f && fastEnv > prevFast
                                && fastEnv > 1.15f * slowEnv + 0.01f)
                            {
                                retrig = true;
                                refractory = refractoryLen;
                                fbArmed = false;
                                fbDisarmSec = 0.0f;
                            }
                        }
                        else
                        {
                            fbDisarmSec += 1.0f / fsF;
                            // re-arm only once the peak envelope has settled
                            // back ONTO its average (ratio <= 1.05 < the 1.15
                            // gate): re-arming earlier hits a window where the
                            // still-converging average makes the sustained
                            // level read as a rise
                            if (fastEnv < 1.05f * slowEnv + 0.005f || fbDisarmSec >= 0.4f)
                            {
                                fbArmed = true;
                                fbDisarmSec = 0.0f;
                            }
                        }
                    }
                }

                if (retrig)
                {
                    phase = phaseAttack;     // grows from the current env value
                    attackLeft = attackSamples;
                }

                if (phase == phaseAttack)
                {
                    envV += aAtt * (1.0f - envV);
                    if (--attackLeft <= 0)
                        phase = phaseRelease;
                }
                else if (phase == phaseRelease)
                {
                    envV -= aRel * envV;
                    if (envV <= 0.001f) { envV = 0.0f; phase = phaseIdle; }
                }
            }

            // bypass: depth forced to 0, so amtSm/w decay to 0 and the output
            // converges to the (delayed) dry path; env logic keeps running
            const float depthTarget = onT ? squashDbT * envV : 0.0f;
            amtSm       += aDepth * (depthTarget - amtSm);
            if (! onT && amtSm < 1.0e-5f) amtSm = 0.0f;
            driveGainSm += aCtrl * (driveTarget - driveGainSm);
            shapeSm     += aCtrl * (shapeT - shapeSm);
            biasSm      += aCtrl * (biasT - biasSm);

            // 10^(-amt/20) as exp2: -log2(10)/20 = -0.1660964047 (exp2 is much
            // cheaper than pow and agrees to float precision)
            tArr[i]     = std::exp2 (amtSm * -0.1660964047f);
            driveArr[i] = driveGainSm;
            shapeArr[i] = shapeSm;
            biasArr[i]  = biasSm;
            wArr[i]     = juce::jmin (amtSm / kSquashFadeDb, 1.0f);
            prevFast = fastEnv;
        }

        // A fully bypassed wet path cannot affect the output. Keep the dry
        // delay and control states running; restart wet DSP on re-engagement.
        const bool skipWet = ! onT && wArr[0] == 0.0f && wArr[chunk - 1] == 0.0f;
        if (! skipWet && wetDormant)
        {
            oversampler.reset();
            dcX1[0] = dcX1[1] = dcY1[0] = dcY1[1] = 0.0f;
        }
        wetDormant = skipWet;
        // --- pass B: soft/hard clip curve, 2x oversampled ---
        if (skipWet)
        {
            juce::FloatVectorOperations::clear (wetL, chunk);
            juce::FloatVectorOperations::clear (wetR, chunk);
        }
        else if (osEnabled)
        {
            float* dryPtrs[2] = { dryL, dryR };
            juce::dsp::AudioBlock<float> dryBlock (dryPtrs, 2, (size_t) chunk);
            auto up = oversampler.processSamplesUp (dryBlock);

            float* upL = up.getChannelPointer (0);
            float* upR = up.getChannelPointer (1);
            const int numUp = (int) up.getNumSamples();

            for (int u = 0; u < numUp; ++u)
            {
                const int bi = juce::jmin (u >> 1, chunk - 1);   // t/shape/drive/bias held per base sample
                const float tc = tArr[bi], dg = driveArr[bi], sh = shapeArr[bi], bs = biasArr[bi];

                // bias shifts the operating point: an asymmetric offset before a
                // symmetric curve produces even harmonics (saw-ish). Both curve
                // branches stay within +/-tc, so the |wet| <= t invariant holds;
                // the resulting DC leaves through the wet-path DC blocker.
                float v = upL[u] * dg + bs * tc * 0.4f;
                upL[u] = squashCurve (v, tc, sh);
                v = upR[u] * dg + bs * tc * 0.4f;
                upR[u] = squashCurve (v, tc, sh);
            }

            float* wetPtrs[2] = { wetL, wetR };
            juce::dsp::AudioBlock<float> wetBlock (wetPtrs, 2, (size_t) chunk);
            oversampler.processSamplesDown (wetBlock);
        }
        else
        {
            for (int i = 0; i < chunk; ++i)
            {
                const float tc = tArr[i], dg = driveArr[i], sh = shapeArr[i], bs = biasArr[i];

                float v = dryL[i] * dg + bs * tc * 0.4f;
                wetL[i] = squashCurve (v, tc, sh);
                v = dryR[i] * dg + bs * tc * 0.4f;
                wetR[i] = squashCurve (v, tc, sh);
            }
        }

        // --- pass C: dry/wet crossfade + makeup (base rate) ---
        constexpr int mask = kDelayCap - 1;
        for (int i = 0; i < chunk; ++i)
        {
            makeupSm += aCtrl * (makeupTarget - makeupSm);
            const float g = makeupSm;
            const float w = wArr[i];

            // DC blocker on the wet path only: it kills the tanh DC offset while
            // the dry path stays bit-transparent at zero squash depth.
            if (! skipWet) for (int ch = 0; ch < 2; ++ch)
            {
                const float wv = ch == 0 ? wetL[i] : wetR[i];
                const float wb = wv - dcX1[ch] + dcR * dcY1[ch];
                dcX1[ch] = wv;
                dcY1[ch] = wb;
                if (ch == 0) wetL[i] = wb; else wetR[i] = wb;
            }

            // restore the wet invariant |wet| <= t: the oversampler's
            // reconstruction filter rings past the ceiling on hard-clipped edges
            const float tc = tArr[i];
            wetL[i] = juce::jlimit (-tc, tc, wetL[i]);
            wetR[i] = juce::jlimit (-tc, tc, wetR[i]);

            dryDelay[0][delayPos] = dryL[i];
            dryDelay[1][delayPos] = dryR[i];
            delayPos = (delayPos + 1) & mask;

            for (int ch = 0; ch < 2; ++ch)
            {
                const float x = ch == 0 ? dryL[i] : dryR[i];
                // delayPos was advanced after the write: the sample from
                // dryDelayLen ago sits one slot further back
                const float xd = dryDelayLen > 0
                    ? dryDelay[ch][(delayPos - dryDelayLen - 1) & mask] : x;
                // no safety clamp here: the wet path is bounded by t by design,
                // and clamping the mix would crush legitimately hot dry audio
                const float out = (1.0f - w) * xd + w * (ch == 0 ? wetL[i] : wetR[i]);

                if (ch < numChannels)
                    buffer.getWritePointer (ch)[start + i] = out * g;
            }
        }

        start += chunk;
    }

    freePos += (double) numSamples;

    grDb.store (amtSm, std::memory_order_relaxed);
    env.store (envV, std::memory_order_relaxed);
    t.store (std::exp2 (amtSm * -0.1660964047f), std::memory_order_relaxed);
    shape.store (shapeSm, std::memory_order_relaxed);
    driveGain.store (driveGainSm, std::memory_order_relaxed);
}

} // namespace tr
