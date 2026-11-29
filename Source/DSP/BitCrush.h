#pragma once

#include "../Parameters.h"

namespace tr
{

//==============================================================================
// Zero-order-hold bit crusher: sample & hold rate reduction plus symmetric
// quantisation, crossfaded against the dry signal. Skips all per-sample work
// when the mix is fully closed or when the settings are mathematically
// transparent (>= 15 bits at ~ the native sample rate).
class BitCrushEngine
{
public:
    void prepare (double sampleRate, int maxBlockSize);

    void process (juce::AudioBuffer<float>& buffer);

    bool isIdle() const noexcept { return mixT == 0.0f && mixSm == 0.0f; }

    // bits 1..16 (16 = no quantisation), rateHz 500..48000, mix 0..1
    void setParams (float bits, float rateHz, float mix);

private:
    static constexpr float kMixGate = 0.0005f;   // below this the crossfade is inaudible

    double fs = 48000.0;
    float  aSm = 0.0f;                           // 20 ms one-pole (kSmoothingTauSec)

    // raw targets / smoothed state
    float bitsT = 16.0f, rateT = 48000.0f, mixT = 0.0f;
    float bitsSm = 16.0f, rateSm = 48000.0f, mixSm = 0.0f;

    float held[2]      = {};   // last captured sample per channel (zero-order hold)
    float holdPhase[2] = {};   // fractional hold phase, wraps at 1.0
};

} // namespace tr
