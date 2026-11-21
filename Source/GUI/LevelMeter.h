#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "../Parameters.h"

// Stereo vertical level meter with hard colour zones: green below -6 dBFS,
// yellow -6..-3 dBFS ("light crush"), red above -3 dBFS ("audible crush").
// The editor drives it via update() (~30 Hz); smoothing, peak-hold and
// clip-hold state are kept here.
class LevelMeter : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    explicit LevelMeter (tr::LevelMeterSource& source);

    void update();
    void paint (juce::Graphics&) override;

private:
    static constexpr float meterMinDb      = -60.0f;
    static constexpr float rmsAttackTau    = 0.05f;   // seconds, rising
    static constexpr float rmsReleaseTau   = 0.40f;   // seconds, falling
    static constexpr double peakHoldSec    = 0.4;     // hold before the peak line falls
    static constexpr float peakFallDbPerSec = 60.0f / 1.5f;  // full scale in ~1.5 s
    static constexpr double clipHoldSec    = 1.5;
    static constexpr float yellowFromDb    = -6.0f;   // green/yellow zone boundary
    static constexpr float redFromDb       = -3.0f;   // yellow/red zone boundary

    static float toDb (float v) noexcept;
    float yForDb (float db, const juce::Rectangle<float>& col) const noexcept;

    struct ChannelState
    {
        float rmsDb = meterMinDb;
        float peakDb = meterMinDb;
        double peakHoldUntil = 0.0;
    };

    tr::LevelMeterSource& sourceRef;
    ChannelState channels[2];
    double clipUntil[2] = { 0.0, 0.0 };
    double lastUpdateTime = 0.0;
    // Last state the repaint was issued for (0.1 dB resolution); initialised
    // so the first update() always repaints.
    int lastRepaint[4] = { -32768, -32768, -32768, -32768 };
    bool lastClipLit[2] = { true, true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelMeter)
};
