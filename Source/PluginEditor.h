#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>

#include "PluginProcessor.h"
#include "Parameters.h"
#include "GUI/LookAndFeel.h"
#include "GUI/LedPill.h"
#include "GUI/Knob.h"
#include "GUI/SpectrumView.h"
#include "GUI/LevelMeter.h"
#include "GUI/TransferView.h"
#include "GUI/CrushScopeView.h"

//==============================================================================
// The whole UI content at the fixed 960x640 design size. The editor keeps this
// child unclipped from window size changes by applying the scale transform
// HERE, not on the editor: an AudioProcessorEditor must keep the host's own
// transform (see AudioProcessorEditor::editorResized), and the peer compensates
// any top-level scaling anyway. Paints background + section panels; all
// controls live inside it at design coordinates.
class EditorCanvas : public juce::Component
{
public:
    explicit EditorCanvas (const TonalLookAndFeel& lnfRef) : lnfRef (lnfRef) {}

    void paint (juce::Graphics&) override;   // PluginEditor.cpp (needs the section layout)

private:
    const TonalLookAndFeel& lnfRef;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EditorCanvas)
};

//==============================================================================
// Bitmap-font plugin title ("RESOTONIC", pixel size 3) in the accent colour.
// Paints from the live palette, so theme/accent switches restyle it for free.
class PixelTitle : public juce::Component
{
public:
    PixelTitle() = default;

    void paint (juce::Graphics& g) override
    {
        TonalLookAndFeel::drawPixelTextCentred (g, getLocalBounds().toFloat(),
            "RESOTONIC", 3.0f, juce::Colour (trgui::pal (*this).accent));
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PixelTitle)
};

//==============================================================================
// Header micro-control: click flips dark / light; the pixel caption shows the
// current mode. The click itself is handled by the editor (see onClick).
class ThemeToggle : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    explicit ThemeToggle (const TonalLookAndFeel& lnfRef) : lnf (lnfRef)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto& pal = trgui::pal (*this);
        const auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (pal.inset));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colour (pal.frame));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        TonalLookAndFeel::drawPixelTextCentred (g, r, lnf.isLightTheme() ? "LIGHT" : "DARK",
                                                1.0f, juce::Colour (pal.text));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick != nullptr && e.mouseWasClicked())
            onClick();
    }

private:
    const TonalLookAndFeel& lnf;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ThemeToggle)
};

//==============================================================================
// Header micro-control: the current accent colour as a small swatch; clicking
// opens the accent picker menu (the editor builds it from trgui::kAccents).
class AccentSwatch : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    AccentSwatch() { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto& pal = trgui::pal (*this);
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (juce::Colour (pal.accent));
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (juce::Colour (pal.frame));
        g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.0f);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (onClick != nullptr && e.mouseWasClicked())
            onClick();
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AccentSwatch)
};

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
        const auto& pal = trgui::pal (*this);
        auto r = getLocalBounds().toFloat();
        g.setColour (juce::Colour (pal.inset));
        g.fillRoundedRectangle (r, 3.0f);

        const float v = juce::jlimit (0.0f, 1.0f, meters.env.load (std::memory_order_relaxed));
        if (v > 0.005f)
        {
            g.setColour (juce::Colour (pal.accent));
            g.fillRoundedRectangle (r.removeFromLeft (r.getWidth() * v), 3.0f);
        }
    }

private:
    tr::SquashMeters& meters;
    float lastEnv = -1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GraphicalEnvBar)
};

//==============================================================================
// MIDI-follow indicator: pitch class of each resonator slot, coloured per role,
// laid out as a 2x2 grid (root / 3rd on top, 5th / 7th below). An unused slot
// (nothing followed yet, or the 7th of a triad) shows a dimmed dash. update()
// copies the lock-free FollowInfo atomics on the editor timer; paint() only
// reads the cached copies (no allocations). Hidden entirely in non-Chord
// targets by the editor.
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
        const auto r = getLocalBounds().toFloat();
        const auto faint = juce::Colour (trgui::pal (*this).faint);
        for (int i = 0; i < tr::kMaxNotes; ++i)
        {
            const bool active = pc[i] >= 0 && pc[i] < 12;
            const auto cell = juce::Rectangle<float> (
                r.getX() + (float) (i % 2) * (r.getWidth() * 0.5f),
                r.getY() + (float) (i / 2) * 9.0f,
                r.getWidth() * 0.5f, 9.0f);
            TonalLookAndFeel::drawPixelTextCentred (g, cell,
                active ? tr::kNoteNames[pc[i]] : "-", 1.0f,
                active ? juce::Colour (tr::kRoleColours[i]) : faint);
        }
    }

private:
    tr::FollowInfo& info;
    int pc[tr::kMaxNotes] = {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FollowInfoView)
};

