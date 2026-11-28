#include "PluginEditor.h"

#include <array>
#include <cmath>
#include <cstring>

namespace
{
    constexpr int windowW = 960;
    constexpr int windowH = 640;

    struct SectionLayout { juce::Rectangle<int> bounds; const char* title; };

    std::array<SectionLayout, 8> getSectionLayout()
    {
        return {{
            // Row 1 (v0.16: RESONATOR widened a touch more (airier knob grid),
            // NOTES and SQUASH slimmed to fit)
            { {  10, 318, 190, 182 }, "HARMONY"   },
            { { 208, 318, 260, 182 }, "NOTES"     },
            { { 476, 318, 192, 182 }, "RESONATOR" },
            { { 676, 318, 274, 182 }, "SQUASH"    },
            // Row 2 (v0.20: FILTER slimmed further so OUTPUT's title + AUTO
            // pill breathe; BITCRUSH took the freed width)
            { {  10, 508, 160, 124 }, "FILTER"    },
            { { 178, 508, 442, 124 }, "BITCRUSH"  },
            { { 628, 508, 162, 124 }, "SQUASH CURVE" },
            { { 798, 508, 152, 124 }, "OUTPUT"    },
        }};
    }

    // NOTES knob parameter IDs per role column (root / 3rd / 5th / 7th)
    constexpr const char* gainIds[4]  = { tr::ids::gainRoot,  tr::ids::gainThird,  tr::ids::gainFifth,  tr::ids::gainSeventh };
    constexpr const char* allOctNoteIds[4] = { tr::ids::allOctRoot, tr::ids::allOctThird, tr::ids::allOctFifth, tr::ids::allOctSeventh };

    constexpr const char* roleNames[4]   = { "ROOT", "3RD", "5TH", "7TH" };

    // Per-note "AO" LED toggle: "AO" caption (11 px) + gap + 34 px pill + gap.
    constexpr int aoToggleWidth  = 53;
    constexpr int aoToggleHeight = 13;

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
      envBar (p.getSquashMeters()),
      transferView (p.getSquashMeters()),
      crushScopeView (p.getCrushScope())
{
    setOpaque (true);
    setLookAndFeel (&lnf);

    // Persisted theme / accent (state properties written by applyUiTheme):
    // per-INSTANCE storage - every plugin window keeps its own look, and a
    // project reload restores exactly what that instance was saved with.
    lnf.applyUiTheme (processorRef.uiThemeLight.load (std::memory_order_relaxed) > 0,
                      resolveAccentFromState());

    // All controls live in the canvas (see EditorCanvas) - the editor itself
    // only paints the letterbox background and hosts the resize grip.
    addAndMakeVisible (canvas);

    canvas.addAndMakeVisible (titleLabel);   // bitmap-font "RESOTONIC", paints itself

    subtitleLabel.setText ("turns any sound into notes in your key", juce::dontSendNotification);
    subtitleLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
    subtitleLabel.setJustificationType (juce::Justification::centredLeft);
    canvas.addAndMakeVisible (subtitleLabel);

    presetBox.setJustificationType (juce::Justification::centredLeft);
    // Factory presets grouped by family: section headings occupy no selectable
    // id, and every preset keeps the stable item id (preset index + 1), so the
    // selection mapping never depends on how many headings exist.
    {
        const auto names = processorRef.getPresetManager().getPresetNames();
        auto addFamily = [&] (const char* heading, int from, int to)   // [from, to)
        {
            presetBox.addSectionHeading (heading);
            for (int i = from; i < to; ++i)
                presetBox.addItem (names[i], i + 1);
        };
        addFamily ("DEFAULT",    0,  1);
        addFamily ("BODIES",     1,  7);
        addFamily ("TEXTURE",    7, 13);
        addFamily ("DYNAMIC",   13, 19);
        addFamily ("SQUASH",    19, 22);
        addFamily ("SURGICAL",  22, 25);
        addFamily ("NOISE",     25, 32);
        addFamily ("CHIPTUNE",  32, 40);
        presetBox.setSelectedId (processorRef.getPresetManager().getCurrentPreset() + 1,
                                 juce::dontSendNotification);
    }

    // v0.20: the popup is the STOCK juce::PopupMenu (vector font, themed);
    // explicit column breaks pin each family (header + its presets) into one
    // column - 16/22/16 rows, so a header can never orphan at a column break
    presetBox.fillMenu = [this] (juce::PopupMenu& menu)
    {
        const auto names = processorRef.getPresetManager().getPresetNames();
        auto addFamily = [&] (const char* heading, int from, int to)   // [from, to)
        {
            menu.addSectionHeader (heading);
            for (int i = from; i < to; ++i)
                menu.addItem (i + 1, names[i], true, i == lastSyncedPreset);
        };
        addFamily ("DEFAULT",    0,  1);
        addFamily ("BODIES",     1,  7);
        addFamily ("TEXTURE",    7, 13);
        menu.addColumnBreak();   // column 2 starts at DYNAMIC
        addFamily ("DYNAMIC",   13, 19);
        addFamily ("SQUASH",    19, 22);
        addFamily ("SURGICAL",  22, 25);
        addFamily ("NOISE",     25, 32);
        menu.addColumnBreak();   // column 3 starts at CHIPTUNE
        addFamily ("CHIPTUNE",  32, 40);
    };
    lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
    canvas.addAndMakeVisible (presetBox);
    presetBox.onChange = [this]
    {
        if (applyingPreset)
            return;
        applyingPreset = true;  // replaceState re-enters via the attachment
        processorRef.getPresetManager().applyPreset (presetBox.getSelectedId() - 1);
        lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
        applyingPreset = false;
        persistUiTheme();   // replaceState replaced the state tree: re-write theme/accent
    };

    // Prev/next pills + mouse wheel: wrap-around preset stepping through the
    // same sequence as the combo. The box is re-synced here (dontSend) because
    // syncPresetSelection() never rewrites an already-synced index.
    auto stepPreset = [this] (int delta)
    {
        if (applyingPreset)
            return;
        const int kNum = processorRef.getPresetManager().getNumPresets();
        const int idx = (processorRef.getPresetManager().getCurrentPreset() + delta + kNum) % kNum;
        applyingPreset = true;  // replaceState re-enters via the attachment
        processorRef.getPresetManager().applyPreset (idx);
        lastSyncedPreset = processorRef.getPresetManager().getCurrentPreset();
        applyingPreset = false;
        presetBox.setSelectedId (idx + 1, juce::dontSendNotification);
        persistUiTheme();   // replaceState replaced the state tree: re-write theme/accent
    };
    presetBox.onWheelStep = stepPreset;

    // Momentary glyph buttons (LedPill animation unused: clicks don't toggle).
    canvas.addAndMakeVisible (presetPrevButton);
    presetPrevButton.getProperties().set ("trGlyphButton", 1);
    presetPrevButton.setClickingTogglesState (false);
    presetPrevButton.onClick = [stepPreset] { stepPreset (-1); };

    canvas.addAndMakeVisible (presetNextButton);
    presetNextButton.getProperties().set ("trGlyphButton", 1);
    presetNextButton.setClickingTogglesState (false);
    presetNextButton.onClick = [stepPreset] { stepPreset (+1); };

    // Theme / accent micro-controls (persisted in applyUiTheme).
    canvas.addAndMakeVisible (themeToggle);
    themeToggle.onClick = [this] { applyUiTheme (! lnf.isLightTheme(), lnf.getAccentIndex()); };
    canvas.addAndMakeVisible (accentSwatch);
    accentSwatch.onClick = [this]
    {
        // v0.11: a picker menu instead of cycling 12 colours by click; each
        // row is drawn in its accent for the current theme, the live one ticked.
        // showMenuAsync outlives the editor: the host may close the window
        // while the menu is open, so every action guards through a SafePointer.
        juce::Component::SafePointer<TonalResonatorAudioProcessorEditor> safe { this };
        juce::PopupMenu menu;
        for (int i = 0; i < trgui::kNumAccents; ++i)
        {
            juce::PopupMenu::Item item;
            item.itemID   = i + 1;
            item.text     = trgui::kAccents[i].name;
            item.colour   = juce::Colour (lnf.isLightTheme() ? trgui::kAccents[i].onLight
                                                             : trgui::kAccents[i].onDark);
            item.isTicked = (i == lnf.getAccentIndex());
            item.action   = [safe, i]
            {
                if (safe == nullptr)
                    return;
                safe->applyUiTheme (safe->lnf.isLightTheme(), i);
            };
            menu.addItem (item);
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&accentSwatch));
    };

