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
        // v0.20: the pixel logo renders ONCE into an integer-resolution image
        // and is blitted 1:1 at a snapped device position - pixel-perfect at
        // any window scale (drawing through the scaled canvas anti-aliased the
        // cells into mush at fractional zooms).
        const auto& pal = trgui::pal (*this);
        const juce::Colour col (pal.accent);
        const float s = TonalLookAndFeel::deviceScaleOf (*this);
        const int cell = juce::jmax (1, (int) std::round (s * 3.0f));
        if (img.isNull() || imgCell != cell || imgCol != col.getARGB())
        {
            constexpr const char* text = "RESOTONIC";
            constexpr int numChars = 9;                // sizeof() on the pointer would be 8!
            const int w = numChars * 6 * cell - cell;
            img = juce::Image (juce::Image::ARGB, w, 7 * cell, true);
            juce::Graphics ig (img);
            juce::Path p;
            float gx = 0.0f;
            for (int i = 0; i < numChars; ++i)
            {
                TonalLookAndFeel::addPixelGlyph (p, (juce::juce_wchar) text[i], gx, 0.0f, (float) cell);
                gx += 6.0f * cell;
            }
            ig.setColour (col);
            ig.fillPath (p);
            imgCol = col.getARGB();
            imgCell = cell;
        }
        // blit 1:1 in device space: undo the canvas scale and land on whole
        // device pixels, vertically centred in the component
        const float bh = (float) getHeight();
        const auto org = localPointToGlobal (juce::Point<float> (0, 0));
        const auto dev = localPointToGlobal (getLocalBounds().toFloat().getPosition());
        const float devX = std::floor (dev.x + ((float) getWidth() * s - img.getWidth()) * 0.5f);
        const float devY = std::floor (dev.y + (bh * s - (float) img.getHeight()) * 0.5f);
        const auto t = juce::AffineTransform::scale (1.0f / s, 1.0f / s)
                           .translated ((devX - org.x) / s, (devY - org.y) / s);
        g.drawImageTransformed (img, t);
    }

private:
    juce::Image img;
    juce::uint32 imgCol = 0;
    int imgCell = 0;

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
        const auto r = trgui::pixelSnapRect (*this, getLocalBounds().toFloat());
        g.setColour (juce::Colour (pal.inset));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (juce::Colour (pal.frame));
        g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        g.setFont (juce::Font (juce::FontOptions (10.0f)));
        g.setColour (juce::Colour (pal.text));
        g.drawFittedText (lnf.isLightTheme() ? "LIGHT" : "DARK", r.toNearestInt(),
                          juce::Justification::centred, 1);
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
            auto cell = juce::Rectangle<float> (
                r.getX() + (float) (i % 2) * (r.getWidth() * 0.5f),
                r.getY() + (float) (i / 2) * (r.getHeight() * 0.5f),
                r.getWidth() * 0.5f, r.getHeight() * 0.5f);
            cell = trgui::pixelSnapRect (*this, cell);
            g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
            g.setColour (active ? juce::Colour (tr::kRoleColours[i]) : faint);
            g.drawFittedText (active ? nameText[i] : "-", cell.toNearestInt(),
                              juce::Justification::centred, 1);
        }
    }

        void setNoteNames (const juce::String& n0, const juce::String& n1,
                           const juce::String& n2, const juce::String& n3) noexcept
        {
            nameText[0] = n0; nameText[1] = n1; nameText[2] = n2; nameText[3] = n3;
        }

    private:
        tr::FollowInfo& info;
        int pc[tr::kMaxNotes] = {};
        juce::String nameText[4];    // v0.19: interval-letter spelled names (Eb, E#, Gb...)

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FollowInfoView)
};

//==============================================================================
// Preset combo with wheel stepping: scroll up = next, down = previous, only
// while the popup is closed (the open menu scrolls itself). The editor
// installs onWheelStep, so stepping reuses the same apply path as the
// prev/next pills.

//==============================================================================
// v0.20: the custom preset popup with VECTOR text. Families are laid out as
// COMPLETE blocks (header + all its presets inside one column), so a category
// header can never be orphaned at a column break - the stock menu's flow left
// SQUASH's header behind at the bottom of a column. Colours come from a
// palette COPY (a callout's own LnF chain may be the default JUCE one).
class PresetMenuPanel : public juce::Component
{
public:
    struct Item  { int id; juce::String name; };
    struct Family { juce::String name; juce::Array<Item> items; };
    using Families = juce::Array<Family>;

    PresetMenuPanel (const Families& fams, int selectedPresetId,
                     const trgui::Palette& p, std::function<void (int)> pick)
        : palette (p), currentId (selectedPresetId), onPick (std::move (pick))
    {
        buildLayout (fams);
    }

    ~PresetMenuPanel() override
    {
        if (onClose)
            onClose();
    }