//==============================================================================
// RESOTONIC editor. The whole content is laid out at a fixed 960x640 design
// size and mapped to the actual window with a scale transform, so the window
// can be resized freely (bottom-right corner grip) between 0.75x and 2.5x.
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
    void applyTargetEnableState (bool force = false);
    void updateScaleEnableState();
    void updateNotesEnableState (bool force = false);
    void syncPresetSelection();
    void fillComboFromParameter (juce::ComboBox& box, const char* paramID);
    void setTooltips();

    // Theme / accent (v0.10): applies to the LnF, persists as APVTS state
    // properties ("theme", "accent") and repaints everything.
    void applyUiTheme (bool lightTheme, int accentIndex);
    void persistUiTheme();

    // v0.11: accent persistence moved from an int index to the accent NAME
    // ("accentName"); resolves the stored state to a current table index.
    int  resolveAccentFromState() const;

    // CHORD SOURCE (v0.10): the MIDI follow mode is cut from the UI, the 3-choice
    // parameter stays. The combo maps Off/Audio onto parameter indices 0/2.
    void applyChordSourceSelection();
    void syncChordSource();

    TonalResonatorAudioProcessor& processorRef;
    TonalLookAndFeel lnf;
    EditorCanvas canvas;   // all controls live in here (declared before them)

    // Header: pixel title, subtitle, presets, theme / accent micro-controls.
    PixelTitle titleLabel;
    juce::Label subtitleLabel;
    juce::ComboBox presetBox;
    ThemeToggle themeToggle { lnf };
    AccentSwatch accentSwatch;

    SpectrumView spectrumView;
    LevelMeter meter;

    // HARMONY
    juce::ComboBox keyBox, targetBox, scaleBox, chordBox, followBox;   // follow: Off / Audio (UI)
    juce::Label followLabel;      // pixel caption above the chord source combo
    juce::Label scaleLabel;       // pixel caption above the scale combo (beside CHORD SOURCE)
    // Two-position LED switch (v0.15): SQUASH Note trigger - PITCH (re-attack
    // on confirmed note changes) / ATTACK (transient fallback only; chords
    // never pump). Captions are drawn by the LnF (trPixelSwitch).
    LedPill squashTrigButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ToggleAttachment> squashTrigAttachment;

    Knob octaveKnob { "OCTAVE", Knob::Size::M };
    FollowInfoView followInfoView;

    // NOTES (v0.9: plain 4-column grid - role label over a GAIN knob (M) with
    // an "AO" LED under it. FINE/SPREAD live on the spectrum nodes, so there
    // is no role selector panel anymore; the 7TH column only lights on 7th
    // chords and every column dims on non-chord targets)
    juce::Label roleHeader[4];      // ROOT/3RD/5TH/7TH captions in the role colours
    Knob gainKnobs[4]  { { "GAIN", Knob::Size::M }, { "GAIN", Knob::Size::M },
                         { "GAIN", Knob::Size::M }, { "GAIN", Knob::Size::M } };
    LedPill allOctNoteButtons[4];   // per-role "AO" LED under each GAIN knob
    juce::Label notesHintLabel;     // non-chord targets: columns dim, global gain = ROOT

    // RESONATOR (2+3 knob grid + the global ALL OCT LED below; bottom-row
    // captions are shortened to fit the three narrow cells)
    Knob overtonesKnob { "OVERTONES", Knob::Size::M };
    Knob widthStKnob   { "WIDTH",     Knob::Size::M };
    Knob harmonicsKnob { "HARM",      Knob::Size::M };
    Knob rolloffKnob   { "ROLL",      Knob::Size::M };
    Knob residualKnob  { "RESID",     Knob::Size::M };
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
    juce::Label filterPreResLabel;   // "PRE-RES" pixel caption: the filter feeds the resonator
    juce::ComboBox filterTypeBox;
    Knob filterFreqKnob { "FREQ", Knob::Size::M };
    Knob filterQKnob    { "RES",  Knob::Size::M };
    Knob crushBitsKnob  { "BITS", Knob::Size::M };
    Knob crushRateKnob  { "RATE", Knob::Size::M };
    Knob crushMixKnob   { "MIX",  Knob::Size::M };
    LedPill crushOnButton;    // LED toggle in the section title
    LedPill crushPosButton;   // LED PRE/POST switch (captions both sides)
    TransferView transferView;
    CrushScopeView crushScopeView;   // mini bitcrush scope (publisher set in the ctor)

    juce::TooltipWindow tooltipWindow { nullptr, 400 };

    // Free window resize (0.75x..2.5x of the fixed 960x640 design size).
    juce::ComponentBoundsConstrainer resizeConstrainer;
    juce::ResizableCornerComponent resizeCorner { this, &resizeConstrainer };

    // Attachments must come after the controls they bind. Knob parameters are
    // bound by Knob::attach() itself; only combos and bare buttons are here.
    // The chord source combo is filled/written manually (see applyChordSourceSelection).
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        rootAttachment, targetAttachment, scaleAttachment, chordAttachment,
        syncAttachment, rateAttachment, filterTypeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        allOctAttachment, squashOnAttachment, crushOnAttachment, crushPosAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        allOctNoteAttachments[4];

    std::atomic<float>* syncParam = nullptr;
    std::atomic<float>* chordParam = nullptr;
    std::atomic<float>* followParam = nullptr;
    std::atomic<float>* targetParam = nullptr;
    bool applyingPreset = false;
    // Last preset index reflected in presetBox by syncPresetSelection(); the
    // timer only touches the combo when PresetManager::getCurrentPreset()
    // differs from this, so it never clobbers a fresh user pick.
    int lastSyncedPreset = -1;
    // Cached 7th-chord state for updateNotesEnableState(); starts "on" because
    // the constructor builds the 7TH column lit, so the first update applies
    // the dimming for a triad instead of early-returning.
    bool seventhColumnOn = true;
    // Cached enable-state inputs (timer-guarded so nothing churns at 30 Hz).
    bool notesChordTarget = true;
    int lastTarget = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessorEditor)
};
