#include "Parameters.h"

namespace tr
{

namespace
{
juce::StringArray toList (const char* const* names, int num)
{
    juce::StringArray result;
    for (int i = 0; i < num; ++i)
        result.add (names[i]);
    return result;
}
} // namespace

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using namespace juce;
    using FloatAttrs = AudioParameterFloatAttributes;

    AudioProcessorValueTreeState::ParameterLayout layout;

    auto addFloat = [&layout] (const char* id, const char* name,
                               NormalisableRange<float> range, float defaultValue,
                               FloatAttrs attrs = {})
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, 1 }, name, std::move (range), defaultValue, std::move (attrs)));
    };

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::root, 1 }, "Key", toList (kNoteNames, 12), 0));
    layout.add (std::make_unique<AudioParameterInt> (
        ParameterID { ids::octave, 1 }, "Octave", 1, 6, 3));

    StringArray scaleNames;
    for (const auto& s : kScales)
        scaleNames.add (s.name);
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::scale, 1 }, "Scale", scaleNames, 0));

    StringArray chordNames;
    for (const auto& c : kChords)
        chordNames.add (c.name);
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::chord, 1 }, "Chord", chordNames, 0));

    // v0.5: bool -> choice (Off / MIDI / Audio). Indices 0/1 keep the old
    // false/true meaning, so pre-v0.5 states load unchanged.
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::follow, 1 }, "Follow Mode", StringArray { "Off", "MIDI", "Audio" }, 0));

    // defaults are all neutral: a freshly loaded plugin passes audio unchanged
    addFloat (ids::gainRoot,    "Root Gain", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);
    addFloat (ids::gainThird,   "3rd Gain",  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);
    addFloat (ids::gainFifth,   "5th Gain",  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);
    addFloat (ids::gainSeventh, "7th Gain",  NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);

    addFloat (ids::fineRoot,    "Root Fine", NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f, FloatAttrs().withLabel (" ct"));
    addFloat (ids::fineThird,   "3rd Fine",  NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f, FloatAttrs().withLabel (" ct"));
    addFloat (ids::fineFifth,   "5th Fine",  NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f, FloatAttrs().withLabel (" ct"));
    addFloat (ids::fineSeventh, "7th Fine",  NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f, FloatAttrs().withLabel (" ct"));

    NormalisableRange<float> widthMultRange (0.25f, 4.0f, 0.01f);   // 1.0 sits at the knob centre
    widthMultRange.setSkewForCentre (1.0f);
    addFloat (ids::widthRoot,    "Root Width", widthMultRange, 1.0f, FloatAttrs().withLabel (" \u00d7"));
    addFloat (ids::widthThird,   "3rd Width",  widthMultRange, 1.0f, FloatAttrs().withLabel (" \u00d7"));
    addFloat (ids::widthFifth,   "5th Width",  widthMultRange, 1.0f, FloatAttrs().withLabel (" \u00d7"));
    addFloat (ids::widthSeventh, "7th Width",  widthMultRange, 1.0f, FloatAttrs().withLabel (" \u00d7"));

    addFloat (ids::overtones, "Overtones", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);
    layout.add (std::make_unique<AudioParameterInt> (
        ParameterID { ids::harmonics, 1 }, "Harmonics", 1, kMaxHarmonics, 6));
    // v0.7: the resonator no longer clamps band gains at 0 dB (negative gains
    // are notches now), so rolloff values decay the overtone series into real
    // cuts. Default 0 keeps a freshly loaded plugin bit-transparent.
    addFloat (ids::rolloff, "Rolloff", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f, FloatAttrs().withLabel (" dB/oct"));
    addFloat (ids::width,   "Width",   NormalisableRange<float> (0.3f, 3.0f, 0.01f), 1.0f, FloatAttrs().withLabel (" st"));

    addFloat (ids::output, "Output", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f);
    addFloat (ids::mix,    "Mix",    NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, FloatAttrs().withLabel (" %"));

    addFloat (ids::drive,  "Drive",  NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f, FloatAttrs().withLabel (" dB"));
    addFloat (ids::squash, "Squash", NormalisableRange<float> (0.0f, 36.0f, 0.1f, 1.5f), 0.0f, FloatAttrs().withLabel (" dB"));
    addFloat (ids::shape,  "Shape",  NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.3f,
              FloatAttrs().withStringFromValueFunction (
                  [] (float v, int) { return String (roundToInt (v * 100.0f)) + " %"; }));
    // v0.7: curve asymmetry - shifts the clipper operating point, even
    // harmonics / saw-like timbre (the wet-path DC blocker removes the offset)
    addFloat (ids::bias,   "Bias",   NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f);
    addFloat (ids::makeup, "Makeup", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 0.0f, FloatAttrs().withLabel (" dB"));

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::sync, 1 }, "Sync", StringArray { "Free", "BPM", "Note" }, 0));
    // v0.5: rebuilt largest -> smallest (feedback list reads top-down, 4/1 and
    // 2/1 lead). NOTE: indices shifted vs v0.4 - saved states and presets
    // written before v0.5 need a rate index remap.
    // v0.9: dotted divisions show the middle dot again (v0.7 used a plain
    // ASCII dot); the string is built at runtime from the codepoint so the
    // source file's encoding can never corrupt the glyph. Order / indices
    // unchanged.
    const juce::String rateDot = juce::String::charToString ((juce::juce_wchar) 0x00B7);
    auto dotted = [&rateDot] (const char* base) { return juce::String (base) + rateDot; };
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::rate, 1 }, "Rate",
        StringArray { "4/1", "2/1", "1/1", dotted ("1/1"), "1/2", dotted ("1/2"),
                      "1/4", dotted ("1/4"), "1/8", dotted ("1/8"),
                      "1/16", dotted ("1/16"), "1/32", dotted ("1/32"),
                      "1/4T", "1/8T", "1/16T" }, 8));

    addFloat (ids::attack,  "Attack",  NormalisableRange<float> (1.0f, 200.0f, 1.0f, 1.5f), 10.0f, FloatAttrs().withLabel (" ms"));
    addFloat (ids::release, "Release", NormalisableRange<float> (10.0f, 2000.0f, 1.0f, 1.5f), 150.0f, FloatAttrs().withLabel (" ms"));

    addFloat (ids::crushBits, "Crush Bits", NormalisableRange<float> (1.0f, 16.0f, 1.0f), 16.0f);
    NormalisableRange<float> crushRateRange (500.0f, 48000.0f, 1.0f);
    crushRateRange.setSkewForCentre (4000.0f);
    addFloat (ids::crushRate, "Crush Rate", crushRateRange, 48000.0f, FloatAttrs().withLabel (" Hz"));
    addFloat (ids::crushMix,  "Crush Mix",  NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, FloatAttrs().withLabel (" %"));
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::crushPos, 1 }, "Crush Position", StringArray { "Pre", "Post" }, 0));

    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::filterType, 1 }, "Filter Type", StringArray { "Off", "LP", "HP", "BP" }, 1));
    NormalisableRange<float> filterFreqRange (20.0f, 20000.0f, 1.0f);
    filterFreqRange.setSkewForCentre (1000.0f);
    addFloat (ids::filterFreq, "Filter Freq", filterFreqRange, 20000.0f, FloatAttrs().withLabel (" Hz"));
    addFloat (ids::filterQ,    "Filter Q",    NormalisableRange<float> (0.5f, 8.0f, 0.01f), 0.71f);

    // v0.4 toggles: squash/crush have their own on switches (transparency is
    // guaranteed by squash 0 dB / crushMix 0 %, but skipping is cheaper)
    // v0.7: the invert toggle is gone - a cut is just a negative gain; allOct
    // gained per-note overrides (effective mode = global || per-note)
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::allOct, 1 }, "All Oct", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::allOctRoot, 1 }, "Root All Oct", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::allOctThird, 1 }, "3rd All Oct", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::allOctFifth, 1 }, "5th All Oct", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::allOctSeventh, 1 }, "7th All Oct", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::squashOn, 1 }, "Squash On", true));
    // v0.12: default true with mix 100 % - bits 16 / rate nyquist keep the
    // stage transparent, but it is engaged out of the box
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::crushOn, 1 }, "Crush On", true));

    // v0.8 additions live at the end of the list: existing parameter indices
    // (and the saved-state / preset formats) must never shift
    // Target: which set the resonator slots cover - Chord (up to 4 notes with
    // per-note gain/fine/width), Scale (all degrees, shared root params) or
    // Chromatic (all 12 pitch classes, shared root params)
    // v0.9: the diatonic toggle is gone - chord mode always uses the fixed
    // chord template (follow mode still harmonises diatonically)
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::target, 1 }, "Target", StringArray { "Chord", "Scale", "Chromatic" }, 0));

    // v0.12, appended last (parameter indices never shift): level of whatever
    // the resonator chain passes at unity - everything the band gains do not
    // lift. 100 % = off; 0 % = only the resonant excess remains
    addFloat (ids::residual, "Residual", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
              FloatAttrs().withLabel (" %"));

    // v0.15, appended last: SQUASH Note trigger - on = Pitch (re-attack on
    // confirmed note changes, for legato/mono material), off = Attack (only
    // the transient fallback fires - held chords never pump)
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::squashTrigPitch, 1 }, "Squash Pitch Trig", false));

    // v0.18, appended last: RESONATOR harmonic spread - keeps the real
    // harmonic series (non-chord partials included) but re-places every
    // harmonic h into its own octave band, so partials of different notes
    // cannot pile up in one octave region. Overrides ALL OCT when both are on.
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::harmSpread, 1 }, "Harmonic Spread", false));

    // v0.18, appended last: match the wet path loudness to the dry input
    // (slow trimmed compensation, +/-24 dB guard)
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::autoGain, 1 }, "Auto Gain", false));

    // v0.20, appended last: the KEY/CHORD spelling override - Auto keeps the
    // musically conventional accidental per key (the old behaviour), Sharps /
    // Flats force the spelling (an explicit Eb major, D# minor etc.)
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::keyAccidental, 1 }, "Key Spelling",
        StringArray { "Auto", "Sharps", "Flats" }, 0));

    // v0.20, appended last: the filter's own on switch (the "Off" combo entry
    // is gone from the UI; false = the filter bypassed, as "Off" did)
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::filterOn, 1 }, "Filter On", false));

    addFloat (ids::seriesPos, "Series", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
              FloatAttrs().withLabel (" %"));
    addFloat (ids::spreadAmt, "Spread Amount", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
              FloatAttrs().withLabel (" %"));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::crushTune, 1 }, "Bitcrush Follow", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::crushDifference, 1 }, "Bitcrush Clock Difference", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::crushNotes, 1 }, "Bitcrush Notes Only", false));
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ids::tremoloOn, 1 }, "Tremolo On", false));
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ids::tremoloRate, 1 }, "Tremolo Rate",
        StringArray { "1/2", "1/4", "1/8", "1/16", "1/8T" }, 2));
    addFloat (ids::tremoloDepth, "Tremolo Depth", NormalisableRange<float> (0.0f, 100.0f, 1.0f),
              50.0f, FloatAttrs().withLabel (" %"));

    return layout;
}

void addMissingParameterDefaults (juce::ValueTree& state)
{
    const auto addIfMissing = [&state] (const char* id, float value)
    {
        if (state.getChildWithProperty ("id", id).isValid())
            return;

        juce::ValueTree parameter ("PARAM");
        parameter.setProperty ("id", id, nullptr);
        parameter.setProperty ("value", value, nullptr);
        state.appendChild (parameter, nullptr);
    };
    addIfMissing (ids::seriesPos, 0.0f);
    addIfMissing (ids::spreadAmt, 100.0f);
    addIfMissing (ids::crushTune, 0.0f);
    addIfMissing (ids::crushDifference, 0.0f);
    addIfMissing (ids::crushNotes, 0.0f);
    addIfMissing (ids::tremoloOn, 0.0f);
    addIfMissing (ids::tremoloRate, 2.0f);
    addIfMissing (ids::tremoloDepth, 50.0f);
}

} // namespace tr
