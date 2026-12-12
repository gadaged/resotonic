#include "../Source/PluginProcessor.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace
{
constexpr double sampleRate = 48000.0;

void check (bool ok, const char* label)
{
    if (! ok) throw std::runtime_error (label);
}

void set (TonalResonatorAudioProcessor& proc, const char* id, float value)
{
    auto* parameter = proc.apvts.getParameter (id);
    check (parameter != nullptr, id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

void prepare (TonalResonatorAudioProcessor& proc, int block = 128)
{
    proc.setRateAndBufferSizeDetails (sampleRate, block);
    proc.prepareToPlay (sampleRate, block);
}

void fillTone (float* data, int start, int count, double frequency, double fs = sampleRate)
{
    for (int i = 0; i < count; ++i)
        data[i] = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * frequency * (start + i) / fs));
}

void checkPitch()
{
    for (const auto fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        tr::PitchFollowEngine pitch;
        pitch.prepare (fs, 128);
        std::vector<float> audio ((size_t) (fs * 0.5));
        fillTone (audio.data(), 0, (int) audio.size(), 55, fs);
        pitch.process (audio.data(), (int) audio.size());
        check (pitch.getPitchClass() == 9 && std::abs (pitch.getDetectedHz() - 55.0) < 1.0,
               "Pitch Follow must keep A1 at every supported rate");
        pitch.reset();
        fillTone (audio.data(), 0, (int) audio.size(), fs / std::lround (fs / 12000.0) - 440.0, fs);
        pitch.process (audio.data(), (int) audio.size());
        check (! pitch.isActive(), "A mirror frequency must not trigger Pitch Follow");
    }
}

void checkToneFilter()
{
    tr::ToneFilterEngine filter;
    filter.prepare (sampleRate);
    filter.setParams (1, 1000, 0.71f);
    juce::AudioBuffer<float> audio (1, 512);
    int start = 0;
    const auto process = [&]
    {
        fillTone (audio.getWritePointer (0), start, audio.getNumSamples(), 12000);
        start += audio.getNumSamples();
        filter.process (audio);
        return audio.getMagnitude (0, 0, audio.getNumSamples());
    };
    for (int i = 0; i < 60; ++i) process();
    filter.setParams (3, 1000, 0.71f);
    check (process() < 0.05f, "LP to BP must not leak the dry input");
}

void checkMidiAndLevels()
{
    TonalResonatorAudioProcessor proc;
    set (proc, tr::ids::follow, 1);
    set (proc, tr::ids::sync, 2);
    prepare (proc);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> audio (2, 128);
    audio.clear();
    audio.setSample (0, 16, 0.75f);
    midi.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 127);
    midi.addEvent (juce::MidiMessage::noteOn (2, 64, (juce::uint8) 100), 127);
    proc.processBlock (audio, midi);
    const float envelope = proc.getSquashMeters().env.load();
    check (envelope > 0.0f && envelope < 0.01f, "A final-sample Note On must start its attack there");
    check (proc.getMeterSource().getPeakL() == 0.75f, "The meter must retain a peak from an earlier MIDI segment");
    midi.clear();
    midi.addEvent (juce::MidiMessage::noteOff (2, 64), 0);
    audio.clear();
    proc.processBlock (audio, midi);
    check (proc.getFollowInfo().degree.load() == 2, "Releasing channel 2 must not release channel 1");
}

