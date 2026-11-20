#include "PluginProcessor.h"
#include "GUI/LookAndFeel.h"     // trgui accent tables for the state theme merge (header-only, offline builds lack PluginEditor.h)
#if ! defined (TR_OFFLINE_TEST)
 #include "PluginEditor.h"        // offline tests (TR_OFFLINE_TEST) build without the GUI
#else
 // offline tests build outside the plugin target: no JucePlugin_* defines exist
 #if ! defined (JucePlugin_VersionString)
  #define JucePlugin_VersionString "0.8.0-test"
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
    crushMixParam   = apvts.getRawParameterValue (tr::ids::crushMix);
    crushPosParam   = apvts.getRawParameterValue (tr::ids::crushPos);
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
    autoGainParam   = apvts.getRawParameterValue (tr::ids::autoGain);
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

    autoTrimLin = 1.0f;          // auto gain trim starts at unity
    autoTrimTargetLin = 1.0f;

    outputGain.reset (sampleRate, 0.02);
    outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (outputParam->load()));

    meterSource.push (0.0f, 0.0f, 0.0f, 0.0f);
    heldCount = 0;
    lastPitchRun = false;
    lastSquashPc = -1;
    pitchRetrigCooldown = 0;
    pitchRetrigInterval = juce::jmax (1, (int) (0.140 * sampleRate + 0.5));
    crushFrame = {};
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

    // NOTE: with the sidechain bus enabled the block buffer carries extra
    // channels AFTER the main bus channels - everything below only ever
    // touches the main in/out pair, so the channel count comes from the main
    // bus, not from the raw buffer.
    // Insurance against hosts that lie about maximumExpectedSamplesPerBlock
    // (old FL versions) and call processBlock with an oversized buffer: never
    // copy past what prepareToPlay actually allocated. No-op under the
    // JUCE contract, since the block cannot exceed the prepared size.
    const int numSamples  = juce::jmin (buffer.getNumSamples(),
                                        dryBuffer.getNumSamples(),
                                        followMono.getNumSamples());
    const int numChannels = juce::jmin (getMainBusNumOutputChannels(), buffer.getNumChannels());
    if (numSamples <= 0 || numChannels <= 0)
        return;

    // dry copy of the raw input (the mix crossfades wet against unprocessed
    // audio); also the raw-input tap for the GUI input fifo, written below
    for (int ch = 0; ch < numChannels; ++ch)
        dryBuffer.copyFrom (ch, 0, buffer, ch, 0, numSamples);

    // --- v0.10 crush scope: the input tap is the raw input (dryBuffer copy).
    // When the crush stage is off, crushed == input (honest "does nothing");
    // otherwise the crushed tap is captured after the stage below (pre or post
    // position as configured). Published once per block, see the post section.
    const bool crushOn  = crushOnParam->load() >= 0.5f;
    const int  crushPos = juce::jlimit (0, 1, juce::roundToInt (crushPosParam->load()));
    pushScopeTap (crushFrame.input, dryBuffer, numChannels, numSamples);
    if (! crushOn)
        std::copy_n (crushFrame.input, kCrushScopeLen, crushFrame.crushed);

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
    // v0.8: ANY incoming MIDI message counts as activity (FollowInfo.midiIdleMs)
    if (midiMessages.getNumEvents() > 0)
        lastMidiMs = juce::Time::getMillisecondCounterHiRes();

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
    // v0.8 Target: 0 = Chord (4 note slots), 1 = Scale (all degrees), 2 = Chromatic (12)
    const int targetIdx = juce::jlimit (0, 2, juce::roundToInt (targetParam->load()));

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
    const int syncIdx = juce::jlimit (0, 2, juce::roundToInt (syncParam->load()));
    const bool pitchRun = followIdx == 2 || syncIdx == 2;
    if (pitchRun)
    {
        if (! lastPitchRun)                  // (re-)entered a detector-fed mode: drop any
            pitchFollow.reset();             // stale lock from a previous pass

        const auto sidechain = getBusBuffer (buffer, true, 1);
        const float* tap[2] = { nullptr, nullptr };
        int tapChannels = 0;
        if (followIdx == 2 && sidechain.getNumChannels() > 0)
        {
            tapChannels = juce::jmin (2, sidechain.getNumChannels());
            tap[0] = sidechain.getReadPointer (0);
            if (tapChannels > 1)
                tap[1] = sidechain.getReadPointer (1);
        }
        else
        {
            tapChannels = numChannels;
            tap[0] = buffer.getReadPointer (0);
            if (tapChannels > 1)
                tap[1] = buffer.getReadPointer (1);
        }

        auto* mono = followMono.getWritePointer (0);
        const float invCh = 1.0f / (float) tapChannels;
        for (int i = 0; i < numSamples; ++i)
        {
            float s = tap[0][i];
            if (tap[1] != nullptr)
                s += tap[1][i];
            mono[i] = s * invCh;
        }
        pitchFollow.process (mono, numSamples);

        // v0.10: a confident pitch-class change retrigs the Note-mode envelope
        // (the detector publishes a pc only after its own 3-measurement
        // confirmation + 300 ms pin). v0.11: additionally gated on the NSDF
        // confidence of the lock - polyphonic/noisy material yields confirmed
        // pcs with weak peaks, and only a strong reading may fire (or arm the
        // cooldown). Uncertain input (no pc) changes nothing - only the
        // transient fallback remains.
        const int sqPc = pitchFollow.getPitchClass();
        const bool retrigAllowed = squashTrigPitchParam->load() >= 0.5f   // v0.15: Pitch mode only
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
    // The engines below pick their channel count as jmin (2, buffer.getNumChannels()):
    // with a mono main bus + an enabled sidechain that extra channel is the
    // sidechain INPUT, not a right channel - the tap above is its only
    // consumer. Zero it so the engines never read it as audio (the Note-mode
    // transient fallback must not trigger on sidechain transients) and the
    // resonator does not spend a full pass on it.
    for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);
    if (pitchRetrigCooldown > 0)
        pitchRetrigCooldown -= numSamples;

    // v0.14 rate fuse release: the fuse opens again after the reading stays
    // mono-like (no incommensurate partner) for 0.5 s straight
    blockClockSec += numSamples / getSampleRate();
    if (retrigFuseBlown)
    {
        if (pitchFollow.getAmbiguity() < 0.30)
        {
            monoStreakSec += numSamples / getSampleRate();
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
            const int latest = heldNotes[heldCount - 1];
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
    cs.numSlots     = numSlots;
    cs.numHarmonics = juce::jmin (
        juce::jlimit (1, tr::kMaxHarmonics, juce::roundToInt (harmonicsParam->load())),
        tr::kMaxBands / numSlots);

    // --- publish the actual resonator notes / follow state to the GUI ---
    for (int n = 0; n < tr::kMaxNotes; ++n)
    {
        const int pc = (n < numSlots && slotSemis[n] >= 0)
            ? (((int) baseMidi + slotSemis[n]) % 12 + 12) % 12 : -1;
        followInfo.pc[n].store (pc, std::memory_order_relaxed);
    }
    followInfo.degree.store (followDegree, std::memory_order_relaxed);
    followInfo.octShiftSemi.store (followOctShiftSemi, std::memory_order_relaxed);
    // v0.8: ms since the last MIDI message (clamped; 9999 = no MIDI recently)
    const double idleMs = lastMidiMs > 0.0
        ? (juce::Time::getMillisecondCounterHiRes() - lastMidiMs) : 9999.0;
    followInfo.midiIdleMs.store (juce::jlimit (0, 9999, (int) idleMs), std::memory_order_relaxed);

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
    if (crushOn)
        bitcrush.setParams (finiteOr (crushBitsParam->load(), 16.0f),
                            finiteOr (crushRateParam->load(), 48000.0f),
                            finiteOr (crushMixParam->load(), 100.0f) / 100.0f);
    toneFilter.setParams (juce::jlimit (0, 3, juce::roundToInt (filterTypeParam->load())),
                          finiteOr (filterFreqParam->load(), 20000.0f),
                          finiteOr (filterQParam->load(), 0.71f));

    if (crushOn && crushPos == 0)
    {
        bitcrush.process (buffer);
        pushScopeTap (crushFrame.crushed, buffer, numChannels, numSamples);   // scope: after crushPre
    }
    // v0.20: the filter has its own on switch (the "Off" combo entry is gone);
    // filterOn defaults to false, so a fresh instance still passes audio through
    if (filterOnParam != nullptr && filterOnParam->load() >= 0.5f)
        toneFilter.process (buffer);

    engine.process (buffer, cs, snapshotPub);

    squash.setParams (finiteOr (driveParam->load(), 0.0f), finiteOr (squashParam->load(), 0.0f),
                      finiteOr (shapeParam->load(), 0.3f), finiteOr (biasParam->load(), 0.0f),
                      finiteOr (makeupParam->load(), 0.0f),
                      syncIdx,
                      juce::jlimit (0, 16, juce::roundToInt (rateParam->load())),
                      finiteOr (attackParam->load(), 10.0f), finiteOr (releaseParam->load(), 150.0f),
                      squashOnParam->load() >= 0.5f);
    squash.process (buffer, noteOnHit, pitchChanged, bpm, ppq, playheadValid);
    squashMeters.grDb.store      (squash.grDb.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.env.store       (squash.env.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.t.store         (squash.t.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.shape.store     (squash.shape.load (std::memory_order_relaxed), std::memory_order_relaxed);
    squashMeters.driveGain.store (squash.driveGain.load (std::memory_order_relaxed), std::memory_order_relaxed);

    if (crushOn && crushPos == 1)
    {
        bitcrush.process (buffer);
        pushScopeTap (crushFrame.crushed, buffer, numChannels, numSamples);   // scope: after crushPost
    }
    crushScope.publish (crushFrame);         // once per block, lock-free triple buffer

    // --- wet/dry mix + output gain ---
    mixGain.setTargetValue (juce::jlimit (0.0f, 100.0f, finiteOr (mixParam->load(), 100.0f)) / 100.0f);
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (finiteOr (outputParam->load(), 0.0f)));

    // v0.18 auto gain: match the wet path loudness to the dry input. The trim
    // rides ONLY the wet branch (a plain output trim would fight the mix knob);
    // the target is recomputed once per block, the ramp is per-sample (~500 ms)
    // so the compensation stays click- and zipper-free. Silent input holds.
    const bool autoGainOn = autoGainParam->load() >= 0.5f;
    autoTrimTargetLin = 1.0f;
    if (autoGainOn)
    {
        double drySum = 0.0, wetSum = 0.0;
        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* dp = dryBuffer.getReadPointer (ch);
            const auto* wp = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
            {
                drySum += (double) dp[i] * dp[i];
                wetSum += (double) wp[i] * wp[i];
            }
        }
        const double n = (double) numSamples * (double) numChannels;
        const float dryRms = (float) std::sqrt (drySum / n);
        const float wetRms = (float) std::sqrt (wetSum / n);
        if (dryRms > 1.0e-4f && wetRms > 1.0e-5f)   // near-silence: hold the trim
        {
            const float trimDb = juce::jlimit (-24.0f, 24.0f,
                20.0f * std::log10 (dryRms / wetRms));
            autoTrimTargetLin = juce::Decibels::decibelsToGain (trimDb);
        }
    }

    // The wet path is delayed by the squash oversampling latency; the global
    // dry path must be delayed by the same amount or 0 < mix < 100 % combs.
    const int dryDelayLen = juce::jlimit (0, kDryDelayCap - 1, squash.getLatencySamples());

    float* outPtrs[2] = { numChannels > 0 ? buffer.getWritePointer (0) : nullptr,
                          numChannels > 1 ? buffer.getWritePointer (1) : nullptr };

    // samples outer / channels inner: the shared mix/output ramps must advance
    // exactly once per sample and stay identical on every channel
    const float aTrim = 1.0f - std::exp (-1.0f / (0.5f * (float) getSampleRate()));
    for (int i = 0; i < numSamples; ++i)
    {
        const float mg = mixGain.getNextValue();
        const float og = outputGain.getNextValue();
        autoTrimLin += aTrim * (autoTrimTargetLin - autoTrimLin);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            float dry = dryBuffer.getReadPointer (ch)[i];
            if (dryDelayLen > 0)
            {
                dryDelay[ch][dryPos] = dry;
                dry = dryDelay[ch][(dryPos - dryDelayLen + kDryDelayCap) & (kDryDelayCap - 1)];
            }
            outPtrs[ch][i] = (mg * outPtrs[ch][i] * autoTrimLin + (1.0f - mg) * dry) * og;
        }

        dryPos = (dryPos + 1) & (kDryDelayCap - 1);
    }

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
    if (accent >= 0)
        state.setProperty ("accentName", juce::String (trgui::kAccents[accent].name), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void TonalResonatorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // replaceState drives ValueTree listeners (attachments touch GUI components),
    // which is only safe on the message thread. The VST3 wrapper asserts this in
    // debug only, so a debug build will flag any host (FL autosave / channel
    // duplication) that breaks the contract.
    jassert (juce::MessageManager::existsAndIsCurrentThread());
    if (const auto xml = getXmlFromBinary (data, sizeInBytes);
        xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        // v0.8 migration, kept in v0.9: chord index 9 was the old "Scale"
        // chord type; it no longer selects anything meaningful, so it loads
        // as chord 0 (Minor). Rewrite the XML BEFORE replaceState so the
        // chord parameter never sits on the legacy index.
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

        // States saved before the "version" attribute load as-is (same format);
        // future format migrations branch on xml->getStringAttribute ("version").
        auto newState = juce::ValueTree::fromXml (*xml);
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
// v0.20: the display when the host bypasses the plugin. The host stops calling
// processBlock on bypassed channels - the snapshot flow stops and the spectrum
// would freeze over the knobs. The editor's timer calls this: an unchanged
// seqlock sequence between ticks means the audio path is idle, so publish the
// parameter-only predicted layout (and only when the display-relevant
// parameters actually moved). On the bypass-toggle instant the audio thread
// may race this publish - both writers emit finite data and the seqlock
// reader re-syncs on the next tick, so the worst case is one glitched frame.
void TonalResonatorAudioProcessor::publishPredictedSnapshotIfIdle()
{
    const int seq = snapshotPub.seqValue();
    if (seq != lastPubSeq)
    {
        lastPubSeq = seq;
        idleTickGate = 0;
        return;
    }
    // throttle: ~10 Hz is plenty for a knob-tracking display - rebuilding the
    // spectrum curves on every 30 Hz tick while idle ate the FPS
    if (++idleTickGate < 3)
        return;
    idleTickGate = 0;
    const auto cs = makePredictedSnapshot();
    int fp = 17;
    auto mix = [&fp] (float v)
    {
        int iv;
        std::memcpy (&iv, &v, 4);
        fp = fp * 31 + iv;
    };
    mix ((float) cs.numSlots);
    for (int k = 0; k < tr::kMaxSlots; ++k)
    {
        mix (cs.slotFreqs[k]);
        mix (cs.slotGainsDb[k]);
        mix (cs.slotWidthMults[k]);
    }
    mix (cs.overtonesDb);
    mix (cs.rolloffDbOct);
    mix (cs.widthSt);
    mix (cs.residual);
    // the octave/spread placement lives outside the ControlSnapshot
    mix (finiteOr (allOctParam->load(), 0.0f));
    mix (finiteOr (allOctRootParam->load(), 0.0f));
    mix (finiteOr (allOctThirdParam->load(), 0.0f));
    mix (finiteOr (allOctFifthParam->load(), 0.0f));
    mix (finiteOr (allOctSeventhParam->load(), 0.0f));
    mix (finiteOr (harmonicsParam->load(), 0.0f));
    mix (finiteOr (harmSpreadParam->load(), 0.0f));
    if (fp == lastIdleFp)
        return;
    lastIdleFp = fp;
    engine.publishPredictedSnapshot (cs, snapshotPub);
}

tr::ControlSnapshot TonalResonatorAudioProcessor::makePredictedSnapshot() const
{
    // the display-relevant slice of the processBlock snapshot, built from the
    // current parameters WITHOUT runtime follow state (the static chord /
    // scale / chromatic template - follow needs the audio path anyway)
    tr::ControlSnapshot cs;
    const int rootPc    = juce::jlimit (0, 11, juce::roundToInt (rootParam->load()));
    const int octave    = juce::jlimit (1, 6, juce::roundToInt (octaveParam->load()));
    const int scaleIdx  = juce::jlimit (0, tr::kNumScales - 1, juce::roundToInt (scaleParam->load()));
    const int chordIdx  = juce::jlimit (0, tr::kNumChords - 1, juce::roundToInt (chordParam->load()));
    const int targetIdx = juce::jlimit (0, 2, juce::roundToInt (targetParam->load()));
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
    return cs;
}

//==============================================================================
// Factory function required by the JUCE plugin wrappers
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TonalResonatorAudioProcessor();
}
