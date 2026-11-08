#include "PluginEditor.h"

#include <array>
#include <cmath>

namespace
{
    constexpr int windowW = 960;
    constexpr int windowH = 640;

    struct SectionLayout { juce::Rectangle<int> bounds; const char* title; };

    std::array<SectionLayout, 8> getSectionLayout()
    {
        return {{
            // Row 1 (existing sections, compressed vertically)
            { {  10, 318, 168, 182 }, "HARMONY"   },
            { { 186, 318, 296, 182 }, "NOTES"     },
            { { 490, 318, 148, 182 }, "RESONATOR" },
            { { 646, 318, 190, 182 }, "SQUASH"    },
            { { 844, 318, 106, 182 }, "OUTPUT"    },
            // Row 2
            { {  10, 508, 220, 124 }, "FILTER"    },
            { { 240, 508, 440, 124 }, "BITCRUSH"  },
            { { 690, 508, 260, 124 }, "SQUASH"    },
        }};
    }

    // NOTES knob parameter IDs per role column (root / 3rd / 5th / 7th)
    constexpr const char* gainIds[4]  = { tr::ids::gainRoot,  tr::ids::gainThird,  tr::ids::gainFifth,  tr::ids::gainSeventh };
    constexpr const char* fineIds[4]  = { tr::ids::fineRoot,  tr::ids::fineThird,  tr::ids::fineFifth,  tr::ids::fineSeventh };
    constexpr const char* widthIds[4] = { tr::ids::widthRoot, tr::ids::widthThird, tr::ids::widthFifth, tr::ids::widthSeventh };
    constexpr const char* allOctNoteIds[4] = { tr::ids::allOctRoot, tr::ids::allOctThird, tr::ids::allOctFifth, tr::ids::allOctSeventh };

    constexpr const char* roleNames[4]   = { "ROOT", "3RD", "5TH", "7TH" };

    // Per-note "AO" LED toggle: "AO" caption (11 px) + gap + 34 px pill + gap.
    constexpr int aoToggleWidth  = 53;
    constexpr int aoToggleHeight = 13;
}