void checkBusesAndRestart()
{
    TonalResonatorAudioProcessor proc;
    auto layout = proc.getBusesLayout();
    layout.inputBuses.set (0, juce::AudioChannelSet::mono());
    layout.inputBuses.set (1, juce::AudioChannelSet::mono());
    layout.outputBuses.set (0, juce::AudioChannelSet::mono());
    check (proc.setBusesLayout (layout), "Mono plus mono sidechain must be supported");
    set (proc, tr::ids::squashOn, 0);
    prepare (proc);
    juce::AudioBuffer<float> audio (2, 513);
    juce::MidiBuffer midi;
    juce::FloatVectorOperations::fill (audio.getWritePointer (0), 0.25f, 513);
    juce::FloatVectorOperations::fill (audio.getWritePointer (1), 0.5f, 513);
    proc.processBlock (audio, midi);
    for (int i = 0; i < 513; ++i)
        check (audio.getSample (1, i) == 0.5f, "The sidechain input must remain read-only");
    check (audio.getSample (0, 512) == 0.25f, "The oversized block's tail must be rendered");
    prepare (proc);
    audio.clear();
    proc.processBlock (audio, midi);
    check (audio.getMagnitude (0, 0, 513) == 0.0f, "prepareToPlay must clear the old delays");
    audio.setSample (0, 0, 1.0f);
    proc.processBlockBypassed (audio, midi);
    for (int i = 0; i < 513; ++i)
        check (audio.getSample (0, i) == (i == proc.getLatencySamples() ? 1.0f : 0.0f),
               "Host bypass must keep the reported latency");

    juce::FloatVectorOperations::fill (audio.getWritePointer (0), 0.25f, 513);
    proc.processBlockBypassed (audio, midi);
    juce::FloatVectorOperations::fill (audio.getWritePointer (0), 0.25f, 513);
    proc.processBlock (audio, midi);
    check (std::abs (audio.getSample (0, 0) - 0.25f) < 0.01f,
           "Returning from bypass must avoid an empty-delay dropout");
}

void checkFilterAutomation()
{
    TonalResonatorAudioProcessor proc;
    set (proc, tr::ids::filterType, 0);
    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditorAndMakeActive());
    check (editor != nullptr, "The editor must construct");
    set (proc, tr::ids::filterOn, 1);
    check (proc.apvts.getRawParameterValue (tr::ids::filterType)->load() == 0.0f,
           "Opening the editor must not turn legacy Off into LP during automation");
    set (proc, tr::ids::root, 0);
    set (proc, tr::ids::keyAccidental, 2);
    juce::Timer::callPendingTimersSynchronously();
    check (proc.apvts.getRawParameterValue (tr::ids::keyAccidental)->load() == 2.0f,
           "Displaying a natural key must not rewrite host automation");
}

void checkResonator()
{
    auto render = [] (int blockSize)
    {
        tr::ResonatorEngine engine;
        engine.prepare (sampleRate);
        engine.setHarmonicSpread (true);
        tr::ControlSnapshot cs;
        cs.numSlots = 1;
        cs.numHarmonics = 3;
        cs.slotFreqs[0] = 440.0f;
        cs.slotWidthMults[0] = 1.0f;
        cs.slotGainsDb[0] = 24.0f;
        tr::SnapshotPublisher pub;
        juce::AudioBuffer<float> audio (1, blockSize);
        std::vector<float> output (4096);
        for (int start = 0; start < (int) output.size(); start += blockSize)
        {
            fillTone (audio.getWritePointer (0), start, blockSize, 440.0);
            engine.process (audio, cs, pub, start == 0);
            if (start == 0)
            {
                tr::Snapshot snap;
                check (pub.read (snap) && snap.bands[0].active && snap.bands[2].freq == 2640.0f,
                       "Harmonic Spread must start with the selected layout");
            }
            std::copy_n (audio.getReadPointer (0), blockSize, output.data() + start);
        }
        return output;
    };
    check (render (1) == render (128), "Resonator coefficients must advance on the same sample schedule");
}

void checkSnapshots()
{
    struct Frame { unsigned id {}; std::array<unsigned, 120> values {}; };
    tr::LatestSnapshot<Frame> mailbox;
    std::atomic<bool> done { false };
    std::thread writer ([&]
    {
        for (unsigned i = 1; i <= 50000; ++i)
        {
            Frame frame;
            frame.id = i;
            frame.values.fill (i);
            mailbox.publish (frame);
        }
        done.store (true, std::memory_order_release);
    });
    bool consistent = true;
    unsigned previous = 0;
    do
    {
        Frame frame;
        if (mailbox.read (frame))
        {
            consistent = consistent && frame.id >= previous
                && std::all_of (frame.values.begin(), frame.values.end(), [id = frame.id] (unsigned v) { return v == id; });
            previous = frame.id;
        }
    }
    while (! done.load (std::memory_order_acquire));
    writer.join();
    Frame final;
    check (consistent && mailbox.read (final) && final.id == 50000,
           "The audio-to-GUI mailbox must deliver coherent, ordered snapshots");
}

