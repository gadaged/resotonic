#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "PluginProcessor.h"
#include "Parameters.h"
#include "GUI/LookAndFeel.h"
#include "GUI/LedPill.h"
#include "GUI/Knob.h"
#include "GUI/SpectrumView.h"
#include "GUI/LevelMeter.h"
#include "GUI/TransferView.h"

//==============================================================================
// Tiny filled bar visualising the squash envelope (0..1). update() (editor
// timer) repaints only when the envelope value actually moved; paint() stays
// stateless and reads the atomic directly.
class GraphicalEnvBar : public juce::Component
{
public:
    explicit GraphicalEnvBar (tr::SquashMeters& metersRef) : meters (metersRef) {}

    void update()
    {
        const float v = juce::jlimit (0.0f, 1.0f, meters.env.load (std::memory_order_relaxed));
        if (v != lastEnv)
        {
            lastEnv = v;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (trgui::inset));
        g.fillRoundedRectangle (r, 3.0f);

        const float v = juce::jlimit (0.0f, 1.0f, meters.env.load (std::memory_order_relaxed));
        if (v > 0.005f)
        {
            g.setColour (juce::Colour (trgui::accent));
            g.fillRoundedRectangle (r.removeFromLeft (r.getWidth() * v), 3.0f);
        }
    }

private:
    tr::SquashMeters& meters;
    float lastEnv = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphicalEnvBar)
};

//==============================================================================
// MIDI-follow indicator: pitch class of each resonator slot, coloured per role.
// An unused slot (nothing followed yet, or the 7th of a triad) shows a dimmed
// dash. update() copies the lock-free FollowInfo atomics on the editor timer;
// paint() only reads the cached copies (no allocations).
class FollowInfoView : public juce::Component
{
public:
    explicit FollowInfoView (tr::FollowInfo& infoRef) : info (infoRef)
    {
        for (auto& p : pc)
            p = -1;
    }

    void update()
    {
        bool changed = false;
        for (int i = 0; i < tr::kMaxNotes; ++i)
        {
            const int v = info.pc[i].load (std::memory_order_relaxed);
            if (v != pc[i])
            {
                pc[i] = v;
                changed = true;
            }
        }
        if (changed)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        for (int i = 0; i < tr::kMaxNotes; ++i)
        {
            const bool active = pc[i] >= 0 && pc[i] < 12;
            TonalLookAndFeel::drawPixelTextCentred (g, r.removeFromTop (9),
                active ? tr::kNoteNames[pc[i]] : "-", 1.0f,
                juce::Colour (active ? tr::kRoleColours[i] : trgui::faint));
        }
    }

private:
    tr::FollowInfo& info;
    int pc[tr::kMaxNotes] = {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FollowInfoView)
};

//==============================================================================
class TonalResonatorAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TonalResonatorAudioProcessorEditor (TonalResonatorAudioProcessor&);
    ~TonalResonatorAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void applySyncEnableState();
    void updateScaleEnableState();
    void updateSeventhColumn();
    void syncPresetSelection();
    void fillComboFromParameter (juce::ComboBox& box, const char* paramID);

    TonalResonatorAudioProcessor& processorRef;
    TonalLookAndFeel lnf;

    juce::Label titleLabel, subtitleLabel;
    juce::ComboBox presetBox;

    SpectrumView spectrumView;
    LevelMeter meter;

    // HARMONY
    juce::ComboBox keyBox, scaleBox, chordBox, followBox;   // follow: Off / MIDI / Audio
    juce::Label scaleHintLabel;   // explains when the scale combo is active
    juce::Label followLabel;      // pixel caption above the follow combo
    Knob octaveKnob { "OCTAVE", Knob::Size::M };
    FollowInfoView followInfoView;

    // NOTES (columns: root / 3rd / 5th / 7th; the 7th column dims on triads)
    juce::Label roleHeader[4];
    Knob gainKnobs[4]  { { "GAIN",  Knob::Size::S }, { "GAIN",  Knob::Size::S },
                         { "GAIN",  Knob::Size::S }, { "GAIN",  Knob::Size::S } };
    Knob fineKnobs[4]  { { "FINE",  Knob::Size::S }, { "FINE",  Knob::Size::S },
                         { "FINE",  Knob::Size::S }, { "FINE",  Knob::Size::S } };
    Knob widthKnobs[4] { { "WIDTH", Knob::Size::S }, { "WIDTH", Knob::Size::S },
                         { "WIDTH", Knob::Size::S }, { "WIDTH", Knob::Size::S } };
    LedPill allOctNoteButtons[4];   // per-note "AO" toggle under each WIDTH knob

    // RESONATOR (2x2 knobs + the global ALL OCT LED below)
    Knob overtonesKnob { "OVERTONES", Knob::Size::M };
    Knob widthStKnob   { "WIDTH",     Knob::Size::M };
    Knob harmonicsKnob { "HARMONICS", Knob::Size::M };
    Knob rolloffKnob   { "ROLLOFF",   Knob::Size::M };
    LedPill allOctButton;   // LED toggle with slide animation

    // SQUASH (4x2 knob grid: 7 knobs, envelope bar in the last cell)
    juce::ComboBox syncBox, rateBox;
    Knob driveKnob   { "DRIVE",   Knob::Size::M };
    Knob squashKnob  { "SQUASH",  Knob::Size::M };
    Knob shapeKnob   { "SHAPE",   Knob::Size::M };
    Knob makeupKnob  { "MAKEUP",  Knob::Size::M };
    Knob attackKnob  { "ATTACK",  Knob::Size::M };
    Knob releaseKnob { "RELEASE", Knob::Size::M };
    Knob biasKnob    { "BIAS",    Knob::Size::M };
    LedPill squashOnButton;   // LED toggle in the section title
    GraphicalEnvBar envBar;

    // OUTPUT
    Knob mixKnob    { "MIX",    Knob::Size::L };
    Knob outputKnob { "OUTPUT", Knob::Size::L };

    // Row 2: FILTER / BITCRUSH / SQUASH scope
    juce::ComboBox filterTypeBox;
    Knob filterFreqKnob { "FREQ", Knob::Size::M };
    Knob filterQKnob    { "RES",  Knob::Size::M };
    Knob crushBitsKnob  { "BITS", Knob::Size::M };
    Knob crushRateKnob  { "RATE", Knob::Size::M };
    Knob crushMixKnob   { "MIX",  Knob::Size::M };
    LedPill crushOnButton;    // LED toggle in the section title
    LedPill crushPosButton;   // LED PRE/POST switch (captions both sides)
    TransferView transferView;

    // Attachments must come after the controls they bind. Knob parameters are
    // bound by Knob::attach() itself; only combos and bare buttons are here.
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        rootAttachment, scaleAttachment, chordAttachment, followAttachment,
        syncAttachment, rateAttachment, filterTypeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        allOctAttachment,
        squashOnAttachment, crushOnAttachment, crushPosAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        allOctNoteAttachments[4];

    std::atomic<float>* syncParam = nullptr;
    std::atomic<float>* chordParam = nullptr;
    std::atomic<float>* followParam = nullptr;
    bool applyingPreset = false;
    // Last preset index reflected in presetBox by syncPresetSelection(); the
    // timer only touches the combo when PresetManager::getCurrentPreset()
    // differs from this, so it never clobbers a fresh user pick.
    int lastSyncedPreset = -1;
    // Cached 7th-chord state for updateSeventhColumn(); starts "on" because the
    // constructor builds the 7TH header lit, so the first update applies the
    // dimming for a triad instead of early-returning.
    bool seventhColumnOn = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessorEditor)
};
