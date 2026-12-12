#include "PluginProcessor.h"
#include "GUI/LookAndFeel.h"     // trgui accent tables for the state theme merge (header-only, offline builds lack PluginEditor.h)
#if ! defined (TR_OFFLINE_TEST)
 #include "PluginEditor.h"        // offline tests (TR_OFFLINE_TEST) build without the GUI
#else
 // offline tests build outside the plugin target: no JucePlugin_* defines exist
 // (keep in sync with the VERSION file: states written by the test must carry
 // a CURRENT version, the state-format migrations gate on it)
 #if ! defined (JucePlugin_VersionString)
  #define JucePlugin_VersionString "0.21.0-test"
 #endif
#endif

namespace
{
// Must match the CrushScopeFrame array length (Parameters.h)
constexpr int kCrushScopeLen = 160;

// Host automation / modulators can push NaN into a parameter; jlimit passes
// NaN through and one NaN poisons every smoothing state it reaches (a NaN
// bandGainDb never recovers). Replace non-finite values with the parameter's
// neutral default so the DSP never sees them.
inline float finiteOr (float v, float neutral) noexcept
{
    return std::isfinite (v) ? v : neutral;
}

// ">= major.minor" for the state "version" attribute ("0.20.1"): a plain
// double parse would rank 0.10 below 0.9. Missing/empty = legacy state.
inline bool stateVersionAtLeast (const juce::String& version, int major, int minor)
{
    if (version.isEmpty())
        return false;
    const int maj = version.upToFirstOccurrenceOf (".", false, false).getIntValue();
    const int min = version.fromFirstOccurrenceOf (".", false, false)
                      .upToFirstOccurrenceOf (".", false, false).getIntValue();
    return maj != major ? maj > major : min >= minor;
}

// Push the last kCrushScopeLen samples of the mono-downmixed main bus into a
// rolling scope window. Blocks >= 160 overwrite it with their tail; shorter
// blocks shift + append, so the window always holds the most recent samples.
// Allocation-free (stack scratch + memmove), audio-thread safe.
void pushScopeTap (float* dst, const juce::AudioBuffer<float>& src,
                   int numChannels, int numSamples) noexcept
{
    const int n = juce::jmin (numSamples, kCrushScopeLen);
    float tmp[kCrushScopeLen];
    const float* c0 = src.getReadPointer (0) + (numSamples - n);
    if (numChannels > 1)
    {
        const float* c1 = src.getReadPointer (1) + (numSamples - n);
        for (int i = 0; i < n; ++i)
            tmp[i] = 0.5f * (c0[i] + c1[i]);
    }
    else
    {
        std::copy_n (c0, n, tmp);
    }

    if (n >= kCrushScopeLen)
    {
        std::copy_n (tmp, kCrushScopeLen, dst);
    }
    else
    {
        std::memmove (dst, dst + n, (size_t) (kCrushScopeLen - n) * sizeof (float));
        std::copy_n (tmp, n, dst + kCrushScopeLen - n);
    }
}
}

//==============================================================================
TonalResonatorAudioProcessor::TonalResonatorAudioProcessor()
    // v0.8: optional sidechain input bus (disabled by default). When the host
    // feeds it and Follow = Audio is selected, the pitch follower taps the
    // sidechain instead of the main input (see processBlock).
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", tr::createParameterLayout()),
      presetManager (apvts)
{
    rootParam       = apvts.getRawParameterValue (tr::ids::root);
    octaveParam     = apvts.getRawParameterValue (tr::ids::octave);
    scaleParam      = apvts.getRawParameterValue (tr::ids::scale);
    residualParam   = apvts.getRawParameterValue (tr::ids::residual);
    squashTrigPitchParam = apvts.getRawParameterValue (tr::ids::squashTrigPitch);
    chordParam      = apvts.getRawParameterValue (tr::ids::chord);
    followParam     = apvts.getRawParameterValue (tr::ids::follow);
    targetParam     = apvts.getRawParameterValue (tr::ids::target);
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
    crushTuneParam  = apvts.getRawParameterValue (tr::ids::crushTune);
    crushDifferenceParam = apvts.getRawParameterValue (tr::ids::crushDifference);
    crushMixParam   = apvts.getRawParameterValue (tr::ids::crushMix);
    crushPosParam   = apvts.getRawParameterValue (tr::ids::crushPos);
    crushNotesParam = apvts.getRawParameterValue (tr::ids::crushNotes);
    filterTypeParam = apvts.getRawParameterValue (tr::ids::filterType);
    filterOnParam   = apvts.getRawParameterValue (tr::ids::filterOn);
    filterFreqParam = apvts.getRawParameterValue (tr::ids::filterFreq);
    filterQParam    = apvts.getRawParameterValue (tr::ids::filterQ);
    allOctParam     = apvts.getRawParameterValue (tr::ids::allOct);
    allOctRootParam    = apvts.getRawParameterValue (tr::ids::allOctRoot);
    allOctThirdParam   = apvts.getRawParameterValue (tr::ids::allOctThird);
    allOctFifthParam   = apvts.getRawParameterValue (tr::ids::allOctFifth);
    allOctSeventhParam = apvts.getRawParameterValue (tr::ids::allOctSeventh);
    squashOnParam   = apvts.getRawParameterValue (tr::ids::squashOn);
    crushOnParam    = apvts.getRawParameterValue (tr::ids::crushOn);
    harmSpreadParam = apvts.getRawParameterValue (tr::ids::harmSpread);
    seriesParam = apvts.getRawParameterValue (tr::ids::seriesPos);
    spreadAmountParam = apvts.getRawParameterValue (tr::ids::spreadAmt);
    autoGainParam   = apvts.getRawParameterValue (tr::ids::autoGain);
    tremoloOnParam = apvts.getRawParameterValue (tr::ids::tremoloOn);
    tremoloRateParam = apvts.getRawParameterValue (tr::ids::tremoloRate);
    tremoloDepthParam = apvts.getRawParameterValue (tr::ids::tremoloDepth);
}

