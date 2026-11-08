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
            // Row 1 (HARMONY/NOTES got wider: TARGET combo + note panel)
            { {  10, 318, 190, 182 }, "HARMONY"   },
            { { 208, 318, 272, 182 }, "NOTES"     },
            { { 488, 318, 144, 182 }, "RESONATOR" },
            { { 640, 318, 196, 182 }, "SQUASH"    },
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
    // "DIATONIC" caption (8 glyphs * 6 px - 1) + gap + 34 px pill.
    constexpr int diatonicPillWidth = 47 + 4 + 34;

    // Free-resize limits: 0.75x..2.5x of the fixed design size.
    constexpr int minWindowW = 720,  minWindowH = 480;
    constexpr int maxWindowW = 2400, maxWindowH = 1600;

    // Target parameter: 0 = Chord (the only target with per-note slots/follow).
    bool isChordTarget (const std::atomic<float>* targetParam)
    {
        return targetParam == nullptr
            || juce::roundToInt (targetParam->load (std::memory_order_relaxed)) == 0;
    }
}

//==============================================================================
TonalResonatorAudioProcessorEditor::TonalResonatorAudioProcessorEditor (TonalResonatorAudioProcessor& p)
    : AudioProcessorEditor (p),
      processorRef (p),
      canvas (lnf),
      spectrumView (p.getSpectrumFifo(), p.getInputFifo(), p.getSnapshotPublisher(),
                    p.apvts, p.apvts.getRawParameterValue (tr::ids::target)),
      meter (p.getMeterSource()),
      followInfoView (p.getFollowInfo()),
      followInfoRef (p.getFollowInfo()),
      envBar (p.getSquashMeters()),
      transferView (p.getSquashMeters())
{
    setOpaque (true);
    setLookAndFeel (&lnf);

    // All controls live in the canvas (see EditorCanvas) - the editor itself
    // only paints the letterbox background and hosts the resize grip.
    addAndMakeVisible (canvas);

    titleLabel.setText ("RESOTONIC", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (26.0f).withStyle ("Bold")));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::accent));
    titleLabel.setJustificationType (juce::Justification::centredLeft);
    canvas.addAndMakeVisible (titleLabel);

    subtitleLabel.setText ("chord resonator with squash", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);
    canvas.addAndMakeVisible (subtitleLabel);

    presetBox.setJustificationType (juce::Justification::centredLeft);
    presetBox.addItemList (processorRef.getPresetManager().getPresetNames(), 1);
    presetBox.setSelectedItemIndex (processorRef.getPresetManager().getCurrentPreset(),
                                    juce::dontSendNotification);
    lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
    canvas.addAndMakeVisible (presetBox);
    presetBox.onChange = [this]
    {
        if (applyingPreset)
            return;
        applyingPreset = true;  // replaceState re-enters via the attachment
        processorRef.getPresetManager().applyPreset (presetBox.getSelectedItemIndex());
        lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
        applyingPreset = false;
    };

    canvas.addAndMakeVisible (spectrumView);
    canvas.addAndMakeVisible (meter);

    keyBox.addItemList (juce::StringArray (tr::kNoteNames, 12), 1);
    canvas.addAndMakeVisible (keyBox);
    fillComboFromParameter (targetBox, tr::ids::target);
    canvas.addAndMakeVisible (targetBox);
    for (const auto& s : tr::kScales)
        scaleBox.addItem (s.name, scaleBox.getNumItems() + 1);
    canvas.addAndMakeVisible (scaleBox);

    // Interval templates only (indices 0..8): the diatonic "Scale" entry
    // (parameter index 9) is replaced by the DIATONIC toggle, so the combo
    // simply does not list it. Combo item indices still match the parameter
    // indices for every entry that is shown.
    for (int i = 0; i < tr::kNumChords - 1; ++i)
        chordBox.addItem (tr::kChords[i].name, i + 1);
    canvas.addAndMakeVisible (chordBox);

    diatonicButton.setButtonText ("DIATONIC");
    diatonicButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (diatonicButton);

    fillComboFromParameter (syncBox, tr::ids::sync);
    canvas.addAndMakeVisible (syncBox);
    fillComboFromParameter (rateBox, tr::ids::rate);
    canvas.addAndMakeVisible (rateBox);

    canvas.addAndMakeVisible (octaveKnob);
    octaveKnob.attach (processorRef.apvts, tr::ids::octave);

    followLabel.setText ("CHORD SOURCE", juce::dontSendNotification);
    followLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::muted));
    followLabel.setJustificationType (juce::Justification::centredLeft);
    followLabel.getProperties().set ("trPixelCaption", 1);
    canvas.addAndMakeVisible (followLabel);
    fillComboFromParameter (followBox, tr::ids::follow);
    canvas.addAndMakeVisible (followBox);
    canvas.addAndMakeVisible (followInfoView);

    followHintLabel.setFont (juce::Font (juce::FontOptions (9.0f)));
    followHintLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::faint));
    followHintLabel.setJustificationType (juce::Justification::topLeft);
    followHintLabel.setMinimumHorizontalScale (0.65f);
    followHintLabel.setVisible (false);
    canvas.addAndMakeVisible (followHintLabel);

    notesHintLabel.setText ("TARGET SCALE/CHROMATIC: global gain = ROOT knob, follow off",
                            juce::dontSendNotification);
    notesHintLabel.setFont (juce::Font (juce::FontOptions (9.0f)));
    notesHintLabel.setColour (juce::Label::textColourId, juce::Colour (trgui::faint));
    notesHintLabel.setJustificationType (juce::Justification::centredLeft);
    notesHintLabel.setMinimumHorizontalScale (0.65f);
    notesHintLabel.setVisible (false);
    canvas.addAndMakeVisible (notesHintLabel);

    // Role select buttons: editor-local radio group (no parameter), styled by
    // the LnF via the "trRoleSelect" property; the panel below follows.
    for (int i = 0; i < 4; ++i)
    {
        roleButtons[i].setButtonText (roleNames[i]);
        roleButtons[i].setClickingTogglesState (true);
        roleButtons[i].setRadioGroupId (1);
        roleButtons[i].getProperties().set ("trRoleSelect", 1);
        roleButtons[i].getProperties().set ("trRoleColour", (int) tr::kRoleColours[i]);
        roleButtons[i].onClick = [this, i] { selectRole (i); };
        canvas.addAndMakeVisible (roleButtons[i]);
    }
    roleButtons[0].setToggleState (true, juce::dontSendNotification);

    for (int i = 0; i < 4; ++i)
    {
        roleHeader[i].setText (roleNames[i], juce::dontSendNotification);
        roleHeader[i].setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
        roleHeader[i].setColour (juce::Label::textColourId, juce::Colour (tr::kRoleColours[i]));
        roleHeader[i].setJustificationType (juce::Justification::centred);
        roleHeader[i].getProperties().set ("trPixelCaption", 1);
        canvas.addAndMakeVisible (roleHeader[i]);

        gainKnobs[i].attach (processorRef.apvts, gainIds[i]);
        gainKnobs[i].setTextSuffix (" dB");
        fineKnobs[i].attach (processorRef.apvts, fineIds[i]);
        fineKnobs[i].setTextSuffix (" ct");
        widthKnobs[i].attach (processorRef.apvts, widthIds[i]);
        canvas.addAndMakeVisible (gainKnobs[i]);
        canvas.addAndMakeVisible (fineKnobs[i]);
        canvas.addAndMakeVisible (widthKnobs[i]);

        allOctNoteButtons[i].setButtonText ("AO");
        allOctNoteButtons[i].getProperties().set ("trLed", 1);
        canvas.addAndMakeVisible (allOctNoteButtons[i]);
    }
    updateRolePanel();   // only the selected role's FINE/SPREAD/AO stack is visible

    canvas.addAndMakeVisible (overtonesKnob);
    overtonesKnob.attach (processorRef.apvts, tr::ids::overtones);
    overtonesKnob.setTextSuffix (" dB");
    canvas.addAndMakeVisible (widthStKnob);
    widthStKnob.attach (processorRef.apvts, tr::ids::width);
    widthStKnob.setTextSuffix (" st");
    canvas.addAndMakeVisible (harmonicsKnob);
    harmonicsKnob.attach (processorRef.apvts, tr::ids::harmonics);
    canvas.addAndMakeVisible (rolloffKnob);
    rolloffKnob.attach (processorRef.apvts, tr::ids::rolloff);
    rolloffKnob.setTextSuffix (" dB/oct");

    allOctButton.setButtonText ("ALL OCT");
    allOctButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (allOctButton);

    canvas.addAndMakeVisible (driveKnob);
    driveKnob.attach (processorRef.apvts, tr::ids::drive);
    canvas.addAndMakeVisible (squashKnob);
    squashKnob.attach (processorRef.apvts, tr::ids::squash);
    canvas.addAndMakeVisible (shapeKnob);
    shapeKnob.attach (processorRef.apvts, tr::ids::shape);
    canvas.addAndMakeVisible (makeupKnob);
    makeupKnob.attach (processorRef.apvts, tr::ids::makeup);
    canvas.addAndMakeVisible (attackKnob);
    attackKnob.attach (processorRef.apvts, tr::ids::attack);
    attackKnob.setTextSuffix (" ms");
    canvas.addAndMakeVisible (releaseKnob);
    releaseKnob.attach (processorRef.apvts, tr::ids::release);
    releaseKnob.setTextSuffix (" ms");
    canvas.addAndMakeVisible (biasKnob);
    biasKnob.attach (processorRef.apvts, tr::ids::bias);
    canvas.addAndMakeVisible (envBar);

    // Compact caption-only layout: the SQUASH knobs share a 4-column grid.
    for (auto* knob : { &driveKnob, &squashKnob, &shapeKnob, &makeupKnob,
                        &attackKnob, &releaseKnob, &biasKnob })
        knob->setCompactText();

    // Section title LED toggles (no "ON"/"OFF" text - the switch itself reads).
    squashOnButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (squashOnButton);
    crushOnButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (crushOnButton);

    canvas.addAndMakeVisible (mixKnob);
    mixKnob.attach (processorRef.apvts, tr::ids::mix);
    mixKnob.setTextSuffix ("%");
    canvas.addAndMakeVisible (outputKnob);
    outputKnob.attach (processorRef.apvts, tr::ids::output);
    outputKnob.setTextSuffix (" dB");

    // Row 2: FILTER
    fillComboFromParameter (filterTypeBox, tr::ids::filterType);
    canvas.addAndMakeVisible (filterTypeBox);

    canvas.addAndMakeVisible (filterFreqKnob);
    filterFreqKnob.attach (processorRef.apvts, tr::ids::filterFreq);
    filterFreqKnob.setTextSuffix (" Hz");
    canvas.addAndMakeVisible (filterQKnob);
    filterQKnob.attach (processorRef.apvts, tr::ids::filterQ);
    for (auto* knob : { &filterFreqKnob, &filterQKnob })
        knob->setPixelKnob();

    // Row 2: BITCRUSH
    canvas.addAndMakeVisible (crushBitsKnob);
    crushBitsKnob.attach (processorRef.apvts, tr::ids::crushBits);
    canvas.addAndMakeVisible (crushRateKnob);
    crushRateKnob.attach (processorRef.apvts, tr::ids::crushRate);
    crushRateKnob.setTextSuffix (" Hz");
    canvas.addAndMakeVisible (crushMixKnob);
    crushMixKnob.attach (processorRef.apvts, tr::ids::crushMix);
    crushMixKnob.setTextSuffix ("%");
    for (auto* knob : { &crushBitsKnob, &crushRateKnob, &crushMixKnob })
        knob->setPixelKnob();

    crushPosButton.setButtonText ({});   // PRE/POST captions are drawn by the LnF
    crushPosButton.getProperties().set ("trPixelSwitch", 1);
    canvas.addAndMakeVisible (crushPosButton);

    // Row 2: SQUASH scope
    canvas.addAndMakeVisible (transferView);

    // Attachments last. Knob parameters are already bound inside Knob::attach()
    // (SliderAttachment on the wrapped slider); only combos and bare buttons
    // need external attachments here.
    rootAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::root,       keyBox);
    targetAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::target,     targetBox);
    scaleAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::scale,      scaleBox);
    chordAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::chord,      chordBox);
    syncAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::sync,       syncBox);
    rateAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::rate,       rateBox);
    filterTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::filterType, filterTypeBox);
    followAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::follow,     followBox);
    allOctAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::allOct,     allOctButton);
    diatonicAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::diatonic,   diatonicButton);
    for (int i = 0; i < 4; ++i)
        allOctNoteAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processorRef.apvts, allOctNoteIds[i], allOctNoteButtons[i]);
    squashOnAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::squashOn,   squashOnButton);
    crushOnAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushOn,    crushOnButton);
    crushPosAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushPos,   crushPosButton);

    syncParam     = processorRef.apvts.getRawParameterValue (tr::ids::sync);
    chordParam    = processorRef.apvts.getRawParameterValue (tr::ids::chord);
    followParam   = processorRef.apvts.getRawParameterValue (tr::ids::follow);
    targetParam   = processorRef.apvts.getRawParameterValue (tr::ids::target);
    diatonicParam = processorRef.apvts.getRawParameterValue (tr::ids::diatonic);
    jassert (syncParam != nullptr && chordParam != nullptr && followParam != nullptr
             && targetParam != nullptr && diatonicParam != nullptr);

    // Free editor resize: the corner grip uses its own constrainer, the host
    // gets the same limits via setResizeLimits. resized() maps the fixed
    // design size onto the window with a canvas scale transform (0.75x..2.5x).
    resizeConstrainer.setMinimumSize (minWindowW, minWindowH);
    resizeConstrainer.setMaximumSize (maxWindowW, maxWindowH);
    setResizeLimits (minWindowW, minWindowH, maxWindowW, maxWindowH);
    addAndMakeVisible (resizeCorner);   // editor child: window coordinates

    setTooltips();
    applySyncEnableState();
    applyTargetEnableState();
    updateScaleEnableState();
    updateNotesEnableState();
    updateFollowHint();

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