    void setOnClose (std::function<void()> f) { onClose = std::move (f); }

    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colour (palette.inset));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        g.setColour (juce::Colour (palette.frame));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 4.0f, 1.0f);

        for (int i = 0; i < rows.size(); ++i)
        {
            const auto& r = rows.getReference (i);
            const auto snapped = trgui::pixelSnapRect (*this, r.bounds);
            if (i == hoverRow && ! r.header)
            {
                g.setColour (juce::Colour (palette.frame));
                g.fillRect (snapped);
            }
            g.setFont (juce::Font (juce::FontOptions (r.header ? 11.0f : 13.0f)
                                       .withStyle (r.header ? "Bold" : "Regular")));
            g.setColour (juce::Colour (r.id == currentId && ! r.header ? palette.accent
                                            : r.header ? palette.muted : palette.text));
            g.drawFittedText (r.label, snapped.toNearestInt(),
                              juce::Justification::centredLeft, 1);
            if (r.header)
            {
                g.setColour (juce::Colour (palette.frame).withAlpha (0.45f));
                g.fillRect (snapped.getX() + 6.0f, snapped.getBottom() - 2.0f,
                            snapped.getWidth() - 12.0f, 1.0f);
            }
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const int hit = rowAt (e.position);
        if (hit != hoverRow)
        {
            hoverRow = hit;
            repaint();
        }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (hoverRow != -1)
        {
            hoverRow = -1;
            repaint();
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int hit = rowAt (e.position);
        if (hit < 0 || rows.getReference (hit).header)
            return;
        const int id = rows.getReference (hit).id;
        if (onPick)
            onPick (id);
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

private:
    struct Row { juce::Rectangle<float> bounds; juce::String label; int id; bool header; };

    int rowAt (juce::Point<float> pos) const
    {
        for (int i = 0; i < rows.size(); ++i)
            if (rows.getReference (i).bounds.contains (pos))
                return i;
        return -1;
    }

    void buildLayout (const Families& fams)
    {
        constexpr float rowH = 26.0f, headerH = 30.0f, famGap = 8.0f, pad = 8.0f, colGap = 12.0f;
        int maxChars = 8;
        for (const auto& f : fams)
        {
            maxChars = juce::jmax (maxChars, (int) f.name.length());
            for (const auto& it : f.items)
                maxChars = juce::jmax (maxChars, (int) it.name.length());
        }
        const float colW = (float) maxChars * 7.5f + 26.0f;

        // total content height -> pick 1-3 columns so the panel fits the screen
        float total = 0.0f;
        for (const auto& f : fams)
            total += headerH + f.items.size() * rowH + famGap;
        const auto screen = juce::Desktop::getInstance().getDisplays()
                                .getPrimaryDisplay()->userArea.toFloat();
        int columns = 1;
        while (columns < 3 && total / (float) columns > screen.getHeight() - 160.0f)
            ++columns;
        const float target = juce::jmax (total / (float) columns, headerH + rowH + famGap);

        // greedy pack: whole families per column, a new column starts when the
        // current one would exceed the target (and only between families)
        float colX = pad;
        float y = pad, colMax = 0.0f;
        int used = 1;
        for (const auto& f : fams)
        {
            const float block = headerH + f.items.size() * rowH;
            if (y > pad && y - pad + block > target && used < columns)
            {
                colMax = juce::jmax (colMax, y - pad + famGap);
                colX += colW + colGap;
                y = pad;
                ++used;
            }
            rows.add ({ { colX, y, colW, headerH - 6.0f }, f.name, 0, true });
            y += headerH;
            for (const auto& it : f.items)
            {
                rows.add ({ { colX, y, colW, rowH }, it.name, it.id, false });
                y += rowH;
            }
            y += famGap;
        }
        colMax = juce::jmax (colMax, y - pad);
        setSize ((int) (pad + used * colW + (used - 1) * colGap + pad),
                 (int) (pad + colMax + pad - famGap + 2.0f));
    }

    const trgui::Palette palette;
    int currentId = 0;
    std::function<void (int)> onPick;
    std::function<void()> onClose;
    juce::Array<Row> rows;
    int hoverRow = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetMenuPanel)
};

class PresetBox : public juce::ComboBox
{
public:
    PresetBox() = default;

    std::function<void (int delta)> onWheelStep;
    // v0.20: the editor builds the family data for the custom preset panel -
    // each family stays whole inside one column (no orphaned headers)
    std::function<void (PresetMenuPanel::Families&)> fillMenu;

    void resized() override
    {
        juce::ComboBox::resized();
        // v0.20: the stock combo text label hugs the left border AND is created
        // lazily by lookAndFeelChanged - after setSelectedId ran, so its text
        // would stay empty forever. Size it explicitly (air on both sides) and
        // sync the text from the current selection.
        for (auto* c : getChildren())
            if (auto* l = dynamic_cast<juce::Label*> (c))
            {
                l->setBounds (getLocalBounds().reduced (6, 2).removeFromRight (getWidth() - 36));
                l->setText (getText(), juce::dontSendNotification);
                l->setColour (juce::Label::backgroundColourId, juce::Colours::red);   // PROBE
                l->setColour (juce::Label::textColourId, juce::Colours::yellow);      // PROBE
                l->setOpaque (false);
            }
        for (auto* c : getChildren())
            {
                auto nm = c->getName();
                c->getProperties().set ("probe", 1);
                (void) nm;
            }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (onWheelStep == nullptr || isPopupActive() || wheel.deltaY == 0.0f)
            return;
        onWheelStep (wheel.deltaY > 0.0f ? 1 : -1);
    }

