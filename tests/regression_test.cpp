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
        std::cout << "Regression checks passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