void TonalResonatorAudioProcessorEditor::applyTargetEnableState()
{
    const int target = targetParam == nullptr ? 0
        : juce::jlimit (0, 2, juce::roundToInt (targetParam->load (std::memory_order_relaxed)));
    if (target == lastTarget)
        return;
    lastTarget = target;
    const bool chordTarget = target == 0;

    // Chord source (and the chord/diatonic controls) only act in the Chord
    // target: dim them and hide the live follow info otherwise.
    followBox.setEnabled (chordTarget);
    followLabel.setColour (juce::Label::textColourId,
                           juce::Colour (chordTarget ? trgui::muted : trgui::faint));
    followLabel.repaint();
    chordBox.setEnabled (chordTarget);
    diatonicButton.setEnabled (chordTarget);
    followInfoView.setVisible (chordTarget);

    // Other targets are driven by the shared ROOT controls - show that stack.
    if (! chordTarget && selectedRole != 0)
        selectRole (0);
}

void TonalResonatorAudioProcessorEditor::updateScaleEnableState()
{
    // The scale combo participates via diatonic chords, MIDI/audio follow, or
    // directly in the Scale/Chromatic targets.
    const bool chordTarget = isChordTarget (targetParam);
    const bool diatonicOn = diatonicParam != nullptr
        && juce::roundToInt (diatonicParam->load (std::memory_order_relaxed)) != 0;
    const int followIdx = followParam == nullptr ? 0
        : juce::roundToInt (followParam->load (std::memory_order_relaxed));
    scaleBox.setEnabled (! chordTarget || diatonicOn || followIdx > 0);
}