//==============================================================================
TonalResonatorAudioProcessorEditor::TonalResonatorAudioProcessorEditor (TonalResonatorAudioProcessor& p)
    : AudioProcessorEditor (p),
      processorRef (p),
      spectrumView (p.getSpectrumFifo(), p.getSnapshotPublisher()),
      meter (p.getMeterSource()),
      followInfoView (p.getFollowInfo()),
      envBar (p.getSquashMeters()),
      transferView (p.getSquashMeters())
{
    setOpaque (true);
    setLookAndFeel (&lnf);

    titleLabel.setText ("TONAL RESONATOR", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (26.0f).withStyle ("Bold")));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::accent));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("chord resonator with squash", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (subtitleLabel);

    presetBox.setJustificationType (juce::Justification::centredLeft);
    presetBox.addItemList (processorRef.getPresetManager().getPresetNames(), 1);
    presetBox.setSelectedItemIndex (processorRef.getPresetManager().getCurrentPreset(),
                                    juce::dontSendNotification);
    lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
    addAndMakeVisible (presetBox);
    presetBox.onChange = [this]
    {
        if (applyingPreset)
            return;
        applyingPreset = true;  // replaceState re-enters via the attachment
        processorRef.getPresetManager().applyPreset (presetBox.getSelectedItemIndex());
        lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
        applyingPreset = false;
    };

    addAndMakeVisible (spectrumView);
    addAndMakeVisible (meter);

    keyBox.addItemList (juce::StringArray (tr::kNoteNames, 12), 1);
    addAndMakeVisible (keyBox);
    for (const auto& s : tr::kScales)
        scaleBox.addItem (s.name, scaleBox.getNumItems() + 1);
    addAndMakeVisible (scaleBox);

    scaleHintLabel.setText ("used by «Scale» chord & Follow", juce::dontSendNotification);
    scaleHintLabel.setFont (juce::Font (juce::FontOptions (9.0f)));
    scaleHintLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::faint));
    scaleHintLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (scaleHintLabel);

    for (const auto& c : tr::kChords)
        chordBox.addItem (c.name, chordBox.getNumItems() + 1);
    addAndMakeVisible (chordBox);

    fillComboFromParameter (syncBox, tr::ids::sync);
    addAndMakeVisible (syncBox);
    fillComboFromParameter (rateBox, tr::ids::rate);
    addAndMakeVisible (rateBox);

    addAndMakeVisible (octaveKnob);
    octaveKnob.attach (processorRef.apvts, tr::ids::octave);

    followLabel.setText ("FOLLOW", juce::dontSendNotification);
    followLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::muted));
    followLabel.setJustificationType (juce::Justification::centredLeft);
    followLabel.getProperties().set ("trPixelCaption", 1);
    addAndMakeVisible (followLabel);
    fillComboFromParameter (followBox, tr::ids::follow);
    addAndMakeVisible (followBox);
    addAndMakeVisible (followInfoView);

    for (int i = 0; i < 4; ++i)
    {
        roleHeader[i].setText (roleNames[i], juce::dontSendNotification);
        roleHeader[i].setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
        roleHeader[i].setColour (juce::Label::textColourId, juce::Colour (tr::kRoleColours[i]));
        roleHeader[i].setJustificationType (juce::Justification::centred);
        roleHeader[i].getProperties().set ("trPixelCaption", 1);
        addAndMakeVisible (roleHeader[i]);

        gainKnobs[i].attach (processorRef.apvts, gainIds[i]);
        gainKnobs[i].setTextSuffix (" dB");
        fineKnobs[i].attach (processorRef.apvts, fineIds[i]);
        fineKnobs[i].setTextSuffix (" ct");
        widthKnobs[i].attach (processorRef.apvts, widthIds[i]);
        addAndMakeVisible (gainKnobs[i]);
        addAndMakeVisible (fineKnobs[i]);
        addAndMakeVisible (widthKnobs[i]);

        allOctNoteButtons[i].setButtonText ("AO");
        allOctNoteButtons[i].getProperties().set ("trLed", 1);
        addAndMakeVisible (allOctNoteButtons[i]);
    }

    addAndMakeVisible (overtonesKnob);
    overtonesKnob.attach (processorRef.apvts, tr::ids::overtones);
    overtonesKnob.setTextSuffix (" dB");
    addAndMakeVisible (widthStKnob);
    widthStKnob.attach (processorRef.apvts, tr::ids::width);
    widthStKnob.setTextSuffix (" st");
    addAndMakeVisible (harmonicsKnob);
    harmonicsKnob.attach (processorRef.apvts, tr::ids::harmonics);
    addAndMakeVisible (rolloffKnob);
    rolloffKnob.attach (processorRef.apvts, tr::ids::rolloff);
    rolloffKnob.setTextSuffix (" dB/oct");

    allOctButton.setButtonText ("ALL OCT");
    allOctButton.getProperties().set ("trLed", 1);
    addAndMakeVisible (allOctButton);

    addAndMakeVisible (driveKnob);
    driveKnob.attach (processorRef.apvts, tr::ids::drive);
    addAndMakeVisible (squashKnob);
    squashKnob.attach (processorRef.apvts, tr::ids::squash);
    addAndMakeVisible (shapeKnob);
    shapeKnob.attach (processorRef.apvts, tr::ids::shape);
    addAndMakeVisible (makeupKnob);
    makeupKnob.attach (processorRef.apvts, tr::ids::makeup);
    addAndMakeVisible (attackKnob);
    attackKnob.attach (processorRef.apvts, tr::ids::attack);
    attackKnob.setTextSuffix (" ms");
    addAndMakeVisible (releaseKnob);
    releaseKnob.attach (processorRef.apvts, tr::ids::release);
    releaseKnob.setTextSuffix (" ms");
    addAndMakeVisible (biasKnob);
    biasKnob.attach (processorRef.apvts, tr::ids::bias);
    addAndMakeVisible (envBar);

    // Compact caption-only layout: the SQUASH knobs share a 4-column grid.
    for (auto* knob : { &driveKnob, &squashKnob, &shapeKnob, &makeupKnob,
                        &attackKnob, &releaseKnob, &biasKnob })
        knob->setCompactText();

    // Section title LED toggles (no "ON"/"OFF" text - the switch itself reads).
    squashOnButton.getProperties().set ("trLed", 1);
    addAndMakeVisible (squashOnButton);
    crushOnButton.getProperties().set ("trLed", 1);
    addAndMakeVisible (crushOnButton);

    addAndMakeVisible (mixKnob);
    mixKnob.attach (processorRef.apvts, tr::ids::mix);
    mixKnob.setTextSuffix ("%");
    addAndMakeVisible (outputKnob);
    outputKnob.attach (processorRef.apvts, tr::ids::output);
    outputKnob.setTextSuffix (" dB");

    // Row 2: FILTER
    fillComboFromParameter (filterTypeBox, tr::ids::filterType);
    addAndMakeVisible (filterTypeBox);

    addAndMakeVisible (filterFreqKnob);
    filterFreqKnob.attach (processorRef.apvts, tr::ids::filterFreq);
    filterFreqKnob.setTextSuffix (" Hz");
    addAndMakeVisible (filterQKnob);
    filterQKnob.attach (processorRef.apvts, tr::ids::filterQ);
    for (auto* knob : { &filterFreqKnob, &filterQKnob })
        knob->setPixelKnob();

    // Row 2: BITCRUSH
    addAndMakeVisible (crushBitsKnob);
    crushBitsKnob.attach (processorRef.apvts, tr::ids::crushBits);
    addAndMakeVisible (crushRateKnob);
    crushRateKnob.attach (processorRef.apvts, tr::ids::crushRate);
    crushRateKnob.setTextSuffix (" Hz");
    addAndMakeVisible (crushMixKnob);
    crushMixKnob.attach (processorRef.apvts, tr::ids::crushMix);
    crushMixKnob.setTextSuffix ("%");
    for (auto* knob : { &crushBitsKnob, &crushRateKnob, &crushMixKnob })
        knob->setPixelKnob();

    crushPosButton.setButtonText ({});   // PRE/POST captions are drawn by the LnF
    crushPosButton.getProperties().set ("trPixelSwitch", 1);
    addAndMakeVisible (crushPosButton);

    // Row 2: SQUASH scope
    addAndMakeVisible (transferView);

    // Attachments last. Knob parameters are already bound inside Knob::attach()
    // (SliderAttachment on the wrapped slider); only combos and bare buttons
    // need external attachments here.
    rootAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::root,       keyBox);
    scaleAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::scale,      scaleBox);
    chordAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::chord,      chordBox);
    syncAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::sync,       syncBox);
    rateAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::rate,       rateBox);
    filterTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::filterType, filterTypeBox);
    followAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::follow,     followBox);
    allOctAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::allOct,     allOctButton);
    for (int i = 0; i < 4; ++i)
        allOctNoteAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processorRef.apvts, allOctNoteIds[i], allOctNoteButtons[i]);
    squashOnAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::squashOn,   squashOnButton);
    crushOnAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushOn,    crushOnButton);
    crushPosAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushPos,   crushPosButton);

    syncParam   = processorRef.apvts.getRawParameterValue (tr::ids::sync);
    chordParam  = processorRef.apvts.getRawParameterValue (tr::ids::chord);
    followParam = processorRef.apvts.getRawParameterValue (tr::ids::follow);
    jassert (syncParam != nullptr && chordParam != nullptr && followParam != nullptr);

    applySyncEnableState();
    updateScaleEnableState();
    updateSeventhColumn();

    startTimerHz (30);
    setSize (windowW, windowH);
    transferView.update();
}