    canvas.addAndMakeVisible (spectrumView);
    canvas.addAndMakeVisible (meter);

    // v0.20 (user model): the key is a NOTE LETTER (C D E F G A B) plus an
    // accidental sign (none / # / b) - the pair IS the key (E + b = Eb). The
    // pair maps onto the chromatic root parameter; the sign also drives the
    // note spelling (see updateNotesEnableState).
    constexpr const char* kNoteLetters[7] = { "C", "D", "E", "F", "G", "A", "B" };
    for (int i = 0; i < 7; ++i)
        keyBox.addItem (kNoteLetters[i], i + 1);
    keyBox.setTooltip ("Key note letter");
    canvas.addAndMakeVisible (keyBox);
    keySpellBox.addItem (" ", 1);   // no accidental: the combo shows blank
    keySpellBox.addItem ("#", 2);
    keySpellBox.addItem ("b", 3);
    keySpellBox.setTooltip ("Key accidental: none, sharp or flat - E + b = Eb; also sets the chord-note spelling");
    canvas.addAndMakeVisible (keySpellBox);
    keyBox.onChange = [this] { syncKeyFromUi(); };
    keySpellBox.onChange = [this] { syncKeyFromUi(); };
    fillComboFromParameter (targetBox, tr::ids::target);
    canvas.addAndMakeVisible (targetBox);
    for (const auto& s : tr::kScales)
        scaleBox.addItem (s.name, scaleBox.getNumItems() + 1);
    canvas.addAndMakeVisible (scaleBox);

    // Interval templates only: the diatonic "Scale" entry (the trailing
    // parameter index) is not selectable from the UI. Written manually (see
    // applyChordSelection): with one item fewer than the parameter's choices a
    // ComboBoxAttachment would map through the normalized value and distort
    // every chord from Sus2 upwards.
    for (int i = 0; i < tr::kNumChords - 1; ++i)
        chordBox.addItem (tr::kChords[i].name, i + 1);
    chordBox.onChange = [this] { applyChordSelection(); };
    canvas.addAndMakeVisible (chordBox);

    fillComboFromParameter (syncBox, tr::ids::sync);
    canvas.addAndMakeVisible (syncBox);
    fillComboFromParameter (rateBox, tr::ids::rate);
    canvas.addAndMakeVisible (rateBox);

    canvas.addAndMakeVisible (octaveKnob);
    octaveKnob.attach (processorRef.apvts, tr::ids::octave);

    followLabel.setText ("FOLLOW", juce::dontSendNotification);
    followLabel.setJustificationType (juce::Justification::centredLeft);
    followLabel.getProperties().set ("trPixelCaption", 1);
    canvas.addAndMakeVisible (followLabel);
    scaleLabel.setText ("SCALE", juce::dontSendNotification);
    scaleLabel.setJustificationType (juce::Justification::centredLeft);
    scaleLabel.getProperties().set ("trPixelCaption", 1);
    canvas.addAndMakeVisible (scaleLabel);

