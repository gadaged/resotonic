// Temporary validation probe (task 4): Note-mode fallback scenarios, new Squash.cpp.
#include <cmath>
#include <cstdio>
#include <vector>

#include "../Source/DSP/Squash.h"

using namespace tr;

namespace
{
constexpr double kFs   = 48000.0;
constexpr int    kBlock = 512;

std::vector<float> makeBursts (double peak, double padLevel, double tauMs)
{
    const int n = 96000;
    std::vector<float> x ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double t  = (double) i / kFs;
        const double tb = std::fmod (t, 0.25);
        const double burst = tb < 0.002 ? (tb / 0.002) : std::exp (-((tb - 0.002) / (tauMs / 1000.0)));
        const double amp = padLevel + (peak - padLevel) * burst;
        x[(size_t) i] = (float) (amp * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t));
    }
    return x;
}

bool run (const std::vector<float>& input, const char* label, int expect)
{
    SquashEngine squash;
    squash.prepare (kFs, kBlock);
    squash.setParams (6.0f, 18.0f, 1.0f, 0.0f, 0.0f, 2, 8, 10.0f, 150.0f, true);
    juce::AudioBuffer<float> buf (1, kBlock);
    bool armed = true;
    int count = 0;
    std::vector<double> times;
    const int n = (int) input.size();
    for (int start = 0; start < n; start += kBlock)
    {
        const int chunk = juce::jmin (kBlock, n - start);
        buf.copyFrom (0, 0, input.data() + start, chunk);
        squash.process (buf, false, false, 120.0, 0.0, false);
        const float env = squash.env.load (std::memory_order_relaxed);
        if (armed && env > 0.6f) { ++count; times.push_back ((double) start / kFs * 1000.0); armed = false; }
        else if (! armed && env < 0.3f) armed = true;
    }
    std::printf ("%s: retrigs=%d (%s) at", label, count, count == expect ? "OK" : "BAD");
    for (double ms : times) std::printf (" %.0f", ms);
    std::printf ("\n");
    return count == expect;
}
}

int main()
{
    bool ok = true;
    ok = run (makeBursts (0.5, 0.0, 50.0),  "bursts to silence (250 ms, tau 50)  ", 8) && ok;
    ok = run (makeBursts (0.5, 0.0, 120.0), "bursts overlapping (250 ms, tau 120)", 8) && ok;
    ok = run (makeBursts (0.5, 0.28, 50.0), "bursts over pad 0.28 (+5 dB)        ", 8) && ok;
    ok = run (makeBursts (0.5, 0.35, 50.0), "bursts over pad 0.35 (+3 dB)        ", 8) && ok;

    const int n = 96000;
    std::vector<float> steady ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
        steady[(size_t) i] = (float) (0.5 * std::sin (
            juce::MathConstants<double>::twoPi * 220.0 * (double) i / kFs));
    ok = run (steady, "steady tone                         ", 1) && ok;
    return ok ? 0 : 1;
}