TonalResonatorAudioProcessorEditor::~TonalResonatorAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::fillComboFromParameter (juce::ComboBox& box, const char* paramID)
{
    auto strings = juce::StringArray();
    if (auto* param = processorRef.apvts.getParameter (paramID))
        strings = param->getAllValueStrings();
    jassert (strings.isNotEmpty());   // combo items must mirror the parameter's choices
    box.addItemList (strings, 1);
}

void TonalResonatorAudioProcessorEditor::applySyncEnableState()
{
    if (syncParam == nullptr)
        return;
    const int sync = juce::roundToInt (syncParam->load (std::memory_order_relaxed));
    rateBox.setEnabled (sync == 1);     // note division only makes sense in BPM mode
    attackKnob.setEnabled (sync > 0);
    releaseKnob.setEnabled (sync > 0);
}

void TonalResonatorAudioProcessorEditor::updateScaleEnableState()
{
    // The scale combo only participates via the "Scale" chord or MIDI/audio follow.
    const int chord = chordParam == nullptr ? 0
        : juce::jlimit (0, tr::kNumChords - 1,
                        juce::roundToInt (chordParam->load (std::memory_order_relaxed)));
    const int followIdx = followParam == nullptr ? 0
        : juce::roundToInt (followParam->load (std::memory_order_relaxed));
    scaleBox.setEnabled (chord == tr::kNumChords - 1 || followIdx > 0);
}