    // CHORD SOURCE: MIDI follow is cut from the UI but the parameter keeps its
    // 3 choices (old states with follow = 1 keep working). Combo item 1 = "Off"
    // (parameter 0), item 2 = "Audio" (parameter 2) - no ComboBoxAttachment.
    followBox.clear (juce::dontSendNotification);
    followBox.addItem ("Off", 1);
    followBox.addItem ("Audio", 2);
    canvas.addAndMakeVisible (followBox);
    followBox.onChange = [this] { applyChordSourceSelection(); };
    canvas.addAndMakeVisible (followInfoView);

    notesHintLabel.setText ("target: scale/chromatic - global gain = ROOT",
                            juce::dontSendNotification);
    notesHintLabel.setFont (juce::Font (juce::FontOptions (9.0f)));
    notesHintLabel.setJustificationType (juce::Justification::centredLeft);
    notesHintLabel.setMinimumHorizontalScale (0.65f);
    notesHintLabel.getProperties().set ("trFaintText", 1);
    notesHintLabel.setVisible (false);
    canvas.addAndMakeVisible (notesHintLabel);

    // NOTES grid: one role caption over one GAIN knob (M) and one "AO" LED per
    // column. No role selector: all four columns are visible and attached at
    // once; enable state (7th chords / non-chord targets) is updateNotesEnableState.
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
        canvas.addAndMakeVisible (gainKnobs[i]);

        allOctNoteButtons[i].setButtonText ("AO");
        allOctNoteButtons[i].getProperties().set ("trLed", 1);
        canvas.addAndMakeVisible (allOctNoteButtons[i]);
    }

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
    rolloffKnob.setTextSuffix (" dB");      // "dB/oct" would not fit the narrow RESONATOR cell
    canvas.addAndMakeVisible (residualKnob);
    residualKnob.attach (processorRef.apvts, tr::ids::residual);
    residualKnob.setTextSuffix (" %");

    allOctButton.setButtonText ("AO");   // v0.17: the LED lives in the RESONATOR grid (caption fits the cell)
    allOctButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (allOctButton);
    harmSpreadButton.setButtonText ("HS");   // v0.18: stacked under AO in the same grid cell
    harmSpreadButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (harmSpreadButton);
    // v0.20: HS owns the octave placement - while it is on, AO cannot engage
    // (and turning HS on switches AO off)
    allOctButton.onClick = [this]
    {
        if (allOctButton.getToggleState() && harmSpreadButton.getToggleState())
            if (auto* p = processorRef.apvts.getParameter (tr::ids::allOct))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (0.0f));
    };
    harmSpreadButton.onClick = [this]
    {
        if (harmSpreadButton.getToggleState() && allOctButton.getToggleState())
            if (auto* p = processorRef.apvts.getParameter (tr::ids::allOct))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (0.0f));
    };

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
    autoGainButton.setButtonText ("AUTO");   // v0.18: LED toggle in the OUTPUT title row
    autoGainButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (autoGainButton);

    // Row 2: FILTER
    // v0.20: the "Off" entry is gone - the filter has its own on switch in the
    // title row. Item ids 2..4 map to the parameter indices 1..3 (LP/HP/BP).
    // v0.20.1: written MANUALLY (applyFilterTypeSelection / syncFilterType).
    // The stock ComboBoxAttachment maps by item INDEX over (numItems - 1), so
    // with "Off" missing from the box it ran out of step with the 4-choice
    // parameter: "LowPass" selected parameter 0 (= Off, the filter silently
    // bypassed) and every LP preset displayed "HighPass".
    filterTypeBox.addItem ("LowPass", 2);
    filterTypeBox.addItem ("HighPass", 3);
    filterTypeBox.addItem ("BandPass", 4);
    filterTypeBox.onChange = [this] { applyFilterTypeSelection(); };
    canvas.addAndMakeVisible (filterTypeBox);
    filterOnButton.getProperties().set ("trLed", 1);
    canvas.addAndMakeVisible (filterOnButton);
    filterTypeBox.setTextWhenNothingSelected ("Off (legacy)");

    canvas.addAndMakeVisible (filterFreqKnob);
    filterFreqKnob.attach (processorRef.apvts, tr::ids::filterFreq);
    filterFreqKnob.setTextSuffix (" Hz");
    canvas.addAndMakeVisible (filterQKnob);
    filterQKnob.attach (processorRef.apvts, tr::ids::filterQ);
    // v0.20: the FILTER knobs keep the smooth arc - the segmented "pixel" arc
    // is BITCRUSH-only (the discrete steps fit the crush behaviour)

    // Row 2: BITCRUSH (compact knobs: the scope below shows what they do)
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

    canvas.addAndMakeVisible (crushScopeView);

    // Row 2: SQUASH scope
    canvas.addAndMakeVisible (transferView);

    // Attachments last. Knob parameters are already bound inside Knob::attach()
    // (SliderAttachment on the wrapped slider); only combos and bare buttons
    // need external attachments here. followBox, chordBox and filterTypeBox are
    // written manually - see applyChordSourceSelection / applyChordSelection /
    // applyFilterTypeSelection.
    // v0.20: the key NOTE/SIGN combos are manual too (the pair maps onto the
    // chromatic root parameter, see syncKeyFromUi / syncKeyUI).
    targetAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::target,     targetBox);
    scaleAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::scale,      scaleBox);
    syncAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::sync,       syncBox);
    rateAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processorRef.apvts, tr::ids::rate,       rateBox);
    if (auto* parameter = processorRef.apvts.getParameter (tr::ids::filterOn))
    {
        // Only an actual click can choose LP for a legacy Off type.
        // Automation and state restore update the LED without invoking onClick.
        filterOnAttachment = std::make_unique<juce::ParameterAttachment> (*parameter,
            [this] (float value) { filterOnButton.setToggleState (value >= 0.5f, juce::dontSendNotification); });
        filterOnButton.onClick = [this]
        {
            const bool enabled = filterOnButton.getToggleState();
            if (enabled && processorRef.apvts.getRawParameterValue (tr::ids::filterType)->load() == 0.0f)
            {
                filterTypeBox.setSelectedId (2, juce::dontSendNotification);
                applyFilterTypeSelection();
            }
            filterOnAttachment->setValueAsCompleteGesture (enabled ? 1.0f : 0.0f);
        };
        filterOnAttachment->sendInitialUpdate();
    }
    allOctAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::allOct,     allOctButton);
    harmSpreadAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::harmSpread, harmSpreadButton);
    autoGainAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::autoGain,   autoGainButton);
    for (int i = 0; i < 4; ++i)
        allOctNoteAttachments[i] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processorRef.apvts, allOctNoteIds[i], allOctNoteButtons[i]);
    squashOnAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::squashOn,   squashOnButton);
    crushOnAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushOn,    crushOnButton);
    crushPosAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>   (processorRef.apvts, tr::ids::crushPos,   crushPosButton);

    syncParam     = processorRef.apvts.getRawParameterValue (tr::ids::sync);
    chordParam    = processorRef.apvts.getRawParameterValue (tr::ids::chord);
    followParam   = processorRef.apvts.getRawParameterValue (tr::ids::follow);
    targetParam   = processorRef.apvts.getRawParameterValue (tr::ids::target);
    jassert (syncParam != nullptr && chordParam != nullptr && followParam != nullptr
             && targetParam != nullptr);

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
    syncChordSource();
    syncChordTemplate();
    syncFilterType();
    syncKeyUI();   // show the saved key at once (the first timer tick is 33 ms away)

    startTimerHz (30);
    setSize (windowW, windowH);
    transferView.update();
}