void checkPrediction()
{
    TonalResonatorAudioProcessor proc;
    set (proc, tr::ids::harmonics, 1);
    set (proc, tr::ids::gainRoot, 12);
    set (proc, tr::ids::harmSpread, 1);
    prepare (proc);
    for (int i = 0; i < 4; ++i) proc.publishPredictedSnapshotIfIdle();
    tr::Snapshot snapshot;
    check (proc.getSnapshotPublisher().read (snapshot)
           && snapshot.bands[0].active && ! snapshot.bands[1].active,
           "The bypass prediction must respect the current harmonic count");
}

void checkHarmonicControls()
{
    TonalResonatorAudioProcessor proc;
    set (proc, tr::ids::gainRoot, 12);
    prepare (proc);
    const auto predictThird = [&]
    {
        for (int i = 0; i < 6; ++i) proc.publishPredictedSnapshotIfIdle();
        tr::Snapshot frame;
        check (proc.getSnapshotPublisher().read (frame), "The spectrum prediction must be readable");
        return frame.bands[2].freq;
    };

    const float harmonic = predictThird();
    set (proc, tr::ids::seriesPos, 100);
    const float octave = predictThird();
    check (octave > harmonic && std::abs (octave / harmonic - 4.0f / 3.0f) < 1.0e-5f,
           "Series must change the idle spectrum from harmonics to octaves");

    set (proc, tr::ids::seriesPos, 0);
    set (proc, tr::ids::harmSpread, 1);
    set (proc, tr::ids::spreadAmt, 0);
    check (predictThird() == harmonic, "Spread Amount at zero must leave the placement intact");
    set (proc, tr::ids::spreadAmt, 100);
    check (predictThird() == 2.0f * harmonic, "Full Spread Amount must match 0.20.2");

    auto oldState = proc.apvts.copyState();
    for (const auto* id : { tr::ids::seriesPos, tr::ids::spreadAmt })
        oldState.removeChild (oldState.getChildWithProperty ("id", id), nullptr);
    oldState.setProperty ("version", "0.20.2", nullptr);
    juce::MemoryBlock stateBytes;
    juce::AudioProcessor::copyXmlToBinary (*oldState.createXml(), stateBytes);
    set (proc, tr::ids::seriesPos, 60);
    set (proc, tr::ids::spreadAmt, 40);
    proc.setStateInformation (stateBytes.getData(), (int) stateBytes.getSize());
    check (proc.apvts.getRawParameterValue (tr::ids::seriesPos)->load() == 0.0f
           && proc.apvts.getRawParameterValue (tr::ids::spreadAmt)->load() == 100.0f,
           "An older session must restore neutral harmonic settings");
}

