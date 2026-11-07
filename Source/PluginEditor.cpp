#include "PluginEditor.h"

//==============================================================================
TonalResonatorAudioProcessorEditor::TonalResonatorAudioProcessorEditor (TonalResonatorAudioProcessor& p)
    : AudioProcessorEditor (p), processorRef (p)
{
    setOpaque (true);
    setLookAndFeel (&lnf);

    lnf.setColour (juce::Slider::thumbColourId,          juce::Colour (0xffe8a33d));
    lnf.setColour (juce::Slider::trackColourId,          juce::Colour (0xff595966));
    lnf.setColour (juce::Slider::backgroundColourId,     juce::Colour (0xff23232b));
    lnf.setColour (juce::Slider::textBoxTextColourId,    juce::Colour (0xffd8d8e0));
    lnf.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0x00000000));
    lnf.setColour (juce::Label::textColourId,            juce::Colour (0xff9a9aa6));
    lnf.setColour (juce::ComboBox::backgroundColourId,   juce::Colour (0xff23232b));
    lnf.setColour (juce::ComboBox::textColourId,         juce::Colour (0xffe6e6ee));
    lnf.setColour (juce::ComboBox::arrowColourId,        juce::Colour (0xffe8a33d));
    lnf.setColour (juce::ComboBox::buttonColourId,       juce::Colour (0xff23232b));
    lnf.setColour (juce::PopupMenu::backgroundColourId,  juce::Colour (0xff23232b));
    lnf.setColour (juce::PopupMenu::textColourId,        juce::Colour (0xffe6e6ee));
    lnf.setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff3a3a46));
    lnf.setColour (juce::PopupMenu::highlightedTextColourId,       juce::Colour (0xffe8a33d));

    addAndMakeVisible (titleLabel);
    titleLabel.setText ("TONAL RESONATOR", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (26.0f).withStyle ("Bold")));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe8a33d));
    titleLabel.setJustificationType (juce::Justification::centredLeft);

    addAndMakeVisible (subtitleLabel);
    subtitleLabel.setText ("boosts the notes of the key chord and their overtones", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);

    addAndMakeVisible (keyCaption);
    keyCaption.setText ("KEY", juce::dontSendNotification);
    keyCaption.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
    keyCaption.setJustificationType (juce::Justification::centredRight);

    addAndMakeVisible (keyBox);
    for (int i = 0; i < 12; ++i)
        keyBox.addItem (kNoteNames[i], i + 1);
    keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, "root", keyBox);

    addAndMakeVisible (chordCaption);
    chordCaption.setText ("CHORD", juce::dontSendNotification);
    chordCaption.setFont (juce::Font (juce::FontOptions (13.0f).withStyle ("Bold")));
    chordCaption.setJustificationType (juce::Justification::centredRight);

    addAndMakeVisible (chordBox);
    chordBox.addItem ("Minor", 1);
    chordBox.addItem ("Major", 2);
    chordAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, "chord", chordBox);

    auto addSlider = [this] (juce::Slider& s, juce::Label& l, const juce::String& paramID,
                             const juce::String& caption, const juce::String& suffix)
    {
        addAndMakeVisible (s);
        addAndMakeVisible (l);
        l.setText (caption, juce::dontSendNotification);
        l.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
        l.setJustificationType (juce::Justification::centred);
        if (suffix.isNotEmpty())
            s.setTextValueSuffix (suffix);
        sliderAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processorRef.apvts, paramID, s));
    };

    addSlider (octaveSlider,    octaveLabel,    "octave",    "OCTAVE",    "");
    addSlider (gainRootSlider,  gainRootLabel,  "gainRoot",  "ROOT",      " dB");
    addSlider (gainThirdSlider, gainThirdLabel, "gainThird", "3RD",       " dB");
    addSlider (gainFifthSlider, gainFifthLabel, "gainFifth", "5TH",       " dB");
    addSlider (overtoneSlider,  overtoneLabel,  "overtones", "OVERTONES", " dB");
    addSlider (harmonicsSlider, harmonicsLabel, "harmonics", "HARMONICS", "");
    addSlider (widthSlider,     widthLabel,     "width",     "WIDTH",     " st");
    addSlider (outputSlider,    outputLabel,    "output",    "OUTPUT",    " dB");

    setSize (880, 430);
}

TonalResonatorAudioProcessorEditor::~TonalResonatorAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16161a));
}

void TonalResonatorAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14);

    auto header = area.removeFromTop (34);
    titleLabel.setBounds (header.removeFromLeft (320));
    subtitleLabel.setBounds (header.removeFromLeft (360));
    area.removeFromTop (8);

    auto comboRow = area.removeFromTop (30);
    keyCaption.setBounds (comboRow.removeFromLeft (40));
    keyBox.setBounds (comboRow.removeFromLeft (100).withTrimmedRight (10));
    chordCaption.setBounds (comboRow.removeFromLeft (60));
    chordBox.setBounds (comboRow.removeFromLeft (100).withTrimmedRight (10));
    area.removeFromTop (12);

    constexpr int numSliders = 8;
    const int colWidth = area.getWidth() / numSliders;

    juce::Component* columns[numSliders][2] =
    {
        { &octaveSlider,    &octaveLabel    }, { &gainRootSlider,  &gainRootLabel  },
        { &gainThirdSlider, &gainThirdLabel }, { &gainFifthSlider, &gainFifthLabel },
        { &overtoneSlider,  &overtoneLabel  }, { &harmonicsSlider, &harmonicsLabel },
        { &widthSlider,     &widthLabel     }, { &outputSlider,    &outputLabel    }
    };

    for (int i = 0; i < numSliders; ++i)
    {
        auto col = area.removeFromLeft (colWidth).reduced (6, 0);
        columns[i][1]->setBounds (col.removeFromTop (18));
        columns[i][0]->setBounds (col);
    }
}
