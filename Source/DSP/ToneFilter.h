#pragma once

#include "../Parameters.h"

#include <juce_dsp/juce_dsp.h>

namespace tr
{

//==============================================================================
// Simple tone stage ahead of the resonator bank: a 2-channel TPT state
// variable filter (12 dB/oct LP / HP / BP) or a full bypass. In juce's TPT
// parametrisation resonance == Q (0.707 = Butterworth); the raw bandpass
// peaks at ~Q, so its output is scaled by 1/resonance to keep 0 dB peak gain.
class ToneFilterEngine
{
public:
    void prepare (double sampleRate);

    void reset();

    // typeIdx: 0 = Off, 1 = LP, 2 = HP, 3 = BP
    void setParams (int typeIdx, float freq, float q);

    void process (juce::AudioBuffer<float>& buffer);

private:
    juce::dsp::StateVariableTPTFilter<float> svf;

    int    typeT = 0;                     // 0 = Off: skip processing entirely
    float  freqT = 20000.0f, qT = 0.71f;  // raw targets
    float  freqSm = 20000.0f, resSm = 0.71f;
    float  aSm = 0.0f;                    // 20 ms one-pole (kSmoothingTauSec)
    double fs = 48000.0;
};

} // namespace tr