void TonalResonatorAudioProcessorEditor::updateNotesEnableState()
{
    // The 7th column only participates on 7th chords (kChords numNotes == 4);
    // triads leave it dimmed and disabled. In Scale/Chromatic targets all
    // per-note controls dim, but the shared ROOT gain/fine stay live (those
    // slots share gainRoot/fineRoot and use the global width).
    const bool chordTarget = isChordTarget (targetParam);
    const int chord = chordParam == nullptr ? 0
        : juce::jlimit (0, tr::kNumChords - 1,
                        juce::roundToInt (chordParam->load (std::memory_order_relaxed)));
    const bool seventhOn = tr::kChords[chord].numNotes >= 4;
    if (chordTarget == notesChordTarget && seventhOn == seventhColumnOn)
        return;
    notesChordTarget = chordTarget;
    seventhColumnOn = seventhOn;

    notesHintLabel.setVisible (! chordTarget);
    roleHeader[3].setColour (juce::Label::textColourId,
                             juce::Colour ((chordTarget && seventhOn) ? tr::kRoleColours[3] : trgui::faint));
    roleHeader[3].repaint();

    for (int i = 0; i < 4; ++i)
    {
        const bool chordOnly = chordTarget && (i != 3 || seventhOn);
        gainKnobs[i].setEnabled (chordOnly || i == 0);
        fineKnobs[i].setEnabled (chordOnly || i == 0);
        widthKnobs[i].setEnabled (chordOnly);
        allOctNoteButtons[i].setEnabled (chordOnly);
        roleButtons[i].setEnabled (chordOnly);
    }
}

