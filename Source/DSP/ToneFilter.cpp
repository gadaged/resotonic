#include "ToneFilter.h"

namespace tr
{

void ToneFilterEngine::prepare (double sampleRate)
{
    fs = sampleRate;
    aSm = 1.0f - std::exp (-1.0f / (kSmoothingTauSec * (float) fs));

    juce::dsp::ProcessSpec spec { fs, (juce::uint32) kCoeffUpdateBlock, 2 };
    svf.prepare (spec);
    svf.reset();

    freqSm = juce::jmin (freqT, (float) fs * kNyquistGate);
    resSm  = juce::jlimit (0.05f, 20.0f, qT);
}

void ToneFilterEngine::reset()
{
    svf.reset();
}

void ToneFilterEngine::setParams (int typeIdx, float freq, float q)
{
    typeT = juce::jlimit (0, 3, typeIdx);
    freqT = juce::jlimit (20.0f, 20000.0f, freq);
    qT    = juce::jlimit (0.5f, 8.0f, q);
}

void ToneFilterEngine::process (juce::AudioBuffer<float>& buffer)
{
    if (typeT == 0)
    {
        // Off: keep the smoothed values glued to the targets so re-enabling
        // starts from the current settings instead of gliding from stale state
        freqSm = juce::jmin (freqT, (float) fs * kNyquistGate);
        resSm  = juce::jlimit (0.05f, 20.0f, qT);
        return;
    }

    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    switch (typeT)
    {
        case 1:  svf.setType (juce::dsp::StateVariableTPTFilterType::lowpass);  break;
        case 2:  svf.setType (juce::dsp::StateVariableTPTFilterType::highpass); break;
        default: svf.setType (juce::dsp::StateVariableTPTFilterType::bandpass); break;
    }

    float* chPtr[2] = { buffer.getWritePointer (0),
                        numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    const float freqMax = (float) fs * kNyquistGate;

    for (int i = 0; i < numSamples; ++i)
    {
        freqSm += aSm * (juce::jmin (freqT, freqMax) - freqSm);
        resSm  += aSm * (juce::jlimit (0.05f, 20.0f, qT) - resSm);

        // the TPT coefficient update (tan/div inside juce) is expensive: run it
        // every 32 samples. The 20 ms parameter smoothing makes the staircase
        // inaudible (each step is ~3 % of the current parameter movement) and
        // the block start always refreshes, so no stale coefficients.
        if ((i & 31) == 0)
        {
            svf.setCutoffFrequency (freqSm);
            svf.setResonance (resSm);
        }

        const float bpGain = 1.0f / resSm;   // juce bandpass peaks at ~Q; scale to 0 dB

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float y = svf.processSample (ch, chPtr[ch][i]);
            if (typeT == 3)
                y *= bpGain;
            chPtr[ch][i] = y;
        }
    }

    svf.snapToZero();
}

} // namespace tr
