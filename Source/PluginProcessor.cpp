#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
TonalResonatorAudioProcessor::TonalResonatorAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    rootParam      = apvts.getRawParameterValue ("root");
    octaveParam    = apvts.getRawParameterValue ("octave");
    chordParam     = apvts.getRawParameterValue ("chord");
    gainRootParam  = apvts.getRawParameterValue ("gainRoot");
    gainThirdParam = apvts.getRawParameterValue ("gainThird");
    gainFifthParam = apvts.getRawParameterValue ("gainFifth");
    overtonesParam = apvts.getRawParameterValue ("overtones");
    harmonicsParam = apvts.getRawParameterValue ("harmonics");
    widthParam     = apvts.getRawParameterValue ("width");
    outputParam    = apvts.getRawParameterValue ("output");
}

juce::AudioProcessorValueTreeState::ParameterLayout TonalResonatorAudioProcessor::createParameterLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    juce::StringArray noteNames;
    for (const auto* name : kNoteNames)
        noteNames.add (name);

    layout.add (std::make_unique<juce::AudioParameterChoice> ("root", "Key", noteNames, 0));
    layout.add (std::make_unique<juce::AudioParameterInt>    ("octave", "Octave", 1, 6, 3));
    layout.add (std::make_unique<juce::AudioParameterChoice> ("chord", "Chord", juce::StringArray { "Minor", "Major" }, 0));

    layout.add (std::make_unique<juce::AudioParameterFloat> ("gainRoot",  "Root Gain", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 6.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> ("gainThird", "3rd Gain",  juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 6.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> ("gainFifth", "5th Gain",  juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 6.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> ("overtones", "Overtones", juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));
    layout.add (std::make_unique<juce::AudioParameterInt>   ("harmonics", "Harmonics", 1, kMaxHarmonics, 6));
    layout.add (std::make_unique<juce::AudioParameterFloat> ("width",     "Width",     juce::NormalisableRange<float> (0.3f, 3.0f, 0.01f), 1.0f));
    layout.add (std::make_unique<juce::AudioParameterFloat> ("output",    "Output",    juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f));

    return layout;
}

//==============================================================================
void TonalResonatorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    currentSampleRate = sampleRate;

    for (int ch = 0; ch < 2; ++ch)
        for (int b = 0; b < kMaxBands; ++b)
        {
            bands[ch][b].reset();
            bands[ch][b].setPassthrough();
        }

    for (auto& g : bandGainDb)
        g = 0.0f;

    for (auto& f : glideFreq)
        f = 0.0f;
    glideQ = 0.0f;

    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));
}

