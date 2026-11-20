#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Shared palette for the Resotonic GUI. Runtime-swappable (dark / light theme
// plus a user-selectable accent colour): the palette lives in the
// TonalLookAndFeel instance; components that paint their own chrome read it
// via trgui::pal(). The old compile-time constants are gone - never cache a
// palette colour across a theme switch (SpectrumView re-bakes its grid image
// via themeChanged()).
namespace trgui
{
    struct Palette
    {
        juce::uint32 background;   // editor background
        juce::uint32 panel;        // section panels
        juce::uint32 inset;        // wells: combos, unlit arcs, meter columns
        juce::uint32 frame;        // borders
        juce::uint32 plotBg;       // spectrum / scope / meter backgrounds
        juce::uint32 text;         // primary text
        juce::uint32 value;        // knob value readouts
        juce::uint32 muted;        // captions, section titles
        juce::uint32 faint;        // dimmed / disabled hints
        juce::uint32 accent;       // user accent (written by TonalLookAndFeel)
        juce::uint32 red;          // functional warning colour (kept per theme)
    };

    inline constexpr Palette kDarkPalette
    {
        0xff16161a, 0xff1e1e24, 0xff23232b, 0xff2a2a33, 0xff121216,
        0xffe6e6ee, 0xffd8d8e0, 0xff9a9aa6, 0xff6a6a76,
        0xffe8a33d, 0xffe05656
    };

    inline constexpr Palette kLightPalette
    {
        0xffe9e9ef, 0xfff2f2f6, 0xffe0e0e8, 0xffc9c9d3, 0xffdfe0e6,
        0xff22222a, 0xff2a2a33, 0xff5a5a66, 0xff8a8a94,
        0xffe8a33d, 0xffc04040
    };

    // Accent choices (the editor persists the selected accent by NAME since
    // v0.11; see kLegacyAccentIndex for old int properties). onLight is the
    // same hue darkened so it keeps contrast on the light theme - White lands
    // on a dark grey there for the same reason.
    struct AccentDef { const char* name; juce::uint32 onDark; juce::uint32 onLight; };

    inline constexpr int kNumAccents = 13;
    inline constexpr AccentDef kAccents[kNumAccents] =
    {
        { "Orange",      0xffe8a33d, 0xffb06e14 },
        { "Red",         0xffe05656, 0xffc04040 },
        { "Dark Red",    0xffe01818, 0xffb01212 },
        { "Yellow",      0xfff0d060, 0xff9a7d10 },
        { "Green",       0xff7bc47f, 0xff3e9245 },
        { "Dark Green",  0xff20c020, 0xff149014 },
        { "Cyan",        0xff5ac8d8, 0xff1e8fa3 },
        { "Blue",        0xff5a9ee6, 0xff2e6fc0 },
        { "Violet",      0xffb678e0, 0xff8a48c2 },
        { "Magenta",     0xffd14ee0, 0xffa635b0 },
        { "Pink",        0xfff08ac0, 0xffc24e8c },
        { "White",       0xffe6e6ee, 0xff4a4a56 },
        // v0.20: appended (index 12) - the XS blueprint accent, user-voted;
        // appending keeps the v0.11 name aliases and the legacy int mapping
        { "Cinnabar",    0xffe0604c, 0xffc0392b },
    };

    // v0.11 grew the table 9 -> 12 by insertion only (user feedback: richer
    // reds/greens + Magenta between Violet and Pink). States saved by v0.10
    // store an int index; remap it onto the same colour in the new order.
    inline constexpr int kNumLegacyAccents = 9;
    inline constexpr int kLegacyAccentIndex[kNumLegacyAccents] = { 0, 1, 3, 4, 6, 7, 8, 10, 11 };

    // Accent index by persisted name, -1 if unknown.
    inline int accentIndexFromName (const juce::String& name)
    {
        // v0.11 names kept as aliases: a state saved before the v0.12 rename
        // still resolves to the same colour instead of falling back to Orange
        if (name.equalsIgnoreCase ("Saturated Red"))   return 2;
        if (name.equalsIgnoreCase ("Saturated Green")) return 5;
        for (int i = 0; i < kNumAccents; ++i)
            if (name.equalsIgnoreCase (kAccents[i].name))
                return i;
        return -1;
    }

    // Fixed rotary geometry, shared by Knob::setRotaryParameters and
    // drawRotarySlider so the value arc and the pointer always use the same
    // convention. JUCE arc angles: 0 = 12 o'clock, increasing clockwise.
    // Start at 8 o'clock (low left), sweep 240 degrees clockwise through 12,
    // end at 4 o'clock (low right) - the 120-degree gap is centered at the bottom.
    inline constexpr float kKnobStart = juce::MathConstants<float>::pi * (4.0f / 3.0f);  // 240 deg = 8 o'clock
    inline constexpr float kKnobRange = juce::MathConstants<float>::pi * (4.0f / 3.0f);  // 240 deg
    inline constexpr float kKnobEnd   = kKnobStart + kKnobRange;                         // 480 deg = 4 o'clock
}