//==============================================================================
void TonalResonatorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    // A host that hands over a non-positive / non-finite rate or block size
    // breaks every rate-derived coefficient (division by zero -> NaN bands
    // that never recover). Nothing sensible can be computed from such a
    // request, so fall back to conventional values and stay alive.
    if (! (sampleRate > 0.0) || ! std::isfinite (sampleRate))
        sampleRate = 48000.0;
    if (samplesPerBlock <= 0)               // 0 announced samples would mute every real block
        samplesPerBlock = 512;
    runSampleRate = sampleRate;
    displaySampleRate.store (sampleRate, std::memory_order_relaxed);

    engine.prepare (sampleRate);
    crushPre.prepare (sampleRate, samplesPerBlock);
    crushPost.prepare (sampleRate, samplesPerBlock);
    crushNotes.prepare (sampleRate, samplesPerBlock);
    toneFilter.prepare (sampleRate);
    squash.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (squash.getLatencySamples());

    dryBuffer.setSize (2, juce::jmax (1, samplesPerBlock), false, false, true);
    dryBuffer.clear();
    resonantLayer.setSize (2, samplesPerBlock, false, false, true);

    followMono.setSize (1, juce::jmax (1, samplesPerBlock), false, false, true);
    followMono.clear();
    pitchFollow.prepare (sampleRate, samplesPerBlock);

    mixGain.reset (sampleRate, 0.02);
    mixGain.setCurrentAndTargetValue (juce::jlimit (0.0f, 100.0f, finiteOr (mixParam->load(), 100.0f)) / 100.0f);
    dryPos = 0;
    for (auto& channel : dryDelay)
        std::fill_n (channel, kDryDelayCap, 0.0f);
    blockClockSec = monoStreakSec = 0.0;
    retrigTimesIdx = 0;
    retrigFuseBlown = false;
    std::fill (std::begin (retrigTimes), std::end (retrigTimes), -1.0e9);
    lastPitchSidechain = false;

    autoTrimLin = autoTrimTargetLin = 1.0f;
    autoTrimAlpha = (float) -std::expm1 (-1.0 / (0.5 * sampleRate));
    autoPowerAlpha = (float) -std::expm1 (-1.0 / (0.05 * sampleRate));
    dryPower = wetPower = 0.0;
    autoGainCountdown = 0;
    wasBypassed = false;
    bypassRecovery.reset (sampleRate, 0.005);
    bypassRecovery.setCurrentAndTargetValue (1.0f);

    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (finiteOr (outputParam->load(), 0.0f)));
    tremoloPhase = 0.0;
    tremoloReduction = 0.0f;
    tremoloSmoothing = (float) -std::expm1 (-1.0 / (0.0015 * sampleRate));

    meterSource.push (0.0f, 0.0f, 0.0f, 0.0f);
    heldCount = 0;
    lastPitchRun = false;
    lastSquashPc = -1;
    pitchRetrigCooldown = 0;
    pitchRetrigInterval = juce::jmax (1, (int) (0.140 * sampleRate + 0.5));
    crushFrame = {};
    tunedCrushRate.store (0.0f, std::memory_order_relaxed);
    lastMidiMs = 0.0;
}

bool TonalResonatorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in  = layouts.getMainInputChannelSet();
    const auto& out = layouts.getMainOutputChannelSet();
    if (in != out || ! (in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono()))
        return false;

    // v0.8 optional sidechain bus (audio-follow tap): either disabled or the
    // same channel set as the main bus
    const auto sidechain = layouts.getChannelSet (true, 1);
    return sidechain == juce::AudioChannelSet::disabled() || sidechain == in;
}

void TonalResonatorAudioProcessor::removeHeldNote (int note, int channel) noexcept
{
    for (int i = 0; i < heldCount; ++i)
    {
        if (heldNotes[i] == (channel - 1) * 128 + note)
        {
            for (int j = i; j < heldCount - 1; ++j)
                heldNotes[j] = heldNotes[j + 1];
            --heldCount;
            return;
        }
    }
}

bool TonalResonatorAudioProcessor::handleMidi (const juce::MidiMessageMetadata& meta) noexcept
{
    // Only channel note/controller messages matter; never construct a long
    // MidiMessage (SysEx can allocate on the realtime thread).
    if (meta.numBytes != 3 || meta.data == nullptr)
        return false;
    const auto status = meta.data[0];
    const int channel = (status & 15) + 1;
    const int note = meta.data[1];
    const int velocity = meta.data[2];
    const int type = status & 0xf0;
    if (type == 0x80 || (type == 0x90 && velocity == 0))
        removeHeldNote (note, channel);
    else if (type == 0x90)
    {
        removeHeldNote (note, channel);
        if (heldCount < kHeldCapacity)
            heldNotes[heldCount++] = (channel - 1) * 128 + note;
        return true;
    }
    else if (type == 0xb0 && (note == 120 || note == 123))
    {
        int write = 0;
        for (int i = 0; i < heldCount; ++i)
            if (heldNotes[i] / 128 != channel - 1)
                heldNotes[write++] = heldNotes[i];
        heldCount = write;
    }
    return false;
}

void TonalResonatorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, getMainBusNumOutputChannels(), buffer.getNumChannels());
    const int capacity = juce::jmin (dryBuffer.getNumSamples(), followMono.getNumSamples());
    if (total <= 0 || numChannels <= 0 || capacity <= 0)
        return;

    if (wasBypassed)
    {
        engine.prepare (runSampleRate);
        toneFilter.reset();
        crushPre.prepare (runSampleRate, capacity);
        crushPost.prepare (runSampleRate, capacity);
        crushNotes.prepare (runSampleRate, capacity);
        squash.reset();
        tremoloReduction = 0.0f;
        lastPitchRun = false;
        retrigFuseBlown = false;
        monoStreakSec = 0.0;
        retrigTimesIdx = 0;
        std::fill (std::begin (retrigTimes), std::end (retrigTimes), -1.0e9);
        bypassRecovery.setCurrentAndTargetValue (0.0f);
        bypassRecovery.setTargetValue (1.0f);
        wasBypassed = false;
    }

    const int sideOffset = getChannelIndexInProcessBlockBuffer (true, 1, 0);
    const int sideChannels = juce::jlimit (0, getChannelCountOfBus (true, 1),
                                          buffer.getNumChannels() - sideOffset);
    const int followIdx = juce::jlimit (0, 2, juce::roundToInt (finiteOr (followParam->load(), 0.0f)));
    const int targetIdx = juce::jlimit (0, 2, juce::roundToInt (finiteOr (targetParam->load(), 0.0f)));
    const int syncIdx = juce::jlimit (0, 2, juce::roundToInt (finiteOr (syncParam->load(), 0.0f)));
    const bool splitForFollow = targetIdx == 0 && followIdx == 1;

    double bpm = 120.0, ppq = 0.0;
    bool playheadValid = false, transportPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (const auto hostBpm = pos->getBpm();
                hostBpm.hasValue() && std::isfinite (*hostBpm) && *hostBpm >= 20.0 && *hostBpm <= 1000.0)
            {
                bpm = *hostBpm;
                if (const auto hostPpq = pos->getPpqPosition(); hostPpq.hasValue() && std::isfinite (*hostPpq))
                {
                    ppq = *hostPpq;
                    playheadValid = true;
                    transportPlaying = pos->getIsPlaying();
                }
            }
        }

    // Bound every DSP call by prepared storage. Split additionally at relevant
    // MIDI timestamps so note changes and Note-mode attacks are sample-accurate.
    auto it = midiMessages.begin();
    const auto end = midiMessages.end();
    auto isBoundary = [splitForFollow, syncIdx] (const juce::MidiMessageMetadata& m)
    {
        if (m.numBytes != 3 || m.data == nullptr) return false;
        const int type = m.data[0] & 0xf0;
        if (type == 0x90 && m.data[2] > 0) return splitForFollow || syncIdx == 2;
        return splitForFollow && (type == 0x80 || type == 0x90
            || (type == 0xb0 && (m.data[1] == 120 || m.data[1] == 123)));
    };
    int start = 0;
    while (start < total)
    {
        bool noteOnHit = false;
        while (it != end)
        {
            const auto m = *it;
            if (m.samplePosition > start && isBoundary (m)) break;
            if (m.samplePosition < total)
                noteOnHit = handleMidi (m) || noteOnHit;
            ++it;
        }
        if (noteOnHit)
            lastMidiMs = juce::Time::getMillisecondCounterHiRes();

        int n = juce::jmin (capacity, total - start);
        if (it != end)
            n = juce::jmin (n, (*it).samplePosition - start);
        float* channels[2] = { buffer.getWritePointer (0, start),
            numChannels > 1 ? buffer.getWritePointer (1, start) : nullptr };
        const float* taps[2] = { sideChannels > 0 ? buffer.getReadPointer (sideOffset, start) : nullptr,
            sideChannels > 1 ? buffer.getReadPointer (sideOffset + 1, start) : nullptr };
        juce::AudioBuffer<float> segment (channels, numChannels, n);
        processSegment (segment, taps, sideChannels, followIdx, targetIdx, syncIdx,
                        start + n == total, noteOnHit, bpm,
                        ppq + start * bpm / (60.0 * runSampleRate), playheadValid, transportPlaying);
        start += n;
    }
    publishLevels (buffer, numChannels);
}

float TonalResonatorAudioProcessor::delayDry (int channel, float input, int latency) noexcept
{
    if (latency == 0) return input;
    dryDelay[channel][dryPos] = input;
    return dryDelay[channel][(dryPos - latency + kDryDelayCap) & (kDryDelayCap - 1)];
}

void TonalResonatorAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer,
                                                         juce::MidiBuffer& midiMessages)
{
    const int numChannels = juce::jmin (2, getMainBusNumOutputChannels(), buffer.getNumChannels());
    const int latency = juce::jlimit (0, kDryDelayCap - 1, getLatencySamples());
    if (numChannels <= 0) return;
    for (const auto message : midiMessages)
        handleMidi (message);

    float* channels[2] = { buffer.getWritePointer (0),
        numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            channels[ch][i] = delayDry (ch, finiteOr (channels[ch][i], 0.0f), latency);
        dryPos = (dryPos + 1) & (kDryDelayCap - 1);
    }
    wasBypassed = true;
    publishLevels (buffer, numChannels);
}