    void showPopup() override
    {
        if (fillMenu == nullptr)
        {
            juce::ComboBox::showPopup();
            return;
        }
        PresetMenuPanel::Families families;
        fillMenu (families);
        if (families.isEmpty())
        {
            juce::ComboBox::showPopup();
            return;
        }
        auto* panel = new PresetMenuPanel (families, getSelectedId(), trgui::pal (*this),
                                           [safe = juce::Component::SafePointer<juce::ComboBox> (this)] (int id)
                                           {
                                               if (safe == nullptr)
                                                   return;
                                               safe->setSelectedId (id, juce::sendNotificationAsync);
                                           });
        panel->setOnClose ([safe = juce::Component::SafePointer<PresetBox> (this)]
                           {
                               if (safe == nullptr)
                                   return;
                               // clear the stock combo latch (isPopupActive) so
                               // wheel stepping works again
                               safe->hidePopup();
                           });
        juce::CallOutBox::launchAsynchronously (std::unique_ptr<juce::Component> (panel),
                                                getScreenBounds(), nullptr);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetBox)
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
    void updateScaleEnableState (bool force = false);
    void updateNotesEnableState (bool force = false);
    void syncPresetSelection();
    // v0.20: the key NOTE/SIGN pair <-> chromatic root parameter
    void syncKeyFromUi();
    void syncKeyUI();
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

    // CHORD template combo: written manually like the chord source combo - with
    // 9 items against the 10-choice parameter a ComboBoxAttachment would map
    // through the normalized value and distort every chord from Sus2 upwards.
    void applyChordSelection();
    void syncChordTemplate();

    TonalResonatorAudioProcessor& processorRef;
    TonalLookAndFeel lnf;
    EditorCanvas canvas;   // all controls live in here (declared before them)

    // Header: pixel title, subtitle, presets, theme / accent micro-controls.
    PixelTitle titleLabel;
    juce::Label subtitleLabel;
    PresetBox presetBox;
    LedPill presetPrevButton { "<" };   // preset stepping pills flanking the combo
    LedPill presetNextButton { ">" };
    ThemeToggle themeToggle { lnf };
    AccentSwatch accentSwatch;

    SpectrumView spectrumView;
    LevelMeter meter;

    // HARMONY
    juce::ComboBox keyBox, targetBox, scaleBox, chordBox, followBox;   // follow: Off / Audio (UI)
    juce::ComboBox keySpellBox;   // v0.20: key/chord accidental spelling (Auto / Sharps / Flats)
    juce::Label followLabel;      // pixel caption above the chord source combo
    juce::Label scaleLabel;       // pixel caption above the scale combo (beside CHORD SOURCE)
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

    // RESONATOR (2x3 grid: OVERTONES/WIDTH + the ALL OCT LED on top,
    // HARMONICS/ROLLOFF/RESIDUAL below)
    Knob overtonesKnob { "OVERTONES", Knob::Size::M };
    Knob widthStKnob   { "WIDTH",     Knob::Size::M };
    Knob harmonicsKnob { "HARMONICS", Knob::Size::M };
    Knob rolloffKnob   { "ROLLOFF",   Knob::Size::M };
    Knob residualKnob  { "RESIDUAL",  Knob::Size::M };
    LedPill allOctButton;   // LED toggle with slide animation
    LedPill harmSpreadButton;   // v0.18: every harmonic into its own octave band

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
    LedPill filterOnButton;   // v0.20: the FILTER on switch (the "Off" combo entry is gone)
    GraphicalEnvBar envBar;

    // OUTPUT
    Knob mixKnob    { "MIX",    Knob::Size::L };
    Knob outputKnob { "OUTPUT", Knob::Size::L };
    LedPill autoGainButton;   // v0.18: match wet loudness to the dry input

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
    // The chord source and chord template combos are filled/written manually
    // (see applyChordSourceSelection / applyChordSelection); the key NOTE/SIGN
    // pair too (v0.20 - the pair maps onto the chromatic root parameter).
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>
        targetAttachment, scaleAttachment,
        syncAttachment, rateAttachment, filterTypeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        allOctAttachment, harmSpreadAttachment, squashOnAttachment, crushOnAttachment,
        crushPosAttachment, autoGainAttachment, filterOnAttachment;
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
    // Cached (root, chord) of the last built note-name spellings; -1 forces
    // the first build (the spellings are juce::Strings - rebuild only on change).
    int notesCachedRootPc = -1;
    int notesCachedChord = -1;
    int notesCachedAcc = -1;      // v0.20: key-spelling override index (rebuilds the names too)
    // Cached (chordTarget, followIdx>0) pair for updateScaleEnableState(),
    // packed as 2*chordTarget + hasFollow; -1 forces the first application.
    int lastScaleState = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessorEditor)
};
