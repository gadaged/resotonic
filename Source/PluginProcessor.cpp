#include "PluginProcessor.h"
#if ! defined (TR_OFFLINE_TEST)
 #include "PluginEditor.h"        // offline tests (TR_OFFLINE_TEST) build without the GUI
#else
 // offline tests build outside the plugin target: no JucePlugin_* defines exist
 #if ! defined (JucePlugin_VersionString)
  #define JucePlugin_VersionString "0.7.0-test"
 #endif
#endif

//==============================================================================
TonalResonatorAudioProcessor::TonalResonatorAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", tr::createParameterLayout()),
      presetManager (apvts)
{
    rootParam       = apvts.getRawParameterValue (tr::ids::root);
    octaveParam     = apvts.getRawParameterValue (tr::ids::octave);
    scaleParam      = apvts.getRawParameterValue (tr::ids::scale);
    chordParam      = apvts.getRawParameterValue (tr::ids::chord);
    followParam     = apvts.getRawParameterValue (tr::ids::follow);
    gainRootParam    = apvts.getRawParameterValue (tr::ids::gainRoot);
    gainThirdParam   = apvts.getRawParameterValue (tr::ids::gainThird);
    gainFifthParam   = apvts.getRawParameterValue (tr::ids::gainFifth);
    gainSeventhParam = apvts.getRawParameterValue (tr::ids::gainSeventh);
    fineRootParam    = apvts.getRawParameterValue (tr::ids::fineRoot);
    fineThirdParam   = apvts.getRawParameterValue (tr::ids::fineThird);
    fineFifthParam   = apvts.getRawParameterValue (tr::ids::fineFifth);
    fineSeventhParam = apvts.getRawParameterValue (tr::ids::fineSeventh);
    widthRootParam   = apvts.getRawParameterValue (tr::ids::widthRoot);
    widthThirdParam  = apvts.getRawParameterValue (tr::ids::widthThird);
    widthFifthParam  = apvts.getRawParameterValue (tr::ids::widthFifth);
    widthSeventhParam = apvts.getRawParameterValue (tr::ids::widthSeventh);
    overtonesParam  = apvts.getRawParameterValue (tr::ids::overtones);
    harmonicsParam  = apvts.getRawParameterValue (tr::ids::harmonics);
    rolloffParam    = apvts.getRawParameterValue (tr::ids::rolloff);
    widthParam      = apvts.getRawParameterValue (tr::ids::width);
    outputParam     = apvts.getRawParameterValue (tr::ids::output);
    mixParam        = apvts.getRawParameterValue (tr::ids::mix);
    driveParam      = apvts.getRawParameterValue (tr::ids::drive);
    squashParam     = apvts.getRawParameterValue (tr::ids::squash);
    shapeParam      = apvts.getRawParameterValue (tr::ids::shape);
    biasParam       = apvts.getRawParameterValue (tr::ids::bias);
    makeupParam     = apvts.getRawParameterValue (tr::ids::makeup);
    syncParam       = apvts.getRawParameterValue (tr::ids::sync);
    rateParam       = apvts.getRawParameterValue (tr::ids::rate);
    attackParam     = apvts.getRawParameterValue (tr::ids::attack);
    releaseParam    = apvts.getRawParameterValue (tr::ids::release);
    crushBitsParam  = apvts.getRawParameterValue (tr::ids::crushBits);
    crushRateParam  = apvts.getRawParameterValue (tr::ids::crushRate);
    crushMixParam   = apvts.getRawParameterValue (tr::ids::crushMix);
    crushPosParam   = apvts.getRawParameterValue (tr::ids::crushPos);
    filterTypeParam = apvts.getRawParameterValue (tr::ids::filterType);
    filterFreqParam = apvts.getRawParameterValue (tr::ids::filterFreq);
    filterQParam    = apvts.getRawParameterValue (tr::ids::filterQ);
    allOctParam     = apvts.getRawParameterValue (tr::ids::allOct);
    allOctRootParam    = apvts.getRawParameterValue (tr::ids::allOctRoot);
    allOctThirdParam   = apvts.getRawParameterValue (tr::ids::allOctThird);
    allOctFifthParam   = apvts.getRawParameterValue (tr::ids::allOctFifth);
    allOctSeventhParam = apvts.getRawParameterValue (tr::ids::allOctSeventh);
    squashOnParam   = apvts.getRawParameterValue (tr::ids::squashOn);
    crushOnParam    = apvts.getRawParameterValue (tr::ids::crushOn);
}