bool TonalResonatorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void TonalResonatorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    // --- read parameters ---
    const int  rootNote = juce::jlimit (0, 11, juce::roundToInt (rootParam->load()));
    const int  octave   = juce::jlimit (1, 6, juce::roundToInt (octaveParam->load()));
    const bool major    = chordParam->load() >= 0.5f;

    const float noteGainDb[kMaxNotes] = { gainRootParam->load(), gainThirdParam->load(), gainFifthParam->load() };
    const float overtoneDb = overtonesParam->load();
    const int   numHarm    = juce::jlimit (1, kMaxHarmonics, juce::roundToInt (harmonicsParam->load()));
    const float widthSt    = widthParam->load();
    const float outDb      = outputParam->load();

    // --- musical math ---
    const int noteOffsets[kMaxNotes] = { 0, major ? 4 : 3, 7 };

    const double rootMidi = 12.0 * (octave + 1) + rootNote;              // e.g. C3 -> MIDI 48
    const double rootFreq = 440.0 * std::pow (2.0, (rootMidi - 69.0) / 12.0);

    float targetNoteFreq[kMaxNotes];
    for (int n = 0; n < kMaxNotes; ++n)
        targetNoteFreq[n] = (float) rootFreq * std::pow (2.0f, noteOffsets[n] / 12.0f);

    // Q from bandwidth in semitones: BW(f0) = f0 * (2^(st/24) - 2^(-st/24))
    const float targetQ = juce::jlimit (1.5f, 40.0f,
        1.0f / (std::pow (2.0f, widthSt / 24.0f) - std::pow (2.0f, -widthSt / 24.0f)));

    const float nyquistLimit = (float) currentSampleRate * kNyquistGate;

    outputGain.setTargetValue (juce::Decibels::decibelsToGain (outDb));

    float* channelData[2] = { numChannels > 0 ? buffer.getWritePointer (0) : nullptr,
                              numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    // Coefficients are refreshed in sub-block chunks so that gain/freq/Q smoothing runs at
    // a roughly constant wall-clock rate regardless of the host buffer size (no zipper).
    int start = 0;
    while (start < numSamples)
    {
        const int chunk = juce::jmin (kCoeffUpdateBlock, numSamples - start);
        const float alpha = 1.0f - std::exp (-(float) chunk / (kSmoothingTauSec * (float) currentSampleRate));

        // glide note base frequencies in the log domain (musically even) and Q linearly
        for (int n = 0; n < kMaxNotes; ++n)
        {
            float f = glideFreq[n];
            if (f <= 0.0f)
                f = targetNoteFreq[n];                                    // first run after prepare
            else if (std::abs (f - targetNoteFreq[n]) > 0.01f)
                f *= std::pow (targetNoteFreq[n] / f, alpha);
            else
                f = targetNoteFreq[n];
            glideFreq[n] = f;
        }

        if (glideQ <= 0.0f)
            glideQ = targetQ;
        else if (std::abs (glideQ - targetQ) > 0.001f)
            glideQ += alpha * (targetQ - glideQ);
        else
            glideQ = targetQ;

        // --- update band coefficients ---
        int band = 0;
        for (int n = 0; n < kMaxNotes; ++n)
        {
            for (int h = 1; h <= kMaxHarmonics; ++h, ++band)
            {
                const float freq = glideFreq[n] * (float) h;

                // Bands only boost, never cut: a negative-gain peaking band is a wide
                // notch, which reads as a muffled "behind glass" sound.
                float targetDb = 0.0f;
                if (h <= numHarm && freq < nyquistLimit)
                {
                    targetDb = juce::jlimit (0.0f, 24.0f,
                        noteGainDb[n] + (h > 1 ? overtoneDb - 20.0f * std::log10 ((float) h) : 0.0f));
                }

                float g = bandGainDb[band] + alpha * (targetDb - bandGainDb[band]);
                if (std::abs (g) < 0.01f && std::abs (targetDb) < 0.01f)
                    g = targetDb;
                bandGainDb[band] = g;

                // Gate near 0 dB: an idle band converges to identity and is bypassed
                // within 0.1 dB of passthrough — no clicks on either transition.
                for (int ch = 0; ch < 2; ++ch)
                {
                    if (g > kGateEpsDb) bands[ch][band].setPeaking ((float) currentSampleRate, freq, glideQ, g);
                    else                bands[ch][band].setPassthrough();
                }
            }
        }

        // --- audio: samples outer / channels inner, so the output-gain ramp advances
        // exactly once per sample and is identical on every channel ---
        for (int i = start; i < start + chunk; ++i)
        {
            const float gain = outputGain.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
            {
                float x = channelData[ch][i];
                auto& chain = bands[ch];
                for (int b = 0; b < kMaxBands; ++b)
                    x = chain[b].process (x);
                channelData[ch][i] = x * gain;
            }
        }

        start += chunk;
    }

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
}

//==============================================================================
juce::AudioProcessorEditor* TonalResonatorAudioProcessor::createEditor()
{
    return new TonalResonatorAudioProcessorEditor (*this);
}

void TonalResonatorAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("version", JucePlugin_VersionString, nullptr);   // for future state-format migrations
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void TonalResonatorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (const auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        // States saved before the "version" attribute load as-is (same format);
        // future format migrations branch on xml->getStringAttribute ("version").
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
    }
}

//==============================================================================
// Factory function required by the JUCE plugin wrappers
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TonalResonatorAudioProcessor();
}