void TonalResonatorAudioProcessor::processSegment (juce::AudioBuffer<float>& buffer,
    const float* const* sidechain, int sidechainChannels, int followIdx, int targetIdx, int syncIdx,
    bool finalSegment, bool noteOnHit, double bpm, double ppq, bool playheadValid, bool transportPlaying)
{
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();

    // dry copy of the raw input (the mix crossfades wet against unprocessed
    // audio); also the raw-input tap for the GUI input fifo, written below
    for (int ch = 0; ch < numChannels; ++ch)
    {
        float* input = buffer.getWritePointer (ch);
        float* dry = dryBuffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            if (! std::isfinite (input[i])) input[i] = 0.0f;
            dry[i] = input[i];
        }
    }

    // --- v0.10 crush scope: the input tap is the raw input (dryBuffer copy).
    // When the crush stage is off, crushed == input (honest "does nothing");
    // otherwise the crushed tap is captured after the stage below (pre or post
    // position as configured). Published once per block, see the post section.
    const bool crushOn  = crushOnParam->load() >= 0.5f;
    const bool notesOnly = crushNotesParam->load() >= 0.5f;
    const int  crushPos = juce::jlimit (0, 1, juce::roundToInt (finiteOr (crushPosParam->load(), 0.0f)));
    if (! notesOnly)
    {
        pushScopeTap (crushFrame.input, dryBuffer, numChannels, numSamples);
        if (! crushOn)
            std::copy_n (crushFrame.input, kCrushScopeLen, crushFrame.crushed);
    }

    // --- parameters -> control snapshot ---
    const int rootPc    = juce::jlimit (0, 11, juce::roundToInt (finiteOr (rootParam->load(), 0.0f)));
    const int octave    = juce::jlimit (1, 6, juce::roundToInt (finiteOr (octaveParam->load(), 0.0f)));
    const int scaleIdx  = juce::jlimit (0, tr::kNumScales - 1, juce::roundToInt (finiteOr (scaleParam->load(), 0.0f)));
    const int chordIdx  = juce::jlimit (0, tr::kNumChords - 1, juce::roundToInt (finiteOr (chordParam->load(), 0.0f)));
    // --- audio follow / Note-sync pitch tracking: feed the pitch detector with
    // a raw mono downmix (before crushPre/filter, the same tap the dry mix is
    // taken from). It runs when Follow = Audio (harmonisation source) and since
    // v0.10 ALSO when Squash Sync = Note: legato note changes carry no
    // amplitude attack, so the Note-mode envelope needs a pitch-class change
    // trigger alongside the transient fallback. v0.8: when the host feeds the
    // optional sidechain bus and Follow = Audio, the sidechain IS the tap - it
    // lets the follower track e.g. a dedicated vocal send instead of the main
    // input. reset() fires only on the false->true edge of the run flag
    // (switching INTO a detector-fed state) or in prepareToPlay, never per
    // block, so a running lock survives unrelated mode switches. ---
    bool pitchChanged = false;
    const bool needsAudioFollow = targetIdx == 0 && followIdx == 2;
    const bool needsPitchTrigger = squashOnParam->load() >= 0.5f && syncIdx == 2
                                    && squashTrigPitchParam->load() >= 0.5f;
    const bool pitchRun = needsAudioFollow || needsPitchTrigger;
    const bool useSidechain = followIdx == 2 && sidechainChannels > 0;
    if (pitchRun)
    {
        if (! lastPitchRun || useSidechain != lastPitchSidechain)
        {
            pitchFollow.reset();
            lastSquashPc = -1;
            pitchRetrigCooldown = 0;
        }
        const int tapChannels = useSidechain ? juce::jmin (2, sidechainChannels) : numChannels;
        const float* tap[2] = { useSidechain ? sidechain[0] : buffer.getReadPointer (0),
            tapChannels > 1 ? (useSidechain ? sidechain[1] : buffer.getReadPointer (1)) : nullptr };

        auto* mono = followMono.getWritePointer (0);
        const float invCh = 1.0f / (float) tapChannels;
        for (int i = 0; i < numSamples; ++i)
        {
            mono[i] = finiteOr (tap[0][i], 0.0f) * invCh;
            if (tap[1] != nullptr)
                mono[i] += finiteOr (tap[1][i], 0.0f) * invCh;
        }

        // v0.10: a confident pitch-class change retrigs the Note-mode envelope
        // (the detector publishes a pc only after its own 3-measurement
        // confirmation + 300 ms pin). v0.11: additionally gated on the NSDF
        // confidence of the lock - polyphonic/noisy material yields confirmed
        // pcs with weak peaks, and only a strong reading may fire (or arm the
        // cooldown). Uncertain input (no pc) changes nothing - only the
        // transient fallback remains.
        const int sqPc = pitchFollow.getPitchClass();
        if (sqPc < 0) lastSquashPc = -1; // allow a fresh attack after lock loss
        const bool retrigAllowed = needsPitchTrigger   // v0.15: Pitch mode only
            && sqPc >= 0 && sqPc != lastSquashPc && pitchRetrigCooldown <= 0
            && pitchFollow.getConfidence() >= kSquashRetrigConf
            && pitchFollow.getPolyHighSec() < kSquashRetrigMaxPolyHigh
            && pitchFollow.getChangeIsClean()
            && ! retrigFuseBlown;
        if (retrigAllowed)
        {
            if (syncIdx == 2)
                pitchChanged = true;
            lastSquashPc = sqPc;
            pitchRetrigCooldown = pitchRetrigInterval;

            // v0.14 rate fuse: 4 retrigs inside a 2.5 s window = a held chord
            // whose balance keeps re-arming the gate - block until mono-like
            retrigTimes[retrigTimesIdx] = blockClockSec;
            retrigTimesIdx = (retrigTimesIdx + 1) % 4;
            bool allRecent = true;
            for (double rt : retrigTimes)
                if (rt < blockClockSec - 2.5)
                    allRecent = false;
            if (allRecent)
            {
                retrigFuseBlown = true;
                monoStreakSec = 0.0;
            }
        }
    }
    lastPitchRun = pitchRun;
    lastPitchSidechain = useSidechain;
    if (pitchRetrigCooldown > 0)
        pitchRetrigCooldown -= numSamples;

    // v0.14 rate fuse release: the fuse opens again after the reading stays
    // mono-like (no incommensurate partner) for 0.5 s straight
    blockClockSec += numSamples / runSampleRate;
    if (retrigFuseBlown)
    {
        if (pitchFollow.getAmbiguity() < 0.30)
        {
            monoStreakSec += numSamples / runSampleRate;
            if (monoStreakSec >= 0.5)
            {
                retrigFuseBlown = false;
                monoStreakSec = 0.0;
                for (double& rt : retrigTimes)
                    rt = -1.0e9;
            }
        }
        else
            monoStreakSec = 0.0;
    }

    tr::ControlSnapshot cs;
    const float noteGainsDb[tr::kMaxNotes] = { finiteOr (gainRootParam->load(), 0.0f),
                                               finiteOr (gainThirdParam->load(), 0.0f),
                                               finiteOr (gainFifthParam->load(), 0.0f),
                                               finiteOr (gainSeventhParam->load(), 0.0f) };
    const float fineCents[tr::kMaxNotes] = { finiteOr (fineRootParam->load(), 0.0f),
                                             finiteOr (fineThirdParam->load(), 0.0f),
                                             finiteOr (fineFifthParam->load(), 0.0f),
                                             finiteOr (fineSeventhParam->load(), 0.0f) };
    const float widthMults[tr::kMaxNotes] = { finiteOr (widthRootParam->load(), 1.0f),
                                              finiteOr (widthThirdParam->load(), 1.0f),
                                              finiteOr (widthFifthParam->load(), 1.0f),
                                              finiteOr (widthSeventhParam->load(), 1.0f) };
    cs.overtonesDb  = finiteOr (overtonesParam->load(), 0.0f);
    cs.rolloffDbOct = finiteOr (rolloffParam->load(), 0.0f);
    cs.widthSt      = finiteOr (widthParam->load(), 1.0f);
    cs.residual     = finiteOr (residualParam->load(), 100.0f) / 100.0f;
    cs.series       = juce::jlimit (0.0f, 1.0f, finiteOr (seriesParam->load(), 0.0f) / 100.0f);
    cs.spreadAmount = juce::jlimit (0.0f, 1.0f, finiteOr (spreadAmountParam->load(), 100.0f) / 100.0f);

    const double baseMidi = 12.0 * (octave + 1) + rootPc;   // e.g. C3 -> MIDI 48
    const double fineRootFactor = std::pow (2.0, fineCents[0] / 1200.0);

    int slotSemis[tr::kMaxSlots] = {};   // semitone offsets relative to the key root
    int numSlots = 0;
    int followDegree = -1;               // published to the GUI (-1 = not following)
    int followOctShiftSemi = 0;          // v0.11: audio-follow register shift (0 / +/-12), published

    if (targetIdx == 1 || targetIdx == 2)
    {
        // --- TARGET = SCALE / CHROMATIC: every slot shares the root params
        // (gainRoot / fineRoot, width multiplier 1). Follow input is IGNORED in
        // these modes (degree stays -1): the slots already cover the whole set.
        numSlots = (targetIdx == 1) ? tr::kScales[scaleIdx].numDegrees : 12;
        for (int k = 0; k < numSlots; ++k)
        {
            slotSemis[k] = (targetIdx == 1) ? tr::degreeToSemitone (scaleIdx, k) : k;
            cs.slotGainsDb[k]    = noteGainsDb[0];
            cs.slotWidthMults[k] = 1.0f;
            cs.slotFreqs[k] = (float) (tr::midiToFreq (baseMidi + slotSemis[k]) * fineRootFactor);
        }
    }
    else
    {
        // --- TARGET = CHORD: 4 note slots with per-note gain/fine/width.
        // Follow (MIDI or Audio) is only active in this mode. ---
        numSlots = tr::kMaxNotes;

        // harmony: follow a pitch class (MIDI or Audio), else static chord
        int followPc = -1;                   // pitch class relative to the key root
        if (followIdx == 1 && heldCount > 0)
        {
            // LIFO top: the most recent note still held
            const int latest = heldNotes[heldCount - 1] % 128;
            followPc = ((latest - rootPc) % 12 + 12) % 12;
        }
        else if (followIdx == 2 && pitchFollow.isActive())
        {
            // detector returns an absolute pitch class; harmonisation is relative
            followPc = ((pitchFollow.getPitchClass() - rootPc) % 12 + 12) % 12;

            // v0.11: the register follows the input too - the slot base shifts
            // towards the detected octave, clamped to +/-1 octave (see
            // followOctaveShiftSemitones). MIDI follow keeps pc-only semantics.
            const int detMidi = pitchFollow.getDetectedMidiNote();
            if (detMidi >= 0)
                followOctShiftSemi = tr::followOctaveShiftSemitones (detMidi, octave);
        }

        // semis[n] < 0 marks a disabled slot (triads have no 7th); the resonator
        // band group then passes audio through untouched.
        if (followPc >= 0)
        {
            // diatonic harmonisation of the followed note
            followDegree = tr::followPcToSemitones (followPc, scaleIdx, chordIdx, slotSemis);
        }
        else
        {
            // v0.9: the diatonic toggle is gone - the static chord always uses
            // its fixed template (the legacy chord index 9 is migrated to 0 on
            // state load; follow mode still harmonises through the scale)
            tr::templateChordSemitones (chordIdx, slotSemis);
        }

        for (int n = 0; n < tr::kMaxNotes; ++n)
        {
            cs.slotGainsDb[n]    = noteGainsDb[n];
            cs.slotWidthMults[n] = widthMults[n];
            cs.slotFreqs[n] = slotSemis[n] < 0 ? 0.0f
                : (float) (tr::midiToFreq (baseMidi + followOctShiftSemi + slotSemis[n])
                           * std::pow (2.0, fineCents[n] / 1200.0));
        }
    }

    // v0.9: harmonics budget lifted to the real band pool (kMaxBands = 120 =
    // kMaxSlots * kMaxHarmonics). Chord 4 -> 10, Scale 7 -> 10 (70 active
    // bands), Chromatic 12 -> 10 (120 active bands); the active-band list of
    // the resonator keeps the CPU proportional to the bands actually passing
    // the gain gate.
    if (pitchRun)
        pitchFollow.process (followMono.getReadPointer (0), numSamples, needsAudioFollow && ! needsPitchTrigger);

    cs.numSlots     = numSlots;
    cs.numHarmonics = juce::jmin (
        juce::jlimit (1, tr::kMaxHarmonics, juce::roundToInt (finiteOr (harmonicsParam->load(), 0.0f))),
        tr::kMaxBands / numSlots);

    // Publish the final control state once per host block.
    if (finalSegment)
    {
        for (int n = 0; n < tr::kMaxNotes; ++n)
        {
            const int pc = (n < numSlots && slotSemis[n] >= 0)
                ? (((int) baseMidi + slotSemis[n]) % 12 + 12) % 12 : -1;
            followInfo.pc[n].store (pc, std::memory_order_relaxed);
        }
        followInfo.degree.store (followDegree, std::memory_order_relaxed);
        followInfo.octShiftSemi.store (followOctShiftSemi, std::memory_order_relaxed);
        // v0.8: ms since the last MIDI note (clamped; 9999 = no MIDI recently)
        const double idleMs = lastMidiMs > 0.0
            ? (juce::Time::getMillisecondCounterHiRes() - lastMidiMs) : 9999.0;
        followInfo.midiIdleMs.store ((int) juce::jlimit (0.0, 9999.0, idleMs), std::memory_order_relaxed);
    }

    // --- engine chain: crushPre -> tone -> resonator -> squash -> crushPost ---
    // octave-series mode: global switch OR per-note toggle. The per-note
    // toggles belong to the chord slots; Scale/Chromatic targets respond to
    // the global switch only.
    const bool globalAllOct = allOctParam->load() >= 0.5f;
    const bool perNoteAllOct[tr::kMaxNotes] =
    {
        targetIdx == 0 && allOctRootParam->load()    >= 0.5f,
        targetIdx == 0 && allOctThirdParam->load()   >= 0.5f,
        targetIdx == 0 && allOctFifthParam->load()   >= 0.5f,
        targetIdx == 0 && allOctSeventhParam->load() >= 0.5f,
    };
    engine.setMode (globalAllOct, perNoteAllOct);
    engine.setHarmonicSpread (harmSpreadParam->load() >= 0.5f);

    // crushOn bypasses the whole stage: it has no latency, so skipping is safe
    const float bits = finiteOr (crushBitsParam->load(), 16.0f);
    const float requestedRate = finiteOr (crushRateParam->load(), 48000.0f);
    const bool tune = crushTuneParam->load() >= 0.5f;
    const float crushRate = tune ? tr::BitCrushEngine::tuneRateToRoot (requestedRate, cs.slotFreqs[0], runSampleRate)
                                 : requestedRate;
    if (finalSegment)
        tunedCrushRate.store (tune ? crushRate : 0.0f, std::memory_order_relaxed);
    const bool difference = crushDifferenceParam->load() >= 0.5f;
    const float crushMix = crushOn ? finiteOr (crushMixParam->load(), 100.0f) / 100.0f : 0.0f;
    crushPre.setParams (bits, crushRate, ! notesOnly && crushPos == 0 ? crushMix : 0.0f, difference);
    crushPost.setParams (bits, crushRate, ! notesOnly && crushPos == 1 ? crushMix : 0.0f, difference);
    crushNotes.setParams (bits, crushRate, notesOnly ? crushMix : 0.0f, difference);
    toneFilter.setParams (filterOnParam->load() >= 0.5f
                              ? juce::jlimit (0, 3, juce::roundToInt (finiteOr (filterTypeParam->load(), 1.0f))) : 0,
                          finiteOr (filterFreqParam->load(), 20000.0f),
                          finiteOr (filterQParam->load(), 0.71f));

    if (! crushPre.isIdle()) crushPre.process (buffer);
    if (crushOn && ! notesOnly && crushPos == 0)
        pushScopeTap (crushFrame.crushed, buffer, numChannels, numSamples);
    // v0.20: the filter has its own on switch (the "Off" combo entry is gone);
    // filterOn defaults to false, so a fresh instance still passes audio through
    toneFilter.process (buffer);

    if (notesOnly || ! crushNotes.isIdle())
    {
        float* layerChannels[2] = { resonantLayer.getWritePointer (0), resonantLayer.getWritePointer (1) };
        juce::AudioBuffer<float> layer (layerChannels, numChannels, numSamples);
        engine.process (buffer, cs, snapshotPub, finalSegment, &layer);
        if (notesOnly)
            pushScopeTap (crushFrame.input, layer, numChannels, numSamples);

        if (! crushNotes.isIdle())
        {
            // Replace the resonator contribution, leaving the filtered
            // remainder and its Residual gain in the original path.
            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addFrom (ch, 0, layer, ch, 0, numSamples, -1.0f);
            crushNotes.process (layer);
            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addFrom (ch, 0, layer, ch, 0, numSamples);
        }
        if (notesOnly)
            pushScopeTap (crushFrame.crushed, layer, numChannels, numSamples);
    }
    else
        engine.process (buffer, cs, snapshotPub, finalSegment);

    squash.setParams (finiteOr (driveParam->load(), 0.0f), finiteOr (squashParam->load(), 0.0f),
                      finiteOr (shapeParam->load(), 0.3f), finiteOr (biasParam->load(), 0.0f),
                      finiteOr (makeupParam->load(), 0.0f),
                      syncIdx,
                      juce::jlimit (0, 16, juce::roundToInt (finiteOr (rateParam->load(), 0.0f))),
                      finiteOr (attackParam->load(), 10.0f), finiteOr (releaseParam->load(), 150.0f),
                      squashOnParam->load() >= 0.5f);
    squash.process (buffer, noteOnHit, pitchChanged, playheadValid ? bpm : 120.0, ppq, playheadValid);
    squashMeters.grDb.store      (squash.grDb.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.env.store       (squash.env.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.t.store         (squash.t.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.shape.store     (squash.shape.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.driveGain.store (squash.driveGain.load (std::memory_order_relaxed), std::memory_order_relaxed);

    if (! crushPost.isIdle()) crushPost.process (buffer);
    if (crushOn && ! notesOnly && crushPos == 1)
        pushScopeTap (crushFrame.crushed, buffer, numChannels, numSamples);
    if (finalSegment) crushScope.publish (crushFrame);

    // --- wet/dry mix + output gain ---
    mixGain.setTargetValue (juce::jlimit (0.0f, 100.0f, finiteOr (mixParam->load(), 100.0f)) / 100.0f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (finiteOr (outputParam->load(), 0.0f)));

    const bool autoGainOn = autoGainParam->load() >= 0.5f;
    if (! autoGainOn)
    {
        autoTrimTargetLin = 1.0f;
        dryPower = wetPower = 0.0;
        autoGainCountdown = 0;
    }

    const int latency = juce::jlimit (0, kDryDelayCap - 1, getLatencySamples());
    float* outPtrs[2] = { buffer.getWritePointer (0),
                          numChannels > 1 ? buffer.getWritePointer (1) : nullptr };
    const float* dryPtrs[2] = { dryBuffer.getReadPointer (0),
                               numChannels > 1 ? dryBuffer.getReadPointer (1) : nullptr };
    for (int i = 0; i < numSamples; ++i)
    {
        const float mg = mixGain.getNextValue();
        const float og = outputGain.getNextValue();
        const float recovery = bypassRecovery.getNextValue();
        float dry[2] = {};
        double dryEnergy = 0.0, wetEnergy = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            dry[ch] = delayDry (ch, dryPtrs[ch][i], latency);
            if (autoGainOn)
            {
                dryEnergy += (double) dry[ch] * dry[ch];
                wetEnergy += (double) outPtrs[ch][i] * outPtrs[ch][i];
            }
        }
        if (autoGainOn)
        {
            dryPower += autoPowerAlpha * (dryEnergy - dryPower);
            wetPower += autoPowerAlpha * (wetEnergy - wetPower);
            if (--autoGainCountdown <= 0)
            {
                autoGainCountdown = 64;
                if (dryPower > 1.0e-8 * numChannels && wetPower > 1.0e-10 * numChannels)
                {
                    const auto trimDb = (float) juce::jlimit (-24.0, 24.0, 10.0 * std::log10 (dryPower / wetPower));
                    autoTrimTargetLin = juce::Decibels::decibelsToGain (trimDb);
                }
            }
        }
        autoTrimLin += autoTrimAlpha * (autoTrimTargetLin - autoTrimLin);
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float processed = finiteOr ((mg * outPtrs[ch][i] * autoTrimLin + (1.0f - mg) * dry[ch]) * og, 0.0f);
            outPtrs[ch][i] = recovery < 1.0f ? dry[ch] + recovery * (processed - dry[ch]) : processed;
        }
        dryPos = (dryPos + 1) & (kDryDelayCap - 1);
    }

    processTremolo (buffer, latency, bpm, ppq, transportPlaying);

    // --- spectrum feeds (mono downmixes, written in <=2048 sample chunks) ---
    // spectrumFifo: processed output (as before); inputFifo (v0.8): the RAW
    // input (the dryBuffer copy made before crush/filter), always written.
    constexpr int kSpecChunk = 2048;
    float monoBuf[kSpecChunk];
    const float* chanPtrs[2] = { buffer.getReadPointer (0),
                                 numChannels > 1 ? buffer.getReadPointer (1) : nullptr };
    const float* inPtrs[2]   = { dryBuffer.getReadPointer (0),
                                 numChannels > 1 ? dryBuffer.getReadPointer (1) : nullptr };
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

        for (int i = 0; i < n; ++i)
        {
            float s = inPtrs[0][start + i];
            if (inPtrs[1] != nullptr)
                s += inPtrs[1][start + i];
            monoBuf[i] = s / (float) numChannels;
        }
        inputFifo.write (monoBuf, n);
    }
}