void checkBitCrushTune()
{
    const auto near = [] (float a, float b) { return std::abs (a - b) < 0.01f; };
    const auto clock = tr::BitCrushEngine::tuneRateToRoot;
    check (near (clock (3000, 110, 48000), 3520), "Tune must select the closest octave of A");
    check (near (clock (48000, 110, 44100), 28160), "Tune must not exceed the host sample rate");
    check (near (clock (500, 220, 48000), 880), "Tune must respect the minimum rate");

    for (const int position : { 0, 1 })
    {
        TonalResonatorAudioProcessor proc;
        set (proc, tr::ids::root, 9);
        set (proc, tr::ids::octave, 2);
        set (proc, tr::ids::crushRate, 3000);
        set (proc, tr::ids::crushPos, (float) position);
        set (proc, tr::ids::squashOn, 0);
        constexpr int block = 240;
        prepare (proc, block);
        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi;
        int start = 0;
        const auto measure = [&]
        {
            double fixedSin = 0, fixedCos = 0, tunedSin = 0, tunedCos = 0;
            for (int b = 0; b < 200; ++b)
            {
                fillTone (audio.getWritePointer (0), start, block, 2860);
                audio.copyFrom (1, 0, audio, 0, 0, block);
                proc.processBlock (audio, midi);
                if (b >= 100)
                {
                    for (int i = 0; i < block; ++i)
                    {
                        const double angle = juce::MathConstants<double>::twoPi * (start + i) / sampleRate;
                        const float x = audio.getSample (0, i);
                        fixedSin += x * std::sin (140 * angle);
                        fixedCos += x * std::cos (140 * angle);
                        tunedSin += x * std::sin (660 * angle);
                        tunedCos += x * std::cos (660 * angle);
                    }
                }
                start += block;
            }
            return std::array<double, 2> { std::hypot (fixedSin, fixedCos), std::hypot (tunedSin, tunedCos) };
        };

        const auto fixed = measure();
        check (near (proc.getTunedCrushRate(), 0) && fixed[0] > 4 * fixed[1],
               "The legacy 3000 Hz clock must produce the 140 Hz alias");
        set (proc, tr::ids::crushTune, 1);
        const auto tuned = measure();
        check (near (proc.getTunedCrushRate(), 3520) && tuned[1] > 4 * tuned[0],
               "Tune must move the alias to 660 Hz in both Pre and Post");

        auto legacy = proc.apvts.copyState();
        legacy.removeChild (legacy.getChildWithProperty ("id", tr::ids::crushTune), nullptr);
        juce::MemoryBlock state;
        juce::AudioProcessor::copyXmlToBinary (*legacy.createXml(), state);
        proc.setStateInformation (state.getData(), (int) state.getSize());
        check (near (proc.apvts.getRawParameterValue (tr::ids::crushTune)->load(), 0),
               "An old project must load with Tune off");
    }
}

void checkClockDifference()
{
    constexpr int samples = 48000;
    juce::AudioBuffer<float> input (2, samples);
    fillTone (input.getWritePointer (0), 0, samples, 110.0);
    fillTone (input.getWritePointer (1), 0, samples, 3400.0);

    tr::BitCrushEngine crusher;
    crusher.setParams (9.0f, 5200.0f, 1.0f, true);
    crusher.prepare (sampleRate, samples);
    auto output = input;
    crusher.process (output);
    std::array<double, 2> sourceEnergy {}, differenceEnergy {};
    for (int ch = 0; ch < input.getNumChannels(); ++ch)
    {
        for (int i = samples / 2; i < samples; ++i)
        {
            const double x = input.getSample (ch, i);
            const double delta = output.getSample (ch, i) - x;
            sourceEnergy[(size_t) ch] += x * x;
            differenceEnergy[(size_t) ch] += delta * delta;
        }
    }
    check (differenceEnergy[0] / sourceEnergy[0] < 0.01,
           "Clock Difference must leave the 110 Hz input largely intact");
    check (differenceEnergy[1] / sourceEnergy[1] > 0.6,
           "The same clocks must add a substantial difference at 3400 Hz");

    const auto aliasMagnitude = [&] (double hz)
    {
        double re = 0.0, im = 0.0;
        for (int i = samples / 2; i < samples; ++i)
        {
            const double angle = juce::MathConstants<double>::twoPi * i * hz / sampleRate;
            const double x = output.getSample (1, i);
            re += x * std::cos (angle);
            im += x * std::sin (angle);
        }
        return std::hypot (re, im);
    };
    check (aliasMagnitude (1300.0) > 40.0 && aliasMagnitude (2300.0) > 40.0,
           "Both the 4700 and 5700 Hz clocks must contribute an alias");

    const juce::ScopedNoDenormals noDenormals;
    const float constant = 0.1875f;
    std::fill_n (output.getWritePointer (0), samples, constant);
    std::fill_n (output.getWritePointer (1), samples, -constant);
    crusher.process (output);
    check (std::abs (output.getSample (0, samples - 1) - constant) < 1.0e-6f
           && std::abs (output.getSample (1, samples - 1) + constant) < 1.0e-6f,
           "Identical steady samples must cancel in the difference");

    output = input;
    crusher.setParams (9.0f, 5200.0f, 0.0f, true);
    crusher.prepare (sampleRate, samples);
    crusher.process (output);
    for (int ch = 0; ch < input.getNumChannels(); ++ch)
        check (std::equal (input.getReadPointer (ch), input.getReadPointer (ch) + samples,
                           output.getReadPointer (ch)), "Mix at zero must pass the input through");
}

