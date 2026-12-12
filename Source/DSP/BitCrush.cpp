#include "BitCrush.h"

namespace tr
{

float BitCrushEngine::HoldClock::capture (float input, float increment) noexcept
{
    phase += increment;
    if (phase >= 1.0f)
    {
        phase -= 1.0f;
        if (phase >= 1.0f)
            phase = std::fmod (phase, 1.0f);
        held = input;
    }
    return held;
}

void BitCrushEngine::prepare (double sampleRate, int maxBlockSize)
{
    juce::ignoreUnused (maxBlockSize);
    fs = sampleRate;
    aSm = 1.0f - std::exp (-1.0f / (kSmoothingTauSec * (float) fs));

    bitsSm = bitsT;
    rateSm = rateT;
    differenceSm = differenceT;
    mixSm = 0.0f;                        // start bypassed: click-free engagement
    for (int ch = 0; ch < 2; ++ch)
    {
        classic[ch].reset();
        lower[ch].reset();
        upper[ch].reset();
    }
}

void BitCrushEngine::setParams (float bits, float rateHz, float mix, bool difference)
{
    bitsT = juce::jlimit (1.0f, 16.0f, bits);
    rateT = juce::jlimit (kMinRateHz, kMaxRateHz, rateHz);
    mixT  = juce::jlimit (0.0f, 1.0f, mix);
    differenceT = difference ? 1.0f : 0.0f;
}

float BitCrushEngine::tuneRateToRoot (float rateHz, float rootHz, double sampleRate) noexcept
{
    const double upper = std::min<double> (sampleRate, kMaxRateHz);
    if (! std::isfinite (rateHz) || rateHz <= 0.0f || ! std::isfinite (rootHz) || rootHz <= 0.0f
        || ! std::isfinite (sampleRate) || upper < kMinRateHz)
        return rateHz;

    const double lowest = std::ceil (std::log2 ((double) kMinRateHz / rootHz));
    const double highest = std::floor (std::log2 (upper / rootHz));
    if (lowest > highest)
        return rateHz;

    // Choose the closest octave to the Rate knob on a logarithmic scale.
    const double wanted = std::round (std::log2 ((double) rateHz / rootHz));
    return std::ldexp (rootHz, (int) juce::jlimit (lowest, highest, wanted));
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
    const float maxDifferenceRate = juce::jmin (fsF, kMaxRateHz);
    constexpr float split = 500.0f / 5200.0f; // 4700 and 5700 Hz at the demo setting

    for (int i = 0; i < numSamples; ++i)
    {
        bitsSm += aSm * (bitsT - bitsSm);
        rateSm += aSm * (rateT - rateSm);
        mixSm  += aSm * (mixT - mixSm);
        differenceSm += aSm * (differenceT - differenceSm);
        if (std::abs (differenceSm - differenceT) < kMixGate)
            differenceSm = differenceT;
        if (mixT == 0.0f && mixSm < kMixGate)
            mixSm = 0.0f;                // flush the decay path (no denormals)

        // transparent shortcuts: closed mix, or >= 15 bits at ~native hold rate.
        // Decided on the SMOOTHED values: on the targets a jump from heavy
        // crush to 16 bits would bypass the stage on the very next sample, a
        // hard step from the quantised to the clean signal (audible click).
        // The smoothed quantiser step is inaudible long before bitsSm
        // reaches 15, so the handover stays click-free in both directions.
        const bool hasMix = mixSm >= kMixGate;
        const bool useClassic = hasMix && (bitsSm < 15.0f || rateSm < transparentRate);
        const bool useDifference = hasMix && differenceSm > 0.0f;

        // quantiser step is channel-independent: derive it once per sample
        const float halfLevels = useClassic || useDifference ? std::exp2 (bitsSm - 1.0f) : 1.0f;
        const auto quantise = [halfLevels] (float value)
        {
            return std::floor (value * halfLevels + 0.5f) / halfLevels;
        };
        const float classicIncrement = rateSm / fsF;
        const float lowerIncrement = useDifference ? juce::jmin (maxDifferenceRate, rateSm * (1.0f - split)) / fsF : 0.0f;
        const float upperIncrement = useDifference ? juce::jmin (maxDifferenceRate, rateSm * (1.0f + split)) / fsF : 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = chPtr[ch][i];
            float classicChange = 0.0f;
            if (useClassic)
                classicChange = quantise (classic[ch].capture (x, classicIncrement)) - x;
            else
                classic[ch].reset (x);

            float differenceChange = 0.0f;
            if (useDifference)
            {
                const float a = quantise (lower[ch].capture (x, lowerIncrement));
                const float b = quantise (upper[ch].capture (x, upperIncrement));
                differenceChange = 0.78f * (a - b);
            }
            else
            {
                lower[ch].reset (x);
                upper[ch].reset (x);
            }

            chPtr[ch][i] = x + mixSm * (classicChange + differenceSm * (differenceChange - classicChange));
        }
    }
}

} // namespace tr