//==============================================================================
class TonalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TonalLookAndFeel();

    // Theme / accent switching: rebuilds the palette (base colours from the
    // theme, accent from trgui::kAccents for that theme) and re-applies every
    // LookAndFeel colour. The editor persists (light, index) as APVTS state
    // properties and calls this on editor open and on user changes.
    void applyUiTheme (bool lightTheme, int accentIndex);
    void setTheme (bool lightTheme)      { applyUiTheme (lightTheme, accentIndex); }
    void setAccent (int newAccentIndex)  { applyUiTheme (isLight, newAccentIndex); }
    bool isLightTheme() const noexcept   { return isLight; }
    int  getAccentIndex() const noexcept { return accentIndex; }
    const trgui::Palette& palette() const noexcept { return pal; }

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox&) override;
    void drawPopupMenuBackgroundWithOptions (juce::Graphics&, int width, int height,
                                             const juce::PopupMenu::Options&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                           bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

    // Not a LookAndFeel hook: rounded section panel with a bitmap-font title.
    // const char* title: no String allocation on the editor's paint path.
    // titleRightInset: shrinks the rect the title is centred in from the
    // right (room for a control in the title row, e.g. the AUTO pill).
    // origin: the painting component - the pixel title renders through the
    // cached-image path (crisp at any scale).
    void drawSectionPanel (juce::Graphics& g, juce::Rectangle<float> bounds, const char* title,
                           int titleRightInset = 0, const juce::Component* origin = nullptr) const;

    // Built-in 5x7 bitmap font ("pixel letters"). One fillRect per horizontal
    // pixel run; the const char* overloads keep paint() allocation-free.
    static void drawPixelText (juce::Graphics& g, const char* text, float x, float y,
                               float pixelSize, juce::Colour colour);
    static void drawPixelText (juce::Graphics& g, const juce::String& text, float x, float y,
                               float pixelSize, juce::Colour colour);
    static void drawPixelTextCentred (juce::Graphics& g, juce::Rectangle<float> rect,
                                      const char* text, float pixelSize, juce::Colour colour);
    static void drawPixelTextCentred (juce::Graphics& g, juce::Rectangle<float> rect,
                                      const juce::String& text, float pixelSize, juce::Colour colour);
    // v0.20: origin-taking variants - the FINAL x,y (after centring) snap to
    // whole device pixels through the origin component. A rect-level snap is
    // not enough: the centring step re-introduces fractional offsets, which is
    // what made some captions (GAIN) blurry while others (DRIVE) stayed crisp.
    static void drawPixelText (juce::Graphics& g, const juce::Component& origin,
                               const juce::String& text, float x, float y,
                               float pixelSize, juce::Colour colour);
    static void drawPixelTextCentred (juce::Graphics& g, const juce::Component& origin,
                                      juce::Rectangle<float> rect, const char* text,
                                      float pixelSize, juce::Colour colour);
    static void drawPixelTextCentred (juce::Graphics& g, const juce::Component& origin,
                                      juce::Rectangle<float> rect, const juce::String& text,
                                      float pixelSize, juce::Colour colour);
    static float pixelTextWidth (const char* text, float pixelSize) noexcept;
    static float pixelTextWidth (const juce::String& text, float pixelSize) noexcept;
    // v0.20: exposed for the logo image renderer (PixelTitle blits a cached
    // integer-resolution image instead of drawing through the scaled canvas).
    static void addPixelGlyph (juce::Path& path, juce::juce_wchar ch, float x, float y,
                               float pixelSize);
    static float deviceScaleOf (const juce::Component& origin);

    // Vertical room reserved for the section title inside drawSectionPanel().
    static constexpr int sectionTitleHeight = 16;

private:
    void applyColours();

    trgui::Palette pal = trgui::kDarkPalette;
    bool isLight = false;
    int accentIndex = 0;
    // v0.20: cached integer-resolution renders of the pixel lettering (key:
    // text + colour + device cell size) - pixel style, crisp at any zoom.
    // Static: the origin-taking drawPixelText is a static member too.
    static juce::HashMap<juce::String, juce::Image> pixelTextCache;
};

namespace trgui
{
    // Palette of the editor's LookAndFeel, for components that paint their own
    // chrome (spectrum, transfer/crush scopes, meter, knob captions). Falls
    // back to the dark palette when no TonalLookAndFeel is installed, so a
    // paint() can never run off a null LookAndFeel.
    inline const Palette& pal (const juce::Component& c) noexcept
    {
        if (auto* l = dynamic_cast<const TonalLookAndFeel*> (&c.getLookAndFeel()))
            return l->palette();
        return kDarkPalette;
    }

    // v0.20: snaps a design-space rect to whole device pixels as seen through
    // the canvas scale transform. Pixel lettering drawn at fractional offsets
    // anti-aliases into mush (the RESONATOR-vs-SQUASH crisp/blurry captions);
    // one snapped origin per run keeps the glyph grid on the pixel grid.
    inline juce::Rectangle<float> pixelSnapRect (const juce::Component& c, juce::Rectangle<float> r)
    {
        const auto p0 = r.getPosition();
        const auto g0 = c.localPointToGlobal (p0);
        const auto g1 = c.localPointToGlobal (p0 + juce::Point<float> (8, 8));
        if (g1.x - g0.x <= 0.0f || g1.y - g0.y <= 0.0f)
            return r;
        const auto gs = juce::Point<float> (std::floor (g0.x), std::floor (g0.y));
        return r.withPosition (c.getLocalPoint (nullptr, gs));
    }
}