void checkNotesOnlyCrush()
{
    // A resonant A3 and a 5 kHz component well outside its narrow band.
    const auto render = [] (bool crush, bool notesOnly, float boost, bool difference = false)
    {
        TonalResonatorAudioProcessor proc;
        set (proc, tr::ids::root, 9.0f);
        set (proc, tr::ids::octave, 3.0f);
        set (proc, tr::ids::harmonics, 1.0f);
        set (proc, tr::ids::gainRoot, boost);
        set (proc, tr::ids::width, 0.3f);
        set (proc, tr::ids::squashOn, 0.0f);
        set (proc, tr::ids::crushBits, 8.0f);
        set (proc, tr::ids::crushRate, difference ? 5200.0f : 1400.0f);
        set (proc, tr::ids::crushOn, crush ? 1.0f : 0.0f);
        set (proc, tr::ids::crushPos, 1.0f);
        set (proc, tr::ids::crushNotes, notesOnly ? 1.0f : 0.0f);
        set (proc, tr::ids::crushDifference, difference ? 1.0f : 0.0f);
        const double alias = difference ? 4480.0 : 1180.0;
        constexpr int block = 240;
        prepare (proc, block);
        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi;
        std::array<double, 2> real {}, imag {};
        for (int b = 0; b < 200; ++b)
        {
            for (int i = 0; i < block; ++i)
            {
                const double t = (b * block + i) * juce::MathConstants<double>::twoPi / sampleRate;
                const float value = (float) (0.10 * std::sin (220.0 * t) + 0.13 * std::sin (5000.0 * t));
                audio.setSample (0, i, value);
                audio.setSample (1, i, value);
            }
            proc.processBlock (audio, midi);
            if (b < 100) continue;
            for (int i = 0; i < block; ++i)
            {
                const double t = (b * block + i) * juce::MathConstants<double>::twoPi / sampleRate;
                const float value = audio.getSample (0, i);
                real[0] += value * std::cos (5000.0 * t);
                imag[0] += value * std::sin (5000.0 * t);
                real[1] += value * std::cos (alias * t);
                imag[1] += value * std::sin (alias * t);
            }
        }
        return std::array<double, 2> { std::hypot (real[0], imag[0]), std::hypot (real[1], imag[1]) };
    };

    const auto crushed = render (true, false, 18);
    const auto notes = render (true, true, 18);
    const auto clean = render (false, true, 18);
    const auto empty = render (true, true, 0);
    check (notes[0] > crushed[0] * 5.0 && std::abs (notes[0] / clean[0] - 1.0) < 0.02,
           "Notes Only must preserve the component outside the resonance");
    check (notes[1] > clean[1] + 10.0, "Notes Only must audibly crush the resonance");
    check (std::abs (empty[0] / clean[0] - 1.0) < 0.02 && empty[1] < 0.01,
           "No resonance means no effect in Notes Only");
    const auto notesDifference = render (true, true, 18, true);
    const auto cleanDifference = render (false, true, 18, true);
    check (std::abs (notesDifference[0] / cleanDifference[0] - 1.0) < 0.02
           && notesDifference[1] > cleanDifference[1] + 4.0,
           "Notes Only must apply Clock Difference to the resonance alone");

    TonalResonatorAudioProcessor proc;
    set (proc, tr::ids::crushNotes, 1.0f);
    auto legacy = proc.apvts.copyState();
    legacy.removeChild (legacy.getChildWithProperty ("id", tr::ids::crushNotes), nullptr);
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*legacy.createXml(), state);
    proc.setStateInformation (state.getData(), (int) state.getSize());
    check (proc.apvts.getRawParameterValue (tr::ids::crushNotes)->load() < 0.5f,
           "Sessions saved before Notes Only must retain their Pre/Post path");
}

