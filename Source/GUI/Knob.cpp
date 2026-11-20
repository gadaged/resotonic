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

    valueLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    valueLabel.setJustificationType (juce::Justification::centred);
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
    // v0.20: the caption is a VECTOR text now - crisp at any canvas scale (the
    // pixel lettering blurred at fractional zooms; the value readouts never did).
    const auto captionRect = getLocalBounds().toFloat().removeFromBottom ((float) captionRowHeight);
    const auto& pal = trgui::pal (*this);
    g.setColour (juce::Colour (isEnabled() ? pal.muted : pal.faint));
    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.drawFittedText (captionText, captionRect.toNearestIntEdges(),
                      juce::Justification::centred, 1);
}

void Knob::resized()
{
    auto bounds = getLocalBounds();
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
