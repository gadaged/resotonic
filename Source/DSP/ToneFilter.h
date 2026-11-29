#pragma once

#include "../Parameters.h"
#include <array>

namespace tr
{

// A two-channel topology-preserving state-variable filter. The three responses
// share the same integrators so a type change can crossfade their outputs.
class ToneFilterEngine
{
public:
    void prepare (double sampleRate);
    void reset() noexcept;
    void setParams (int typeIdx, float freq, float q);
    void process (juce::AudioBuffer<float>& buffer);

private:
    double fs = 48000.0;
    float freqT = 20000.0f, qT = 0.71f;
    float freqSm = 20000.0f, resSm = 0.71f;
    float aSm = 0.0f;
    float g = 0.0f, inverseQ = 1.0f, normaliser = 1.0f;
    float appliedFreq = -1.0f, appliedQ = -1.0f;
    int samplesToCoeff = 0;
    float integrator1[2] {}, integrator2[2] {};

    // Weights for dry, LP, HP and unity-peak BP.
    std::array<float, 4> weights { 1.0f, 0.0f, 0.0f, 0.0f }, startWeights = weights;
    int typeT = 0, destination = 0;
    int fadeLength = 1, fadeRemaining = 0;
};

} // namespace tr
