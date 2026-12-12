#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "Parameters.h"
#include "DSP/ResonatorEngine.h"
#include "DSP/Squash.h"
#include "DSP/BitCrush.h"
#include "DSP/ToneFilter.h"
#include "DSP/PitchFollow.h"

//==============================================================================
class TonalResonatorAudioProcessor : public juce::AudioProcessor
{
public:
    TonalResonatorAudioProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                  { return true; }
    const juce::String getName() const override
    {
#ifdef JucePlugin_Name
        return JucePlugin_Name;
#else
        return "Resotonic";
#endif
    }
    bool acceptsMidi() const override                { return true; }
    bool producesMidi() const override               { return false; }
    bool isMidiEffect() const override               { return false; }
    double getTailLengthSeconds() const override     { return 2.0; }  // resonant tail estimate

    int getNumPrograms() override                    { return 1; }
    int getCurrentProgram() override                 { return 0; }
    void setCurrentProgram (int) override            {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    //=== per-instance UI theme (v0.19.1: plain atomics instead of live-state
    //=== properties - the host may run the state callbacks off the message
    //=== thread, and writing the live ValueTree from the editor raced them;
    //=== the state methods merge these in and out of copies only) ===
    std::atomic<int> uiThemeLight  { -1 };   // -1 = default (dark), else 0/1
    std::atomic<int> uiAccentIndex { -1 };   // -1 = default (0), else kAccents index

    //=== v0.20: the bypassed-plugin display - the editor's timer calls this;
    //=== unchanged audio sequence suggests idle; the message thread keeps a
    //=== separate predicted layout for the spectrum while bypassed ===
    void publishPredictedSnapshotIfIdle();

    //=== shared GUI state (thread-safe, see Parameters.h) ===
    tr::SpectrumFifo&      getSpectrumFifo()       { return spectrumFifo; }
    tr::SpectrumFifo&      getInputFifo()          { return inputFifo; }    // raw input mono downmix
    tr::SnapshotPublisher& getSnapshotPublisher()  { return snapshotPub; }
    tr::LevelMeterSource&  getMeterSource()        { return meterSource; }
    tr::SquashMeters&      getSquashMeters()       { return squashMeters; }
    tr::FollowInfo&        getFollowInfo()         { return followInfo; }
    tr::CrushScopePublisher& getCrushScope()       { return crushScope; }
    float getTunedCrushRate() const noexcept { return tunedCrushRate.load (std::memory_order_relaxed); }
    tr::PresetManager&     getPresetManager()      { return presetManager; }

private:
    void removeHeldNote (int note, int channel) noexcept;
    void processSegment (juce::AudioBuffer<float>& buffer, const float* const* sidechain,
                         int sidechainChannels, int followIdx, int targetIdx, int syncIdx,
                         bool finalSegment, bool noteOnHit, double bpm, double ppq,
                         bool playheadValid, bool transportPlaying);
    void processTremolo (juce::AudioBuffer<float>& buffer, int latency, double bpm,
                         double ppq, bool transportPlaying) noexcept;
    void publishLevels (const juce::AudioBuffer<float>& buffer, int numChannels) noexcept;
    float delayDry (int channel, float input, int latency) noexcept;
    bool handleMidi (const juce::MidiMessageMetadata& meta) noexcept;
    // v0.20: the display-relevant slice of the processBlock snapshot, built
    // from the current parameters without runtime follow state
    tr::ControlSnapshot makePredictedSnapshot() const;
    std::uint32_t lastPubSeq = 0;
    std::atomic<double> displaySampleRate { 44100.0 };
    int idleTickGate = 0;   // publishes at most every 3rd idle tick (~10 Hz)

    //=== raw parameter cache (read once per block on the audio thread) ===
    std::atomic<float>* rootParam       = nullptr;
    std::atomic<float>* octaveParam     = nullptr;
    std::atomic<float>* scaleParam      = nullptr;
    std::atomic<float>* residualParam   = nullptr;
    std::atomic<float>* squashTrigPitchParam = nullptr;
    std::atomic<float>* chordParam      = nullptr;
    std::atomic<float>* followParam     = nullptr;
    std::atomic<float>* targetParam     = nullptr;
    std::atomic<float>* gainRootParam    = nullptr;
    std::atomic<float>* gainThirdParam   = nullptr;
    std::atomic<float>* gainFifthParam   = nullptr;
    std::atomic<float>* gainSeventhParam = nullptr;
    std::atomic<float>* fineRootParam    = nullptr;
    std::atomic<float>* fineThirdParam   = nullptr;
    std::atomic<float>* fineFifthParam   = nullptr;
    std::atomic<float>* fineSeventhParam = nullptr;
    std::atomic<float>* widthRootParam   = nullptr;
    std::atomic<float>* widthThirdParam  = nullptr;
    std::atomic<float>* widthFifthParam  = nullptr;
    std::atomic<float>* widthSeventhParam = nullptr;
    std::atomic<float>* overtonesParam  = nullptr;
    std::atomic<float>* harmonicsParam  = nullptr;
    std::atomic<float>* rolloffParam    = nullptr;
    std::atomic<float>* widthParam      = nullptr;
    std::atomic<float>* outputParam     = nullptr;
    std::atomic<float>* mixParam        = nullptr;
    std::atomic<float>* driveParam      = nullptr;
    std::atomic<float>* squashParam     = nullptr;
    std::atomic<float>* shapeParam      = nullptr;
    std::atomic<float>* biasParam       = nullptr;
    std::atomic<float>* makeupParam     = nullptr;
    std::atomic<float>* syncParam       = nullptr;
    std::atomic<float>* rateParam       = nullptr;
    std::atomic<float>* attackParam     = nullptr;
    std::atomic<float>* releaseParam    = nullptr;
    std::atomic<float>* crushBitsParam  = nullptr;
    std::atomic<float>* crushRateParam  = nullptr;
    std::atomic<float>* crushTuneParam = nullptr;
    std::atomic<float>* crushDifferenceParam = nullptr;
    std::atomic<float>* crushMixParam   = nullptr;
    std::atomic<float>* crushPosParam   = nullptr;
    std::atomic<float>* crushNotesParam = nullptr;
    std::atomic<float>* filterTypeParam = nullptr;
    std::atomic<float>* filterOnParam   = nullptr;
    std::atomic<float>* filterFreqParam = nullptr;
    std::atomic<float>* filterQParam    = nullptr;
    std::atomic<float>* allOctParam     = nullptr;
    std::atomic<float>* allOctRootParam    = nullptr;
    std::atomic<float>* allOctThirdParam   = nullptr;
    std::atomic<float>* allOctFifthParam   = nullptr;
    std::atomic<float>* allOctSeventhParam = nullptr;
    std::atomic<float>* squashOnParam   = nullptr;
    std::atomic<float>* crushOnParam    = nullptr;
    std::atomic<float>* harmSpreadParam = nullptr;
    std::atomic<float>* seriesParam = nullptr;
    std::atomic<float>* spreadAmountParam = nullptr;
    std::atomic<float>* autoGainParam   = nullptr;
    std::atomic<float>* tremoloOnParam = nullptr;
    std::atomic<float>* tremoloRateParam = nullptr;
    std::atomic<float>* tremoloDepthParam = nullptr;

    tr::ResonatorEngine engine;
    tr::SquashEngine squash;
    tr::BitCrushEngine crushPre, crushPost, crushNotes;
    tr::ToneFilterEngine toneFilter;
    tr::PitchFollowEngine pitchFollow;
    double runSampleRate = 48000.0;       // rate the engines were prepared for (guarded, see prepareToPlay)

    juce::AudioBuffer<float> dryBuffer;      // raw input kept aside for the wet/dry mix
    juce::AudioBuffer<float> resonantLayer;  // output of the resonator minus its input
    // dry-path delay ring: aligns the global mix with the squash oversampling latency
    static constexpr int kDryDelayCap = 64;  // power of two; real latency is ~4-16 samples
    float dryDelay[2][kDryDelayCap] = {};
    int   dryPos = 0;
    bool wasBypassed = false;
    juce::AudioBuffer<float> followMono;     // mono downmix tap for the audio pitch follower
    juce::SmoothedValue<float> mixGain, outputGain, bypassRecovery;
    double tremoloPhase = 0.0;
    float tremoloReduction = 0.0f, tremoloSmoothing = 0.0f;
    // Auto Gain compares delay-aligned powers on a continuous time base.
    float autoTrimLin = 1.0f, autoTrimTargetLin = 1.0f;
    float autoTrimAlpha = 0.0f, autoPowerAlpha = 0.0f;
    double dryPower = 0.0, wetPower = 0.0;
    int autoGainCountdown = 0;

    static constexpr int kHeldCapacity = 16 * 128;
    int heldNotes[kHeldCapacity] = {};       // LIFO stack, top = most recent note
    int heldCount = 0;
    bool lastPitchSidechain = false;
    bool lastPitchRun = false;               // detector was fed last block (false->true edge resets it)
    // v0.14 rate fuse: >= 4 pitch retrigs within 2.5 s means the input is a
    // held chord whose balance keeps re-arming the gate - block further pitch
    // retrigs until the reading stays mono-like (ambiguity < 0.3) for 0.5 s.
    double blockClockSec = 0.0;              // process-block clock for the fuse window
    double retrigTimes[4] = { -1.0e9, -1.0e9, -1.0e9, -1.0e9 };
    int  retrigTimesIdx = 0;
    bool retrigFuseBlown = false;
    double monoStreakSec = 0.0;
    int  lastSquashPc = -1;                  // last pitch class seen by the Note-mode retrig (-1 = none)
    int  pitchRetrigCooldown = 0;            // samples left before the next pitch retrig is allowed
    // v0.16: the Note retrig additionally requires the PITCH trigger mode
    // (squashTrigPitch, default OFF = Attack: only the transient fallback
    // fires, held chords never pump). UI-hidden since v0.16 (user request) -
    // reachable via automation; the reading must also be MONO-like (a held
    // chord keeps the NSDF ambiguity high continuously, a real note change
    // only for ~100 ms).
    static constexpr float kSquashRetrigMaxPolyHigh = 0.25f;
    int  pitchRetrigInterval = 3840;         // min retrig spacing, 140 ms at 48 kHz (set in prepareToPlay)
    // v0.11: the Note-mode pitch retrig fires only on a strong detector lock -
    // NSDF peak floor (clean tones sit near 1.0, polyphony/noise well below).
    static constexpr float kSquashRetrigConf = 0.9f;
    double lastMidiMs = 0.0;                 // informational only (once per block)

    tr::PresetManager presetManager;
    tr::LevelMeterSource meterSource;
    tr::SnapshotPublisher snapshotPub;
    tr::SpectrumFifo spectrumFifo;
    tr::SpectrumFifo inputFifo;              // raw input mono downmix (pre crush/filter)
    tr::SquashMeters squashMeters;
    tr::FollowInfo followInfo;
    tr::CrushScopePublisher crushScope;      // input/crushed mini-scope for the GUI
    std::atomic<float> tunedCrushRate { 0.0f };
    tr::CrushScopeFrame crushFrame;          // rolling 160-sample windows, assembled per block

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessor)
};
