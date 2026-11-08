#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Shared dark palette for the Tonal Resonator GUI.
namespace trgui
{
    inline constexpr juce::uint32 background = 0xff16161a;
    inline constexpr juce::uint32 panel      = 0xff1e1e24;
    inline constexpr juce::uint32 inset      = 0xff23232b;
    inline constexpr juce::uint32 frame      = 0xff2a2a33;
    inline constexpr juce::uint32 plotBg     = 0xff121216;
    inline constexpr juce::uint32 text       = 0xffe6e6ee;
    inline constexpr juce::uint32 value      = 0xffd8d8e0;
    inline constexpr juce::uint32 muted      = 0xff9a9aa6;
    inline constexpr juce::uint32 faint      = 0xff6a6a76;
    inline constexpr juce::uint32 accent     = 0xffe8a33d;
    inline constexpr juce::uint32 red        = 0xffe05656;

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
    void drawSectionPanel (juce::Graphics& g, juce::Rectangle<float> bounds, const char* title) const;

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
    static float pixelTextWidth (const char* text, float pixelSize) noexcept;
    static float pixelTextWidth (const juce::String& text, float pixelSize) noexcept;

    // Vertical room reserved for the section title inside drawSectionPanel().
    static constexpr int sectionTitleHeight = 16;
};