void TonalResonatorAudioProcessor::processTremolo (juce::AudioBuffer<float>& buffer, int latency,
                                                  double bpm, double ppq, bool transportPlaying) noexcept
{
    constexpr double beats[] { 2.0, 1.0, 0.5, 0.25, 1.0 / 3.0 };
    const int rateIdx = juce::jlimit (0, (int) std::size (beats) - 1,
        juce::roundToInt (finiteOr (tremoloRateParam->load(), 2.0f)));
    const double beatLength = beats[rateIdx];
    const double phaseStep = bpm / (60.0 * beatLength * juce::jmax (1.0, runSampleRate));
    const auto wrap = [] (double phase) { return phase - std::floor (phase); };
    // Apply the host phase to the audio at the input time represented by this
    // latency-aligned output sample. Standalone and stopped transport free-run.
    if (transportPlaying)
        tremoloPhase = wrap (std::fmod (ppq, beatLength) / beatLength - latency * phaseStep);

    const float depth = tremoloOnParam->load() >= 0.5f
        ? juce::jlimit (0.0f, 100.0f, finiteOr (tremoloDepthParam->load(), 50.0f)) * 0.01f
        : 0.0f;
    const int samples = buffer.getNumSamples();
    if (depth <= 0.0f && tremoloReduction < 1.0e-6f)
    {
        tremoloReduction = 0.0f;
        tremoloPhase = wrap (tremoloPhase + samples * phaseStep);
        return;
    }

    auto* const* channels = buffer.getArrayOfWritePointers();
    const int count = buffer.getNumChannels();
    for (int i = 0; i < samples; ++i)
    {
        const auto dip = (float) (0.5 * (1.0 - std::cos (juce::MathConstants<double>::twoPi * tremoloPhase)));
        tremoloReduction += tremoloSmoothing * (depth * dip - tremoloReduction);
        const float gain = 1.0f - tremoloReduction;
        for (int ch = 0; ch < count; ++ch)
            channels[ch][i] *= gain;
        tremoloPhase += phaseStep;
        if (tremoloPhase >= 1.0)
            tremoloPhase = wrap (tremoloPhase);
    }
}