void checkTremolo()
{
    struct Playhead : juce::AudioPlayHead
    {
        PositionInfo info;
        juce::Optional<PositionInfo> getPosition() const override { return info; }
    };
    const auto render = [] (bool playing, double offset, float depth, bool bypass)
    {
        constexpr int block = 511;
        constexpr double bpm = 96.0;
        Playhead host;
        host.info.setBpm (bpm);
        host.info.setIsPlaying (playing);
        TonalResonatorAudioProcessor proc;
        proc.setPlayHead (&host);
        set (proc, tr::ids::squashOn, 0);
        set (proc, tr::ids::crushOn, 0);
        set (proc, tr::ids::tremoloOn, 1);
        set (proc, tr::ids::tremoloRate, 2);
        set (proc, tr::ids::tremoloDepth, depth);
        prepare (proc, 173); // exercise splitting inside the host buffer
        juce::AudioBuffer<float> audio (2, block);
        juce::MidiBuffer midi;
        std::vector<float> output;
        for (int b = 0; b < 90; ++b)
        {
            host.info.setPpqPosition (offset + (playing ? b * block * bpm / (60.0 * sampleRate) : 0.0));
            std::fill_n (audio.getWritePointer (0), block, 0.32f);
            std::fill_n (audio.getWritePointer (1), block, 0.16f);
            if (bypass) proc.processBlockBypassed (audio, midi);
            else proc.processBlock (audio, midi);
            for (int i = 0; i < block; ++i)
                check (std::abs (audio.getSample (0, i) - 2.0f * audio.getSample (1, i)) < 1.0e-5f,
                       "Tremolo must preserve the channels' level relationship");
            output.insert (output.end(), audio.getReadPointer (0), audio.getReadPointer (0) + block);
        }
        return output;
    };
    const auto near = [] (float a, float b) { return std::abs (a - b) < 0.005f; };
    // At 96 BPM the 1/8 division takes 15000 samples.
    const auto locked = render (true, 0.25, 70, false);
    check (near (locked[22500], 0.32f) && near (locked[30000], 0.096f),
           "Tremolo must phase-lock to a nonzero host beat offset");
    const auto stopped = render (false, 0.25, 70, false);
    check (near (stopped[22500], 0.096f) && near (stopped[30000], 0.32f),
           "Tremolo must keep moving at the host tempo when the transport is stopped");
    const auto zero = render (true, 0.25, 0, false);
    const auto dry = render (true, 0.25, 70, true);
    check (zero == dry, "Zero depth and host bypass must both pass the same dry audio");

    TonalResonatorAudioProcessor proc;
    auto& presets = proc.getPresetManager();
    const auto names = presets.getPresetNames();
    for (const auto* name : { "Tremolo Bass", "Tremolo Lead", "Tremolo Drums" })
        check (presets.applyPreset (names.indexOf (name)) && ! presets.isDirty()
               && proc.apvts.getRawParameterValue (tr::ids::tremoloOn)->load() > 0.5f,
               "Every Tremolo preset must load with the effect enabled");
    check (presets.applyPreset (0) && proc.apvts.getRawParameterValue (tr::ids::tremoloOn)->load() < 0.5f,
           "Default must restore tremolo bypass");

    set (proc, tr::ids::tremoloOn, 1);
    auto legacy = proc.apvts.copyState();
    for (const auto* id : { tr::ids::tremoloOn, tr::ids::tremoloRate, tr::ids::tremoloDepth })
        legacy.removeChild (legacy.getChildWithProperty ("id", id), nullptr);
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary (*legacy.createXml(), state);
    proc.setStateInformation (state.getData(), (int) state.getSize());
    check (proc.apvts.getRawParameterValue (tr::ids::tremoloOn)->load() < 0.5f,
           "Loading a session saved before Tremolo must turn it off");
}

