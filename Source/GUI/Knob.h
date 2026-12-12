#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

// Thin rotary knob wrapper: bitmap-font caption (pixel size 1) drawn by the
// component itself and an optional value readout. The inline variant keeps
// both to the right of a smaller dial. Rotary drawing lives in TonalLookAndFeel; arc and pointer
// share the fixed trgui::kKnob* sweep.
class Knob : public juce::Component, private juce::Slider::Listener
{
public:
    enum class Size { S, M, L, Inline };

    Knob (const juce::String& labelText, Size knobSize = Size::M);
    ~Knob() override;

    void attach (juce::AudioProcessorValueTreeState& state, const juce::String& paramID);
    void setTextSuffix (const juce::String& suffix);

    // The wrapped slider is the hit component over most of the knob, so the
    // tooltip lives on it (the caption row keeps no tooltip of its own).
    void setTooltip (const juce::String& newTooltip) { slider.setTooltip (newTooltip); }

    // v0.13: right-click opens the host's parameter context menu (FL Studio:
    // create automation clip / edit events) for the attached parameter
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isRightButtonDown() || parameter == nullptr)
            return;
        if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
            if (auto* host = editor->getHostContext())
                if (auto menu = host->getContextMenuForParameter (parameter))
                    // showNativeMenu takes editor-relative coords (forwarded
                    // verbatim to the host's IContextMenu::popup), not screen
                    // coords like e.getScreenPosition().
                    menu->showNativeMenu (e.getEventRelativeTo (editor).getPosition());
    }

    // Compact layout: hides the value readout (M/L) and reserves a single
    // caption row (used where several knobs share one row of cells).
    void setCompactText (bool compact = true);

    // Stepped 32-segment arc + square pointer (FILTER/BITCRUSH sections).
    void setPixelKnob (bool pixel = true);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void sliderValueChanged (juce::Slider*) override;
    void updateValueText();

    static int diameterFor (Size s) noexcept;

    static constexpr int captionRowHeight = 9;   // 7 px bitmap glyphs + 2 px padding
    static constexpr int valueRowHeight   = 12;

    static constexpr int inlineDialWidth = 26;

    juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::Label valueLabel;
    juce::String captionText;
    juce::String suffix;
    juce::AudioProcessorParameter* parameter = nullptr;   // host context menu (v0.13)
    Size size;
    bool compactText = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Knob)
};
