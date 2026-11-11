#include "LevelMeter.h"

#include "LookAndFeel.h"

#include <cmath>

namespace
{
    // Hard zone colours (no gradient): green < -6 dBFS, yellow -6..-3, red > -3.
    constexpr juce::uint32 zoneGreen  = 0xff7bc47f;
    constexpr juce::uint32 zoneYellow = 0xffe8c33d;
    constexpr juce::uint32 zoneRed    = 0xffe05656;
}

//==============================================================================
LevelMeter::LevelMeter (tr::LevelMeterSource& source)
    : sourceRef (source)
{
    setOpaque (true);
}

float LevelMeter::toDb (float v) noexcept
{
    return juce::jlimit (meterMinDb, 0.0f, 20.0f * std::log10 (juce::jmax (v, 1.0e-6f)));
}

void LevelMeter::update()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const double dt = lastUpdateTime == 0.0 ? 0.033
                                            : juce::jlimit (0.001, 0.5, (now - lastUpdateTime) / 1000.0);
    lastUpdateTime = now;

    const float targets[2][2] =
    {
        { sourceRef.getRmsL(), sourceRef.getPeakL() },
        { sourceRef.getRmsR(), sourceRef.getPeakR() }
    };

    for (int ch = 0; ch < 2; ++ch)
    {
        auto& st = channels[ch];

        const float rmsTargetDb = toDb (targets[ch][0]);
        const float tau = rmsTargetDb > st.rmsDb ? rmsAttackTau : rmsReleaseTau;
        st.rmsDb += (rmsTargetDb - st.rmsDb) * (1.0f - std::exp (-(float) dt / tau));

        const float peakTargetDb = toDb (targets[ch][1]);
        if (peakTargetDb >= st.peakDb)
        {
            st.peakDb = peakTargetDb;
            st.peakHoldUntil = now + peakHoldSec * 1000.0;   // hold constants are seconds, now is ms
        }
        else if (now > st.peakHoldUntil)
        {
            st.peakDb = juce::jmax (peakTargetDb, st.peakDb - peakFallDbPerSec * (float) dt);
        }

        if (targets[ch][1] >= 1.0f)
            clipUntil[ch] = now + clipHoldSec * 1000.0;
    }

    // Repaint only when a level rounded to 0.1 dB moved or a clip LED state
    // flipped - at rest (and during static audio) paint() is skipped.
    const int r0 = (int) std::round (channels[0].rmsDb * 10.0f);
    const int r1 = (int) std::round (channels[1].rmsDb * 10.0f);
    const int p0 = (int) std::round (channels[0].peakDb * 10.0f);
    const int p1 = (int) std::round (channels[1].peakDb * 10.0f);
    const bool clip0 = now < clipUntil[0];
    const bool clip1 = now < clipUntil[1];

    if (r0 == lastRepaint[0] && r1 == lastRepaint[1]
        && p0 == lastRepaint[2] && p1 == lastRepaint[3]
        && clip0 == lastClipLit[0] && clip1 == lastClipLit[1])
        return;

    lastRepaint[0] = r0;  lastRepaint[1] = r1;
    lastRepaint[2] = p0;  lastRepaint[3] = p1;
    lastClipLit[0] = clip0;
    lastClipLit[1] = clip1;
    repaint();
}

void LevelMeter::paint (juce::Graphics& g)
{
    const auto& pal = trgui::pal (*this);
    g.fillAll (juce::Colour (pal.plotBg));
    g.setColour (juce::Colour (pal.frame));
    g.drawRect (getLocalBounds(), 1);

    const auto r = getLocalBounds().toFloat().reduced (4.0f);
    const float ledZone = 7.0f;
    const float colW = juce::jmin (12.0f, (r.getWidth() - 4.0f) * 0.5f);
    const float gap = 4.0f;
    float x = r.getX() + juce::jmax (0.0f, (r.getWidth() - (colW * 2.0f + gap)) * 0.5f);
    const auto colTop = r.getY() + ledZone;
    const auto colRect = juce::Rectangle<float> (x, colTop, colW, r.getBottom() - colTop);

    const double now = juce::Time::getMillisecondCounterHiRes();

    for (int ch = 0; ch < 2; ++ch)
    {
        auto col = colRect.translated ((float) ch * (colW + gap), 0.0f);

        g.setColour (juce::Colour (pal.inset));
        g.fillRect (col);

        // Lit part of the column, clipped to the current RMS level.
        const auto rmsRect = col.withTop (juce::jlimit (col.getY(), col.getBottom(),
                                                        yForDb (channels[ch].rmsDb, col)));
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (rmsRect.toNearestIntEdges());

            const float yYellow = yForDb (yellowFromDb, col);   // green/yellow boundary
            const float yRed    = yForDb (redFromDb, col);      // yellow/red boundary

            g.setColour (juce::Colour (zoneGreen));   // below -6 dBFS
            g.fillRect (col);
            g.setColour (juce::Colour (zoneYellow));  // -6..-3 dBFS band
            g.fillRect (col.getX(), yRed, colW, yYellow - yRed);
            g.setColour (juce::Colour (zoneRed));     // above -3 dBFS
            g.fillRect (col.getX(), col.getY(), colW, yRed - col.getY());
        }

        const float yPeak = yForDb (channels[ch].peakDb, col);
        g.setColour (juce::Colour (pal.text));
        g.fillRect (col.getX(), yPeak - 1.0f, colW, 2.0f);

        const bool clipLit = now < clipUntil[ch];
        g.setColour (clipLit ? juce::Colour (pal.red) : juce::Colour (pal.red).withAlpha (0.30f));
        g.fillEllipse (col.getCentreX() - 2.5f, r.getY() + 0.5f, 5.0f, 5.0f);
    }
}

float LevelMeter::yForDb (float db, const juce::Rectangle<float>& col) const noexcept
{
    // 0 dB at the top, -60 dB at the bottom (linear in dB = log in amplitude).
    return col.getY() + col.getHeight() * (juce::jlimit (meterMinDb, 0.0f, db) / meterMinDb);
}