TonalResonatorAudioProcessorEditor::~TonalResonatorAudioProcessorEditor()
{
    // an open menu keeps a raw LookAndFeel pointer to this editor alive
    // (juce MenuWindow copies it into its component) - close all menus first
    // so the host can destroy the editor with a menu still on screen
    juce::PopupMenu::dismissAllActiveMenus();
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

//==============================================================================
// Theme / accent: restyle the LnF, persist as state properties (survive via
// getStateInformation) and repaint. The enable-state functions re-apply their
// palette colours (labels hold dynamic muted/faint colours).
void TonalResonatorAudioProcessorEditor::applyUiTheme (bool lightTheme, int accentIndex)
{
    lnf.applyUiTheme (lightTheme, accentIndex);
    persistUiTheme();
    // v0.11: a ComboBox copies its text colour into the internal label only at
    // lookAndFeelChanged time, so a live theme switch left every combo's
    // label in the previous theme's colour (white text on light). Re-notify
    // the whole subtree so all components re-resolve from the new palette.
    canvas.sendLookAndFeelChange();
    spectrumView.themeChanged();   // re-bake the grid image (caches palette colours)
    repaint();                     // everything else reads the palette per paint
    applyTargetEnableState (true);
    updateScaleEnableState (true);   // scaleLabel colour comes from the palette
    updateNotesEnableState (true);
}

void TonalResonatorAudioProcessorEditor::persistUiTheme()
{
    // v0.19.1: the theme lives in plain atomics on the processor now. Writing
    // the live ValueTree from here raced getStateInformation (the host may run
    // it off the message thread, e.g. FL autosave) and could corrupt the tree.
    processorRef.uiThemeLight.store (lnf.isLightTheme() ? 1 : 0,
                                     std::memory_order_relaxed);
    processorRef.uiAccentIndex.store (lnf.getAccentIndex(),
                                      std::memory_order_relaxed);
}

int TonalResonatorAudioProcessorEditor::resolveAccentFromState() const
{
    const int idx = processorRef.uiAccentIndex.load (std::memory_order_relaxed);
    return idx >= 0 ? idx : 0;   // -1 = never persisted, palette default
}

//==============================================================================
// v0.20: the key NOTE/SIGN pair <-> chromatic root parameter. The pair IS the
// key (E + b = Eb); the sign also drives the chord-note spelling.
void TonalResonatorAudioProcessorEditor::syncKeyFromUi()
{
    static constexpr int letterPc[7] = { 0, 2, 4, 5, 7, 9, 11 };
    const int letter = juce::jlimit (1, 7, keyBox.getSelectedId()) - 1;
    const int sign   = juce::jlimit (1, 3, keySpellBox.getSelectedId()) - 1;   // 0 none, 1 #, 2 b
    const int pc = (letterPc[letter] + (sign == 1 ? 1 : sign == 2 ? -1 : 0) + 12) % 12;
    if (auto* p = processorRef.apvts.getParameter (tr::ids::root))
        p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 ((float) pc));
    if (auto* p = processorRef.apvts.getParameter (tr::ids::keyAccidental))
        p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 ((float) sign));
}

void TonalResonatorAudioProcessorEditor::syncKeyUI()
{
    // the parameter state -> the NOTE/SIGN combos (preset loads, host changes)
    static constexpr int letterPc[7] = { 0, 2, 4, 5, 7, 9, 11 };
    const int pc  = juce::jlimit (0, 11, juce::roundToInt (
        processorRef.apvts.getRawParameterValue (tr::ids::root)->load (std::memory_order_relaxed)));
    const int sign = juce::jlimit (0, 2, juce::roundToInt (
        processorRef.apvts.getRawParameterValue (tr::ids::keyAccidental)->load (std::memory_order_relaxed)));
    const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
    // This is a display choice. Only explicit UI edits write parameters.
    int shown = sign;
    if (! black)
        shown = 0;                                   // a natural key carries no sign
    else if (sign == 0)
    {
        // v0.20.1: Auto on a black key - the root still needs an accidental.
        // Show the conventional spelling of this key (the same rule the
        // chord-note names follow) instead of a bare natural: the old code
        // displayed "C" for a C# root, which is how every pre-v0.20 state and
        // any Key automation arrives here.
        const int chordIdx = chordParam != nullptr
            ? juce::jlimit (0, tr::kNumChords - 1, juce::roundToInt (chordParam->load (std::memory_order_relaxed)))
            : 0;
        shown = tr::keyPrefersFlatsForChord (pc, tr::kChords[chordIdx].semitones[1] <= 3) ? 2 : 1;
    }
    int letter = -1;
    const int want = black ? (shown == 2 ? (pc + 1) % 12 : pc - 1) : pc;
    for (int i = 0; i < 7; ++i)
        if (letterPc[i] == want) { letter = i; break; }
    if (letter < 0) { letter = 0; shown = 1; }       // defensive fallback

    if (keyBox.getSelectedId() != letter + 1)
        keyBox.setSelectedId (letter + 1, juce::dontSendNotification);
    if (keySpellBox.getSelectedId() != shown + 1)
        keySpellBox.setSelectedId (shown + 1, juce::dontSendNotification);
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::applyChordSourceSelection()
{
    // Combo item id 1/2 -> parameter index 0 ("Off") / 2 ("Audio"). MIDI (index
    // 1) stays reachable through automation / saved states, just not from here.
    if (auto* param = processorRef.apvts.getParameter (tr::ids::follow))
    {
        const int realIndex = followBox.getSelectedId() == 2 ? 2 : 0;
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) realIndex));
        param->endChangeGesture();
    }
}

