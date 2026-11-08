#pragma once

#include <cmath>

#include <juce_audio_processors/juce_audio_processors.h>

#include "../Parameters.h"

namespace tr
{

//==============================================================================
// Allocation-free peaking biquad (RBJ cookbook formulas, normalized).
// Coefficients are refreshed at block rate; gain changes are smoothed there,
// so no per-sample control smoothing is needed.
struct Biquad
{
    // Raw RBJ coefficient set, so callers can derive a filter once and apply
    // it to several state instances (e.g. both channels of a band).
    struct Coeffs { float b0, b1, b2, a1, a2; };

    void reset() noexcept          { x1 = x2 = y1 = y2 = 0.0f; }
    void setPassthrough() noexcept { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; }
    void setCoefficients (const Coeffs& c) noexcept
    {
        b0 = c.b0; b1 = c.b1; b2 = c.b2; a1 = c.a1; a2 = c.a2;
    }

    // state warm-up for chain re-entry: seed the memory as if the signal
    // (s1 = sample t-1, s2 = sample t-2) had just passed through as passthrough,
    // where the passthrough output equals its input
    void seedPassthroughHistory (float s1, float s2) noexcept
    {
        x1 = s1; x2 = s2; y1 = s1; y2 = s2;
    }
    float lastOut1() const noexcept { return y1; }   // output at t-1
    float lastOut2() const noexcept { return y2; }   // output at t-2

    inline float process (float x) noexcept
    {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x;
        y2 = y1; y1 = y;
        return y;
    }

    void setPeaking (float sampleRate, float f0, float q, float gainDb) noexcept
    {
        // magnitude check: negative peaking gains (notches) must still build
        // a filter, not collapse to passthrough
        if (std::abs (gainDb) < kGateEpsDb)
        {
            setPassthrough();
            return;
        }

        Coeffs c;
        computePeaking (sampleRate, f0, q, gainDb, c);
        setCoefficients (c);
    }

    // RBJ peaking coefficients (identical expression order as before, keep it
    // so coefficient values stay bit-exact across refactors)
    static void computePeaking (float sampleRate, float f0, float q, float gainDb,
                                Coeffs& c) noexcept
    {
        const float a  = std::pow (10.0f, gainDb * 0.025f);
        const float w0 = juce::MathConstants<float>::twoPi
                       * juce::jlimit (15.0f, sampleRate * kFreqClamp, f0) / sampleRate;
        const float cw    = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);

        const float invA0 = 1.0f / (1.0f + alpha / a);
        c.b0 = (1.0f + alpha * a) * invA0;
        c.b1 = (-2.0f * cw) * invA0;
        c.b2 = (1.0f - alpha * a) * invA0;
        c.a1 = (-2.0f * cw) * invA0;
        c.a2 = (1.0f - alpha / a) * invA0;
    }

private:
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
};

} // namespace tr