void TonalResonatorAudioProcessor::publishLevels (const juce::AudioBuffer<float>& buffer,
                                                 int numChannels) noexcept
{
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;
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
    // The UI theme lives in plain atomics (see the member comment): merge it
    // into the COPY - this method may run on any host thread.
    const int theme  = uiThemeLight.load (std::memory_order_relaxed);
    const int accent = uiAccentIndex.load (std::memory_order_relaxed);
    if (theme >= 0)
        state.setProperty ("theme", theme, nullptr);
    if (accent >= 0 && accent < trgui::kNumAccents)
        state.setProperty ("accentName", juce::String (trgui::kAccents[accent].name), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void TonalResonatorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // APVTS serialises state replacement and its attachments dispatch GUI updates.
    if (const auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && xml->hasTagName ("PARAMS"))
    {
        // v0.8 migration, legacy states only: chord index 9 was the old
        // "Scale" chord type and loaded as chord 0 (Minor). Since v0.18 index
        // 9 is a real chord (Dim7), so the remap must fire ONLY for states
        // saved before v0.9 - the "version" attribute exists since v0.7.1.
        // Rewrite the XML BEFORE replaceState so the chord parameter never
        // sits on the legacy index.
        if (! stateVersionAtLeast (xml->getStringAttribute ("version"), 0, 9))
        {
            for (auto* paramXml = xml->getFirstChildElement(); paramXml != nullptr;
                 paramXml = paramXml->getNextElement())
            {
                if (paramXml->hasTagName ("PARAM") && paramXml->compareAttribute ("id", tr::ids::chord)
                    && paramXml->getIntAttribute ("value", 0) == 9)
                {
                    paramXml->setAttribute ("value", 0);
                    break;
                }
            }
        }

        // v0.20.1 migration: states written before the filter got its own on
        // switch carry no "filterOn" PARAM - back then any type other than
        // "Off" meant the filter was engaged. Restore that meaning, or the
        // tone filter of every pre-v0.20 project would load bypassed.
        {
            bool hasFilterOn = false;
            int filterTypeValue = 0;
            for (auto* paramXml = xml->getFirstChildElement(); paramXml != nullptr;
                 paramXml = paramXml->getNextElement())
            {
                if (! paramXml->hasTagName ("PARAM"))
                    continue;
                if (paramXml->compareAttribute ("id", tr::ids::filterOn))
                    hasFilterOn = true;
                else if (paramXml->compareAttribute ("id", tr::ids::filterType))
                    filterTypeValue = paramXml->getIntAttribute ("value", 0);
            }
            if (! hasFilterOn)
            {
                auto* filterOnXml = xml->createNewChildElement ("PARAM");
                filterOnXml->setAttribute ("id", tr::ids::filterOn);
                filterOnXml->setAttribute ("value", filterTypeValue > 0 ? 1 : 0);
            }
        }

        auto newState = juce::ValueTree::fromXml (*xml);
        tr::addMissingParameterDefaults (newState);
        // The UI theme lives in the atomics (see the member comment): adopt the
        // incoming values; a state older than the accent-name scheme falls back
        // to the legacy int index, no theme info at all keeps the current one.
        if (newState.hasProperty ("theme"))
            uiThemeLight.store ((int) newState.getProperty ("theme", 0),
                                std::memory_order_relaxed);
        const int byName = trgui::accentIndexFromName (newState.getProperty ("accentName").toString());
        if (byName >= 0)
            uiAccentIndex.store (byName, std::memory_order_relaxed);
        else if (newState.hasProperty ("accent"))
        {
            const int legacy = (int) newState.getProperty ("accent", 0);
            if (legacy >= 0 && legacy < trgui::kNumLegacyAccents)
                uiAccentIndex.store (trgui::kLegacyAccentIndex[legacy],
                                     std::memory_order_relaxed);
        }
        apvts.replaceState (newState);
        presetManager.markExternalState();   // the combo no longer matches a factory preset
    }
}

//==============================================================================
// Message thread only: predicted frames never enter the audio mailbox.
void TonalResonatorAudioProcessor::publishPredictedSnapshotIfIdle()
{
    const auto seq = snapshotPub.seqValue();
    if (seq != lastPubSeq)
    {
        lastPubSeq = seq;
        idleTickGate = 0;
        return;
    }
    if (++idleTickGate < 3) return;
    idleTickGate = 0;
    const auto cs = makePredictedSnapshot();
    const bool chord = juce::roundToInt (finiteOr (targetParam->load(), 0.0f)) == 0;
    const bool perNote[tr::kMaxNotes] = { chord && allOctRootParam->load() >= 0.5f,
        chord && allOctThirdParam->load() >= 0.5f, chord && allOctFifthParam->load() >= 0.5f,
        chord && allOctSeventhParam->load() >= 0.5f };
    const auto prediction = tr::ResonatorEngine::makePredictedSnapshot (cs,
        displaySampleRate.load (std::memory_order_relaxed), allOctParam->load() >= 0.5f,
        perNote, harmSpreadParam->load() >= 0.5f);
    snapshotPub.setPrediction (prediction, seq);
}

tr::ControlSnapshot TonalResonatorAudioProcessor::makePredictedSnapshot() const
{
    // the display-relevant slice of the processBlock snapshot, built from the
    // current parameters WITHOUT runtime follow state (the static chord /
    // scale / chromatic template - follow needs the audio path anyway)
    tr::ControlSnapshot cs;
    const int rootPc    = juce::jlimit (0, 11, juce::roundToInt (finiteOr (rootParam->load(), 0.0f)));
    const int octave    = juce::jlimit (1, 6, juce::roundToInt (finiteOr (octaveParam->load(), 0.0f)));
    const int scaleIdx  = juce::jlimit (0, tr::kNumScales - 1, juce::roundToInt (finiteOr (scaleParam->load(), 0.0f)));
    const int chordIdx  = juce::jlimit (0, tr::kNumChords - 1, juce::roundToInt (finiteOr (chordParam->load(), 0.0f)));
    const int targetIdx = juce::jlimit (0, 2, juce::roundToInt (finiteOr (targetParam->load(), 0.0f)));
    const float noteGainsDb[tr::kMaxNotes] = { finiteOr (gainRootParam->load(), 0.0f),
                                               finiteOr (gainThirdParam->load(), 0.0f),
                                               finiteOr (gainFifthParam->load(), 0.0f),
                                               finiteOr (gainSeventhParam->load(), 0.0f) };
    const float fineCents[tr::kMaxNotes] = { finiteOr (fineRootParam->load(), 0.0f),
                                             finiteOr (fineThirdParam->load(), 0.0f),
                                             finiteOr (fineFifthParam->load(), 0.0f),
                                             finiteOr (fineSeventhParam->load(), 0.0f) };
    const float widthMults[tr::kMaxNotes] = { finiteOr (widthRootParam->load(), 1.0f),
                                              finiteOr (widthThirdParam->load(), 1.0f),
                                              finiteOr (widthFifthParam->load(), 1.0f),
                                              finiteOr (widthSeventhParam->load(), 1.0f) };
    cs.overtonesDb  = finiteOr (overtonesParam->load(), 0.0f);
    cs.rolloffDbOct = finiteOr (rolloffParam->load(), 0.0f);
    cs.widthSt      = finiteOr (widthParam->load(), 1.0f);
    cs.residual     = finiteOr (residualParam->load(), 100.0f) / 100.0f;
    cs.series       = juce::jlimit (0.0f, 1.0f, finiteOr (seriesParam->load(), 0.0f) / 100.0f);
    cs.spreadAmount = juce::jlimit (0.0f, 1.0f, finiteOr (spreadAmountParam->load(), 100.0f) / 100.0f);

    const double baseMidi = 12.0 * (octave + 1) + rootPc;
    const double fineRootFactor = std::pow (2.0, fineCents[0] / 1200.0);
    int slotSemis[tr::kMaxSlots] = {};

    if (targetIdx == 1 || targetIdx == 2)
    {
        cs.numSlots = (targetIdx == 1) ? tr::kScales[scaleIdx].numDegrees : 12;
        for (int k = 0; k < cs.numSlots; ++k)
        {
            slotSemis[k] = (targetIdx == 1) ? tr::degreeToSemitone (scaleIdx, k) : k;
            cs.slotGainsDb[k]    = noteGainsDb[0];
            cs.slotWidthMults[k] = 1.0f;
            cs.slotFreqs[k] = (float) (tr::midiToFreq (baseMidi + slotSemis[k]) * fineRootFactor);
        }
    }
    else
    {
        cs.numSlots = tr::kMaxNotes;
        tr::templateChordSemitones (chordIdx, slotSemis);
        for (int n = 0; n < tr::kMaxNotes; ++n)
        {
            cs.slotGainsDb[n]    = noteGainsDb[n];
            cs.slotWidthMults[n] = widthMults[n];
            cs.slotFreqs[n] = slotSemis[n] < 0 ? 0.0f
                : (float) (tr::midiToFreq (baseMidi + slotSemis[n])
                           * std::pow (2.0, fineCents[n] / 1200.0));
        }
    }
    cs.numHarmonics = juce::jlimit (1, tr::kMaxHarmonics, juce::roundToInt (finiteOr (harmonicsParam->load(), 6.0f)));
    return cs;
}

//==============================================================================
// Factory function required by the JUCE plugin wrappers
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TonalResonatorAudioProcessor();
}
