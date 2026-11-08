#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>

// ToggleButton drawn as an LED capsule by TonalLookAndFeel (property "trLed"
// or "trPixelSwitch"). Owns the slide animation so the LookAndFeel stays
// stateless: the runner position/colour follow `anim` (0 = off, 1 = on),
// approached exponentially at 60 fps (~135 ms per full swing). setToggleState()
// always repaints, so paintButton() is a reliable state-change hook; the timer
// runs only while the pill is actually moving. Header-only: the CMake target
// lists sources explicitly and this must not require CMake changes.
class LedPill : public juce::ToggleButton, private juce::Timer
{
public:
    LedPill() = default;
    explicit LedPill (const juce::String& buttonText) : juce::ToggleButton (buttonText) {}
    ~LedPill() override { stopTimer(); }

    float getAnim() const noexcept { return anim; }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        syncTarget();
        getLookAndFeel().drawToggleButton (g, *this, over, down);
    }

private:
    void timerCallback() override
    {
        const float target = getToggleState() ? 1.0f : 0.0f;
        anim += (target - anim) * stepFactor;
        if (std::abs (target - anim) < snapEpsilon)
        {
            anim = target;
            stopTimer();
        }
        repaint();
    }

    // Start/stop the timer so the drawn frame matches the toggle state; the
    // first paint snaps instead of sliding (editor may open with the toggle on).
    void syncTarget()
    {
        const float target = getToggleState() ? 1.0f : 0.0f;
        if (firstPaint)
        {
            firstPaint = false;
            anim = target;
            return;
        }
        if (std::abs (target - anim) < snapEpsilon)
        {
            anim = target;
            stopTimer();
            return;
        }
        if (! isTimerRunning())
            startTimerHz (60);
    }

    static constexpr float stepFactor = 0.45f;  // per 60 fps tick
    static constexpr float snapEpsilon = 0.01f;
    float anim = 0.0f;
    bool firstPaint = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LedPill)
};
