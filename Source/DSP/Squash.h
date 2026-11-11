#pragma once

#include <atomic>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "../Parameters.h"

namespace tr
{

//==============================================================================
// Tape-style squash: an AR envelope (Free / BPM-synced / Note-triggered, with
// MIDI note-ons, pitch-class changes and a transient-detector fallback as
// triggers) drives a soft-clipper depth. The clipper stage runs 2x
// oversampled; crossfade, DC blocker and makeup are applied at the base rate.
// Dry path is delayed by the oversampler latency so the reported latency
// covers both paths.
class SquashEngine
{
public:
    void prepare (double sampleRate, int maxBlockSize);

    // Raw parameter values, read by the processor once per block; internal
    // smoothing of all of them happens per sample inside process().
    // biasVal (-1..1) shifts the curve's operating point: even harmonics, saw-
    // like asymmetry (the wet-path DC blocker removes the resulting offset).
    // on == false forces depth 0 (transparent dry path); the oversampled
    // clipper stage keeps running so the reported latency never changes.
    void setParams (float driveDb, float squashDb, float shapeVal, float biasVal,
                    float makeupDb, int syncIdx, int rateIdx,
                    float attackMs, float releaseMs, bool on);

    // pitchChanged (v0.10): a confirmed input pitch-class change (processor-side
    // detector, Note sync only) - legato note changes carry no amplitude attack,
    // so the transient fallback cannot see them. v0.11: the processor fires it
    // only on strong (NSDF >= 0.9) locks. Merged with noteOnHit into at most
    // one retrig per block.
    void process (juce::AudioBuffer<float>& buffer, bool noteOnHit, bool pitchChanged,
                  double bpm, double ppqPosition, bool playheadValid);

    int getLatencySamples() const noexcept { return reportedLatency; }

#if TR_OFFLINE_TEST
    // offline harness only: direct observation of the chunked BPM phase
    // bookkeeping (the audio path never reads it)
    long long getPeriodIdxForTest() const noexcept { return lastPeriodIdx; }
#endif

    std::atomic<float> grDb      { 0.0f };  // effective press depth (depth * envelope)
    std::atomic<float> env       { 0.0f };  // envelope value 0..1
    std::atomic<float> t         { 1.0f };  // current ceiling (linear)
    std::atomic<float> shape     { 0.3f };  // smoothed shape 0..1
    std::atomic<float> driveGain { 1.0f };  // smoothed drive gain (linear)

private:
    static constexpr int kMaxWorkBlock = 4096;
    // Dry-path latency line: must stay above the 2x polyphase oversampler
    // latency (~14 samples at 44.1-48 kHz); 512 leaves headroom for 4x.
    static constexpr int kDelayCap     = 512;  // power of two

    enum Phase { phaseIdle, phaseAttack, phaseRelease };

    // BPM note divisions in beats, v0.5 order (largest -> smallest, must match
    // the ids::rate choice list in Parameters.cpp; the dotted entries are
    // 1/1., 1/2., 1/4., 1/8., 1/16., 1/32. - v0.9 renders the dot as U+00B7
    // again, built at runtime, indices unchanged):
    // 4/1 2/1 1/1 1/1. 1/2 1/2. 1/4 1/4. 1/8 1/8. 1/16 1/16. 1/32 1/32. 1/4T 1/8T 1/16T
    static constexpr float kRateBeats[17] =
    {
        16.0f, 8.0f, 4.0f, 6.0f, 2.0f, 3.0f, 1.0f, 1.5f, 0.5f, 0.75f,
        0.25f, 0.375f, 0.125f, 0.1875f,
        2.0f / 3.0f, 1.0f / 3.0f, 1.0f / 6.0f
    };

    double fs = 48000.0;
    int    workBlock = kMaxWorkBlock;
    bool   osEnabled = false;
    int    reportedLatency = 0;

    // raw parameter targets (updated once per block)
    float driveDbT = 0.0f, squashDbT = 0.0f, shapeT = 0.3f, biasT = 0.0f, makeupDbT = 0.0f;
    float attackMsT = 10.0f, releaseMsT = 150.0f;
    int   syncIdxT = 0, rateIdxT = 8;
    bool  onT = true;

    // sample-rate-derived coefficients
    float aDepth   = 0.0f;                 // depth anti-click one-pole, tau 1.5 ms
    float aCtrl    = 0.0f;                 // 20 ms one-pole (drive/shape/makeup)
    float aFastAtt = 0.0f, aFastRel = 0.0f, aSlow = 0.0f;  // transient detector
    float aRefUp   = 0.0f;                 // transient detector reference up-attack (15 ms)
    float dcR      = 0.0f;                 // 8 Hz DC blocker
    int   refractoryLen = 0, fallbackAfter = 0;

    // smoothed state
    float envV = 0.0f, amtSm = 0.0f, driveGainSm = 1.0f, shapeSm = 0.3f, biasSm = 0.0f, makeupSm = 1.0f;
    int   phase = phaseIdle, attackLeft = 0;

    // transient detector (kept warm regardless of the trigger mode).
    // fastEnv: peak tracker (1 ms attack / 30 ms release); slowEnv: reference
    // level of the peak envelope - asymmetric follower (15 ms up / 150 ms down)
    // so a sustained tone sits at fast/slow ~ 1.0 and the Note-mode gate
    // measures a genuine rise over the recent peak level
    float fastEnv = 0.0f, slowEnv = 0.0f, prevFast = 0.0f;
    int   samplesSinceNote = 1 << 30, refractory = 0;
    // Note-mode fallback re-arm hysteresis: after a fallback trigger the
    // detector stays disarmed until the peak envelope has settled back near
    // its recent average (or a 400 ms timeout passes) - otherwise the still-
    // ramping average re-classifies the transient's own tail as an onset and
    // the spurious hit's refractory swallows the next real transient
    bool  fbArmed = true;
    float fbDisarmSec = 0.0f;

    // bpm phase (playhead) and free-running counter (no playhead)
    double    freePos = 0.0;
    long long lastPeriodIdx = -1;

    // per-base-sample curve parameters, written in pass A, read in pass B
    float tArr[kMaxWorkBlock]     = {};
    float driveArr[kMaxWorkBlock] = {};
    float shapeArr[kMaxWorkBlock] = {};
    float biasArr[kMaxWorkBlock]  = {};
    float wArr[kMaxWorkBlock]     = {};

    // work buffer layout: [0, workBlock) = input copy, [workBlock, 2*workBlock) = wet path
    juce::AudioBuffer<float> workBuffer;
    juce::dsp::Oversampling<float> oversampler
    {
        2, 1,   // factor is a power of two: 2^1 = 2x
        juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR,
        true, true
    };

    float dcX1[2] = {}, dcY1[2] = {};
    float dryDelay[2][kDelayCap] = {};
    int   dryDelayLen = 0, delayPos = 0;
};

} // namespace tr
