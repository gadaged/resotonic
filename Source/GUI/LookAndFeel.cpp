#include "LookAndFeel.h"

#include "LedPill.h"

#include <cmath>
#include <cstdint>

namespace
{
    //==========================================================================
    // Built-in 5x7 bitmap font: one byte per row, bit 4 = leftmost column.
    // Glyph order must match kGlyphIndex below.
    constexpr uint8_t kPixelGlyphs[][7] =
    {
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, // space
        { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, // A
        { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, // B
        { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, // C
        { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, // D
        { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, // E
        { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, // F
        { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, // G
        { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, // H
        { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, // I
        { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C }, // J
        { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, // K
        { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, // L
        { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, // M
        { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, // N
        { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, // O
        { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, // P
        { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, // Q
        { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, // R
        { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E }, // S
        { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, // T
        { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, // U
        { 0x11, 0x11, 0x11, 0x11, 0x0A, 0x0A, 0x04 }, // V
        { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A }, // W
        { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, // X
        { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, // Y
        { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, // Z
        { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, // 0
        { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, // 1
        { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F }, // 2
        { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E }, // 3
        { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, // 4
        { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, // 5
        { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, // 6
        { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, // 7
        { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, // 8
        { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, // 9
        { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 }, // /
        { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, // %
        { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A }, // #
        { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C }, // .
        { 0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00 }, // -
        { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, // +
        { 0x04, 0x08, 0x10, 0x10, 0x10, 0x08, 0x04 }, // (
        { 0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x04 }, // )
        { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E }, // [
        { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E }, // ]
        { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 }, // <
        { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 }, // >
        { 0x08, 0x08, 0x0E, 0x0A, 0x0A, 0x0A, 0x0C }, // b (flat sign: stem right, bowl left)
    };

    constexpr const char* kGlyphIndex = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/%#.-+()[]<>b";
    static_assert (sizeof (kPixelGlyphs) / sizeof (kPixelGlyphs[0]) == 50,
                   "pixel glyph table out of sync with kGlyphIndex");

    const uint8_t* glyphForChar (juce::juce_wchar ch) noexcept
    {
        // the flat sign is a lowercase 'b' and must not be uppercased (there is
        // no musical flat glyph; 'b' is the standard text rendering)
        if (ch == (juce::juce_wchar) 'b')
            return kPixelGlyphs[50 - 1];
        ch = juce::CharacterFunctions::toUpperCase (ch);
        for (int i = 0; kGlyphIndex[i] != '\0'; ++i)
            if (ch == (juce::juce_wchar) kGlyphIndex[i])
                return kPixelGlyphs[i];
        return kPixelGlyphs[0];   // unknown characters render as blank space
    }

    //==========================================================================
    // Compact LED capsule (~34x14) with an animated round runner. `t` is the
    // animated position, 0 = off (runner left, greys) to 1 = on (runner right,
    // accent border + glow + accent runner); in between the colours lerp.
    // All greys come from the palette so both themes read. No allocations.
    void drawLedPill (juce::Graphics& g, const trgui::Palette& pal,
                      juce::Rectangle<float> pill, float t, float dim)
    {
        const float corner  = pill.getHeight() * 0.5f;
        const float runSize = pill.getHeight() - 6.0f;
        const float runX    = juce::jmap (juce::jlimit (0.0f, 1.0f, t),
                                          pill.getX() + 3.0f, pill.getRight() - runSize - 3.0f);

        if (t > 0.01f)
        {
            g.setColour (juce::Colour (pal.accent).withAlpha (0.30f * t * dim));   // glow
            g.drawRoundedRectangle (pill.expanded (1.5f), corner + 1.5f, 1.5f);
        }

        g.setColour (juce::Colour (pal.frame).withMultipliedAlpha (dim));
        g.fillRoundedRectangle (pill, corner);

        // Border derived toward the text colour: darkens on the light theme,
        // brightens on the dark one, and flips to the accent while lit.
        const auto border = juce::Colour (pal.frame).interpolatedWith (juce::Colour (pal.text), 0.15f);
        g.setColour (border.interpolatedWith (juce::Colour (pal.accent), t).withMultipliedAlpha (dim));
        g.drawRoundedRectangle (pill.reduced (0.5f), corner, 1.0f);

        g.setColour (juce::Colour (pal.faint).interpolatedWith (juce::Colour (pal.accent),
                                                                t).withMultipliedAlpha (dim));
        g.fillEllipse (runX, pill.getY() + 3.0f, runSize, runSize);
    }
}

//==============================================================================
TonalLookAndFeel::TonalLookAndFeel()
{
    applyUiTheme (false, 0);
}

void TonalLookAndFeel::applyUiTheme (bool lightTheme, int newAccentIndex)
{
    isLight = lightTheme;
    accentIndex = juce::jlimit (0, trgui::kNumAccents - 1, newAccentIndex);
    pal = isLight ? trgui::kLightPalette : trgui::kDarkPalette;
    pal.accent = isLight ? trgui::kAccents[accentIndex].onLight
                         : trgui::kAccents[accentIndex].onDark;
    pixelTextCache.clear();   // the cached lettering carries the old colours
    applyColours();
}

void TonalLookAndFeel::applyColours()
{
    setColour (juce::Slider::backgroundColourId,            juce::Colour (pal.inset));
    setColour (juce::Slider::thumbColourId,                 juce::Colour (pal.accent));
    setColour (juce::Slider::trackColourId,                 juce::Colour (pal.faint).withAlpha (0.55f));
    setColour (juce::Slider::rotarySliderFillColourId,      juce::Colour (pal.accent));
    setColour (juce::Slider::rotarySliderOutlineColourId,   juce::Colour (pal.inset));
    setColour (juce::Slider::textBoxTextColourId,           juce::Colour (pal.value));
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (pal.panel));
    setColour (juce::Slider::textBoxOutlineColourId,    juce::Colour (0x00000000));
    setColour (juce::Slider::textBoxHighlightColourId,  juce::Colour (pal.accent).withAlpha (0.35f));

    setColour (juce::Label::textColourId,       juce::Colour (pal.muted));
    setColour (juce::Label::outlineColourId,    juce::Colour (0x00000000));
    setColour (juce::Label::backgroundColourId, juce::Colour (0x00000000));

    setColour (juce::ComboBox::backgroundColourId, juce::Colour (pal.inset));
    setColour (juce::ComboBox::textColourId,       juce::Colour (pal.text));
    setColour (juce::ComboBox::arrowColourId,      juce::Colour (pal.accent));
    setColour (juce::ComboBox::buttonColourId,     juce::Colour (pal.inset));
    setColour (juce::ComboBox::outlineColourId,    juce::Colour (pal.frame));

    setColour (juce::PopupMenu::backgroundColourId,            juce::Colour (pal.inset));
    setColour (juce::PopupMenu::textColourId,                  juce::Colour (pal.text));
    setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (pal.frame).brighter (0.15f));
    setColour (juce::PopupMenu::highlightedTextColourId,       juce::Colour (pal.accent));
    setColour (juce::PopupMenu::headerTextColourId,            juce::Colour (pal.muted));

    setColour (juce::ToggleButton::textColourId,        juce::Colour (pal.muted));
    setColour (juce::ToggleButton::tickColourId,        juce::Colour (pal.accent));
    setColour (juce::ToggleButton::tickDisabledColourId, juce::Colour (pal.faint));
}

//==============================================================================
void TonalLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                         float sliderPos, float, float, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height);
    const auto centre = bounds.getCentre();
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 2.5f;
    const float dim = slider.isEnabled() ? 1.0f : 0.4f;

    // Fixed sweep shared with Knob::setRotaryParameters (trgui::kKnob*). The
    // slider's own angle parameters are deliberately ignored so the value arc
    // and the pointer can never use different conventions.
    const float angle = trgui::kKnobStart + sliderPos * trgui::kKnobRange;

    if (static_cast<int> (slider.getProperties().getWithDefault ("trPixelKnob", 0)) != 0)
    {
        // Bitcrush section knob: arc drawn as 32 discrete segments, square pointer.
        constexpr int numSteps = 32;
        const float stepAngle = trgui::kKnobRange / (float) numSteps;
        const int litSteps = juce::roundToInt (sliderPos * (float) numSteps);

        for (int i = 0; i < numSteps; ++i)
        {
            const float a0 = trgui::kKnobStart + (float) i * stepAngle;
            juce::Path segment;
            segment.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                                   a0 + 0.02f, a0 + stepAngle - 0.02f, true);
            g.setColour ((i < litSteps ? juce::Colour (pal.accent)
                                       : juce::Colour (pal.inset)).withMultipliedAlpha (dim));
            g.strokePath (segment, juce::PathStrokeType (3.0f));
        }

        // Arc angles are measured from 12 o'clock clockwise (JUCE arc convention),
        // so the pointer direction is (sin, -cos), matching addCentredArc.
        const float dirX = std::sin (angle);
        const float dirY = -std::cos (angle);
        juce::Path pointer;
        pointer.startNewSubPath (centre.x + dirX * (radius * 0.55f), centre.y + dirY * (radius * 0.55f));
        pointer.lineTo (centre.x + dirX * (radius - 2.0f), centre.y + dirY * (radius - 2.0f));
        g.setColour (juce::Colour (pal.text).withMultipliedAlpha (dim));
        g.strokePath (pointer, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::butt));
        return;
    }

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, trgui::kKnobStart, trgui::kKnobEnd, true);
    g.setColour (juce::Colour (pal.inset).withMultipliedAlpha (dim));
    g.strokePath (track, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (sliderPos > 0.0001f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, trgui::kKnobStart, angle, true);
        g.setColour (juce::Colour (pal.accent).withMultipliedAlpha (dim));
        g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // Arc angles are measured from 12 o'clock clockwise (JUCE arc convention),
    // so the pointer direction is (sin, -cos), matching addCentredArc.
    const float dirX = std::sin (angle);
    const float dirY = -std::cos (angle);
    juce::Path pointer;
    pointer.startNewSubPath (centre.x + dirX * (radius * 0.35f), centre.y + dirY * (radius * 0.35f));
    pointer.lineTo (centre.x + dirX * (radius - 2.0f), centre.y + dirY * (radius - 2.0f));
    g.setColour (juce::Colour (pal.text).withMultipliedAlpha (dim));
    g.strokePath (pointer, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

//==============================================================================
// Pixel font: text is rendered as filled squares, one fillRect per pixel run.
//==============================================================================
juce::HashMap<juce::String, juce::Image> TonalLookAndFeel::pixelTextCache;

float TonalLookAndFeel::pixelTextWidth (const char* text, float pixelSize) noexcept
{
    // 5 columns + 1 column gap per glyph, trailing gap removed.
    int length = 0;
    while (text[length] != '\0')
        ++length;
    return juce::jmax (0.0f, ((float) length * 6.0f - 1.0f) * pixelSize);
}

// One glyph as pixel-run rectangles appended to a SHARED path: the whole text
// run fills as a single shape, so at fractional canvas scales the adjacent
// cells can never split into dotted squares with seams between. x is the
// glyph's left edge. (Public: the logo image renderer in PluginEditor uses it.)
void TonalLookAndFeel::addPixelGlyph (juce::Path& path, juce::juce_wchar ch, float x, float y,
                                      float pixelSize)
{
    const auto* rows = glyphForChar (ch);
    for (int row = 0; row < 7; ++row)
    {
        int col = 0;
        while (col < 5)
        {
            if ((rows[row] >> (4 - col)) & 1)
            {
                int runEnd = col;
                while (runEnd < 5 && ((rows[row] >> (4 - runEnd)) & 1) != 0)
                    ++runEnd;
                path.addRectangle (juce::Rectangle<float> (
                    x + (float) col * pixelSize, y + (float) row * pixelSize,
                    (float) (runEnd - col) * pixelSize, pixelSize));
                col = runEnd;
            }
            else
            {
                ++col;
            }
        }
    }
}

// Uniform design->device scale at the component's position (the editor canvas
// scales uniformly) - used to quantize the pixel lettering.
float TonalLookAndFeel::deviceScaleOf (const juce::Component& origin)
{
    const auto g0 = origin.localPointToGlobal (juce::Point<float> (0.0f, 0.0f));
    const auto g1 = origin.localPointToGlobal (juce::Point<float> (8.0f, 8.0f));
    const float sx = g1.x - g0.x;
    const float sy = g1.y - g0.y;
    return (sx > 0.0f && sy > 0.0f) ? 0.5f * (sx + sy) : 1.0f;
}

float TonalLookAndFeel::pixelTextWidth (const juce::String& text, float pixelSize) noexcept
{
    return juce::jmax (0.0f, ((float) text.length() * 6.0f - 1.0f) * pixelSize);
}

void TonalLookAndFeel::drawPixelText (juce::Graphics& g, const char* text, float x, float y,
                                      float pixelSize, juce::Colour colour)
{
    g.setColour (colour);
    float glyphX = x;
    juce::Path p;
    for (int i = 0; text[i] != '\0'; ++i)
    {
        addPixelGlyph (p, (juce::juce_wchar) (unsigned char) text[i], glyphX, y, pixelSize);
        glyphX += 6.0f * pixelSize;
    }
    g.fillPath (p);
}

void TonalLookAndFeel::drawPixelText (juce::Graphics& g, const juce::String& text, float x, float y,
                                      float pixelSize, juce::Colour colour)
{
    // The whole run fills as a single path: at fractional canvas scales the
    // per-cell fillRects would split into dotted squares with seams between,
    // while one merged shape only softens its outline.
    g.setColour (colour);
    float glyphX = x;
    juce::Path p;
    for (int i = 0; i < text.length(); ++i)
    {
        addPixelGlyph (p, text[i], glyphX, y, pixelSize);
        glyphX += 6.0f * pixelSize;
    }
    g.fillPath (p);
}

void TonalLookAndFeel::drawPixelTextCentred (juce::Graphics& g, juce::Rectangle<float> rect,
                                             const char* text, float pixelSize, juce::Colour colour)
{
    drawPixelText (g, text, rect.getCentreX() - pixelTextWidth (text, pixelSize) * 0.5f,
                   rect.getCentreY() - 3.5f * pixelSize, pixelSize, colour);
}

void TonalLookAndFeel::drawPixelTextCentred (juce::Graphics& g, juce::Rectangle<float> rect,
                                             const juce::String& text, float pixelSize,
                                             juce::Colour colour)
{
    drawPixelText (g, text, rect.getCentreX() - pixelTextWidth (text, pixelSize) * 0.5f,
                   rect.getCentreY() - 3.5f * pixelSize, pixelSize, colour);
}

//==============================================================================
// v0.20: origin-taking variants - the FINAL coordinates snap to whole device
// pixels. A rect-level snap alone is undone by the centring step (the centred
// x lands on a half device pixel again), which is exactly why some captions
// rendered blurry while others stayed crisp.
void TonalLookAndFeel::drawPixelTextCentred (juce::Graphics& g, const juce::Component& origin,
                                             juce::Rectangle<float> rect, const char* text,
                                             float pixelSize, juce::Colour colour)
{
    // v0.20: TWO snaps make the lettering crisp at ANY window scale. A design
    // pixel cell spans (scale x pixelSize) device px - at a fractional zoom
    // that is e.g. 1.13 device px, and every cell edge anti-aliases into mush
    // (resizing changed which captions were blurry). So: (1) the pixel size
    // quantizes to whole device pixels - glyphs are always drawn with integer
    // cells; (2) the final x,y snap to whole device pixels.
    const float s       = deviceScaleOf (origin);
    const float psAdj   = juce::jmax (1.0f, std::round (s * pixelSize)) / s;
    float x = rect.getCentreX() - pixelTextWidth (text, psAdj) * 0.5f;
    float y = rect.getCentreY() - 3.5f * psAdj;
    const auto g0 = origin.localPointToGlobal (juce::Point<float> (x, y));
    const auto back = origin.getLocalPoint (nullptr,
        juce::Point<float> (std::floor (g0.x), std::floor (g0.y)));
    drawPixelText (g, text, back.x, back.y, psAdj, colour);
}

void TonalLookAndFeel::drawPixelTextCentred (juce::Graphics& g, const juce::Component& origin,
                                             juce::Rectangle<float> rect, const juce::String& text,
                                             float pixelSize, juce::Colour colour)
{
    const float s       = deviceScaleOf (origin);
    const float psAdj   = juce::jmax (1.0f, std::round (s * pixelSize)) / s;
    float x = rect.getCentreX() - pixelTextWidth (text, psAdj) * 0.5f;
    float y = rect.getCentreY() - 3.5f * psAdj;
    const auto g0 = origin.localPointToGlobal (juce::Point<float> (x, y));
    const auto back = origin.getLocalPoint (nullptr,
        juce::Point<float> (std::floor (g0.x), std::floor (g0.y)));
    drawPixelText (g, text, back.x, back.y, psAdj, colour);
}

void TonalLookAndFeel::drawPixelText (juce::Graphics& g, const juce::Component& origin,
                                      const juce::String& text, float x, float y,
                                      float pixelSize, juce::Colour colour)
{
    // v0.20: the text run renders ONCE into a cached integer-resolution image
    // (one glyph cell = round(scale * pixelSize) device px) and blits 1:1 at a
    // snapped device position - pixel-perfect lettering at any window zoom
    // (drawing through the scaled canvas anti-aliased the cells into mush).
    const float s    = deviceScaleOf (origin);
    const int   cell = juce::jmax (1, (int) std::round (s * pixelSize));
    const juce::String key = text + "|" + juce::String::toHexString (colour.getARGB())
                           + "|" + juce::String (cell);
    auto& img = pixelTextCache.getReference (key);
    if (img.isNull())
    {
        img = juce::Image (juce::Image::ARGB,
                           juce::jmax (1, text.length() * 6 * cell), 7 * cell, true);
        juce::Graphics ig (img);
        juce::Path p;
        float gx = 0.0f;
        for (int i = 0; i < text.length(); ++i)
        {
            addPixelGlyph (p, text[i], gx, 0.0f, (float) cell);
            gx += 6.0f * cell;
        }
        ig.setColour (colour);
        ig.fillPath (p);
        if (pixelTextCache.size() > 300)   // zoom sweeps pile up stale sizes
            pixelTextCache.clear();
    }
    const auto g0  = origin.localPointToGlobal (juce::Point<float> (x, y));
    const auto org = origin.localPointToGlobal (juce::Point<float> (0.0f, 0.0f));
    const auto t = juce::AffineTransform::scale (1.0f / s, 1.0f / s)
                       .translated ((std::floor (g0.x) - org.x) / s,
                                    (std::floor (g0.y) - org.y) / s);
    g.drawImageTransformed (img, t);
}

//==============================================================================
void TonalLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                     int, int, int, int, juce::ComboBox& box)
{
    auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    const float dim = box.isEnabled() ? 1.0f : 0.4f;

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (dim));
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (juce::Colour (pal.frame).withMultipliedAlpha (dim));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);

    const auto arrowZone = bounds.removeFromRight (18.0f).withSizeKeepingCentre (10.0f, 5.0f);
    juce::Path arrow;
    arrow.addTriangle (arrowZone.getX(), arrowZone.getY(),
                       arrowZone.getRight(), arrowZone.getY(),
                       arrowZone.getCentreX(), arrowZone.getBottom());
    g.setColour (juce::Colour (pal.accent).withMultipliedAlpha (dim));
    g.fillPath (arrow);
}

void TonalLookAndFeel::drawPopupMenuBackgroundWithOptions (juce::Graphics& g, int width, int height,
                                                           const juce::PopupMenu::Options&)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    g.setColour (juce::Colour (pal.inset));
    g.fillRect (bounds);
    g.setColour (juce::Colour (pal.frame));
    g.drawRect (bounds, 1);
}

void TonalLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    const auto font = label.getFont();
    const float dim = label.isEnabled() ? 1.0f : 0.4f;

    // Labels marked with a property resolve their colour from the live palette
    // (knob value readouts / faint hints), so a theme switch needs no per-label
    // bookkeeping; everything else uses the (theme-applied) Label colour.
    auto colour = label.findColour (juce::Label::textColourId);
    if (static_cast<int> (label.getProperties().getWithDefault ("trValueText", 0)) != 0)
        colour = juce::Colour (pal.value);
    else if (static_cast<int> (label.getProperties().getWithDefault ("trFaintText", 0)) != 0)
        colour = juce::Colour (pal.faint);
    colour = colour.withMultipliedAlpha (dim);

    // v0.20: the bitmap-font labels (role headers, PRE-RES) render through the
    // cached-image path - pixel style, crisp at any canvas scale.
    if (static_cast<int> (label.getProperties().getWithDefault ("trPixelCaption", 0)) != 0)
    {
        const auto& text = label.getText();
        const auto r = label.getLocalBounds().toFloat();
        const auto just = label.getJustificationType();
        const float w = pixelTextWidth (text, 1.0f);
        const float x = just.testFlags (juce::Justification::left)  ? r.getX()
                      : just.testFlags (juce::Justification::right) ? r.getRight() - w
                                                                    : r.getCentreX() - w * 0.5f;
        drawPixelText (g, label, text, x, r.getCentreY() - 3.5f, 1.0f, colour);
        return;
    }

    g.setFont (font);
    g.setColour (colour);
    g.drawFittedText (label.getText(), label.getLocalBounds(), label.getJustificationType(),
                      juce::jmax (1, (int) ((float) label.getHeight() / font.getHeight())), 1.0f);
}

void TonalLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button,
                                         bool over, bool)
{
    const auto r = trgui::pixelSnapRect (button, button.getLocalBounds().toFloat().reduced (1.0f));
    const bool on = button.getToggleState();
    const float dim = button.isEnabled() ? 1.0f : 0.4f;
    const auto& props = button.getProperties();

    // Animated pill position; plain juce::ToggleButton (no LedPill) falls back
    // to the static end states.
    const auto* animated = dynamic_cast<const LedPill*> (&button);
    const float t = animated != nullptr ? animated->getAnim() : (on ? 1.0f : 0.0f);

    if (static_cast<int> (props.getWithDefault ("trRoleSelect", 0)) != 0)
    {
        // NOTES role selector (ROOT/3RD/5TH/7TH): pixel caption in the role
        // colour (cached-image path, crisp at any scale); the selected button
        // is filled with it and flips to a dark caption.
        const auto rr = r.reduced (2.0f);
        const auto roleCol = juce::Colour (
            (juce::uint32) (int) props.getWithDefault ("trRoleColour", (int) pal.muted));
        if (on)
        {
            g.setColour (roleCol.withMultipliedAlpha (dim));
            g.fillRoundedRectangle (rr, 3.0f);
            drawPixelTextCentred (g, button, rr, button.getButtonText(), 1.0f,
                                  juce::Colour (pal.background).withMultipliedAlpha (dim));
        }
        else
        {
            g.setColour (juce::Colour (pal.inset).withMultipliedAlpha (dim));
            g.fillRoundedRectangle (rr, 3.0f);
            g.setColour (roleCol.withAlpha (0.55f).withMultipliedAlpha (dim));
            g.drawRoundedRectangle (rr.reduced (0.5f), 3.0f, 1.0f);
            drawPixelTextCentred (g, button, rr, button.getButtonText(), 1.0f,
                                  roleCol.withAlpha (0.9f).withMultipliedAlpha (dim));
        }
        return;
    }

    if (static_cast<int> (props.getWithDefault ("trPixelSwitch", 0)) != 0)
    {
        // Two-position LED switch: a pill with a runner plus pixel captions on
        // both sides, cross-faded between the inactive and lit colours.
        const auto pill = juce::Rectangle<float> (34.0f, 14.0f).withCentre (r.getCentre());
        drawLedPill (g, pal, pill, t, dim);

        // v0.13: captions come from properties (PRE/POST default); width per
        // pixel-font glyph (6 px, minus 1 for the string)
        const auto capL = props.getWithDefault ("trSwitchCaptL", "PRE").toString();
        const auto capR = props.getWithDefault ("trSwitchCaptR", "POST").toString();
        const auto capLW = (float) (capL.length() * 6 - 1);
        const auto capRW = (float) (capR.length() * 6 - 1);
        const auto litColour = juce::Colour (pal.accent).withMultipliedAlpha (dim);
        const auto offColour = juce::Colour (pal.muted).withMultipliedAlpha (dim);
        const auto preRect   = pill.withWidth (capLW + 2.0f).translated (-(capLW + 4.0f), 0.0f);
        const auto postRect  = pill.withLeft (pill.getRight() + 4.0f).withWidth (capRW + 2.0f);
        drawPixelTextCentred (g, button, preRect, capL, 1.0f, offColour.interpolatedWith (litColour, t));
        drawPixelTextCentred (g, button, postRect, capR, 1.0f, litColour.interpolatedWith (offColour, t));
        return;
    }

    if (static_cast<int> (props.getWithDefault ("trLed", 0)) != 0)
    {
        // Compact LED toggle: a capsule with the sliding round runner. An
        // optional pixel caption (button text) sits left of the pill and
        // cross-fades muted -> accent with it.
        auto bounds  = button.getLocalBounds().toFloat();
        const auto& caption = button.getButtonText();
        if (caption.isEmpty())
        {
            drawLedPill (g, pal, bounds, t, dim);
        }
        else
        {
            const auto pill = bounds.removeFromRight (34.0f);
            drawLedPill (g, pal, pill, t, dim);
            drawPixelTextCentred (g, button, bounds, caption, 1.0f,
                                  juce::Colour (pal.muted)
                                      .interpolatedWith (juce::Colour (pal.accent), t)
                                      .withMultipliedAlpha (dim));
        }
        return;
    }

    if (static_cast<int> (props.getWithDefault ("trGlyphButton", 0)) != 0)
    {
        // Micro momentary button (preset prev/next): a small well with a frame
        // border, the pixel glyph centred; border + glyph warm to the accent
        // on hover.
        const auto frameCol = (over ? juce::Colour (pal.accent)
                                    : juce::Colour (pal.frame)).withMultipliedAlpha (dim);
        const auto textCol  = (over ? juce::Colour (pal.accent)
                                    : juce::Colour (pal.text)).withMultipliedAlpha (dim);
        g.setColour (juce::Colour (pal.inset).withMultipliedAlpha (dim));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (frameCol);
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        drawPixelTextCentred (g, button, r, button.getButtonText(), 1.0f, textCol);
        return;
    }

    const float corner = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;

    g.setColour ((on ? juce::Colour (pal.accent).withAlpha (0.25f)
                     : juce::Colour (pal.inset)).withMultipliedAlpha (dim));
    g.fillRoundedRectangle (r, corner);
    g.setColour ((on ? juce::Colour (pal.accent) : juce::Colour (pal.frame)).withMultipliedAlpha (dim));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);

    g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
    g.setColour ((on ? juce::Colour (pal.accent) : juce::Colour (pal.muted)).withMultipliedAlpha (dim));
    g.drawFittedText (button.getButtonText(), r.toNearestInt(), juce::Justification::centred, 1);
}

void TonalLookAndFeel::drawSectionPanel (juce::Graphics& g, juce::Rectangle<float> bounds,
                                         const char* title, int titleRightInset,
                                         const juce::Component* origin) const
{
    g.setColour (juce::Colour (pal.panel));
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (juce::Colour (pal.frame));
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

    // titleRightInset: room for a control in the title row (OUTPUT's AUTO
    // pill) - the title is centred in the rect remaining right of it.
    // v0.20: the pixel title renders through the cached-image path (crisp at
    // any canvas scale).
    const auto titleRect = bounds.removeFromTop ((float) sectionTitleHeight)
                               .withTrimmedRight ((float) titleRightInset);
    if (origin != nullptr)
        drawPixelTextCentred (g, *origin, titleRect, title, 2.0f, juce::Colour (pal.muted));
    else
        drawPixelTextCentred (g, titleRect, title, 2.0f, juce::Colour (pal.muted));
}