//==============================================================================
void TonalResonatorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate);
    bitcrush.prepare (sampleRate, samplesPerBlock);
    toneFilter.prepare (sampleRate);
    squash.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (squash.getLatencySamples());

    dryBuffer.setSize (2, juce::jmax (1, samplesPerBlock), false, false, true);
    dryBuffer.clear();

    followMono.setSize (1, juce::jmax (1, samplesPerBlock), false, false, true);
    followMono.clear();
    pitchFollow.prepare (sampleRate, samplesPerBlock);

    mixGain.reset (sampleRate, 0.02);
    mixGain.setCurrentAndTargetValue (juce::jlimit (0.0f, 100.0f, mixParam->load()) / 100.0f);
    dryPos = 0;

    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    meterSource.push (0.0f, 0.0f, 0.0f, 0.0f);
    heldCount = 0;
    lastFollowIdx = 0;
    lastMidiMs = 0.0;
}

bool TonalResonatorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    return in == out && (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void TonalResonatorAudioProcessor::removeHeldNote (int note) noexcept
{
    for (int i = 0; i < heldCount; ++i)
    {
        if (heldNotes[i] == note)
        {
            for (int j = i; j < heldCount - 1; ++j)
                heldNotes[j] = heldNotes[j + 1];
            --heldCount;
            return;
        }
    }
}

void TonalResonatorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples  = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    // dry copy of the raw input (the mix crossfades wet against unprocessed audio)
    for (int ch = 0; ch < numChannels; ++ch)
        dryBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

    // --- MIDI: LIFO stack of held notes for Follow mode + note-on flag for Squash ---
    bool noteOnHit = false;
    for (const auto meta : midiMessages)
    {
        const auto& msg = meta.getMessage();
        // velocity-0 note-ons are note-offs in disguise (some hosts, e.g. FL
        // Studio, use them); isNoteOn()/isNoteOff() ignore them by default
        if (msg.isNoteOff() || (msg.isNoteOn() && msg.getVelocity() == 0))
        {
            removeHeldNote (msg.getNoteNumber());
        }
        else if (msg.isNoteOn())
        {
            noteOnHit = true;
            lastMidiMs = juce::Time::getMillisecondCounterHiRes();
            const int note = msg.getNoteNumber();
            removeHeldNote (note);           // retrigger moves an existing note to the top
            if (heldCount < kHeldCapacity)
                heldNotes[heldCount++] = note;
        }
        else if (msg.isController()
                 && (msg.getControllerNumber() == 120 || msg.getControllerNumber() == 123))
        {
            heldCount = 0;                   // all notes off / all sound off
        }
    }

    // --- playhead ---
    double bpm = 120.0, ppq = 0.0;
    bool playheadValid = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (pos->getBpm().hasValue() && pos->getPpqPosition().hasValue())
            {
                bpm = *pos->getBpm();
                ppq = *pos->getPpqPosition();
                playheadValid = true;
            }

    // --- parameters -> control snapshot ---
    const int rootPc    = juce::jlimit (0, 11, juce::roundToInt (rootParam->load()));
    const int octave    = juce::jlimit (1, 6, juce::roundToInt (octaveParam->load()));
    const int scaleIdx  = juce::jlimit (0, tr::kNumScales - 1, juce::roundToInt (scaleParam->load()));
    const int chordIdx  = juce::jlimit (0, tr::kNumChords - 1, juce::roundToInt (chordParam->load()));
    // Follow Mode: 0 = Off, 1 = MIDI (LIFO stack), 2 = Audio (pitch detector)
    const int followIdx = juce::jlimit (0, 2, juce::roundToInt (followParam->load()));

    // --- audio follow: feed the pitch detector with the raw input (before
    // crushPre/filter, the same tap the dry mix is taken from) ---
    if (followIdx == 2)
    {
        if (lastFollowIdx != 2)              // (re-)entered Audio mode: drop any
            pitchFollow.reset();             // stale lock from a previous pass
        auto* mono = followMono.getWritePointer (0);
        const float invCh = 1.0f / (float) numChannels;
        for (int i = 0; i < numSamples; ++i)
        {
            float s = buffer.getReadPointer (0)[i];
            if (numChannels > 1)
                s += buffer.getReadPointer (1)[i];
            mono[i] = s * invCh;
        }
        pitchFollow.process (mono, numSamples);
    }
    lastFollowIdx = followIdx;

    tr::ControlSnapshot cs;
    cs.noteGainsDb[0] = gainRootParam->load();
    cs.noteGainsDb[1] = gainThirdParam->load();
    cs.noteGainsDb[2] = gainFifthParam->load();
    cs.noteGainsDb[3] = gainSeventhParam->load();
    const float fineCents[tr::kMaxNotes] = { fineRootParam->load(), fineThirdParam->load(),
                                             fineFifthParam->load(), fineSeventhParam->load() };
    cs.widthMults[0] = widthRootParam->load();
    cs.widthMults[1] = widthThirdParam->load();
    cs.widthMults[2] = widthFifthParam->load();
    cs.widthMults[3] = widthSeventhParam->load();
    cs.overtonesDb  = overtonesParam->load();
    cs.rolloffDbOct = rolloffParam->load();
    cs.widthSt      = widthParam->load();
    cs.numHarmonics = juce::jlimit (1, tr::kMaxHarmonics, juce::roundToInt (harmonicsParam->load()));

    // --- harmony: follow a pitch class (MIDI or Audio), else static chord ---
    // semis[n] < 0 marks a disabled slot (triads have no 7th); the resonator
    // band group then passes audio through untouched.
    int semis[tr::kMaxNotes] = {};
    int followDegree = -1;               // published to the GUI (-1 = not following)

    int followPc = -1;                   // pitch class relative to the key root
    if (followIdx == 1 && heldCount > 0)
    {
        // LIFO top: the most recent note still held
        const int latest = heldNotes[heldCount - 1];
        followPc = ((latest - rootPc) % 12 + 12) % 12;
    }
    else if (followIdx == 2 && pitchFollow.isActive())
    {
        // detector returns an absolute pitch class; harmonisation is relative
        followPc = ((pitchFollow.getPitchClass() - rootPc) % 12 + 12) % 12;
    }

    if (followPc >= 0)
    {
        followDegree = tr::followPcToSemitones (followPc, scaleIdx, chordIdx, semis);
    }
    else if (tr::kChords[chordIdx].diatonic)
    {
        int degs[tr::kMaxNotes];
        tr::diatonicChordDegrees (0, false, degs);   // static "Scale" chord: tonic = degree 0
        for (int n = 0; n < tr::kMaxNotes; ++n)
            semis[n] = degs[n] < 0 ? -1 : tr::degreeToSemitone (scaleIdx, degs[n]);
    }
    else
    {
        tr::templateChordSemitones (chordIdx, semis);
    }

    const double baseMidi = 12.0 * (octave + 1) + rootPc;   // e.g. C3 -> MIDI 48
    for (int n = 0; n < tr::kMaxNotes; ++n)
    {
        if (semis[n] < 0)
        {
            cs.noteFreqs[n] = 0.0f;      // slot off: engine passes the band through
            continue;
        }
        cs.noteFreqs[n] = (float) (tr::midiToFreq (baseMidi + semis[n])
                                   * std::pow (2.0, fineCents[n] / 1200.0));
    }

    // --- publish the actual resonator notes / follow degree to the GUI ---
    for (int n = 0; n < tr::kMaxNotes; ++n)
    {
        const int pc = semis[n] < 0 ? -1 : (((int) baseMidi + semis[n]) % 12 + 12) % 12;
        followInfo.pc[n].store (pc, std::memory_order_relaxed);
    }
    followInfo.degree.store (followDegree, std::memory_order_relaxed);

    // --- engine chain: crushPre -> tone -> resonator -> squash -> crushPost ---
    // octave-series mode: global switch OR per-note toggle
    const bool globalAllOct = allOctParam->load() >= 0.5f;
    const bool perNoteAllOct[tr::kMaxNotes] =
    {
        allOctRootParam->load()    >= 0.5f,
        allOctThirdParam->load()   >= 0.5f,
        allOctFifthParam->load()   >= 0.5f,
        allOctSeventhParam->load() >= 0.5f,
    };
    engine.setMode (globalAllOct, perNoteAllOct);

    // crushOn bypasses the whole stage: it has no latency, so skipping is safe
    const bool crushOn = crushOnParam->load() >= 0.5f;
    if (crushOn)
        bitcrush.setParams (crushBitsParam->load(), crushRateParam->load(), crushMixParam->load() / 100.0f);
    toneFilter.setParams (juce::jlimit (0, 3, juce::roundToInt (filterTypeParam->load())),
                          filterFreqParam->load(), filterQParam->load());

    const int crushPos = juce::jlimit (0, 1, juce::roundToInt (crushPosParam->load()));
    if (crushOn && crushPos == 0)
        bitcrush.process (buffer);
    toneFilter.process (buffer);

    engine.process (buffer, cs, snapshotPub);

    squash.setParams (driveParam->load(), squashParam->load(), shapeParam->load(), biasParam->load(),
                      makeupParam->load(),
                      juce::jlimit (0, 2, juce::roundToInt (syncParam->load())),
                      juce::jlimit (0, 16, juce::roundToInt (rateParam->load())),
                      attackParam->load(), releaseParam->load(),
                      squashOnParam->load() >= 0.5f);
    squash.process (buffer, noteOnHit, bpm, ppq, playheadValid);
    squashMeters.grDb.store      (squash.grDb.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.env.store       (squash.env.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.t.store         (squash.t.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.shape.store     (squash.shape.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.driveGain.store (squash.driveGain.load (std::memory_order_relaxed), std::memory_order_relaxed);

    if (crushOn && crushPos == 1)
        bitcrush.process (buffer);

    // --- wet/dry mix + output gain ---
    mixGain.setTargetValue (juce::jlimit (0.0f, 100.0f, mixParam->load()) / 100.0f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    // The wet path is delayed by the squash oversampling latency; the global
    // dry path must be delayed by the same amount or 0 < mix < 100 % combs.
    const int dryDelayLen = juce::jlimit (0, kDryDelayCap - 1, squash.getLatencySamples());

    float* outPtrs[2] = { numChannels > 0 ? buffer.getWritePointer (0) : nullptr,
                          numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    // samples outer / channels inner: the shared mix/output ramps must advance
    // exactly once per sample and stay identical on every channel
    for (int i = 0; i < numSamples; ++i)
    {
        const float mg = mixGain.getNextValue();
        const float og = outputGain.getNextValue();

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float dry = dryBuffer.getReadPointer (ch)[i];
            if (dryDelayLen > 0)
            {
                dryDelay[ch][dryPos] = dry;
                dry = dryDelay[ch][(dryPos - dryDelayLen + kDryDelayCap) & (kDryDelayCap - 1)];
            }
            outPtrs[ch][i] = (mg * outPtrs[ch][i] + (1.0f - mg) * dry) * og;
        }

        dryPos = (dryPos + 1) & (kDryDelayCap - 1);
    }

    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    // --- meters (post-fader) ---
    float rms[2] = { 0.0f, 0.0f }, peak[2] = { 0.0f, 0.0f };
    for (int ch = 0; ch < numChannels; ++ch)
    {
        const auto* p = buffer.getReadPointer (ch);
        double sum = 0.0;
        float pk = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            const float v = p[i];
            sum += (double) v * (double) v;
            pk = juce::jmax (pk, std::abs (v));
        }
        rms[ch]  = (float) std::sqrt (sum / (double) numSamples);
        peak[ch] = pk;
    }
    meterSource.push (rms[0], numChannels > 1 ? rms[1] : rms[0],
                      peak[0], numChannels > 1 ? peak[1] : peak[0]);

    // --- spectrum feed (mono downmix, written in <=2048 sample chunks) ---
    constexpr int kSpecChunk = 2048;
    float monoBuf[kSpecChunk];
    const float* chanPtrs[2] = { buffer.getReadPointer (0),
                                 numChannels > 1 ? buffer.getReadPointer (1) : nullptr };
    for (int start = 0; start < numSamples; start += kSpecChunk)
    {
        const int n = juce::jmin (kSpecChunk, numSamples - start);
        for (int i = 0; i < n; ++i)
        {
            float s = chanPtrs[0][start + i];
            if (chanPtrs[1] != nullptr)
                s += chanPtrs[1][start + i];
            monoBuf[i] = s / (float) numChannels;
        }
        spectrumFifo.write (monoBuf, n);
    }
}

//==============================================================================
juce::AudioProcessorEditor* TonalResonatorAudioProcessor::createEditor()
{
#if defined (TR_OFFLINE_TEST)
    return nullptr;                  // offline tests never open the editor
#else
    return new TonalResonatorAudioProcessorEditor (*this);
#endif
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
        presetManager.markExternalState();   // the combo no longer matches a factory preset
    }
}

//==============================================================================
// Factory function required by the JUCE plugin wrappers
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TonalResonatorAudioProcessor();
}