void TonalResonatorAudioProcessorEditor::updateSeventhColumn()
{
    // The 7th column only participates on 7th chords (kChords numNotes == 4);
    // triads (and the diatonic "Scale" chord) leave it dimmed and disabled.
    const int chord = chordParam == nullptr ? 0
        : juce::jlimit (0, tr::kNumChords - 1,
                        juce::roundToInt (chordParam->load (std::memory_order_relaxed)));
    const bool seventhOn = tr::kChords[chord].numNotes >= 4;
    if (seventhOn == seventhColumnOn)
        return;
    seventhColumnOn = seventhOn;

    roleHeader[3].setColour (juce::Label::textColourId,
                             juce::Colour (seventhOn ? tr::kRoleColours[3] : trgui::faint));
    roleHeader[3].repaint();
    gainKnobs[3].setEnabled (seventhOn);
    fineKnobs[3].setEnabled (seventhOn);
    widthKnobs[3].setEnabled (seventhOn);
    allOctNoteButtons[3].setEnabled (seventhOn);
}

void TonalResonatorAudioProcessorEditor::syncPresetSelection()
{
    // Never touch the combo while its menu is open (the sync would fight the
    // popup) and only react to real preset changes (cached index), so a pick
    // made right after closing the menu is never clobbered by the timer.
    if (presetBox.isPopupActive())
        return;
    const int current = processorRef.getPresetManager().getCurrentPreset();
    if (current == lastSyncedPreset)
        return;
    lastSyncedPreset = current;
    presetBox.setSelectedItemIndex (current, juce::dontSendNotification);
}

void TonalResonatorAudioProcessorEditor::timerCallback()
{
    // Child components only: the meter/env/transfer/follow views each repaint
    // just themselves (and only when their values moved) - never the window.
    meter.update();
    envBar.update();
    transferView.update();
    followInfoView.update();
    applySyncEnableState();
    updateScaleEnableState();
    updateSeventhColumn();
    syncPresetSelection();
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (trgui::background));

    for (const auto& s : getSectionLayout())
        lnf.drawSectionPanel (g, s.bounds.toFloat(), s.title);
}

