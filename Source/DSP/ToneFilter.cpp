#include "ToneFilter.h"

namespace tr
{

void ToneFilterEngine::prepare (double sampleRate)
{
    fs = sampleRate;
    aSm = (float) -std::expm1 (-1.0 / (kSmoothingTauSec * fs));
    fadeLength = juce::jmax (1, juce::roundToInt (0.005 * fs));
    reset();
}

void ToneFilterEngine::reset() noexcept
{
    std::fill_n (integrator1, 2, 0.0f);
    std::fill_n (integrator2, 2, 0.0f);
    freqSm = juce::jmin (freqT, (float) fs * kNyquistGate);
    resSm = qT;
    weights = { 1.0f, 0.0f, 0.0f, 0.0f };
    appliedFreq = appliedQ = -1.0f;
    samplesToCoeff = destination = fadeRemaining = 0;
}

void ToneFilterEngine::setParams (int typeIdx, float freq, float q)
{
    typeT = juce::jlimit (0, 3, typeIdx);
    freqT = juce::jlimit (20.0f, 20000.0f, freq);
    qT = juce::jlimit (0.5f, 8.0f, q);
}

void ToneFilterEngine::process (juce::AudioBuffer<float>& buffer)
{
    if (typeT != destination)
    {
        startWeights = weights;
        destination = typeT;
        fadeRemaining = fadeLength;
    }
    if (destination == 0 && fadeRemaining == 0)
    {
        reset();
        return;
    }

    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numChannels <= 0) return;
    float* channels[2] { buffer.getWritePointer (0),
                         numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    const float freqTarget = juce::jmin (freqT, (float) fs * kNyquistGate);

    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        freqSm += aSm * (freqTarget - freqSm);
        resSm += aSm * (qT - resSm);
        if (samplesToCoeff == 0)
        {
            samplesToCoeff = 32;
            if (freqSm != appliedFreq || resSm != appliedQ)
            {
                appliedFreq = freqSm;
                appliedQ = resSm;
                g = (float) std::tan (juce::MathConstants<double>::pi * appliedFreq / fs);
                inverseQ = 1.0f / appliedQ;
                normaliser = 1.0f / (1.0f + g * (g + inverseQ));
            }
        }
        --samplesToCoeff;
        if (fadeRemaining > 0)
        {
            const float previous = (float) --fadeRemaining / (float) fadeLength;
            for (size_t k = 0; k < weights.size(); ++k)
                weights[k] = previous * startWeights[k];
            weights[(size_t) destination] += 1.0f - previous;
            if (destination == 0 && fadeRemaining == 0)
            {
                reset();
                return;
            }
        }

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float x = channels[ch][i];
            const float hp = normaliser * (x - (g + inverseQ) * integrator1[ch] - integrator2[ch]);
            const float bp = g * hp + integrator1[ch];
            const float lp = g * bp + integrator2[ch];
            integrator1[ch] = g * hp + bp;
            integrator2[ch] = g * bp + lp;
            channels[ch][i] = weights[0] * x + weights[1] * lp
                            + weights[2] * hp + weights[3] * inverseQ * bp;
        }
    }
}

} // namespace tr
