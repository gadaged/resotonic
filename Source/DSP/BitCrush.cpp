#include "BitCrush.h"

namespace tr
{

void BitCrushEngine::prepare (double sampleRate, int maxBlockSize)
{
    juce::ignoreUnused (maxBlockSize);
    fs = sampleRate;
    aSm = 1.0f - std::exp (-1.0f / (kSmoothingTauSec * (float) fs));

    bitsSm = bitsT;
    rateSm = rateT;
    mixSm = 0.0f;                        // start bypassed: click-free engagement
    for (int ch = 0; ch < 2; ++ch)
    {
        held[ch] = 0.0f;
        holdPhase[ch] = 0.0f;
    }
}

void BitCrushEngine::setParams (float bits, float rateHz, float mix)
{
    bitsT = juce::jlimit (1.0f, 16.0f, bits);
    rateT = juce::jlimit (500.0f, 48000.0f, rateHz);
    mixT  = juce::jlimit (0.0f, 1.0f, mix);
}

void BitCrushEngine::process (juce::AudioBuffer<float>& buffer)
{
    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    float* chPtr[2] = { buffer.getWritePointer (0),
                        numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    const float fsF = (float) fs;
    // The rate knob tops out at 48 kHz = "Nyquist hold": at fs > ~49 kHz the
    // 0.98*fs gate is unreachable and the stage would never be transparent,
    // so cap the threshold at the knob maximum.
    const float transparentRate = juce::jmin (fsF * 0.98f, 47999.0f);

    for (int i = 0; i < numSamples; ++i)
    {
        bitsSm += aSm * (bitsT - bitsSm);
        rateSm += aSm * (rateT - rateSm);
        mixSm  += aSm * (mixT - mixSm);
        if (mixT == 0.0f && mixSm < kMixGate)
            mixSm = 0.0f;                // flush the decay path (no denormals)

        // transparent shortcuts: closed mix, or >= 15 bits at ~native hold rate.
        // Decided on the SMOOTHED values: on the targets a jump from heavy
        // crush to 16 bits would bypass the stage on the very next sample, a
        // hard step from the quantised to the clean signal (audible click).
        // The smoothed quantiser step is inaudible long before bitsSm
        // reaches 15, so the handover stays click-free in both directions.
        const bool bypass = mixSm < kMixGate || (bitsSm >= 15.0f && rateSm >= transparentRate);

        // quantiser step is channel-independent: derive it once per sample
        const float halfLevels = bypass ? 0.0f : std::exp2 (bitsSm - 1.0f);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = chPtr[ch][i];
            float y = x;

            if (! bypass)
            {
                holdPhase[ch] += rateSm / fsF;
                if (holdPhase[ch] >= 1.0f)
                {
                    holdPhase[ch] -= 1.0f;
                    if (holdPhase[ch] >= 1.0f)   // rate > fs: wrap the excess so the state stays bounded
                        holdPhase[ch] = std::fmod (holdPhase[ch], 1.0f);
                    held[ch] = x;
                }

                // symmetric quantisation: round(x * levels/2) / (levels/2)
                const float q = std::floor (held[ch] * halfLevels + 0.5f) / halfLevels;
                y = x + mixSm * (q - x);
            }
            else
            {
                held[ch] = x;            // keep the hold state warm for re-entry
                holdPhase[ch] = 0.0f;
            }

            chPtr[ch][i] = y;
        }
    }
}

} // namespace tr