void TonalResonatorAudioProcessorEditor::resized()
{
    titleLabel.setBounds (10, 4, 280, 32);
    subtitleLabel.setBounds (295, 4, 395, 32);
    presetBox.setBounds (700, 8, 246, 28);

    spectrumView.setBounds (10, 44, 940, 268);

    const auto sections = getSectionLayout();

    // HARMONY (row 1)
    {
        auto a = sections[0].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        keyBox.setBounds (a.removeFromTop (18));         a.removeFromTop (1);
        scaleBox.setBounds (a.removeFromTop (18));       a.removeFromTop (1);
        scaleHintLabel.setBounds (a.removeFromTop (9));  a.removeFromTop (1);
        chordBox.setBounds (a.removeFromTop (18));       a.removeFromTop (2);

        // Octave knob (with value readout) on the left, follow combo and the
        // live follow info on the right.
        octaveKnob.setBounds (a.removeFromLeft (64));
        auto followCol = a;
        followLabel.setBounds    (followCol.removeFromTop (9));   followCol.removeFromTop (1);
        followBox.setBounds      (followCol.removeFromTop (18));  followCol.removeFromTop (2);
        followInfoView.setBounds (followCol.removeFromTop (38));
    }

    // NOTES (row 1): four columns - root / 3rd / 5th / 7th, an "AO" LED toggle
    // under each WIDTH knob
    {
        auto a = sections[1].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto headerRow = a.removeFromTop (10);
        a.removeFromTop (1);
        const int colW = a.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
            roleHeader[i].setBounds (headerRow.removeFromLeft (colW));
        for (int i = 0; i < 4; ++i)
        {
            auto col = a.removeFromLeft (colW);
            gainKnobs[i].setBounds (col.removeFromTop (43));
            fineKnobs[i].setBounds (col.removeFromTop (43));
            widthKnobs[i].setBounds (col.removeFromTop (43));
            col.removeFromTop (1);
            allOctNoteButtons[i].setBounds (col.removeFromTop (aoToggleHeight)
                                                .withSizeKeepingCentre (aoToggleWidth, aoToggleHeight));
        }
    }

    // RESONATOR (row 1): 2x2 knobs + the global ALL OCT LED below
    {
        auto a = sections[2].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto switchArea = a.removeFromBottom (14);   // one 14 px LED row
        a.removeFromBottom (2);

        const int cellW = a.getWidth() / 2;
        const int cellH = a.getHeight() / 2;
        overtonesKnob.setBounds ({ a.getX(), a.getY(), cellW, cellH });
        widthStKnob.setBounds   ({ a.getX() + cellW, a.getY(), cellW, cellH });
        harmonicsKnob.setBounds ({ a.getX(), a.getY() + cellH, cellW, cellH });
        rolloffKnob.setBounds   ({ a.getX() + cellW, a.getY() + cellH, cellW, cellH });

        // Caption + gap + pill widths (pixel font: 6 px per glyph minus 1).
        allOctButton.setBounds (switchArea.removeFromRight (41 + 4 + 34));
    }

    // SQUASH (row 1)
    {
        auto a = sections[3].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto comboRow = a.removeFromTop (20);
        syncBox.setBounds (comboRow.removeFromLeft ((comboRow.getWidth() - 4) / 2));
        comboRow.removeFromLeft (4);
        rateBox.setBounds (comboRow);
        a.removeFromTop (2);

        const int cellW = a.getWidth() / 4;
        const int cellH = a.getHeight() / 2;
        driveKnob.setBounds   ({ a.getX(),             a.getY(),         cellW, cellH });
        squashKnob.setBounds  ({ a.getX() + cellW,     a.getY(),         cellW, cellH });
        shapeKnob.setBounds   ({ a.getX() + 2 * cellW, a.getY(),         cellW, cellH });
        makeupKnob.setBounds  ({ a.getX() + 3 * cellW, a.getY(),         cellW, cellH });

        const int row2Y = a.getY() + cellH;
        attackKnob.setBounds  ({ a.getX(),             row2Y, cellW, cellH });
        releaseKnob.setBounds ({ a.getX() + cellW,     row2Y, cellW, cellH });
        biasKnob.setBounds    ({ a.getX() + 2 * cellW, row2Y, cellW, cellH });

        // The envelope bar fills the single cell left by the 7th knob.
        const auto envCell = juce::Rectangle<int> (a.getX() + 3 * cellW, row2Y, cellW, cellH);
        envBar.setBounds (envCell.withSizeKeepingCentre (cellW - 14, 8));
    }

    // OUTPUT (row 1)
    {
        auto a = sections[4].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        meter.setBounds (a.removeFromRight (30));
        a.removeFromRight (4);
        mixKnob.setBounds (a.removeFromTop (a.getHeight() / 2));
        outputKnob.setBounds (a);
    }

    // FILTER (row 2)
    {
        auto a = sections[5].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        filterTypeBox.setBounds (a.removeFromTop (20));
        a.removeFromTop (2);
        filterFreqKnob.setBounds (a.removeFromLeft (a.getWidth() / 2));
        filterQKnob.setBounds (a);
    }

    // BITCRUSH (row 2)
    {
        auto a = sections[6].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto knobRow = a.removeFromTop (74);
        a.removeFromTop (2);
        // LED switch: PRE caption + pill + POST caption (17 + 4 + 34 + 4 + 23).
        crushPosButton.setBounds (a.removeFromTop (20).withSizeKeepingCentre (82, 14));

        crushBitsKnob.setBounds (knobRow.removeFromLeft (knobRow.getWidth() / 3));
        crushRateKnob.setBounds (knobRow.removeFromLeft (knobRow.getWidth() / 3));
        crushMixKnob.setBounds (knobRow);
    }

    // SQUASH scope (row 2)
    transferView.setBounds (sections[7].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight));

    // Header LED toggles, right-aligned inside the section title rows.
    squashOnButton.setBounds ({ sections[3].bounds.getRight() - 38, sections[3].bounds.getY() + 1, 34, 14 });
    crushOnButton.setBounds  ({ sections[6].bounds.getRight() - 38, sections[6].bounds.getY() + 1, 34, 14 });
}
