#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>

#include "LookAndFeel.h"
#include "../Parameters.h"

// Intuitive view of the squash transfer function. y(x) crossfades the unity
// diagonal with the shaped curve: y = (1-w')*x + w'*curve(driveGain*x, t, shape),
// where w' = min(grDb / kSquashFadeDb, 1) and
// curve(v) = (1-shape)*t*tanh(v/t) + shape*clamp(v, -t, t).
// Meter values are copied from the atomics in update() (editor timer) and all
// paths are prebuilt there, so paint() performs no allocations.
// Header-only on purpose: the plugin's CMake target lists sources explicitly
// and this GUI revision must not require CMake changes.
class TransferView : public juce::Component
{
public:
    explicit TransferView (tr::SquashMeters& metersRef) : meters (metersRef)
    {
        setOpaque (true);
        setInterceptsMouseClicks (false, false);
    }

    void update (bool enabled)
    {
        const float newGr      = enabled ? juce::jmax (0.0f, meters.grDb.load (std::memory_order_relaxed)) : 0.0f;
        const float newCeiling = juce::jmax (0.05f, meters.t.load (std::memory_order_relaxed));
        const float newShape   = juce::jlimit (0.0f, 1.0f, meters.shape.load (std::memory_order_relaxed));
        const float newDrive   = juce::jmax (0.0f, meters.driveGain.load (std::memory_order_relaxed));

        // Idle squash: values frozen -> keep the cached paths, skip the repaint.
        if (enabled == active && newGr == grDb && newCeiling == ceiling && newShape == shape && newDrive == driveGain)
            return;

        active    = enabled;
        grDb      = newGr;
        ceiling   = newCeiling;
        shape     = newShape;
        driveGain = newDrive;
        rebuildPaths();
        repaint();
    }

    void resized() override
    {
        plotRect = getLocalBounds().toFloat().reduced (1.0f);
        rebuildPaths();
    }

    void paint (juce::Graphics& g) override
    {
        const auto& pal = trgui::pal (*this);
        g.fillAll (juce::Colour (pal.plotBg));
        if (plotRect.isEmpty())
            return;

        // centre axes
        g.setColour (juce::Colour (pal.frame));
        g.fillRect (plotRect.getCentreX() - 0.5f, plotRect.getY(), 1.0f, plotRect.getHeight());
        g.fillRect (plotRect.getX(), plotRect.getCentreY() - 0.5f, plotRect.getWidth(), 1.0f);
        g.drawRect (getLocalBounds(), 1);

        g.setColour (juce::Colour (pal.faint));      // unity diagonal (dashed)
        g.strokePath (unityPath, juce::PathStrokeType (1.0f));

        if (active && grDb > 0.05f)
        {
            g.setColour (juce::Colour (pal.red).withAlpha (0.50f));
            g.strokePath (ceilingPath, juce::PathStrokeType (1.0f));
            g.setColour (juce::Colour (pal.accent));
            g.strokePath (curvePath, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved,
                                                           juce::PathStrokeType::rounded));
        }
    }

private:
    static float curve (float v, float t, float shapeAmt) noexcept
    {
        const float soft = t * std::tanh (v / t);
        const float hard = juce::jlimit (-t, t, v);
        return (1.0f - shapeAmt) * soft + shapeAmt * hard;
    }

    float xFor (float x) const noexcept
    {
        return plotRect.getX() + (x + 1.0f) * 0.5f * plotRect.getWidth();
    }

    float yFor (float y) const noexcept
    {
        return plotRect.getY()
             + (1.0f - juce::jlimit (-yMax, yMax, y) / yMax) * 0.5f * plotRect.getHeight();
    }

    void rebuildPaths()
    {
        curvePath.clear();
        unityPath.clear();
        ceilingPath.clear();
        if (plotRect.isEmpty())
            return;

        // Dashed lines are prebuilt from short segments (createDashedPath would
        // allocate on every paint).
        auto addDashedLine = [this] (juce::Path& path, float x0, float y0, float x1, float y1)
        {
            constexpr float dashStep = 0.16f;   // in curve-space units
            constexpr float dashLen  = 0.09f;
            for (float v = 0.0f; v < 1.0f; v += dashStep)
            {
                const float v1 = juce::jmin (v + dashLen, 1.0f);
                path.startNewSubPath (xFor (x0 + (x1 - x0) * v),  yFor (y0 + (y1 - y0) * v));
                path.lineTo      (xFor (x0 + (x1 - x0) * v1), yFor (y0 + (y1 - y0) * v1));
            }
        };

        addDashedLine (unityPath, -1.0f, -1.0f, 1.0f, 1.0f);
        addDashedLine (ceilingPath, -1.0f,  ceiling, 1.0f,  ceiling);
        addDashedLine (ceilingPath, -1.0f, -ceiling, 1.0f, -ceiling);

        const float wet = juce::jlimit (0.0f, 1.0f, grDb / tr::kSquashFadeDb);
        constexpr int numPoints = 128;
        for (int i = 0; i <= numPoints; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / (float) numPoints;
            const float y = (1.0f - wet) * x + wet * curve (driveGain * x, ceiling, shape);
            if (i == 0)
                curvePath.startNewSubPath (xFor (x), yFor (y));
            else
                curvePath.lineTo (xFor (x), yFor (y));
        }
    }

    tr::SquashMeters& meters;
    bool active = false;
    float grDb = 0.0f, ceiling = 1.0f, shape = 0.3f, driveGain = 1.0f;
    juce::Rectangle<float> plotRect;
    juce::Path curvePath, unityPath, ceilingPath;

    static constexpr float yMax = 1.2f;   // display range of the y axis

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransferView)
};