void TonalResonatorAudioProcessorEditor::syncChordSource()
{
    // Mirror the raw parameter (presets / automation may move it). Only the
    // value 2 shows as "Audio"; anything else (Off or the hidden MIDI) shows
    // "Off". The popup is left alone while the user is picking.
    if (followParam == nullptr || followBox.isPopupActive())
        return;
    const int realIndex = juce::roundToInt (followParam->load (std::memory_order_relaxed));
    const int wantedId = realIndex == 2 ? 2 : 1;
    if (followBox.getSelectedId() != wantedId)
        followBox.setSelectedId (wantedId, juce::dontSendNotification);
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::applyChordSelection()
{
    // Combo item index == parameter index for every shown entry; the diatonic
    // "Scale" entry (the trailing parameter index) stays automation-only.
    if (auto* param = processorRef.apvts.getParameter (tr::ids::chord))
    {
        const int idx = juce::jlimit (0, tr::kNumChords - 2, chordBox.getSelectedItemIndex());
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) idx));
        param->endChangeGesture();
    }
}

void TonalResonatorAudioProcessorEditor::syncChordTemplate()
{
    // Mirror the raw parameter (presets / automation may move it). The hidden
    // "Scale" trailing index clamps onto the last shown template, as everywhere
    // else in the UI. The popup is left alone while the user is picking.
    if (chordParam == nullptr || chordBox.isPopupActive())
        return;
    const int idx = juce::jlimit (0, tr::kNumChords - 2,
                                  juce::roundToInt (chordParam->load (std::memory_order_relaxed)));
    if (chordBox.getSelectedItemIndex() != idx)
        chordBox.setSelectedItemIndex (idx, juce::dontSendNotification);
}

//==============================================================================
void TonalResonatorAudioProcessorEditor::applyFilterTypeSelection()
{
    // Combo item id == parameter index + 1 (ids 2..4 = LP / HP / BP). Index 0
    // ("Off", pre-v0.20) has no menu entry: the filter has its own switch.
    if (auto* param = processorRef.apvts.getParameter (tr::ids::filterType))
    {
        const int idx = juce::jlimit (1, 3, filterTypeBox.getSelectedId() - 1);
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) idx));
        param->endChangeGesture();
    }
}

