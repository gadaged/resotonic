#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstring>

#include "LookAndFeel.h"
#include "../Parameters.h"

// Mini oscilloscope for the bitcrush stage: draws the latest CrushScopeFrame
// as two zero-order-hold (stepped) traces - the raw input in a dim grey and
// the crushed signal in the accent colour, so the sample & hold staircase of
// the crusher stays visible. update() (editor timer) copies the triple-
// buffered frame and rebuilds the paths only when it changed; paint() performs
// no allocations. Header-only on purpose: the CMake target lists sources
// explicitly and this must not require CMake changes.
class CrushScopeView : public juce::Component,
                       public juce::SettableTooltipClient
{
public:
    explicit CrushScopeView (tr::CrushScopePublisher& pub) : publisher (pub)
    {
        setOpaque (true);
        // v0.20: intercepts on - the component carries a tooltip, and with
        // mouse interception off JUCE's hit test never reaches it
        setInterceptsMouseClicks (true, false);
    }

    void update()
    {
        tr::CrushScopeFrame f;
        if (! publisher.read (f))
            return;   // the audio thread has not published anything yet
        if (std::memcmp (&f, &frame, sizeof (tr::CrushScopeFrame)) == 0)
            return;   // same frame as drawn -> keep the cached paths

        frame = f;
        hasFrame = true;
        // v0.11: the audio thread publishes a frame every block (~every 10 ms),
        // so redrawing each editor tick made the trace race past the eye. Keep
        // the latest frame but rebuild only every 3rd tick (~10 fps at the
        // 30 Hz editor timer) - slow enough to follow.
        if (++redrawTick % 3 != 0)
            return;
        rebuildPaths();
        repaint();
    }

    void resized() override
    {
        rebuildPaths();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& pal = trgui::pal (*this);
        g.fillAll (juce::Colour (pal.plotBg));
        g.setColour (juce::Colour (pal.frame));
        g.drawRect (getLocalBounds(), 1);

        if (plotRect.isEmpty() || ! hasFrame)
            return;

        g.setColour (juce::Colour (pal.faint).withAlpha (0.5f));   // 0 line
        g.fillRect (plotRect.getX(), plotRect.getCentreY() - 0.5f,
                    plotRect.getWidth(), 1.0f);

        g.setColour (juce::Colour (pal.muted).withAlpha (0.55f));  // raw input
        g.strokePath (inputPath, juce::PathStrokeType (1.0f));

        g.setColour (juce::Colour (pal.accent));                   // crushed
        g.strokePath (crushedPath, juce::PathStrokeType (1.5f));
    }

private:
    void rebuildPaths()
    {
        inputPath.clear();
        crushedPath.clear();
        plotRect = getLocalBounds().toFloat().reduced (3.0f);
        if (plotRect.isEmpty() || ! hasFrame)
            return;
        buildSteps (inputPath, frame.input);
        buildSteps (crushedPath, frame.crushed);
    }

    // Zero-order hold: one horizontal step per sample plus the vertical
    // transition to the next - the staircase IS the visual point here.
    void buildSteps (juce::Path& path, const float* samples) const
    {
        constexpr int numSamples = (int) (sizeof (tr::CrushScopeFrame::input) / sizeof (float));
        const float dx = plotRect.getWidth() / (float) numSamples;
        const float midY = plotRect.getCentreY();
        const float amp = plotRect.getHeight() * 0.45f;

        float y = midY - juce::jlimit (-1.2f, 1.2f, samples[0]) * amp;
        path.startNewSubPath (plotRect.getX(), y);
        for (int i = 1; i < numSamples; ++i)
        {
            const float x = plotRect.getX() + dx * (float) i;
            const float ny = midY - juce::jlimit (-1.2f, 1.2f, samples[i]) * amp;
            path.lineTo (x, y);    // hold the previous sample
            path.lineTo (x, ny);   // then step to the new one
            y = ny;
        }
    }

    tr::CrushScopePublisher& publisher;
    tr::CrushScopeFrame frame {};
    juce::Rectangle<float> plotRect;
    juce::Path inputPath, crushedPath;
    bool hasFrame = false;
    int  redrawTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CrushScopeView)
};
