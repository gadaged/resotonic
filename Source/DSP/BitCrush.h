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
    void setParams (float bits, float rateHz, float mix, bool difference = false);

    static float tuneRateToRoot (float rateHz, float rootHz, double sampleRate) noexcept;

private:
    struct HoldClock
    {
        float capture (float input, float increment) noexcept;
        void reset (float input = 0.0f) noexcept { phase = 0.0f; held = input; }

        float phase = 0.0f, held = 0.0f;
    };

    static constexpr float kMixGate = 0.0005f;   // below this the crossfade is inaudible
    static constexpr float kMinRateHz = 500.0f;
    static constexpr float kMaxRateHz = 48000.0f;

    double fs = 48000.0;
    float  aSm = 0.0f;                           // 20 ms one-pole (kSmoothingTauSec)

    // raw targets / smoothed state
    float bitsT = 16.0f, rateT = 48000.0f, mixT = 0.0f;
    float bitsSm = 16.0f, rateSm = 48000.0f, mixSm = 0.0f;

    float differenceT = 0.0f, differenceSm = 0.0f;
    HoldClock classic[2], lower[2], upper[2];
};

} // namespace tr