void checkUserPresets()
{
    struct PresetFolder
    {
        juce::File file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                              .getNonexistentChildFile ("Resotonic-test-presets", {});
        ~PresetFolder() { file.deleteRecursively(); }
    } folder;

    TonalResonatorAudioProcessor proc;
    tr::PresetManager presets (proc.apvts, folder.file);
    check (! presets.isDirty(), "A new instance must match Default");
    check (! presets.rescanUserPresets() && ! folder.file.exists(),
           "Reading presets must not create a user folder");
    check (presets.applyPreset (3) && ! presets.isDirty(), "Loading Glass Shimmer must clear the dirty flag");
    set (proc, tr::ids::seriesPos, 60);
    set (proc, tr::ids::spreadAmt, 40);
    set (proc, tr::ids::crushDifference, 1);
    check (presets.isDirty(), "Changing a parameter must flag the preset as edited");
    check (presets.saveUserPreset ("Glass Soft").wasOk() && ! presets.isDirty(),
           "Saving must select the new preset and clear the dirty flag");
    check (presets.getCurrentPresetName() == "Glass Soft", "The current preset must be the saved copy");

    set (proc, tr::ids::seriesPos, 85);
    check (presets.saveUserPreset ("Glass Soft").failed(), "Saving a duplicate must keep the first copy");
    check (presets.saveUserPreset ("../escaped").failed(), "A name must not contain path components");
    check (folder.file.getChildFile ("Glass Soft.xml").copyFileTo (folder.file.getChildFile ("A Glass.xml")),
           "The test copy must be writable");
    check (presets.rescanUserPresets() && presets.getCurrentPresetName() == "Glass Soft",
           "Rescanning must keep the selected file when its index moves");

    check (presets.applyPreset (presets.getCurrentPreset()) && ! presets.isDirty(),
           "A saved preset must reload and match its stored values");
    check (proc.apvts.getRawParameterValue (tr::ids::seriesPos)->load() == 60.0f
           && proc.apvts.getRawParameterValue (tr::ids::spreadAmt)->load() == 40.0f
           && proc.apvts.getRawParameterValue (tr::ids::crushDifference)->load() > 0.5f,
           "User presets must restore the harmonic settings and Clock Difference");

    const auto older = folder.file.getChildFile ("A Glass.xml");
    const auto xml = juce::XmlDocument::parse (older);
    check (xml != nullptr, "Read user preset fixture");
    auto legacy = juce::ValueTree::fromXml (*xml);
    legacy.removeChild (legacy.getChildWithProperty ("id", tr::ids::crushDifference), nullptr);
    check (legacy.createXml()->writeTo (older), "Write the legacy preset fixture");
    check (presets.applyPreset (presets.getPresetNames().indexOf ("A Glass"))
           && proc.apvts.getRawParameterValue (tr::ids::crushDifference)->load() < 0.5f,
           "A user preset saved before Clock Difference must load with it off");
    check (presets.applyPreset (presets.getPresetNames().indexOf ("Glass Soft")), "Reload the saved preset");

    check (folder.file.getChildFile ("Invalid.xml").replaceWithText ("<PARAMS/>"),
           "The invalid preset fixture must be writable");
    presets.rescanUserPresets();
    check (! presets.applyPreset (presets.getPresetNames().indexOf ("Invalid"))
           && presets.getCurrentPresetName() == "Glass Soft",
           "An incomplete preset must leave the current sound and selection in place");
}
}

int main()
{
    try
    {
        juce::ScopedJuceInitialiser_GUI initialise;
        checkPitch();
        checkToneFilter();
        checkMidiAndLevels();
        checkBusesAndRestart();
        checkFilterAutomation();
        checkResonator();
        checkSnapshots();
        checkPrediction();
        checkHarmonicControls();
        checkBitCrushTune();
        checkClockDifference();
        checkNotesOnlyCrush();
        checkTremolo();
        checkUserPresets();
        std::cout << "Regression checks passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
