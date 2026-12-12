#include "Knob.h"

#include "LookAndFeel.h"

//==============================================================================
Knob::Knob (const juce::String& labelText, Size knobSize)
    : size (knobSize)
{
    // Fixed sweep shared with drawRotarySlider (trgui::kKnob*): arc and pointer
    // use the same constants, so they always coincide. The parameters also drive
    // the drag mapping of the rotary slider.
    slider.setRotaryParameters (trgui::kKnobStart, trgui::kKnobEnd, true);
    addAndMakeVisible (slider);
    slider.addMouseListener (this, false);   // right-click: host parameter menu
    slider.addListener (this);

    captionText = labelText;

    const bool isInline = size == Size::Inline;
    if (isInline)
    {
        slider.getProperties().set ("trInlineDialWidth", inlineDialWidth);
        slider.setName (captionText);
        valueLabel.setInterceptsMouseClicks (false, false);
    }
    valueLabel.setFont (juce::Font (juce::FontOptions (isInline ? 10.5f : 11.0f)));
    valueLabel.setJustificationType (isInline ? juce::Justification::centredLeft
                                              : juce::Justification::centred);
    // drawLabel resolves "trValueText" against the live palette, so theme /
    // accent switches restyle the readout with no per-knob bookkeeping.
    valueLabel.getProperties().set ("trValueText", 1);
    if (size != Size::S)
    {
        addAndMakeVisible (valueLabel);
        updateValueText();
    }
}

Knob::~Knob()
{
    slider.removeListener (this);
}

int Knob::diameterFor (Size s) noexcept
{
    return s == Size::S ? 44 : (s == Size::M ? 48 : 56);
}

void Knob::attach (juce::AudioProcessorValueTreeState& state, const juce::String& paramID)
{
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramID, slider);
    parameter = state.getParameter (paramID);   // v0.13: host context menu
    updateValueText();
}

void Knob::setTextSuffix (const juce::String& s)
{
    suffix = s;
    updateValueText();
}

void Knob::setCompactText (bool compact)
{
    compactText = compact;
}

void Knob::setPixelKnob (bool pixel)
{
    slider.getProperties().set ("trPixelKnob", pixel ? 1 : 0);
}

void Knob::paint (juce::Graphics& g)
{
    const auto& pal = trgui::pal (*this);
    const auto colour = juce::Colour (isEnabled() ? pal.muted : pal.faint);
    if (size == Size::Inline)
    {
        TonalLookAndFeel::drawPixelText (g, *this, captionText, (float) inlineDialWidth + 2.0f,
                                         (float) getHeight() * 0.5f - 9.0f, 0.75f, colour);
        return;
    }

    auto captionRect = getLocalBounds().toFloat().removeFromBottom ((float) captionRowHeight);
    captionRect = trgui::pixelSnapRect (*this, captionRect);
    TonalLookAndFeel::drawPixelTextCentred (g, *this, captionRect, captionText, 1.0f, colour);
}

void Knob::resized()
{
    auto bounds = getLocalBounds();
    if (size == Size::Inline)
    {
        slider.setBounds (bounds);
        valueLabel.setBounds (bounds.withTrimmedLeft (inlineDialWidth + 2)
                                    .withY (bounds.getCentreY() - 3)
                                    .withHeight (valueRowHeight));
        return;
    }

    const bool showValue = (size != Size::S) && ! compactText;
    const int textRows = showValue ? captionRowHeight + valueRowHeight : captionRowHeight;

    auto knobArea = bounds.withTrimmedBottom (textRows);
    const int dia = juce::jmin (knobArea.getWidth(), knobArea.getHeight(), diameterFor (size));
    slider.setBounds (knobArea.withSizeKeepingCentre (dia, dia));

    if (showValue)
        valueLabel.setBounds (bounds.removeFromBottom (textRows).removeFromTop (valueRowHeight));
}

void Knob::sliderValueChanged (juce::Slider*)
{
    updateValueText();
}

void Knob::updateValueText()
{
    valueLabel.setText (slider.getTextFromValue (slider.getValue()) + suffix, juce::dontSendNotification);
}