void TonalResonatorAudioProcessorEditor::updateFollowHint()
{
    // One context hint line under the chord source column: why follow is
    // dimmed (non-chord target) or why nothing follows (no MIDI input).
    int hint = 0;   // 0 = hidden, 1 = non-chord target, 2 = no MIDI input
    if (! isChordTarget (targetParam))
        hint = 1;
    else if (followParam != nullptr
             && juce::roundToInt (followParam->load (std::memory_order_relaxed)) == 1
             && followInfoRef.midiIdleMs.load (std::memory_order_relaxed) > 2000)
        hint = 2;

    if (hint == lastFollowHint)
        return;
    lastFollowHint = hint;

    if (hint == 1)
        followHintLabel.setText ("follow works in Chord target", juce::dontSendNotification);
    else if (hint == 2)
        followHintLabel.setText ("no MIDI input - FL: add MIDI Out channel, set wrapper Input port (README)",
                                 juce::dontSendNotification);
    followHintLabel.setVisible (hint != 0);
}

void TonalResonatorAudioProcessorEditor::selectRole (int role)
{
    selectedRole = juce::jlimit (0, tr::kMaxNotes - 1, role);
    for (int i = 0; i < 4; ++i)
        roleButtons[i].setToggleState (i == selectedRole, juce::dontSendNotification);
    updateRolePanel();
}