void TonalResonatorAudioProcessorEditor::syncFilterType()
{
    // Mirror the raw parameter (presets / automation may move it). Index 0 is
    // the legacy "Off" value: nothing is selected then (the switch is off).
    // The popup is left alone while the user is picking.
    if (filterTypeBox.isPopupActive())
        return;
    if (auto* raw = processorRef.apvts.getRawParameterValue (tr::ids::filterType))
    {
        const int idx = juce::jlimit (0, 3, juce::roundToInt (raw->load (std::memory_order_relaxed)));
        const int wantedId = idx > 0 ? idx + 1 : 0;
        if (filterTypeBox.getSelectedId() != wantedId)
            filterTypeBox.setSelectedId (wantedId, juce::dontSendNotification);
    }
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

void TonalResonatorAudioProcessorEditor::applyTargetEnableState (bool force)
{
    const int target = targetParam == nullptr ? 0
        : juce::jlimit (0, 2, juce::roundToInt (targetParam->load (std::memory_order_relaxed)));
    if (! force && target == lastTarget)
        return;
    lastTarget = target;
    const bool chordTarget = target == 0;

    // Chord source (and the chord template) only act in the Chord target: dim
    // them and hide the live follow info otherwise. The NOTES columns follow
    // in updateNotesEnableState.
    followBox.setEnabled (chordTarget);
    followLabel.setColour (juce::Label::textColourId,
                           juce::Colour (chordTarget ? lnf.palette().muted : lnf.palette().faint));
    followLabel.repaint();
    chordBox.setEnabled (chordTarget);
    followInfoView.setVisible (chordTarget);
}

void TonalResonatorAudioProcessorEditor::updateScaleEnableState (bool force)
{
    // The scale combo participates via MIDI/audio follow, or directly in the
    // Scale/Chromatic targets. Timer-guarded like its siblings: without the
    // early exit the label would repaint at 30 Hz even at rest.
    const bool chordTarget = isChordTarget (targetParam);
    const int followIdx = followParam == nullptr ? 0
        : juce::roundToInt (followParam->load (std::memory_order_relaxed));
    const int state = (chordTarget ? 2 : 0) + (followIdx > 0 ? 1 : 0);
    if (! force && state == lastScaleState)
        return;
    lastScaleState = state;

    scaleBox.setEnabled (! chordTarget || followIdx > 0);
    scaleLabel.setColour (juce::Label::textColourId,
                          juce::Colour ((chordTarget && followIdx == 0) ? lnf.palette().faint
                                                                        : lnf.palette().muted));
    scaleLabel.repaint();
}

void TonalResonatorAudioProcessorEditor::updateNotesEnableState (bool force)
{
    // The 7TH column only participates on 7th chords (kChords numNotes == 4);
    // triads leave it dimmed and disabled. Non-chord targets dim ALL four
    // columns (their slots share gainRoot, edited via automation / the host -
    // the hint line below the grid says so).
    const bool chordTarget = isChordTarget (targetParam);
    const int chord = chordParam == nullptr ? 0
        : juce::jlimit (0, tr::kNumChords - 1,
                        juce::roundToInt (chordParam->load (std::memory_order_relaxed)));
    const bool seventhOn = tr::kChords[chord].numNotes >= 4;

    // v0.18: the 4th slot is the NINTH on add9 templates, not the seventh
    // v0.19: chord note names spelled by interval letters at the key root
    // (C + minor template -> "C Eb G"; C# major -> "C# E# G#"; add9's 4th slot
    // is spelled as a NINTH, not a seventh). All of it depends only on
    // (root, chord): rebuild the strings when either moves - the 30 Hz timer
    // must not allocate juce::Strings while the session is idle.
    {
        const int rootPcNow = juce::jlimit (0, 11, juce::roundToInt (
            processorRef.apvts.getRawParameterValue (tr::ids::root)->load (std::memory_order_relaxed)));
        // v0.20: the spelling override (0 auto, 1 sharps, 2 flats) also
        // rebuilds the names
        const int accIdx = juce::jlimit (0, 2, juce::roundToInt (
            processorRef.apvts.getRawParameterValue (tr::ids::keyAccidental)->load (std::memory_order_relaxed)));
        if (force || rootPcNow != notesCachedRootPc || chord != notesCachedChord
                || accIdx != notesCachedAcc)
        {
            notesCachedRootPc = rootPcNow;
            notesCachedChord = chord;
            notesCachedAcc = accIdx;
            roleHeader[3].setText (tr::kChords[chord].semitones[3] > 12 ? "9TH" : roleNames[3],
                                   juce::dontSendNotification);
            const bool minorChord = tr::kChords[chord].semitones[1] <= 3;
            const bool flats = accIdx == 2 ? true
                             : accIdx == 1 ? false
                             : tr::keyPrefersFlatsForChord (rootPcNow, minorChord);
            followInfoView.setNoteNames (
                tr::spellNote (rootPcNow, flats, tr::kSemiToSteps[0],
                               (rootPcNow + tr::kChords[chord].semitones[0] + 120) % 12),
                tr::spellNote (rootPcNow, flats, tr::kSemiToSteps[tr::kChords[chord].semitones[1] & 15],
                               (rootPcNow + tr::kChords[chord].semitones[1] + 120) % 12),
                tr::spellNote (rootPcNow, flats, tr::kSemiToSteps[tr::kChords[chord].semitones[2] & 15],
                               (rootPcNow + tr::kChords[chord].semitones[2] + 120) % 12),
                tr::spellNote (rootPcNow, flats, tr::kSemiToSteps[tr::kChords[chord].semitones[3] & 15],
                               (rootPcNow + tr::kChords[chord].semitones[3] + 120) % 12));
        }
    }

    if (! force && chordTarget == notesChordTarget && seventhOn == seventhColumnOn)
        return;
    notesChordTarget = chordTarget;
    seventhColumnOn = seventhOn;

    notesHintLabel.setVisible (! chordTarget);

    for (int i = 0; i < 4; ++i)
    {
        const bool enabled = chordTarget && (i != 3 || seventhOn);
        gainKnobs[i].setEnabled (enabled);
        allOctNoteButtons[i].setEnabled (enabled);
        roleHeader[i].setColour (juce::Label::textColourId,
                                 juce::Colour (enabled ? tr::kRoleColours[i] : lnf.palette().faint));
        roleHeader[i].repaint();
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
    // v0.20: a state that matches no factory preset (the host restored its own
    // parameters) leaves current < 0 - display the Default entry selected, an
    // empty combo looked broken (user request)
    if (current < 0 && presetBox.getSelectedId() == 0)
    {
        presetBox.setSelectedId (1, juce::dontSendNotification);   // display-only: "Default"
        lastSyncedPreset = current;
        return;
    }
    if (current == lastSyncedPreset)
        return;
    lastSyncedPreset = current;
    presetBox.setSelectedId (current + 1, juce::dontSendNotification);
}

void TonalResonatorAudioProcessorEditor::setTooltips()
{
    presetBox.setTooltip ("Factory preset - scroll to step");
    presetPrevButton.setTooltip ("Previous preset");
    presetNextButton.setTooltip ("Next preset");
    themeToggle.setTooltip ("Theme: dark / light");
    accentSwatch.setTooltip ("Accent colour: pick from menu");
    residualKnob.setTooltip ("Residual: level of the signal that does not resonate (100% = off)");

    keyBox.setTooltip ("Key: root note of the scale");
    targetBox.setTooltip ("Target: Chord = four chord slots; Scale = scale degrees; Chromatic = all 12 notes");
    scaleBox.setTooltip ("Scale: note set for the Scale target and for Follow harmonisation");
    chordBox.setTooltip ("Chord: interval template for the root / 3rd / 5th / 7th slots");
    octaveKnob.setTooltip ("Octave: transposes all resonator frequencies");
    followBox.setTooltip ("Follow: Off = static chord; Audio = retune the chord to the input pitch (sidechain if routed)");

    for (int i = 0; i < 4; ++i)
    {
        const auto roleName = juce::String (i == 3 ? "7TH/9TH" : roleNames[i]);
        gainKnobs[i].setTooltip (roleName + " gain: level of the slot (fine/spread: edit the node on the spectrum)");
        allOctNoteButtons[i].setTooltip (roleName + " all octaves: harmonics = octave series (f, 2f, 4f...)");
    }

    overtonesKnob.setTooltip ("Overtones: level offset of the harmonic series");
    widthStKnob.setTooltip ("Bandwidth: global resonator width in semitones");
    harmonicsKnob.setTooltip ("Harmonics: number of resonated harmonics per slot");
    rolloffKnob.setTooltip ("Rolloff: per-octave harmonic level decay");
    allOctButton.setTooltip ("All octaves: harmonics = octave series for every slot");
    harmSpreadButton.setTooltip ("Harmonic spread: every harmonic lands in its own octave band (overrides All Oct)");
    autoGainButton.setTooltip ("Auto gain: match the effect loudness to the input level");

    driveKnob.setTooltip ("Drive: pre-squash input gain");
    squashKnob.setTooltip ("Squash: depth of the downward compressor");
    shapeKnob.setTooltip ("Shape: crossfades the soft tanh curve into hard clipping");
    biasKnob.setTooltip ("Bias: shifts the clipper operating point (even harmonics)");
    makeupKnob.setTooltip ("Makeup: post-squash make-up gain");
    syncBox.setTooltip ("Sync: attack/release time base (Free / BPM / Note)");
    rateBox.setTooltip ("Rate: note division for BPM sync");
    attackKnob.setTooltip ("Attack: squash envelope attack time");
    releaseKnob.setTooltip ("Release: squash envelope release time");
    squashOnButton.setTooltip ("Squash on/off");

    mixKnob.setTooltip ("Mix: wet/dry blend");
    outputKnob.setTooltip ("Output: final level trim");

    filterTypeBox.setTooltip ("Filter type: low-pass / high-pass / band-pass (always pre-resonator)");
    filterOnButton.setTooltip ("Filter on/off");
    meter.setTooltip ("Output level: RMS bar, peak line (post-fader)");
    followInfoView.setTooltip ("Live chord notes, one per slot (spelled in the current key)");
    filterFreqKnob.setTooltip ("Filter cutoff frequency");
    filterQKnob.setTooltip ("Filter resonance (Q)");

    crushBitsKnob.setTooltip ("Crush bits: bit depth (16 = off)");
    crushRateKnob.setTooltip ("Crush rate: sample & hold rate");
    crushMixKnob.setTooltip ("Crush mix: bitcrusher wet amount");
    crushPosButton.setTooltip ("Crush position: pre resonator / post squash");
    crushOnButton.setTooltip ("Bitcrush on/off");
    crushScopeView.setTooltip ("Bitcrush scope: input (grey) vs crushed (accent) waveform");
}

void TonalResonatorAudioProcessorEditor::timerCallback()
{
    // Child components only: the meter/env/transfer/crush/follow views each
    // repaint just themselves (and only when their values moved) - never the
    // window.
    processorRef.publishPredictedSnapshotIfIdle();   // v0.20: keep the spectrum live while bypassed
    meter.update();
    envBar.update();
    transferView.update();
    crushScopeView.update();
    followInfoView.update();
    applySyncEnableState();
    applyTargetEnableState();
    updateScaleEnableState();
    updateNotesEnableState();
    syncChordSource();
    syncChordTemplate();
    syncFilterType();
    syncPresetSelection();
    syncKeyUI();
}

//==============================================================================
void EditorCanvas::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (lnfRef.palette().background));

    for (const auto& s : getSectionLayout())
    {
        // OUTPUT: the AUTO pill shares the title row - keep the centred
        // title clear of it.
        const int titleInset = std::strcmp (s.title, "OUTPUT") == 0 ? 66 : 0;
        lnfRef.drawSectionPanel (g, s.bounds.toFloat(), s.title, titleInset);
    }
}

void TonalResonatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    // The canvas draws background + section panels inside the scaled design
    // rect; this only fills the letterbox areas and satisfies the opaque
    // contract for the editor's own (window-sized) bounds.
    g.fillAll (juce::Colour (trgui::pal (*this).background));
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

    titleLabel.setBounds (10, 7, 170, 26);
    subtitleLabel.setBounds (188, 4, 500, 32);
    presetPrevButton.setBounds (696, 14, 22, 16);   // v0.20: a touch taller, a touch further from the box
    presetBox.setBounds (724, 8, 138, 28);
    presetNextButton.setBounds (868, 14, 22, 16);
    themeToggle.setBounds (892, 14, 38, 16);
    accentSwatch.setBounds (934, 14, 16, 16);

    spectrumView.setBounds (10, 44, 940, 268);

    const auto sections = getSectionLayout();

    // HARMONY (row 1): key + target, scale, chord, then the octave knob with
    // the chord source column.
    {
        auto a = sections[0].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);

        auto keyRow = a.removeFromTop (18);              a.removeFromTop (1);
        // v0.20: three-way - key letter, the accidental sign, target (the
        // Target combo stays wide enough for "Chromatic"; JUCE reserves ~30 px
        // of every combo for the arrow, hence the generous widths)
        keyBox.setBounds (keyRow.removeFromLeft (42));
        keyRow.removeFromLeft (2);
        keySpellBox.setBounds (keyRow.removeFromLeft (48));
        keyRow.removeFromLeft (2);
        targetBox.setBounds (keyRow);

        auto chordRow = a.removeFromTop (18);            a.removeFromTop (1);
        chordBox.setBounds (chordRow);

        // v0.11: SCALE sits beside CHORD SOURCE (it steers the diatonic follow
        // and the Scale target), both under pixel captions.
        auto captionRow = a.removeFromTop (9);           a.removeFromTop (1);
        scaleLabel.setBounds  (captionRow.removeFromLeft ((captionRow.getWidth() - 4) / 2));
        captionRow.removeFromLeft (4);
        followLabel.setBounds (captionRow);

        auto pairRow = a.removeFromTop (18);             a.removeFromTop (2);
        scaleBox.setBounds  (pairRow.removeFromLeft ((pairRow.getWidth() - 4) / 2));
        pairRow.removeFromLeft (4);
        followBox.setBounds (pairRow);

        auto bottom = a;
        octaveKnob.setBounds (bottom.removeFromLeft (64));
        bottom.removeFromLeft (6);
        followInfoView.setBounds (bottom);
    }

    // NOTES (row 1): four equal columns - role caption, GAIN knob (M) and the
    // "AO" LED under it. Non-chord targets dim every column and show the
    // one-line hint at the bottom.
    {
        auto a = sections[1].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        notesHintLabel.setBounds (a.removeFromBottom (10));
        a.removeFromBottom (2);

        constexpr int headerH = 10;   // role caption row
        constexpr int knobH   = 76;   // Knob M: dial 48 + value 12 + caption 9
        constexpr int ledH    = 14;   // "AO" LED row
        constexpr int gapH    = 3;
        const int blockH = headerH + gapH + knobH + gapH + ledH;
        auto block = a.withSizeKeepingCentre (a.getWidth(), blockH);

        auto headerRow = block.removeFromTop (headerH);
        block.removeFromTop (gapH);
        auto knobRow = block.removeFromTop (knobH);
        block.removeFromTop (gapH);
        auto ledRow = block;

        const int colW = a.getWidth() / 4;
        for (int i = 0; i < 4; ++i)
        {
            roleHeader[i].setBounds (headerRow.removeFromLeft (colW));
            gainKnobs[i].setBounds (knobRow.removeFromLeft (colW));
            allOctNoteButtons[i].setBounds (
                ledRow.removeFromLeft (colW).withSizeKeepingCentre (aoToggleWidth, aoToggleHeight));
        }
    }

    // RESONATOR (row 1): 2x3 grid - OVERTONES/WIDTH + the ALL OCT LED on top,
    // HARMONICS/ROLLOFF/RESIDUAL below (the full captions fit the 60 px cells)
    {
        auto a = sections[2].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        const int cellH  = a.getHeight() / 2;
        const int cellW3 = a.getWidth() / 3;
        overtonesKnob.setBounds ({ a.getX(), a.getY(), cellW3, cellH });
        widthStKnob.setBounds   ({ a.getX() + cellW3, a.getY(), cellW3, cellH });
        // Third cell of the top row holds TWO stacked LED pills: ALL OCT and
        // (v0.18) the harmonic spread - the cell is ~80 px tall, both fit.
        allOctButton.setBounds  (juce::Rectangle<int> (a.getX() + 2 * cellW3, a.getY(),
                                  a.getWidth() - 2 * cellW3, cellH)
                                  .withSizeKeepingCentre (49, 14).translated (0, -10));
        harmSpreadButton.setBounds (juce::Rectangle<int> (a.getX() + 2 * cellW3, a.getY(),
                                    a.getWidth() - 2 * cellW3, cellH)
                                    .withSizeKeepingCentre (49, 14).translated (0, 10));
        harmonicsKnob.setBounds ({ a.getX(),              a.getY() + cellH, cellW3, cellH });
        rolloffKnob.setBounds   ({ a.getX() + cellW3,     a.getY() + cellH, cellW3, cellH });
        residualKnob.setBounds  ({ a.getX() + 2 * cellW3, a.getY() + cellH, a.getWidth() - 2 * cellW3, cellH });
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

    // OUTPUT (row 2, v0.13): moved down right of the SQUASH scope - MIX and
    // OUTPUT side by side with an even gap, the level meter on the right
    {
        auto a = sections[7].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        meter.setBounds (a.removeFromRight (24));
        a.removeFromRight (4);
        const int gap = 6;
        const int cellW = (a.getWidth() - gap) / 2;
        mixKnob.setBounds    ({ a.getX(),             a.getY(), cellW, a.getHeight() });
        outputKnob.setBounds ({ a.getX() + cellW + gap, a.getY(), cellW, a.getHeight() });
    }

    // FILTER (row 2): the type combo spans the full width under the title
    // (v0.20: the "PRE-RES" caption is gone - the position is explained in the
    // filter tooltip).
    {
        auto a = sections[4].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        auto comboRow = a.removeFromTop (20);
        filterTypeBox.setBounds (comboRow);
        a.removeFromTop (2);
        filterFreqKnob.setBounds (a.removeFromLeft (a.getWidth() / 2));
        filterQKnob.setBounds (a);
    }

    // BITCRUSH (row 2): compact knobs + PRE/POST on the left, the mini scope
    // fills the right side of the section.
    {
        auto a = sections[5].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight);
        crushScopeView.setBounds (a.removeFromRight (180));
        a.removeFromRight (6);
        auto knobRow = a.removeFromTop (74);
        a.removeFromTop (2);
        // LED switch: PRE caption + pill + POST caption (17 + 4 + 34 + 4 + 23).
        crushPosButton.setBounds (a.removeFromTop (20).withSizeKeepingCentre (96, 14));   // v0.20: the POST caption needs its full zone

        crushBitsKnob.setBounds (knobRow.removeFromLeft (knobRow.getWidth() / 3));
        crushRateKnob.setBounds (knobRow.removeFromLeft (knobRow.getWidth() / 3));
        crushMixKnob.setBounds (knobRow);
    }

    // SQUASH scope (row 2)
    transferView.setBounds (sections[6].bounds.reduced (6).withTrimmedTop (TonalLookAndFeel::sectionTitleHeight));

    // Header LED toggles, right-aligned inside the section title rows.
    squashOnButton.setBounds ({ sections[3].bounds.getRight() - 38, sections[3].bounds.getY() + 1, 34, 14 });
    crushOnButton.setBounds  ({ sections[5].bounds.getRight() - 38, sections[5].bounds.getY() + 1, 34, 14 });
    filterOnButton.setBounds ({ sections[4].bounds.getRight() - 38, sections[4].bounds.getY() + 1, 34, 14 });
    autoGainButton.setBounds ({ sections[7].bounds.getRight() - 66, sections[7].bounds.getY() + 1, 64, 14 });   // v0.20: caption zone = width - 34, AUTO needs 23
}
