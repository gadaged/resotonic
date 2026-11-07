#pragma once

#include <cmath>

#include <juce_audio_processors/juce_audio_processors.h>

//==============================================================================
// Resonant band layout: 3 chord notes x up to N harmonics each
constexpr int kMaxNotes = 3;
constexpr int kMaxHarmonics = 10;
constexpr int kMaxBands = kMaxNotes * kMaxHarmonics;

constexpr float kGateEpsDb        = 0.1f;    // bands within this of 0 dB are bypassed (0 dB = identity)
constexpr float kNyquistGate      = 0.45f;   // band target freq must stay below this fraction of fs
constexpr float kFreqClamp        = 0.475f;  // hard clamp fraction of fs in Biquad (margin > gate)
constexpr int   kCoeffUpdateBlock = 128;     // max samples between coefficient refreshes (anti-zipper)
constexpr float kSmoothingTauSec  = 0.02f;   // smoothing time constant, seconds

inline constexpr const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

//==============================================================================
// Allocation-free peaking biquad (RBJ cookbook formulas, normalized).
// Coefficients are refreshed at block rate; gain changes are smoothed there,
// so no per-sample control smoothing is needed.
struct Biquad
{
    void reset() noexcept          { x1 = x2 = y1 = y2 = 0.0f; }
    void setPassthrough() noexcept { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; }

    inline float process (float x) noexcept
    {
        const float y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x;
        y2 = y1; y1 = y;
        return y;
    }

    void setPeaking (float sampleRate, float f0, float q, float gainDb) noexcept
    {
        if (gainDb < kGateEpsDb)
        {
            setPassthrough();
            return;
        }

        const float a  = std::pow (10.0f, gainDb * 0.025f);
        const float w0 = juce::MathConstants<float>::twoPi
                       * juce::jlimit (15.0f, sampleRate * kFreqClamp, f0) / sampleRate;
        const float cw    = std::cos (w0);
        const float alpha = std::sin (w0) / (2.0f * q);

        const float invA0 = 1.0f / (1.0f + alpha / a);
        b0 = (1.0f + alpha * a) * invA0;
        b1 = (-2.0f * cw) * invA0;
        b2 = (1.0f - alpha * a) * invA0;
        a1 = (-2.0f * cw) * invA0;
        a2 = (1.0f - alpha / a) * invA0;
    }

private:
    float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
    float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
};

//==============================================================================
class TonalResonatorAudioProcessor : public juce::AudioProcessor
{
public:
    TonalResonatorAudioProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                  { return true; }
    const juce::String getName() const override      { return "Tonal Resonator"; }
    bool acceptsMidi() const override                { return false; }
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

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    std::atomic<float>* rootParam      = nullptr;
    std::atomic<float>* octaveParam    = nullptr;
    std::atomic<float>* chordParam     = nullptr;
    std::atomic<float>* gainRootParam  = nullptr;
    std::atomic<float>* gainThirdParam = nullptr;
    std::atomic<float>* gainFifthParam = nullptr;
    std::atomic<float>* overtonesParam = nullptr;
    std::atomic<float>* harmonicsParam = nullptr;
    std::atomic<float>* widthParam     = nullptr;
    std::atomic<float>* outputParam    = nullptr;

    Biquad bands[2][kMaxBands];   // [channel][band], processed in series
    float  bandGainDb[kMaxBands] = {};
    float  glideFreq[kMaxNotes] = {};  // smoothed note base frequencies (log-domain glide)
    float  glideQ = 0.0f;              // smoothed Q
    juce::SmoothedValue<float> outputGain;
    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TonalResonatorAudioProcessor)
};
