#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"

//==============================================================================
class TonalResonatorAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit TonalResonatorAudioProcessorEditor (TonalResonatorAudioProcessor&);
    ~TonalResonatorAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    TonalResonatorAudioProcessor& processorRef;

    juce::LookAndFeel_V4 lnf;

    juce::Label titleLabel;
    juce::Label subtitleLabel;

    juce::ComboBox keyBox;
    juce::ComboBox chordBox;
    juce::Label keyCaption, chordCaption;

    struct VerticalSlider : juce::Slider
    {
        VerticalSlider()
        {
            setSliderStyle (juce::Slider::LinearVertical);
            setTextBoxStyle (juce::Slider::TextBoxBelow, false, 74, 20);
        }
    };

    VerticalSlider octaveSlider, gainRootSlider, gainThirdSlider, gainFifthSlider,
                   overtoneSlider, harmonicsSlider, widthSlider, outputSlider;

    juce::Label octaveLabel, gainRootLabel, gainThirdLabel, gainFifthLabel,
                overtoneLabel, harmonicsLabel, widthLabel, outputLabel;

    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sliderAttachments;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment, chordAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessorEditor)
};