void TonalResonatorAudioProcessorEditor::updateRolePanel()
{
    // All four FINE/SPREAD/AO stacks share one panel position; only the
    // selected role's stack is visible (all stay attached to their parameters).
    for (int i = 0; i < 4; ++i)
    {
        const bool visible = i == selectedRole;
        fineKnobs[i].setVisible (visible);
        widthKnobs[i].setVisible (visible);
        allOctNoteButtons[i].setVisible (visible);
    }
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

void TonalResonatorAudioProcessorEditor::setTooltips()
{
    presetBox.setTooltip ("Factory preset");

    keyBox.setTooltip ("Key: root note of the scale");
    targetBox.setTooltip ("Target: Chord = four chord slots; Scale / Chromatic = notes built from the scale");
    scaleBox.setTooltip ("Scale: source scale for diatonic chords, Scale/Chromatic targets and follow");
    chordBox.setTooltip ("Chord: interval template for the root / 3rd / 5th / 7th slots");
    diatonicButton.setTooltip ("build chord intervals from the selected scale");
    octaveKnob.setTooltip ("Octave: transposes all resonator frequencies");
    followBox.setTooltip ("Chord Source: Off = chord knob; MIDI = follow incoming notes; Audio = follow input pitch");

    for (int i = 0; i < 4; ++i)
    {
        const auto roleName = juce::String (roleNames[i]);
        gainKnobs[i].setTooltip (roleName + " gain: level of the slot");
        fineKnobs[i].setTooltip (roleName + " fine: detune in cents");
        widthKnobs[i].setTooltip (roleName + " spread: resonator bandwidth multiplier");
        allOctNoteButtons[i].setTooltip (roleName + " all octaves: harmonics = octave series (f, 2f, 4f...)");
        roleButtons[i].setTooltip ("Select the " + roleName + " note for the panel below");
    }

    overtonesKnob.setTooltip ("Overtones: level offset of the harmonic series");
    widthStKnob.setTooltip ("Bandwidth: global resonator width in semitones");
    harmonicsKnob.setTooltip ("Harmonics: number of resonated harmonics per slot");
    rolloffKnob.setTooltip ("Rolloff: per-octave harmonic level decay");
    allOctButton.setTooltip ("All octaves: harmonics = octave series for every slot");

    driveKnob.setTooltip ("Drive: pre-squash input gain");
    squashKnob.setTooltip ("Squash: depth of the downward compressor");
    shapeKnob.setTooltip ("Shape: crossfades the soft tanh curve into hard clipping");
    biasKnob.setTooltip ("Bias: shifts the clipper operating point (even harmonics)");
    makeupKnob.setTooltip ("Makeup: post-squash make-up gain");
    syncBox.setTooltip ("Sync: attack/release time base (Free / BPM / Note)");
    rateBox.setTooltip ("Rate: note division for BPM/Note sync");
    attackKnob.setTooltip ("Attack: squash envelope attack time");
    releaseKnob.setTooltip ("Release: squash envelope release time");
    squashOnButton.setTooltip ("Squash on/off");

    mixKnob.setTooltip ("Mix: wet/dry blend");
    outputKnob.setTooltip ("Output: final level trim");

    filterTypeBox.setTooltip ("Filter type: Off / LP / HP / BP");
    filterFreqKnob.setTooltip ("Filter cutoff frequency");
    filterQKnob.setTooltip ("Filter resonance (Q)");

    crushBitsKnob.setTooltip ("Crush bits: bit depth (16 = off)");
    crushRateKnob.setTooltip ("Crush rate: sample & hold rate");
    crushMixKnob.setTooltip ("Crush mix: bitcrusher wet amount");
    crushPosButton.setTooltip ("Crush position: pre resonator / post squash");
    crushOnButton.setTooltip ("Bitcrush on/off");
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
    applyTargetEnableState();
    updateScaleEnableState();
    updateNotesEnableState();
    updateFollowHint();
    syncPresetSelection();
}

//==============================================================================
void EditorCanvas::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (trgui::background));

    for (const auto& s : getSectionLayout())
        lnfRef.drawSectionPanel (g, s.bounds.toFloat(), s.title);
}

void TonalResonatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    // The canvas draws background + section panels inside the scaled design
    // rect; this only fills the letterbox areas and satisfies the opaque
    // contract for the editor's own (window-sized) bounds.
    g.fillAll (juce::Colour (trgui::background));
}

void TonalResonatorAudioProcessorEditor::resized()
{
    // Scale the fixed 960x640 design layout onto the actual window (free
    // resize via the corner grip or the host), centred with letterboxing.
    // The transform goes on the canvas child, not on the editor: an
    // AudioProcessorEditor must keep the host's transform (and the peer
    // compensates top-level scaling anyway).
    const float s = juce::jmin (getWidth() / (float) windowW, getHeight() / (float) windowH);
    canvas.setTransform (juce::AffineTransform::scale (s)
                             .translated ((getWidth() - windowW * s) * 0.5f,
                                          (getHeight() - windowH * s) * 0.5f));
    canvas.setBounds (0, 0, windowW, windowH);

    // Corner grip in window coordinates (the editor is not transformed).
    resizeCorner.setBounds (getWidth() - 18, getHeight() - 18, 16, 16);

    titleLabel.setBounds (10, 4, 280, 32);
    subtitleLabel.setBounds (295, 4, 395, 32);
    presetBox.setBounds (700, 8, 246, 28);

    spectrumView.setBounds (10, 44, 940, 268);

    const auto sections = getSectionLayout();

    // HARMONY (row 1): key + target, scale, chord + diatonic, then the octave
    // knob with the chord source column and the context hint line.
    {
        auto a = sections[0].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);

        auto keyRow = a.removeFromTop (18);              a.removeFromTop (1);
        keyBox.setBounds (keyRow.removeFromLeft ((keyRow.getWidth() - 4) / 2));
        keyRow.removeFromLeft (4);
        targetBox.setBounds (keyRow);

        scaleBox.setBounds (a.removeFromTop (18));       a.removeFromTop (1);

        auto chordRow = a.removeFromTop (18);            a.removeFromTop (2);
        chordBox.setBounds (chordRow.removeFromLeft (chordRow.getWidth() - diatonicPillWidth - 4));
        chordRow.removeFromLeft (4);
        diatonicButton.setBounds (chordRow.withSizeKeepingCentre (diatonicPillWidth, aoToggleHeight));

        auto bottom = a;
        followHintLabel.setBounds (bottom.removeFromBottom (23));
        bottom.removeFromBottom (2);
        octaveKnob.setBounds (bottom.removeFromLeft (64));
        bottom.removeFromLeft (6);
        followLabel.setBounds    (bottom.removeFromTop (9));   bottom.removeFromTop (1);
        followBox.setBounds      (bottom.removeFromTop (18));  bottom.removeFromTop (2);
        followInfoView.setBounds (bottom.removeFromTop (18));
    }

    // NOTES (row 1): role headers over 4 GAIN knobs, the role select buttons,
    // the selected-note panel (FINE / SPREAD / AO of one role) and the
    // non-chord-target hint line.
    {
        auto a = sections[1].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto headerRow = a.removeFromTop (10);
        a.removeFromTop (2);
        const int colW = a.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
            roleHeader[i].setBounds (headerRow.removeFromLeft (colW));
        for (int i = 0; i < 4; ++i)
            gainKnobs[i].setBounds (a.removeFromTop (50));
        a.removeFromTop (3);
        auto buttonRow = a.removeFromTop (16);
        for (int i = 0; i < 4; ++i)
            roleButtons[i].setBounds (buttonRow.removeFromLeft (colW).withSizeKeepingCentre (56, 14));
        a.removeFromTop (3);
        auto panel = a.removeFromTop (56);
        a.removeFromTop (2);
        notesHintLabel.setBounds (a.removeFromTop (10));

        // All four role stacks share the same panel position; updateRolePanel
        // makes exactly one of them visible.
        const auto fineRect   = juce::Rectangle<int> (panel.getX(), panel.getY(), 100, panel.getHeight());
        const auto spreadRect = juce::Rectangle<int> (panel.getX() + 100, panel.getY(), 100, panel.getHeight());
        const auto aoRect     = juce::Rectangle<int> (panel.getX() + 205, panel.getY(), aoToggleWidth, panel.getHeight());
        for (int i = 0; i < 4; ++i)
        {
            fineKnobs[i].setBounds (fineRect);
            widthKnobs[i].setBounds (spreadRect);
            allOctNoteButtons[i].setBounds (aoRect.withSizeKeepingCentre (aoToggleWidth, aoToggleHeight));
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
