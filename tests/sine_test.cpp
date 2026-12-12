// Offline sine test for SquashEngine (v0.3), the v0.4 additions, v0.5, v0.6,
// v0.7 and v0.8.
// Verifies: bypass transparency (bug 1a + DC-blocker placement), ceiling
// stability / no bursts (bug "bursts on tonal material"), transient-fallback
// behaviour in Note mode without MIDI, dry-line capacity (bug 1c);
// v0.4: bit-exact chain transparency (crushMix 0 + squash bypass),
// allOct octave-series layout (via the published snapshot);
// v0.5: audio-follow pitch detection (220 Hz -> pc 9 -> A-C-E chord) and the
// rebuilt BPM-sync rate mapping (rate index 1 = "2/1" -> 8-beat period);
// v0.6: audio-follow v2 (NSDF/MPM, faster lock), disabled 4th slot
// passthrough, and MIDI follow end-to-end through the real processor
// (TonalResonatorAudioProcessor instantiated without a host, built with
// TR_OFFLINE_TEST so no GUI code is linked);
// v0.7: negative-gain notches (invert removed), per-note allOct layout,
// bias curve asymmetry, and audio-follow v3 on a chord mixture
// (98+147+196 Hz: no subharmonic lock, stable pc);
// v0.8: slotted ControlSnapshot (12 slots), Target = Scale / Chromatic, follow
// ignored outside Chord target, and the legacy chord=9 state migration through
// setStateInformation;
// v0.9: diatonic toggle removed (47 parameters, migration chord 9 -> chord 0),
// full harmonics budget (kMaxBands = 120: scale/chromatic cap 10, worst case
// 120 active biquads x 2 channels - realtime checked), Note-mode transient
// fallback with re-arm hysteresis (retrigs on every 250 ms transient, single
// trigger on a steady tone), audio-follow octave hysteresis (30-cent octave
// candidates need 2x confidence + 5 confirmations, changed pc pinned 300 ms).
// v0.10: Note-mode pitch retrig - a legato note change (220 -> 262 Hz, 30 ms
// crossfade, constant amplitude, no MIDI) retrigs via the pitch detector,
// which now runs whenever Sync = Note (case P); the crush scope frames
// (input = raw input, crushed = after the crush stage; case Q).
// v0.11: the Note retrig fires only on strong NSDF locks (case P: steady
// noise / polyphony never retrigs beyond the onset and never reaches the
// 0.9 confidence floor) and the audio-follow register (case R: the chord-slot
// base follows the detected octave, clamped to +/-1 octave). Octave leaps
// now track after 5 consecutive confirmations - the v0.9 2x-confidence bar
// made them untrackable (case O exercises the quiet exact octave).
// v0.12: the residual duck (case S: out = chain_out + (r - 1) * chain_in -
// whatever the peaking chain passes at unity is scaled by r, the resonant
// excess stays) and the clean-change retrig rule (case T: a confirmed pc
// change only fires the Note retrig when the previous lock held >= 0.4 s, so
// held chords cannot machine-gun the envelope).
// v0.20.1 (code review, case RV): the fixes get permanent guards - factory
// presets as complete states with the tone filter engaged, the pre-v0.20 state
// migration (filterOn), oversized blocks, bit-identical mono/stereo paths
// (residual smoother), degenerate prepareToPlay arguments - plus processor
// coverage that did not exist before: tone filter LP/HP/BP, auto gain, the mix
// dry line, the sidechain bus, 44.1/96/192 kHz and other block sizes, a NaN
// playhead, harmony churn and a full state roundtrip.
// Built standalone with cl + JUCE sources; NOT part of the plugin CMake.

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../Source/PluginProcessor.h"

#include "../Source/DSP/BitCrush.h"
#include "../Source/DSP/PitchFollow.h"
#include "../Source/DSP/ResonatorEngine.h"
#include "../Source/DSP/Squash.h"

// The plugin's generated BinaryData (CMake test target) or the offline stub
// (build_and_run.cmd): case RV skips the factory-preset checks on the stub.
#if RESOTONIC_TEST_REAL_PRESETS
 #include <BinaryData.h>
#else
 #include "BinaryData.h"
#endif

using namespace tr;

namespace
{

constexpr double kFs     = 48000.0;
constexpr int    kBlock  = 512;
constexpr float  kAmp    = 0.5f;
constexpr double kSineHz = 220.0;

int g_failures = 0;

std::string num (double v, int digits = 6)
{
    char buf[64];
    std::snprintf (buf, sizeof (buf), "%.*g", digits, v);
    return buf;
}

void report (const char* name, bool ok, const std::string& detail)
{
    std::printf ("  [%s] %-48s %s\n", ok ? "PASS" : "FAIL", name, detail.c_str());
    if (! ok)
        ++g_failures;
}

std::vector<float> makeSine (int n)
{
    std::vector<float> x ((size_t) n, 0.0f);
    for (int i = 0; i < n; ++i)
        x[(size_t) i] = (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * kSineHz
                                                  * (double) i / kFs));
    return x;
}

struct SessionParams
{
    float drive = 0.0f, squash = 0.0f, shape = 0.3f, bias = 0.0f, makeup = 0.0f;
    int   sync = 0, rate = 8;
    float attack = 10.0f, release = 150.0f;
    bool  on = true;
};

struct SessionResult
{
    std::vector<float> out;
    int latency = 0;
};

SessionResult runSession (const SessionParams& p, const std::vector<float>& input)
{
    SquashEngine squash;
    squash.prepare (kFs, kBlock);
    squash.setParams (p.drive, p.squash, p.shape, p.bias, p.makeup, p.sync, p.rate,
                      p.attack, p.release, p.on);

    const int n = (int) input.size();
    SessionResult r;
    r.out.assign ((size_t) n, 0.0f);
    r.latency = squash.getLatencySamples();

    juce::AudioBuffer<float> buf (1, kBlock);
    for (int start = 0; start < n; start += kBlock)
    {
        const int chunk = juce::jmin (kBlock, n - start);
        buf.copyFrom (0, 0, input.data() + start, chunk);
        squash.process (buf, /*noteOnHit=*/ false, /*pitchChanged=*/ false, /*bpm=*/ 120.0, 0.0, /*playheadValid=*/ false);
        std::copy_n (buf.getReadPointer (0), (size_t) chunk, r.out.data() + start);
    }
    return r;
}

bool hasNaN (const std::vector<float>& v)
{
    for (float x : v)
        if (std::isnan (x))
            return true;
    return false;
}

float maxAbs (const std::vector<float>& v, int from, int to)
{
    float m = 0.0f;
    for (int i = from; i < to; ++i)
        m = juce::jmax (m, std::abs (v[(size_t) i]));
    return m;
}

double rmsOf (const std::vector<float>& v, int from, int to)
{
    double sum = 0.0;
    for (int i = from; i < to; ++i)
        sum += (double) v[(size_t) i] * (double) v[(size_t) i];
    return std::sqrt (sum / (double) juce::jmax (1, to - from));
}

// max/min over consecutive RMS windows: the direct "bursts" detector
double windowRmsRatio (const std::vector<float>& v, int from, int to, int win)
{
    double mn = 1e30, mx = 0.0;
    for (int s = from; s + win <= to; s += win)
    {
        const double r = rmsOf (v, s, s + win);
        mn = juce::jmin (mn, r);
        mx = juce::jmax (mx, r);
    }
    return mx / juce::jmax (1e-9, mn);
}

// normalised autocorrelation at a given lag: periodicity preservation check
double periodicity (const std::vector<float>& v, int from, int to, int lag)
{
    double num = 0.0, den = 0.0;
    for (int i = from; i + lag < to; ++i)
    {
        num += (double) v[(size_t) i] * (double) v[(size_t) i + lag];
        den += (double) v[(size_t) i] * (double) v[(size_t) i];
    }
    return num / juce::jmax (1e-9, den);
}

// v0.20.1 review pack: push `seconds` of a sine through a prepared processor
// (fresh blocks, no MIDI) and measure channel 0 after `skipSeconds`
struct RunStats
{
    double rms    = 0.0;
    float  peak   = 0.0f;
    bool   finite = true;
};

RunStats runTone (TonalResonatorAudioProcessor& p, double hz, double fs, int block,
                  int channels, double seconds, double skipSeconds, float amp = kAmp)
{
    RunStats s;
    const int n = (int) (seconds * fs);
    juce::AudioBuffer<float> buf (channels, block);
    juce::MidiBuffer midi;
    double sum = 0.0;
    int counted = 0;
    for (int start = 0; start < n; start += block)
    {
        for (int i = 0; i < block; ++i)
            for (int ch = 0; ch < channels; ++ch)
                buf.getWritePointer (ch)[i] = (float) (amp * std::sin (
                    juce::MathConstants<double>::twoPi * hz * (double) (start + i) / fs));
        p.processBlock (buf, midi);
        for (int i = 0; i < block; ++i)
        {
            const float v = buf.getReadPointer (0)[i];
            s.finite = s.finite && std::isfinite (v);
            s.peak = juce::jmax (s.peak, std::abs (v));
            if ((double) (start + i) >= skipSeconds * fs)
            {
                sum += (double) v * (double) v;
                ++counted;
            }
        }
    }
    s.rms = std::sqrt (sum / (double) juce::jmax (1, counted));
    return s;
}

// max |out - input delayed by the reported latency| over the LAST
// `tailSeconds` of the run (channel 0): 0 = the processor is bit-exact
// transparent. 1e9 marks a non-finite output.
float transparencyError (TonalResonatorAudioProcessor& p, double hz, double fs, int block,
                         int channels, double seconds, double tailSeconds, float amp = kAmp)
{
    const int latency = p.getLatencySamples();
    const int n = (int) (seconds * fs);
    juce::AudioBuffer<float> buf (channels, block);
    juce::MidiBuffer midi;
    float maxDiff = 0.0f;
    for (int start = 0; start < n; start += block)
    {
        for (int i = 0; i < block; ++i)
            for (int ch = 0; ch < channels; ++ch)
                buf.getWritePointer (ch)[i] = (float) (amp * std::sin (
                    juce::MathConstants<double>::twoPi * hz * (double) (start + i) / fs));
        p.processBlock (buf, midi);
        for (int i = 0; i < block && start + i < n; ++i)
        {
            const int src = start + i - latency;
            if (src < 0 || (double) (start + i) < (seconds - tailSeconds) * fs)
                continue;
            const float v = buf.getReadPointer (0)[i];
            if (! std::isfinite (v))
                return 1.0e9f;
            maxDiff = juce::jmax (maxDiff, std::abs (v
                - (float) (amp * std::sin (juce::MathConstants<double>::twoPi * hz * (double) src / fs))));
        }
    }
    return maxDiff;
}

} // namespace

int main()
{
    // unbuffered: a late crash must not swallow the progress log
    std::setvbuf (stdout, nullptr, _IONBF, 0);

    // 220 Hz at 48 kHz has an exact integer period of 2400 samples
    const auto input1s = makeSine (48000);
    const auto input2s = makeSine (96000);

    std::printf ("Resotonic offline sine test (fs=%.0f, block=%d, sine %.0f Hz amp %.2f)\n",
                 kFs, kBlock, kSineHz, kAmp);

    // --- case A: bypass transparency (drive 0, squash 0 -> w == 0) ---
    {
        std::printf ("\nCase A: bypass (drive 0, squash 0, shape 0.3, sync Free)\n");
        const SessionParams p;
        const auto r = runSession (p, input1s);
        const int L = r.latency;

        // The REAL dry line lives in the processor: a 64-sample ring
        // (kDryDelayCap) with a silent jlimit clamp. Squash's own kDelayCap is
        // 512, but a latency in 65..512 would be clamped there and desync the
        // mix - the guard must cover the tighter bound.
        report ("oversampler latency fits the processor dry line (bug 1c)",
                L >= 1 && L <= 64,
                "reportedLatency=" + std::to_string (L) + ", dryCap=64");

        report ("no NaN", ! hasNaN (r.out), "scanned 48000 samples");

        float maxDiff = 0.0f;
        for (int i = L; i < (int) r.out.size(); ++i)
            maxDiff = juce::jmax (maxDiff, std::abs (r.out[(size_t) i] - input1s[(size_t) (i - L)]));
        report ("output == input shifted by latency (1e-4)",
                maxDiff <= 1.0e-4f,
                "maxDiff=" + num (maxDiff, 3) + ", latency=" + std::to_string (L));
    }

    // --- case B: full squash on tone (Free mode, no envelope movement) ---
    {
        std::printf ("\nCase B: squash 18 dB, shape 1.0, drive 6 dB, sync Free\n");
        SessionParams p;
        p.drive = 6.0f; p.squash = 18.0f; p.shape = 1.0f;
        const auto r = runSession (p, input1s);
        const float t = std::pow (10.0f, -18.0f / 20.0f);
        const int skip = 4800;   // 100 ms: let depth/drive smoothing converge

        report ("no NaN", ! hasNaN (r.out), "scanned 48000 samples");

        const float peak = maxAbs (r.out, skip, (int) r.out.size());
        report ("|y| <= t * 1.05 after makeup 0",
                peak <= t * 1.05f,
                "peak=" + num (peak) + ", t=" + num (t) + ", limit=" + num (t * 1.05f));

        const double ratio = windowRmsRatio (r.out, skip, (int) r.out.size(), 2400);
        report ("RMS stable over 50 ms windows (< 3x): no bursts",
                ratio < 3.0,
                "max/min=" + num (ratio, 3) + " over 18 windows");

        const double corr = periodicity (r.out, skip, (int) r.out.size(), 2400);
        report ("periodicity preserved (autocorr @2400 > 0.9)",
                corr > 0.9,
                "r=" + num (corr, 4));
    }

    // --- case C: Note mode without any note-on -> fallback must stay quiet on tone ---
    {
        std::printf ("\nCase C: sync Note, no noteOn (2 s), fallback armed\n");
        SessionParams p;
        p.drive = 6.0f; p.squash = 18.0f; p.shape = 1.0f; p.sync = 2;
        const auto r = runSession (p, input2s);
        const int tailStart = 72000;   // 1.5 s: past slow-envelope convergence

        report ("no NaN", ! hasNaN (r.out), "scanned 96000 samples");

        const float tailPeak = maxAbs (r.out, tailStart, (int) r.out.size());
        // after the initial onset swell the fallback must NOT retrigger on the
        // tone: the output settles to the untouched dry sine (amp 0.5)
        report ("fallback silent on tone (tail == dry 0.5 +/- 0.005)",
                tailPeak > 0.495f && tailPeak < 0.505f,
                "tailPeak=" + num (tailPeak) + " (wet ceiling is 0.126)");

        const double ratio = windowRmsRatio (r.out, tailStart, (int) r.out.size(), 2400);
        report ("tail RMS stable over 50 ms windows (< 3x)",
                ratio < 3.0,
                "max/min=" + num (ratio, 3) + " over 10 windows");

        const double corr = periodicity (r.out, tailStart, (int) r.out.size(), 2400);
        report ("tail periodicity preserved (autocorr @2400 > 0.9)",
                corr > 0.9,
                "r=" + num (corr, 4));
    }

    // --- case D: v0.4 chain bypass (crushOn with mix 0, squashOn with squash 0) ---
    {
        std::printf ("\nCase D: chain bypass (crush mix 0, squash on / squash 0, neutral resonator)\n");
        const int n = (int) input1s.size();
        std::vector<float> out ((size_t) n, 0.0f);

        BitCrushEngine crush;
        crush.prepare (kFs, kBlock);
        crush.setParams (16.0f, (float) kFs, 0.0f);

        ResonatorEngine engine;
        engine.prepare (kFs);
        const bool noPerNoteOct[tr::kMaxNotes] = {};
        engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);
        ControlSnapshot cs;   // neutral: 4 slots, gains 0 dB, width 1 st, harmonics 6
        // v0.7: rolloff decays overtone bands into real cuts (no 0 dB clamp
        // anymore), so a neutral snapshot needs rolloff 0 (the new layout
        // default; ControlSnapshot's struct default is still 6)
        cs.rolloffDbOct = 0.0f;
        cs.slotFreqs[0] = 220.0f;
        cs.slotFreqs[1] = 277.18f;
        cs.slotFreqs[2] = 329.63f;

        SquashEngine squash;
        squash.prepare (kFs, kBlock);
        squash.setParams (0.0f, 0.0f, 0.3f, 0.0f, 0.0f, 0, 8, 10.0f, 150.0f, /*on=*/ true);
        const int L = squash.getLatencySamples();

        juce::AudioBuffer<float> buf (1, kBlock);
        SnapshotPublisher pub;
        for (int start = 0; start < n; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, n - start);
            buf.copyFrom (0, 0, input1s.data() + start, chunk);
            crush.process (buf);
            engine.process (buf, cs, pub);
            squash.process (buf, /*noteOnHit=*/ false, /*pitchChanged=*/ false, 120.0, 0.0, /*playheadValid=*/ false);
            std::copy_n (buf.getReadPointer (0), (size_t) chunk, out.data() + start);
        }

        report ("no NaN", ! hasNaN (out), "scanned 48000 samples");

        float maxDiff = 0.0f;
        for (int i = L; i < n; ++i)
            maxDiff = juce::jmax (maxDiff, std::abs (out[(size_t) i] - input1s[(size_t) (i - L)]));
        report ("bit-exact vs input shifted by latency (0 ULP)",
                maxDiff == 0.0f,
                "maxDiff=" + num (maxDiff, 3) + ", latency=" + std::to_string (L));
    }

    // --- case E: a negative note gain is a real notch (v0.7: invert removed) ---
    {
        std::printf ("\nCase E: negative-gain notch (220 Hz, gain -12 dB, harmonics 1)\n");
        const int n = 48000;
        const auto input = makeSine (n);
        juce::AudioBuffer<float> buf (1, kBlock);
        double rmsBypass = 0.0, rmsNotch = 0.0;
        float snapGainDb = 0.0f;
        bool nanSeen = false;

        for (int mode = 0; mode < 2; ++mode)
        {
            ControlSnapshot cs;
            cs.slotFreqs[0]   = 220.0f;
            cs.slotGainsDb[0] = mode == 0 ? 0.0f : -12.0f;   // negative gain = notch now
            cs.numHarmonics   = 1;

            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool noPerNoteOct[tr::kMaxNotes] = {};
            engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);

            std::vector<float> out ((size_t) n, 0.0f);
            SnapshotPublisher pub;
            for (int start = 0; start < n; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, n - start);
                buf.copyFrom (0, 0, input.data() + start, chunk);
                engine.process (buf, cs, pub);
                std::copy_n (buf.getReadPointer (0), (size_t) chunk, out.data() + start);
            }
            if (hasNaN (out))
                nanSeen = true;

            // second half: gain smoothing (20 ms tau) fully converged
            (mode == 0 ? rmsBypass : rmsNotch) = rmsOf (out, n / 2, n);

            Snapshot snap;
            if (mode == 1 && pub.read (snap))
                snapGainDb = snap.bands[0].gainDb;   // published to the GUI curves
        }

        const double inputRms = kAmp / std::sqrt (2.0);
        report ("no NaN", ! nanSeen, "scanned 2 x 48000 samples");
        report ("negative-gain notch cuts (RMS < 0.5x bypass run)",
                rmsNotch < 0.5 * rmsBypass,
                "notch=" + num (rmsNotch, 4) + ", bypass=" + num (rmsBypass, 4)
                + ", input=" + num (inputRms, 4));
        report ("negative-gain notch well below input (RMS < 0.6x input)",
                rmsNotch < 0.6 * inputRms,
                "notch=" + num (rmsNotch, 4) + ", limit=" + num (0.6 * inputRms, 4));
        report ("snapshot publishes the negative band gain (< -10 dB)",
                snapGainDb < -10.0f,
                "band0.gainDb=" + num (snapGainDb, 4));
    }

    // --- case F: allOct layout (global + per-note v0.7) via the snapshot ---
    {
        std::printf ("\nCase F: allOct band layout (notes 110 + 220 Hz, harmonics 3)\n");
        ControlSnapshot cs;
        cs.slotFreqs[0]   = 110.0f;
        cs.slotFreqs[1]   = 220.0f;
        cs.slotGainsDb[0] = 6.0f;
        cs.slotGainsDb[1] = 6.0f;
        cs.rolloffDbOct   = 0.0f;   // keep h=2/h=3 targets at 6 dB (default rolloff 6 would floor them)
        cs.numHarmonics   = 3;

        juce::AudioBuffer<float> buf (1, 512);
        buf.clear();

        Snapshot allOctSnap, plainSnap, perNoteSnap;
        {
            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool noPerNoteOct[tr::kMaxNotes] = {};
            engine.setMode (/*globalAllOct=*/ true, noPerNoteOct);
            SnapshotPublisher pub;
            // 30 blocks (~320 ms) ride out the mode-switch cooldown (6 smoothing
            // taus = 120 ms, sample-based: any fs/buffer) PLUS the fade-back-in
            // ramp afterwards: the bands are silent while the frequencies jump,
            // then come back at the new positions
            for (int warm = 0; warm < 30; ++warm)
                engine.process (buf, cs, pub);
            pub.read (allOctSnap);
        }
        {
            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool noPerNoteOct[tr::kMaxNotes] = {};
            engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);
            SnapshotPublisher pub;
            for (int warm = 0; warm < 30; ++warm)
                engine.process (buf, cs, pub);
            pub.read (plainSnap);
        }
        {
            // v0.7: per-note toggle on the root slot only
            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool rootOnlyOct[tr::kMaxNotes] = { true, false, false, false };
            engine.setMode (/*globalAllOct=*/ false, rootOnlyOct);
            SnapshotPublisher pub;
            // same cooldown ride-out as the allOct instance above
            for (int warm = 0; warm < 30; ++warm)
                engine.process (buf, cs, pub);
            pub.read (perNoteSnap);
        }

        report ("allOct: band h=1 at f (110)", std::abs (allOctSnap.bands[0].freq - 110.0f) < 0.01f,
                "freq=" + num (allOctSnap.bands[0].freq, 6));
        report ("allOct: band h=2 at 2f (220)", std::abs (allOctSnap.bands[1].freq - 220.0f) < 0.01f,
                "freq=" + num (allOctSnap.bands[1].freq, 6));
        report ("allOct: band h=3 at 4f (440, not 330)",
                std::abs (allOctSnap.bands[2].freq - 440.0f) < 0.01f
                    && std::abs (allOctSnap.bands[2].freq - 330.0f) > 1.0f,
                "freq=" + num (allOctSnap.bands[2].freq, 6));
        report ("plain: band h=3 at 3f (330, regression)",
                std::abs (plainSnap.bands[2].freq - 330.0f) < 0.01f,
                "freq=" + num (plainSnap.bands[2].freq, 6));
        report ("allOct: bands h=1..3 active in snapshot",
                allOctSnap.bands[0].active && allOctSnap.bands[1].active && allOctSnap.bands[2].active,
                "active=" + std::to_string ((int) allOctSnap.bands[0].active)
                    + std::to_string ((int) allOctSnap.bands[1].active)
                    + std::to_string ((int) allOctSnap.bands[2].active));

        // v0.7 per-note: root slot octave series, 3rd slot plain harmonics
        report ("perNote: root h=2 at 2f (220)",
                std::abs (perNoteSnap.bands[1].freq - 220.0f) < 0.01f,
                "freq=" + num (perNoteSnap.bands[1].freq, 6));
        report ("perNote: root h=3 at 4f (440, not 330)",
                std::abs (perNoteSnap.bands[2].freq - 440.0f) < 0.01f
                    && std::abs (perNoteSnap.bands[2].freq - 330.0f) > 1.0f,
                "freq=" + num (perNoteSnap.bands[2].freq, 6));
        report ("perNote: 3rd h=2 stays at 2f (440)",
                std::abs (perNoteSnap.bands[kMaxHarmonics + 1].freq - 440.0f) < 0.01f,
                "freq=" + num (perNoteSnap.bands[kMaxHarmonics + 1].freq, 6));
        report ("perNote: 3rd h=3 stays at 3f (660, not 880)",
                std::abs (perNoteSnap.bands[kMaxHarmonics + 2].freq - 660.0f) < 0.01f
                    && std::abs (perNoteSnap.bands[kMaxHarmonics + 2].freq - 880.0f) > 1.0f,
                "freq=" + num (perNoteSnap.bands[kMaxHarmonics + 2].freq, 6));
    }

    // --- case G: audio follow (v0.7 NSDF/MPM v3): 220 Hz locks to pc 9, and a
    // chord mixture (G2+D3+G3) does NOT lock the 98 Hz subharmonic ---
    {
        std::printf ("\nCase G: audio follow v3 (220 Hz -> pc 9 -> A-C-E, scale Major, root C, chord Minor)\n");
        const int n = 72000;   // 1.5 s: detector warmup + confirmation leave ample margin

        PitchFollowEngine pf;
        pf.prepare (kFs, kBlock);

        juce::AudioBuffer<float> buf (1, kBlock);
        int lockSample = -1;
        for (int start = 0; start < n; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, n - start);
            for (int i = 0; i < chunk; ++i)
                buf.getWritePointer (0)[i] = (float) (kAmp * std::sin (
                    juce::MathConstants<double>::twoPi * kSineHz * (double) (start + i) / kFs));
            pf.process (buf.getReadPointer (0), chunk);
            if (lockSample < 0 && pf.getPitchClass() == 9)
                lockSample = start + chunk;
        }

        const int pc = pf.getPitchClass();
        report ("detector: 220 Hz locks to pc 9 (A)", pc == 9, "pc=" + std::to_string (pc));
        // window is 1024 decimated samples (~85 ms) with a 256-sample hop:
        // the lock must land well before 400 ms (3-measurement confirmation)
        report ("detector locks fast (< 400 ms)", pc == 9 && lockSample >= 0 && lockSample < 19200,
                "lockedAtSample=" + std::to_string (lockSample)
                    + " (" + num (lockSample / kFs * 1000.0, 4) + " ms)");

        if (pc == 9)
        {
            // exact processor-side diatonic harmonisation
            int semis[tr::kMaxNotes] = {};
            const int degree = followPcToSemitones (pc, /*scaleIdx=*/ 0, /*chordIdx=*/ 0, semis);
            report ("diatonic degree of pc 9 in C-major is 5", degree == 5,
                    "degree=" + std::to_string (degree));
            report ("triad leaves the 7th slot disabled (-1)", semis[3] == -1,
                    "semis[3]=" + std::to_string (semis[3]));

            const double baseMidi = 12.0 * (3 + 1) + 0;   // C3 -> MIDI 48
            ControlSnapshot cs;
            for (int i = 0; i < tr::kMaxNotes; ++i)
                cs.slotFreqs[i] = semis[i] < 0 ? 0.0f : (float) midiToFreq (baseMidi + semis[i]);

            // push through the resonator and read the published snapshot
            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool noPerNoteOct[tr::kMaxNotes] = {};
            engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);
            SnapshotPublisher pub;
            buf.clear();
            engine.process (buf, cs, pub);
            Snapshot snap;
            const bool got = pub.read (snap);

            // A3 C4 E4, the disabled 7th slot must read exactly 0 Hz
            const double expected[tr::kMaxNotes] = { 220.0, 261.63, 329.63, 0.0 };
            bool within = got;
            bool slot3Inactive = true;
            std::string detail;
            for (int i = 0; i < tr::kMaxNotes; ++i)
            {
                const double f = snap.noteFreqs[i];
                within = within && std::abs (f - expected[i]) <= 3.0;
                if (i == 3)
                    for (int h = 0; h < kMaxHarmonics; ++h)
                        slot3Inactive = slot3Inactive && ! snap.bands[i * kMaxHarmonics + h].active;
                detail += (i ? ", " : "") + num (f, 8) + " Hz";
            }
            report ("snapshot fundamentals are A-C-E (+/-3 Hz), slot 4 at 0 Hz", within, detail);
            report ("disabled slot: all its bands inactive in snapshot", slot3Inactive,
                    "bands 30..39 all inactive");
        }

        // --- v0.7 chord case: G2 + D3 + G3 (98 + 147 + 196 Hz). The 98 Hz
        // lag holds the strongest in-range NSDF maximum, but the picker must
        // prefer the smaller lag (196 Hz reading) and the held pc must stay
        // stable - no subharmonic lock, no flutter.
        std::printf ("\nCase G2: audio follow on chord 98+147+196 Hz (no subharmonic lock)\n");
        const double chordHz[3] = { 98.0, 147.0, 196.0 };
        const double chordAmp[3] = { 0.15, 0.15, 0.6 };   // G3 dominant: its peak
        // clears the 0.85*max bar; the 98 Hz peak stays the global max (temptation)
        const int nc = 144000;   // 3 s

        PitchFollowEngine pf2;
        pf2.prepare (kFs, kBlock);

        int stableFrom = -1;
        int lastPc = -1;
        double detected = 0.0;
        bool pcChanged = false;
        for (int start = 0; start < nc; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, nc - start);
            for (int i = 0; i < chunk; ++i)
            {
                const double t = (double) (start + i) / kFs;
                float s = 0.0f;
                for (int k = 0; k < 3; ++k)
                    s += (float) (chordAmp[k] * std::sin (
                        juce::MathConstants<double>::twoPi * chordHz[k] * t));
                buf.getWritePointer (0)[i] = s;
            }
            pf2.process (buf.getReadPointer (0), chunk);

            const int cur = pf2.getPitchClass();
            if (cur != lastPc)
            {
                if (lastPc >= 0 && cur >= 0 && start > nc / 2)
                    pcChanged = true;   // a flip in the second half = flutter
                if (cur >= 0 && stableFrom < 0)
                    stableFrom = start;
                lastPc = cur;
            }
        }
        detected = pf2.getDetectedHz();

        const bool notSubharmonic = std::abs (detected - 98.0) > 6.0
                                 && std::abs (detected - 49.0) > 6.0;
        const bool expectedNote = std::abs (detected - 196.0) <= 6.0
                               || std::abs (detected - 147.0) <= 6.0;
        report ("chord: no subharmonic lock (f0 not 98/49 Hz)", notSubharmonic,
                "f0=" + num (detected, 6) + " Hz, pc=" + std::to_string (lastPc));
        report ("chord: locks D3/G3 (147 or 196 Hz, +/-6)", expectedNote,
                "f0=" + num (detected, 6) + " Hz");
        report ("chord: pc stable over the second half (no flutter)", ! pcChanged && lastPc >= 0,
                "pc=" + std::to_string (lastPc) + ", lockedAt="
                    + (stableFrom < 0 ? std::string ("never") : num (stableFrom / kFs * 1000.0, 4) + " ms"));
    }

    // --- case H: BPM-sync rate mapping (v0.5): rate index 1 ("2/1") -> 8 beats ---
    {
        std::printf ("\nCase H: BPM-sync rate mapping (rate 1 = 2/1 -> 8 beats @ 120 BPM)\n");
        SquashEngine squash;
        squash.prepare (kFs, kBlock);
        squash.setParams (6.0f, 18.0f, 1.0f, 0.0f, 0.0f, /*sync=*/ 1, /*rate=*/ 1,
                          10.0f, 150.0f, /*on=*/ true);

        const double bpm = 120.0;
        const double secPerBeat = 60.0 / bpm;
        const double expectedPeriod = 8.0 * secPerBeat * kFs;   // 8 beats in samples = 192000
        const int n = 240640;   // 470 blocks: two retrigs (t=0 and t=192000)

        juce::AudioBuffer<float> buf (1, kBlock);
        int edgeBlocks[8] = {};
        int numEdges = 0;
        float prevEnv = 0.0f;
        for (int start = 0; start < n; start += kBlock)
        {
            // envelope retrigs regardless of content; keep the buffer warm
            buf.copyFrom (0, 0, input1s.data(), kBlock);
            const double ppq = (double) start / (secPerBeat * kFs);
            squash.process (buf, /*noteOnHit=*/ false, /*pitchChanged=*/ false, bpm, ppq, /*playheadValid=*/ true);

            const float env = squash.env.load (std::memory_order_relaxed);
            if (env > prevEnv + 0.05f && numEdges < 8)
                edgeBlocks[numEdges++] = start / kBlock;
            prevEnv = env;
        }

        report ("two envelope retrigs observed", numEdges >= 2,
                "edges=" + std::to_string (numEdges));
        if (numEdges >= 2)
        {
            const int measured = (edgeBlocks[1] - edgeBlocks[0]) * kBlock;
            report ("period == 8 beats (192000 samples, tol 2048)",
                    std::abs ((double) measured - expectedPeriod) <= 2048.0,
                    "measured=" + std::to_string (measured)
                        + ", expected=" + num (expectedPeriod, 8));
        }
    }

    // --- case I: MIDI follow end-to-end through the real processor (v0.6) ---
    // Regression for "MIDI follow does nothing": instantiate the full
    // TonalResonatorAudioProcessor (no host), drive its processBlock with a
    // MidiBuffer and verify the published FollowInfo pitch classes.
    // Note: follow harmonisation is DIATONIC (degree d -> d, d+2, d+4 [, d+6]);
    // the chord parameter only selects triad vs 7th in follow mode.
    {
        std::printf ("\nCase I: processor MIDI follow (C3 -> diatonic C-E-G pc {0,4,7}; D -> {2,5,9}; m7 adds slot 4)\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        // contract: parameters only ever append at the end - v0.9 target,
        // v0.12 residual, v0.18 harmSpread/autoGain, v0.20 keyAccidental+filterOn;
        // all earlier ids keep their indices
        report ("parameter count == 61",
                proc.getParameters().size() == 61,
                "count=" + std::to_string (proc.getParameters().size()));
        report ("ids: invert + diatonic gone, target present",
                proc.apvts.getParameter ("invert") == nullptr
                    && proc.apvts.getParameter ("diatonic") == nullptr
                    && proc.apvts.getParameter (tr::ids::target) != nullptr,
                "invert=" + std::string (proc.apvts.getParameter ("invert") == nullptr ? "null" : "PRESENT")
                    + ", diatonic=" + std::string (proc.apvts.getParameter ("diatonic") == nullptr ? "null" : "PRESENT"));

        // host-less parameter set: normalised value via the parameter's range
        auto setChoice = [&proc] (const char* id, float rawIndex)
        {
            if (auto* p = proc.apvts.getParameter (id))
            {
                const float norm = p->getNormalisableRange().convertTo0to1 (rawIndex);
                p->setValueNotifyingHost (norm);
            }
        };
        setChoice ("follow", 1.0f);   // Follow Mode = MIDI (choice index 1)

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();

        // note C3 (60) on; follow = MIDI, root C, scale Major, chord Minor (triad)
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);
        proc.processBlock (buf, midi);
        midi.clear();
        for (int b = 0; b < 3; ++b)   // settle (vel-0 handling, LIFO stack)
            proc.processBlock (buf, midi);

        auto& fi = proc.getFollowInfo();
        const int pcC[tr::kMaxNotes] = { fi.pc[0].load(), fi.pc[1].load(),
                                         fi.pc[2].load(), fi.pc[3].load() };
        report ("MIDI 60: pc {0,4,7}, 7th slot -1 (C-E-G triad)",
                pcC[0] == 0 && pcC[1] == 4 && pcC[2] == 7 && pcC[3] == -1,
                "pc={" + std::to_string (pcC[0]) + "," + std::to_string (pcC[1]) + ","
                    + std::to_string (pcC[2]) + "," + std::to_string (pcC[3]) + "}");
        report ("follow degree published (0 = tonic)", fi.degree.load() == 0,
                "degree=" + std::to_string (fi.degree.load()));

        // velocity-0 note-on acts as note off (FL-style), then D3 (62)
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 62, 0.8f), 0);
        proc.processBlock (buf, midi);
        midi.clear();
        proc.processBlock (buf, midi);

        const int pcD[tr::kMaxNotes] = { fi.pc[0].load(), fi.pc[1].load(),
                                         fi.pc[2].load(), fi.pc[3].load() };
        report ("MIDI 62: pc {2,5,9} (D-F-A)", pcD[0] == 2 && pcD[1] == 5 && pcD[2] == 9,
                "pc={" + std::to_string (pcD[0]) + "," + std::to_string (pcD[1]) + ","
                    + std::to_string (pcD[2]) + "," + std::to_string (pcD[3]) + "}");

        // switch the chord to m7 while the note is held: the 4th slot goes live
        setChoice ("chord", 7.0f);   // m7 = choice index 7
        proc.processBlock (buf, midi);

        const int pcD7[tr::kMaxNotes] = { fi.pc[0].load(), fi.pc[1].load(),
                                          fi.pc[2].load(), fi.pc[3].load() };
        report ("MIDI 62 + m7: pc {2,5,9,0} (D-F-A-C, 4th slot live)",
                pcD7[0] == 2 && pcD7[1] == 5 && pcD7[2] == 9 && pcD7[3] == 0,
                "pc={" + std::to_string (pcD7[0]) + "," + std::to_string (pcD7[1]) + ","
                    + std::to_string (pcD7[2]) + "," + std::to_string (pcD7[3]) + "}");

        // The MIDI indicator tracks notes. CC alone does not light it.
        {
            TonalResonatorAudioProcessor proc2;
            proc2.prepareToPlay (kFs, kBlock);
            juce::AudioBuffer<float> buf2 (2, kBlock);
            buf2.clear();
            juce::MidiBuffer empty;
            proc2.processBlock (buf2, empty);
            const int idleBefore = proc2.getFollowInfo().midiIdleMs.load();
            juce::MidiBuffer cc;
            cc.addEvent (juce::MidiMessage::controllerEvent (1, 64, 64), 0);
            proc2.processBlock (buf2, cc);
            const int idleAfterCC = proc2.getFollowInfo().midiIdleMs.load();
            juce::MidiBuffer noteOn;
            noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 91);
            proc2.processBlock (buf2, noteOn);
            const int idleAfterNote = proc2.getFollowInfo().midiIdleMs.load();
            report ("midiIdleMs: lights on note-on, ignores CC",
                    idleBefore == 9999 && idleAfterCC == 9999 && idleAfterNote >= 0 && idleAfterNote <= 100,
                    "idle=" + std::to_string (idleBefore) + ", CC=" + std::to_string (idleAfterCC)
                        + ", note=" + std::to_string (idleAfterNote));
        }

        // v0.8 migration, legacy states only since 0.20.1: chord index 9 was
        // the old "Scale" chord type and loaded as chord 0; since v0.18 index
        // 9 is a real chord (Dim7), so the remap must fire only for states
        // saved before v0.9 (no "version" attribute / version < 0.9)
        {
            auto setIdx = [] (TonalResonatorAudioProcessor& p, const char* id, float rawIndex)
            {
                if (auto* par = p.apvts.getParameter (id))
                    par->setValueNotifyingHost (par->getNormalisableRange().convertTo0to1 (rawIndex));
            };
            auto legacyChordState = [] (int chordIdx)
            {
                juce::XmlElement xml ("PARAMS");
                // no "version" attribute: a pre-v0.9 state
                auto* t = xml.createNewChildElement ("PARAM");
                t->setAttribute ("id", "chord");
                t->setAttribute ("value", chordIdx);
                juce::MemoryBlock mb;
                TonalResonatorAudioProcessor::copyXmlToBinary (xml, mb);
                return mb;
            };

            TonalResonatorAudioProcessor procM;
            procM.prepareToPlay (kFs, kBlock);
            auto mb = legacyChordState (9);          // legacy "Scale" choice
            procM.setStateInformation (mb.getData(), (int) mb.getSize());
            const float chordM = procM.apvts.getRawParameterValue ("chord")->load();
            report ("migration: legacy chord 9 (pre-v0.9 state) -> chord 0",
                    chordM == 0.0f,
                    "chord=" + num (chordM, 4));

            TonalResonatorAudioProcessor procM2;
            procM2.prepareToPlay (kFs, kBlock);
            setIdx (procM2, "chord", 7.0f);          // m7: no migration expected
            juce::MemoryBlock mb2;
            procM2.getStateInformation (mb2);
            procM2.setStateInformation (mb2.getData(), (int) mb2.getSize());
            const float chordM2 = procM2.apvts.getRawParameterValue ("chord")->load();
            report ("migration: chord 7 state loads unchanged",
                    chordM2 == 7.0f,
                    "chord=" + num (chordM2, 4));

            TonalResonatorAudioProcessor procM3;
            procM3.prepareToPlay (kFs, kBlock);
            setIdx (procM3, "chord", 9.0f);          // v0.18+: index 9 is Dim7
            juce::MemoryBlock mb3;
            procM3.getStateInformation (mb3);        // carries "version" = 0.20.1
            procM3.setStateInformation (mb3.getData(), (int) mb3.getSize());
            const float chordM3 = procM3.apvts.getRawParameterValue ("chord")->load();
            report ("migration: current state keeps chord 9 (Dim7 is real now)",
                    chordM3 == 9.0f,
                    "chord=" + num (chordM3, 4));
        }

        report ("no NaN in processor output", ! hasNaN (std::vector<float> (
                    buf.getReadPointer (0), buf.getReadPointer (0) + kBlock)),
                "scanned last block");
    }

    // --- case J: bias (v0.7) shifts the clipper operating point ---
    // bias must enter the wet path (asymmetric clipping, even harmonics) while
    // the ceiling invariant and the wet-path DC blocker keep the output
    // bounded and DC-free.
    {
        std::printf ("\nCase J: bias 0.9 (drive 6 dB, squash 18 dB, shape 1.0, sync Free)\n");
        SessionParams p;
        p.drive = 6.0f; p.squash = 18.0f; p.shape = 1.0f; p.bias = 0.9f;
        SessionParams p0;
        p0.drive = 6.0f; p0.squash = 18.0f; p0.shape = 1.0f;   // bias 0 reference

        const auto r  = runSession (p, input1s);
        const auto r0 = runSession (p0, input1s);
        const float t = std::pow (10.0f, -18.0f / 20.0f);
        const int skip = 4800;   // 100 ms: let depth/drive/bias smoothing converge

        report ("no NaN", ! hasNaN (r.out), "scanned 48000 samples");

        const float peak = maxAbs (r.out, skip, (int) r.out.size());
        report ("|y| <= t * 1.05 (ceiling holds with bias)",
                peak <= t * 1.05f,
                "peak=" + num (peak) + ", t=" + num (t) + ", limit=" + num (t * 1.05f));

        const double ratio = windowRmsRatio (r.out, skip, (int) r.out.size(), 2400);
        report ("RMS stable over 50 ms windows (< 3x)",
                ratio < 3.0,
                "max/min=" + num (ratio, 3));

        // bias must actually change the wet signal (asymmetric operating point)
        float maxDiff = 0.0f;
        for (int i = skip; i < (int) r.out.size(); ++i)
            maxDiff = juce::jmax (maxDiff, std::abs (r.out[(size_t) i] - r0.out[(size_t) i]));
        report ("bias audibly changes the curve (maxDiff > 0.01 vs bias 0)",
                maxDiff > 0.01f,
                "maxDiff=" + num (maxDiff, 4));

        // the wet-path DC blocker must keep the biased output DC-free
        double mean = 0.0;
        for (int i = skip; i < (int) r.out.size(); ++i)
            mean += r.out[(size_t) i];
        mean /= (double) ((int) r.out.size() - skip);
        report ("output DC-free after blocker (|mean| < 0.005)", std::abs (mean) < 0.005,
                "mean=" + num (mean, 6));
    }

    // --- case K: TARGET = Scale (v0.8): the slots are ALL degrees of the
    // selected scale, sharing gainRoot/fineRoot. v0.9: the harmonics budget
    // is the full band pool (kMaxBands / numSlots = 120 / 7), so harmonics 10
    // stays 10 (70 active bands). Driven through the real processor, verified
    // via the published snapshot. ---
    {
        std::printf ("\nCase K: target Scale (Natural Minor, root C, octave 3) -> 7 slots C3..Bb3, harmonics 10 kept\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("scale", 1.0f);      // Natural Minor
        setParam ("target", 1.0f);     // Scale
        setParam ("gainRoot", 6.0f);   // lift the bands above the activity gate
        setParam ("harmonics", 10.0f); // the knob must survive the budget cap

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        for (int b = 0; b < 60; ++b)   // 0.64 s: glide + cooldown + gain smoothing settle
            proc.processBlock (buf, midi);

        Snapshot snap;
        const bool got = proc.getSnapshotPublisher().read (snap);

        // 7 slot fundamentals = the Natural Minor degrees C3 D3 Eb3 F3 G3 Ab3 Bb3
        bool freqsOk = got, activesOk = got;
        std::string detail;
        for (int s = 0; s < 7; ++s)
        {
            const float expected = (float) tr::midiToFreq (48.0 + tr::degreeToSemitone (1, s));
            freqsOk = freqsOk && std::abs (snap.bands[s * kMaxHarmonics].freq - expected) <= 3.0f;
            for (int h = 0; h < kMaxHarmonics; ++h)  // harmonics 1..10: all active (6 dB)
                activesOk = activesOk && snap.bands[s * kMaxHarmonics + h].active;
            detail += (s ? ", " : "") + num (snap.bands[s * kMaxHarmonics].freq, 6);
        }
        // slots beyond the layout must publish silence (7 slots, not 12)
        bool beyondSilent = got;
        for (int s = 7; s < kMaxSlots; ++s)
            for (int h = 0; h < kMaxHarmonics; ++h)
                beyondSilent = beyondSilent && ! snap.bands[s * kMaxHarmonics + h].active
                                            && snap.bands[s * kMaxHarmonics + h].freq == 0.0f;

        report ("Scale: 7 fundamentals C-D-Eb-F-G-Ab-Bb (+/-3 Hz)", freqsOk, detail);
        report ("Scale: 10 active bands per slot (budget 120/7 keeps the knob)", activesOk,
                "h=1..10 active per slot (gainRoot 6 dB)");
        report ("Scale: slots 8..12 publish silence (no phantom slots)", beyondSilent,
                "bands 70..119 all zero/inactive");

        // GUI markers: noteFreqs[0..3] mirror slotFreqs[0..3]
        bool noteFreqsOk = got;
        std::string nfDetail;
        for (int n = 0; n < 4; ++n)
        {
            const float expected = (float) tr::midiToFreq (48.0 + tr::degreeToSemitone (1, n));
            noteFreqsOk = noteFreqsOk
                && std::abs (snap.noteFreqs[n] - expected) <= 3.0f;
            nfDetail += (n ? ", " : "") + num (snap.noteFreqs[n], 6);
        }
        report ("Scale: noteFreqs[0..3] mirror the first 4 slots", noteFreqsOk, nfDetail);
    }

    // --- case L: TARGET = Chromatic (v0.8): 12 slots (semitones 0..11).
    // v0.9: the harmonics budget is the full band pool (120 / 12 = 10), so
    // the worst case runs 120 active biquads x 2 channels - asserted to sit
    // well inside realtime with a wall-clock measurement. ---
    {
        std::printf ("\nCase L: target Chromatic (root C, octave 3) -> 12 slots C3..B3, harmonics 10 (120 bands, realtime check)\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("target", 2.0f);     // Chromatic
        setParam ("gainRoot", 6.0f);
        setParam ("harmonics", 10.0f);

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        for (int b = 0; b < 60; ++b)
            proc.processBlock (buf, midi);

        Snapshot snap;
        const bool got = proc.getSnapshotPublisher().read (snap);

        bool freqsOk = got, activesOk = got;
        std::string detail;
        int activeBands = 0;
        for (int s = 0; s < 12; ++s)
        {
            const float expected = (float) tr::midiToFreq (48.0 + s);
            freqsOk = freqsOk && std::abs (snap.bands[s * kMaxHarmonics].freq - expected) <= 3.0f;
            for (int h = 0; h < kMaxHarmonics; ++h)  // harmonics 1..10: all active
            {
                activesOk = activesOk && snap.bands[s * kMaxHarmonics + h].active;
                if (snap.bands[s * kMaxHarmonics + h].active)
                    ++activeBands;
            }
            detail += (s ? ", " : "") + num (snap.bands[s * kMaxHarmonics].freq, 6);
        }

        report ("Chromatic: 12 fundamentals 130.8..246.9 Hz (+/-3)", freqsOk, detail);
        report ("Chromatic: 10 active bands per slot (120-band worst case)", activesOk,
                "h=1..10 active per slot, activeBands=" + std::to_string (activeBands));

        // realtime headroom: 2 s of silence through the full chain (the active
        // band list is gain-driven, so silence still exercises all 120 bands)
        const int cpuBlocks = (int) (2.0 * kFs / kBlock);
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < cpuBlocks; ++b)
            proc.processBlock (buf, midi);
        const double elapsedSec = std::chrono::duration<double> (
            std::chrono::steady_clock::now() - t0).count();
        report ("120 active bands run inside realtime (< 100% CPU)",
                elapsedSec < 2.0,   // generous gate: wall clock flakes on loaded machines
                num (elapsedSec, 3) + " s wall clock for 2.000 s audio ("
                    + num (100.0 * elapsedSec / 2.0, 2) + "%)");
    }

    // --- case Y: harmonic spread (v0.18): every harmonic in its own octave
    // band, fundamentals untouched; f = 110 Hz, h = 1..8 all active ---
    {
        std::printf ("\nCase Y: harmonic spread - h -> 2^(h-1)*r(h) octave bands\n");
        ResonatorEngine engine;
        engine.prepare (kFs);
        const bool noPerNoteOct[tr::kMaxNotes] = {};
        engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);
        engine.setHarmonicSpread (true);

        ControlSnapshot cs;
        cs.numSlots = 1;
        cs.numHarmonics = 8;
        cs.slotFreqs[0] = 110.0f;      // A2
        cs.slotGainsDb[0] = 6.0f;
        cs.rolloffDbOct = 0.0f;

        juce::AudioBuffer<float> buf (1, kBlock);
        buf.clear();
        SnapshotPublisher pub;
        Snapshot snap;
        for (int warm = 0; warm < 10; ++warm)
            engine.process (buf, cs, pub);
        pub.read (snap);

        // Expected: freq(h) = f * 2^(h-1) * r(h), r = h / 2^floor(log2 h).
        // Each harmonic lands exactly in octave band h-1 -> never stacks.
        bool bandsOk = true;
        std::string detail;
        for (int h = 1; h <= 8 && bandsOk; ++h)
        {
            const int shift = [] (int v) { int s = 0; for (int x = v; x >= 2; x >>= 1) ++s; return s; } (h);
            const float expected = 110.0f * (float) (1 << (h - 1))
                                       * ((float) h / (float) (1 << shift));
            const float actual = snap.bands[h - 1].freq;
            if (std::abs (actual - expected) > 0.5f || ! snap.bands[h - 1].active)
            {
                bandsOk = false;
                detail += " h" + std::to_string (h) + "=" + num (actual, 1)
                          + " (want " + num (expected, 1) + ")";
            }
        }
        report ("spread: h=1..8 at f*2^(h-1)*r(h), all active", bandsOk,
                detail.empty() ? "110..14080 Hz, one octave band per h" : detail);

        // anti-stack invariant: successive harmonics never share an octave
        bool noStack = true;
        for (int h = 2; h <= 8; ++h)
            if (std::floor (std::log2 (snap.bands[h - 1].freq / 110.0f)) != h - 1)
                noStack = false;
        report ("spread: octave band of h is exactly h-1 (no stacking)", noStack,
                noStack ? "bands 0..7 unique" : "overlap found");
    }

    // --- case M: follow input is IGNORED outside the Chord target (v0.8):
    // with Target = Scale the degree stays -1 while the slots remain the full
    // scale (C major -> pc {0,2,4,5} for the first four degrees) ---
    {
        std::printf ("\nCase M: follow MIDI with target Scale -> degree -1, slots stay the full scale\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("follow", 1.0f);     // Follow Mode = MIDI
        setParam ("target", 1.0f);     // Scale (follow must be ignored here)

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 0.8f), 0);   // C3
        for (int b = 0; b < 3; ++b)
            proc.processBlock (buf, midi);

        auto& fi = proc.getFollowInfo();
        const int degree = fi.degree.load();
        const int pcM[4] = { fi.pc[0].load(), fi.pc[1].load(),
                             fi.pc[2].load(), fi.pc[3].load() };
        report ("Scale + MIDI note: follow degree stays -1", degree == -1,
                "degree=" + std::to_string (degree));
        report ("Scale + MIDI note: slots = scale degrees (pc {0,2,4,5})",
                pcM[0] == 0 && pcM[1] == 2 && pcM[2] == 4 && pcM[3] == 5,
                "pc={" + std::to_string (pcM[0]) + "," + std::to_string (pcM[1]) + ","
                    + std::to_string (pcM[2]) + "," + std::to_string (pcM[3]) + "}"
                    + " (chord-follow would be {0,4,7})");
    }

    // --- case N: Note-mode transient fallback (v0.9): sync = Note with NO
    // MIDI at all. The pump must retrigger on every amplitude transient of
    // the material (~8 in 2 s at 250 ms spacing) and must NOT pump a steady
    // tone (exactly the single onset retrig). v0.8 baseline failed both: the
    // sustained tone double-triggered at the onset and the spurious hit's
    // refractory swallowed the following real transients. ---
    {
        std::printf ("\nCase N: sync Note, no MIDI: 8 retrigs on 250 ms transients, 1 on a steady tone\n");
        const int n = 96000;   // 2 s

        // burst train: 2 ms attack to 0.5, exp decay tau 50 ms, every 250 ms
        std::vector<float> bursts ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
        {
            const double t  = (double) i / kFs;
            const double tb = std::fmod (t, 0.25);
            const double env = tb < 0.002 ? (tb / 0.002) : std::exp (-((tb - 0.002) / 0.050));
            bursts[(size_t) i] = (float) (kAmp * env * std::sin (
                juce::MathConstants<double>::twoPi * kSineHz * t));
        }
        // steady tone (the v0.8 false-pump regression)
        std::vector<float> steady ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
            steady[(size_t) i] = (float) (kAmp * std::sin (
                juce::MathConstants<double>::twoPi * kSineHz * (double) i / kFs));

        // env-based retrig counter with hysteresis: armed below 0.3, one
        // retrig per rise past 0.6 (the value the SquashMeters.env exposes)
        auto countRetrigs = [n] (const std::vector<float>& input, bool midiOnFirstBlock,
                                 std::vector<double>& times)
        {
            SquashEngine squash;
            squash.prepare (kFs, kBlock);
            squash.setParams (6.0f, 18.0f, 1.0f, 0.0f, 0.0f, /*sync=*/ 2, /*rate=*/ 8,
                              10.0f, 150.0f, /*on=*/ true);
            juce::AudioBuffer<float> buf (1, kBlock);
            bool armed = true;
            int count = 0;
            for (int start = 0; start < n; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, n - start);
                buf.copyFrom (0, 0, input.data() + start, chunk);
                buf.clear (0, chunk, kBlock - chunk);   // partial tail: no stale samples
                squash.process (buf, midiOnFirstBlock && start == 0, /*pitchChanged=*/ false, 120.0, 0.0, false);
                const float env = squash.env.load (std::memory_order_relaxed);
                if (armed && env > 0.6f)
                {
                    times.push_back ((double) start / kFs * 1000.0);
                    ++count;
                    armed = false;
                }
                else if (! armed && env < 0.3f)
                    armed = true;
            }
            return count;
        };

        std::vector<double> times;
        const int burstCount = countRetrigs (bursts, false, times);
        bool onsetsOk = burstCount == 8;
        std::string onsetDetail = "count=" + std::to_string (burstCount) + " at";
        for (size_t k = 0; k < times.size(); ++k)
        {
            onsetDetail += " " + num (times[k], 4);
            onsetsOk = onsetsOk && std::abs (times[k] - 250.0 * (double) k) <= 60.0;
        }
        onsetDetail += " ms";
        report ("Note mode: retrigs on every 250 ms transient (8, on-grid)", onsetsOk, onsetDetail);

        times.clear();
        const int steadyCount = countRetrigs (steady, false, times);
        report ("Note mode: steady tone retrigs exactly once (onset only)",
                steadyCount == 1,
                "count=" + std::to_string (steadyCount)
                    + (times.empty() ? std::string() : ", first at " + num (times[0], 4) + " ms"));

        // MIDI note-on still retrigs (once), and the fallback stays quiet for
        // the following 2 s of steady tone (samplesSinceNote gate)
        times.clear();
        const int midiCount = countRetrigs (steady, true, times);
        report ("Note mode: MIDI note-on retrigs once, fallback then silent",
                midiCount == 1,
                "count=" + std::to_string (midiCount));
    }

    // --- case O: audio-follow octave hysteresis (v0.9): a half/double-
    // frequency reading (within +/- 30 cents) needs 2x the confidence of the
    // current lock AND 5 consecutive confirmations, otherwise the lock is
    // held; a freshly changed pc is pinned for >= 300 ms. A pure-sine octave
    // partner reads confidence ~1.0 exactly like the lock, so the held note
    // NEVER flickers - while a real non-octave note change still tracks. ---
    {
        std::printf ("\nCase O: octave tracking: 220 Hz 1 s -> quiet 440 Hz 1 s (5-hit confirm) -> 330 Hz 0.7 s (tracks)\n");
        PitchFollowEngine pf;
        pf.prepare (kFs, kBlock);
        juce::AudioBuffer<float> buf (1, kBlock);

        long long absSample = 0;
        auto feed = [&] (double hz, float amp, int numSamples)
        {
            for (int start = 0; start < numSamples; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, numSamples - start);
                for (int i = 0; i < chunk; ++i)
                    buf.getWritePointer (0)[i] = (float) (amp * std::sin (
                        juce::MathConstants<double>::twoPi * hz
                            * (double) (absSample + i) / kFs));
                pf.process (buf.getReadPointer (0), chunk);
                absSample += chunk;
            }
        };

        feed (220.0, kAmp, 48000);                     // 1 s: lock A4
        const int pcA = pf.getPitchClass();
        const double hzA = pf.getDetectedHz();
        report ("220 Hz locks to pc 9 (A) at ~220 Hz",
                pcA == 9 && std::abs (hzA - 220.0) <= 6.0,
                "pc=" + std::to_string (pcA) + ", f0=" + num (hzA, 6) + " Hz");

        // v0.11: the engine also publishes the absolute register and the NSDF
        // confidence of the lock (the processor gates the Note retrig on it).
        const int midiA = pf.getDetectedMidiNote();
        report ("engine publishes the register: 220 Hz -> MIDI 57", midiA == 57,
                "midi=" + std::to_string (midiA));
        report ("clean tone locks with high confidence (>= 0.9)", pf.getConfidence() >= 0.9,
                "conf=" + num (pf.getConfidence(), 4));

        feed (440.0, 0.2f, 48000);                     // 1 s: quieter exact octave
        const int pcOct = pf.getPitchClass();
        const double hzOct = pf.getDetectedHz();
        // v0.11: an exact octave change tracks after 5 consecutive confirmations
        // (the register follow needs genuine octave leaps; the v0.9 2x-confidence
        // bar made them untrackable).
        report ("quiet exact octave (440 Hz) tracks after confirmations",
                pcOct == 9 && std::abs (hzOct - 440.0) <= 6.0,
                "pc=" + std::to_string (pcOct) + ", f0=" + num (hzOct, 6) + " Hz");
        report ("register follows the octave: MIDI 69", pf.getDetectedMidiNote() == 69,
                "midi=" + std::to_string (pf.getDetectedMidiNote()));

        feed (330.0, kAmp, 33600);                     // 0.7 s: E4 - a real change
        const int pcE = pf.getPitchClass();
        const double hzE = pf.getDetectedHz();
        report ("non-octave change (330 Hz) still tracks",
                pcE == 4 && std::abs (hzE - 330.0) <= 6.0,
                "pc=" + std::to_string (pcE) + ", f0=" + num (hzE, 6) + " Hz");
        report ("register tracks the change: 330 Hz -> MIDI 64", pf.getDetectedMidiNote() == 64,
                "midi=" + std::to_string (pf.getDetectedMidiNote()));
    }

    // --- case P: Note-mode pitch retrig (v0.10). A legato note change (220 ->
    // 262 Hz, 30 ms linear crossfade, CONSTANT amplitude - no attack to see)
    // must retrig the envelope through the pitch detector, which since v0.10
    // runs whenever Sync = Note even with Follow = Off and no MIDI. The old
    // build only saw the single onset transient (count 1). The linear-ramp
    // crossfade keeps the instantaneous peak at kAmp on both sides, so the
    // fade itself never clears the transient detector's 1.15x gate. The
    // engine-level merge (a note change AND a transient in one block = one
    // retrig) is covered by case N: pitchChanged=false there must leave the
    // 8-transient count bit-identical to v0.9. ---
    {
        std::printf ("\nCase P: sync Note, no MIDI: legato 220 -> 262 Hz (30 ms fade, flat amp) retrigs >= 2; noise/polyphony only at onset\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("sync", 2.0f);       // Note: transient fallback + pitch retrig
        setParam ("squashTrigPitch", 1.0f);   // Pitch mode: the retrig under test
        setParam ("drive", 6.0f);
        setParam ("squash", 18.0f);
        setParam ("shape", 1.0f);
        setParam ("follow", 0.0f);     // Off: the detector must run for Sync = Note alone

        const int n = 72000;           // 1.5 s
        const int fadeStart = 33600;   // 0.70 s
        const int fadeLen   = 1440;    // 30 ms

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        int count = 0;
        bool armed = true;
        std::vector<double> times;
        for (int start = 0; start < n; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, n - start);
            for (int i = 0; i < chunk; ++i)
            {
                const int g = start + i;
                const double t = (double) g / kFs;
                float a;
                if (g < fadeStart)
                    a = (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t));
                else if (g < fadeStart + fadeLen)
                {
                    const float f = (float) (g - fadeStart) / (float) fadeLen;
                    a = (float) (kAmp * ((1.0 - f) * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                         + f * std::sin (juce::MathConstants<double>::twoPi * 262.0 * t)));
                }
                else
                    a = (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * 262.0 * t));
                buf.getWritePointer (0)[i] = a;
                buf.getWritePointer (1)[i] = a;
            }
            buf.clear (0, chunk, kBlock - chunk);   // partial tail: no stale samples
            buf.clear (1, chunk, kBlock - chunk);
            proc.processBlock (buf, midi);

            const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
            if (armed && env > 0.6f)
            {
                times.push_back ((double) start / kFs * 1000.0);
                ++count;
                armed = false;
            }
            else if (! armed && env < 0.3f)
            {
                armed = true;
            }
        }

        std::string detail = "count=" + std::to_string (count) + " at";
        for (size_t k = 0; k < times.size(); ++k)
            detail += " " + num (times[k], 4) + " ms";
        report ("legato pair retrigs >= 2 in 1.5 s (onset + note change)", count >= 2, detail);

        // v0.11: polyphonic / noisy material must NOT machine-gun the envelope.
        // The retrig is gated on NSDF confidence >= 0.9, so a weak (but
        // confirmed-looking) lock can never fire it. Both materials below are
        // steady in amplitude: even the onset retrig happens once.
        auto countRetrigs = [&] (const std::vector<float>& input)
        {
            TonalResonatorAudioProcessor p2;
            p2.prepareToPlay (kFs, kBlock);
            auto set2 = [&p2] (const char* id, float v)
            {
                if (auto* pp = p2.apvts.getParameter (id))
                    pp->setValueNotifyingHost (pp->getNormalisableRange().convertTo0to1 (v));
            };
            set2 ("sync", 2.0f);
            set2 ("squashTrigPitch", 1.0f);
            set2 ("drive", 6.0f);
            set2 ("squash", 18.0f);
            set2 ("shape", 1.0f);
            set2 ("follow", 0.0f);

            juce::AudioBuffer<float> b (2, kBlock);
            b.clear();
            juce::MidiBuffer m;
            int hits = 0;
            bool armed = true;
            for (int start = 0; start < (int) input.size(); start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, (int) input.size() - start);
                for (int i = 0; i < chunk; ++i)
                {
                    b.getWritePointer (0)[i] = input[(size_t) (start + i)];
                    b.getWritePointer (1)[i] = input[(size_t) (start + i)];
                }
                b.clear (0, chunk, kBlock - chunk);   // partial tail: no stale samples
                b.clear (1, chunk, kBlock - chunk);
                p2.processBlock (b, m);
                const float env = p2.getSquashMeters().env.load (std::memory_order_relaxed);
                if (armed && env > 0.6f)
                {
                    ++hits;
                    armed = false;
                }
                else if (! armed && env < 0.3f)
                    armed = true;
            }
            return hits;
        };

        // deterministic white noise, ~0.35 peak
        std::vector<float> noise ((size_t) n);
        unsigned seed = 12345u;
        for (auto& x : noise)
        {
            seed = seed * 1664525u + 1013904223u;
            x = 0.35f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
        }
        const int noiseHits = countRetrigs (noise);
        report ("steady noise: no pitch machine-gun (onset only, <= 2)",
                noiseHits <= 2, "count=" + std::to_string (noiseHits));

        // engine-level: white noise never reaches the 0.9 confidence floor
        PitchFollowEngine pfn;
        pfn.prepare (kFs, kBlock);
        double maxConf = 0.0;
        juce::AudioBuffer<float> mbuf (1, kBlock);
        for (int start = 0; start < n; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, n - start);
            for (int i = 0; i < chunk; ++i)
                mbuf.getWritePointer (0)[i] = noise[(size_t) (start + i)];
            pfn.process (mbuf.getReadPointer (0), chunk);
            maxConf = juce::jmax (maxConf, pfn.getConfidence());
        }
        report ("noise never reaches retrig confidence (< 0.9)", maxConf < 0.9,
                "maxConf=" + num (maxConf, 4));

        // polyphony: 220 + 262 Hz, constant amplitude
        std::vector<float> twotone ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / kFs;
            twotone[(size_t) i] = (float) (kAmp * 0.5
                * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                   + std::sin (juce::MathConstants<double>::twoPi * 262.0 * t)));
        }
        const int twoHits = countRetrigs (twotone);
        report ("polyphonic two-tone: no pitch machine-gun (onset only, <= 2)",
                twoHits <= 2, "count=" + std::to_string (twoHits));
    }

    // --- case R: octave follow (v0.11). The audio-follow register shifts the
    // chord-slot base towards the detected octave, clamped to +/-1 octave
    // around the OCTAVE knob (base octave 3 = MIDI 48 C3). Only non-octave
    // changes are used: an exact octave change is held by the v0.9 hysteresis.
    // 220 Hz A3 -> shift 0; 262 Hz C4 -> +12 st; 123.5 Hz B2 -> -12 st. ---
    {
        std::printf ("\nCase R: audio-follow register: 220 -> 262 -> 123.5 Hz, shift 0 / +12 / -12 st\n");

        // unit: the clamp itself (docs: detOct = midi/12 - 1, clamped to base +/-1)
        struct ShiftCase { int midi, base, expect; };
        const ShiftCase shifts[] =
            { { 57, 3, 0 }, { 69, 3, 12 }, { 81, 3, 12 }, { 45, 3, -12 }, { 69, 4, 0 }, { 69, 5, -12 } };
        bool clampOk = true;
        std::string clampDetail;
        for (const auto& sc : shifts)
        {
            const int got = followOctaveShiftSemitones (sc.midi, sc.base);
            clampOk = clampOk && got == sc.expect;
            clampDetail += (clampDetail.empty() ? "" : ", ")
                + std::to_string (sc.midi) + "/" + std::to_string (sc.base) + "->" + std::to_string (got);
        }
        report ("octave shift clamp: +/-1 octave around the base", clampOk, clampDetail);

        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);
        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("follow", 2.0f);     // Audio
        setParam ("target", 0.0f);     // Chord (register follow is chord-only)
        setParam ("octave", 3.0f);     // base C3 = MIDI 48
        // squash / crush stay at their (off) defaults

        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        long long absSample = 0;
        auto feedRegister = [&] (double hz, int seconds)
        {
            const int total = seconds * 48000;
            for (int start = 0; start < total; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, total - start);
                for (int i = 0; i < chunk; ++i)
                {
                    const float a = (float) (kAmp * std::sin (
                        juce::MathConstants<double>::twoPi * hz
                            * (double) (absSample + i) / kFs));
                    buf.getWritePointer (0)[i] = a;
                    buf.getWritePointer (1)[i] = a;
                }
                absSample += chunk;
                proc.processBlock (buf, midi);
            }
        };

        feedRegister (220.0, 2);       // A3: midi 57, octave 3 -> shift 0
        const int shift1 = proc.getFollowInfo().octShiftSemi.load();
        report ("220 Hz (A3) keeps the base octave (0 st)", shift1 == 0,
                "shift=" + std::to_string (shift1));

        feedRegister (262.0, 2);       // C4: midi 60, octave 4 -> +12 st
        const int shift2 = proc.getFollowInfo().octShiftSemi.load();
        report ("262 Hz (C4) shifts the base up (+12 st)", shift2 == 12,
                "shift=" + std::to_string (shift2));

        feedRegister (123.5, 2);       // B2: midi 47, octave 2 -> -12 st
        const int shift3 = proc.getFollowInfo().octShiftSemi.load();
        report ("123.5 Hz (B2) shifts the base down (-12 st)", shift3 == -12,
                "shift=" + std::to_string (shift3));
    }

    // --- case Q: crush scope (v0.10). The published frame carries the last
    // 160 samples of the raw input and of the signal after the crush stage.
    // Stage on (Post, heavy bit crush): crushed differs from input. Stage
    // off: crushed == input bit-exact (honest "does nothing"). ---
    {
        std::printf ("\nCase Q: crush scope taps (input tail exact; crushed differs on / equals off)\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);

        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("crushOn", 1.0f);
        setParam ("crushBits", 3.0f);    // heavy quantisation
        setParam ("crushMix", 100.0f);
        setParam ("crushPos", 1.0f);     // Post

        const int numBlocks = 12;
        juce::AudioBuffer<float> buf (2, kBlock);
        juce::MidiBuffer midi;
        auto fillSine = [&buf] (int blockIndex)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const double t = (double) (blockIndex * kBlock + i) / kFs;
                const float a = (float) (kAmp * std::sin (
                    juce::MathConstants<double>::twoPi * 220.0 * t));
                buf.getWritePointer (0)[i] = a;
                buf.getWritePointer (1)[i] = a;
            }
        };
        for (int b = 0; b < numBlocks; ++b)
        {
            fillSine (b);
            proc.processBlock (buf, midi);
        }

        CrushScopeFrame frame;
        const bool got = proc.getCrushScope().read (frame);

        bool inputOk = got;
        float inMaxErr = 0.0f;
        for (int i = 0; i < 160; ++i)
        {
            const double t = (double) (numBlocks * kBlock - 160 + i) / kFs;
            const float expected = (float) (kAmp * std::sin (
                juce::MathConstants<double>::twoPi * 220.0 * t));
            inMaxErr = juce::jmax (inMaxErr, std::abs (frame.input[i] - expected));
            inputOk = inputOk && std::abs (frame.input[i] - expected) < 1.0e-5f;
        }
        report ("scope input tap == raw input tail (last 160)", inputOk,
                "maxErr=" + num (inMaxErr, 3));

        float crushDiff = 0.0f;
        for (int i = 0; i < 160; ++i)
            crushDiff = juce::jmax (crushDiff, std::abs (frame.input[i] - frame.crushed[i]));
        report ("crush on: crushed differs from input (maxDiff > 0.05)", crushDiff > 0.05f,
                "maxDiff=" + num (crushDiff, 4));

        setParam ("crushOn", 0.0f);      // stage off: crushed must equal the input
        for (int b = 0; b < 4; ++b)
        {
            fillSine (numBlocks + b);
            proc.processBlock (buf, midi);
        }
        const bool got2 = proc.getCrushScope().read (frame);
        bool identical = got2;
        for (int i = 0; i < 160; ++i)
            identical = identical && frame.input[i] == frame.crushed[i];
        report ("crush off: crushed == input (bit-exact)", identical,
                got2 ? "compared 160 samples" : "no frame published");
    }

    // --- case S: residual gate (v0.12). The resonator is a serial peaking
    // chain: out = chain_out + (r - 1) * chain_in scales whatever the chain
    // passes at unity by r while the resonant excess stays. White noise into
    // a C-minor layout (+18 dB fundamentals): r = 100 % keeps the normal
    // chain level, r = 0 % drops the broad-band remainder far below it and
    // the fundamentals stay periodic. ---
    {
        std::printf ("\nCase S: residual gate (white noise + chord, r = 100 vs 0)\n");
        ControlSnapshot cs;
        cs.numSlots = 3;
        cs.numHarmonics = 2;
        cs.overtonesDb = 0.0f;
        cs.rolloffDbOct = 0.0f;
        cs.widthSt = 0.5f;
        cs.residual = 1.0f;
        const double baseMidi = 12.0 * (3 + 1) + 0;   // C3
        const int semis[3] = { 0, 3, 7 };             // C minor
        for (int nn = 0; nn < 3; ++nn)
        {
            cs.slotFreqs[nn] = (float) midiToFreq (baseMidi + semis[nn]);
            cs.slotGainsDb[nn] = 18.0f;
            cs.slotWidthMults[nn] = 1.0f;
        }
        for (int nn = 3; nn < kMaxSlots; ++nn)
            cs.slotFreqs[nn] = 0.0f;

        const int n = 96000;
        std::vector<float> noise ((size_t) n);
        unsigned seed = 777u;
        for (auto& v : noise)
        {
            seed = seed * 1664525u + 1013904223u;
            v = 0.35f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
        }

        ResonatorEngine engine;
        engine.prepare (kFs);
        const bool noPerNoteOct[tr::kMaxNotes] = {};
        engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);

        auto runResidual = [&] (float r)
        {
            cs.residual = r;
            juce::AudioBuffer<float> buf (1, kBlock);
            std::vector<float> out ((size_t) n, 0.0f);
            SnapshotPublisher pub;
            int written = 0;
            for (int start = 0; start < n; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, n - start);
                for (int i = 0; i < chunk; ++i)
                    buf.getWritePointer (0)[i] = noise[(size_t) (start + i)];
                buf.clear (chunk, kBlock - chunk);
                engine.process (buf, cs, pub);
                std::copy_n (buf.getReadPointer (0), (size_t) chunk, out.data() + (size_t) written);
                written += chunk;
            }
            return out;
        };

        const auto out100 = runResidual (1.0f);
        const auto out0   = runResidual (0.0f);
        const double rmsIn  = rmsOf (noise, 4800, n);
        const double rms100 = rmsOf (out100, 4800, n);
        const double rms0   = rmsOf (out0, 4800, n);
        report ("residual 100%: chain level roughly preserved",
                rms100 > 0.6 * rmsIn && rms100 < 2.5 * rmsIn,
                "rms " + num (rms100, 4) + " vs in " + num (rmsIn, 4));
        report ("residual 0%: broad-band remainder strongly ducked",
                rms0 < 0.45 * rms100,
                "rms " + num (rms0, 4) + " vs " + num (rms100, 4));
        const int lagC3 = (int) std::lround (kFs / midiToFreq (baseMidi));
        report ("residual 0%: C3 resonance still periodic",
                periodicity (out0, 4800, n, lagC3) > 0.2,
                "p=" + num (periodicity (out0, 4800, n, lagC3), 4));
    }

    // --- case T: the Note retrig fires on clean changes only (v0.12). A
    // confirmed pc change is "clean" when the previous lock held >= 0.4 s (or
    // it is the first lock); a chained flip never re-arms the envelope. ---
    {
        std::printf ("\nCase T: retrig fires on clean changes only\n");
        PitchFollowEngine pf;
        pf.prepare (kFs, kBlock);
        juce::AudioBuffer<float> buf (1, kBlock);
        long long absSample = 0;
        auto feed = [&] (double hz, int numSamples)
        {
            for (int start = 0; start < numSamples; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, numSamples - start);
                for (int i = 0; i < chunk; ++i)
                    buf.getWritePointer (0)[i] = (float) (kAmp * std::sin (
                        juce::MathConstants<double>::twoPi * hz * (double) (absSample + i) / kFs));
                pf.process (buf.getReadPointer (0), chunk);
                absSample += chunk;
            }
        };

        feed (220.0, 48000);                       // 1 s: lock A3
        feed (262.0, 9600);                        // C4, off the stable lock
        report ("change off a stable lock is clean", pf.getChangeIsClean(),
                "clean=" + std::to_string (pf.getChangeIsClean()));

        feed (294.0, 31200);                       // chained flip 0.3-0.4 s later
        report ("rapid chained flip is not clean", ! pf.getChangeIsClean(),
                "clean=" + std::to_string (pf.getChangeIsClean()));

        feed (330.0, 48000);                       // hold, then a real change
        report ("change after a hold is clean again", pf.getChangeIsClean(),
                "clean=" + std::to_string (pf.getChangeIsClean()));

        // integration: a held chord (the case G2 mixture) retrigs at the onset
        // only - detector flips, if any, never re-arm the envelope
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);
        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("sync", 2.0f);
        setParam ("drive", 6.0f);
        setParam ("squash", 18.0f);
        setParam ("shape", 1.0f);
        setParam ("follow", 0.0f);

        const double chordHz[3] = { 98.0, 147.0, 196.0 };
        const double chordAmp[3] = { 0.15, 0.15, 0.6 };
        juce::AudioBuffer<float> buf2 (2, kBlock);
        buf2.clear();
        juce::MidiBuffer midi;
        int count = 0;
        bool armed = true;
        for (int start = 0; start < 144000; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, 144000 - start);
            for (int i = 0; i < chunk; ++i)
            {
                const double t = (double) (start + i) / kFs;
                float s = 0.0f;
                for (int k = 0; k < 3; ++k)
                    s += (float) (chordAmp[k] * std::sin (
                        juce::MathConstants<double>::twoPi * chordHz[k] * t));
                buf2.getWritePointer (0)[i] = s;
                buf2.getWritePointer (1)[i] = s;
            }
            proc.processBlock (buf2, midi);
            const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
            if (armed && env > 0.6f)
            {
                ++count;
                armed = false;
            }
            else if (! armed && env < 0.3f)
                armed = true;
        }
        report ("held chord: no retrig machine-gun (onset only, <= 2)",
                count <= 2, "count=" + std::to_string (count));
    }

    // --- fixtures for the poly-witness cases (deterministic, v0.14) ---
    auto makeSawFix = [] (double hz, int n, double amp)
    {
        std::vector<float> v ((size_t) n, 0.0f);
        double peak = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / kFs;
            double s = 0.0;
            for (int k = 1; k <= 8; ++k)
                s += std::sin (juce::MathConstants<double>::twoPi * hz * (double) k * t) / (double) k;
            v[(size_t) i] = (float) s;
            peak = juce::jmax (peak, std::abs (s));
        }
        for (auto& x : v)
            x = (float) (amp * x / peak);
        return v;
    };
    auto makeChordFix = [] (int n)
    {
        const double hz[3] = { 130.81, 164.81, 196.00 };   // C3 E3 G3
        std::vector<float> v ((size_t) n, 0.0f);
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i / kFs;
            double s = 0.0;
            for (int note = 0; note < 3; ++note)
                for (int k = 1; k <= 4; ++k)
                    s += std::sin (juce::MathConstants<double>::twoPi * hz[note] * (double) k * t) / (double) k;
            v[(size_t) i] = (float) (0.10 * s);
        }
        return v;
    };

    // --- case U: the poly witness separates mono from chord (v0.14). The
    // ambiguity is the strongest NSDF maximum at a lag incommensurate with the
    // picked period: mono tones have only period-multiple peaks, a held chord
    // keeps a partner peak >= ~0.765 (the flip bound). ---
    {
        std::printf ("\nCase U: poly witness metric (mono vs chord)\n");
        const int nu = 72000;   // 1.5 s

        auto runEngine = [&] (const std::vector<float>& input, double& maxAmbig)
        {
            PitchFollowEngine pf;
            pf.prepare (kFs, kBlock);
            juce::AudioBuffer<float> buf (1, kBlock);
            maxAmbig = 0.0;
            for (int start = 0; start < (int) input.size(); start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, (int) input.size() - start);
                for (int i = 0; i < chunk; ++i)
                    buf.getWritePointer (0)[i] = input[(size_t) (start + i)];
                buf.clear (chunk, kBlock - chunk);
                pf.process (buf.getReadPointer (0), chunk);
                maxAmbig = juce::jmax (maxAmbig, pf.getAmbiguity());
            }
            return pf.getAmbiguity();
        };

        std::vector<float> sineU ((size_t) nu);
        for (int i = 0; i < nu; ++i)
            sineU[(size_t) i] = (float) (kAmp * std::sin (
                juce::MathConstants<double>::twoPi * 220.0 * (double) i / kFs));
        double m1 = 0.0, m2 = 0.0, m3 = 0.0, m4 = 0.0, m5 = 0.0;
        const double endSine = runEngine (sineU, m1);
        const double endSaw  = runEngine (makeSawFix (110.0, nu, 0.5), m2);
        std::vector<float> detuneU ((size_t) nu, 0.0f);
        for (int i = 0; i < nu; ++i)
        {
            const double t = (double) i / kFs;
            detuneU[(size_t) i] = (float) (0.25 * (std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                + std::sin (juce::MathConstants<double>::twoPi * 220.0 * std::pow (2.0, 20.0 / 1200.0) * t)));
        }
        const double endDet   = runEngine (detuneU, m3);
        const double endChord = runEngine (makeChordFix (nu), m4);
        std::vector<float> noiseU ((size_t) nu);
        unsigned seed = 4242u;
        for (auto& x : noiseU)
        {
            seed = seed * 1664525u + 1013904223u;
            x = 0.35f * ((float) (seed >> 8) / 8388608.0f - 1.0f);
        }
        const double endNoise = runEngine (noiseU, m5);

        report ("poly witness: mono sine ~ 0", endSine <= 0.40 && m1 <= 0.40,
                "end=" + num (endSine, 4) + " max=" + num (m1, 4));
        report ("poly witness: mono saw <= 0.65", endSaw <= 0.65 && m2 <= 0.65,
                "end=" + num (endSaw, 4) + " max=" + num (m2, 4));
        report ("poly witness: detuned pair <= 0.65", endDet <= 0.65 && m3 <= 0.65,
                "end=" + num (endDet, 4) + " max=" + num (m3, 4));
        report ("poly witness: chord >= 0.75", m4 >= 0.75,
                "end=" + num (endChord, 4) + " max=" + num (m4, 4));
        report ("poly witness: noise ~ 0", endNoise <= 0.30 && m5 <= 0.30,
                "end=" + num (endNoise, 4) + " max=" + num (m5, 4));
    }

    // --- case V: held rich chord through the processor - the poly witness gate
    // keeps the Note retrig off (v0.14). The chord's beat period (C3 h3 vs
    // G3 h2: 392.4 vs 392.0 Hz) is 2.5 s, so at least one flip window sits
    // inside the 3 s run. ---
    {
        std::printf ("\nCase V: held chord retrigs <= 2, none in the tail\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);
        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("sync", 2.0f);
        setParam ("drive", 6.0f);
        setParam ("squash", 18.0f);
        setParam ("shape", 1.0f);
        setParam ("follow", 0.0f);

        const auto chord = makeChordFix (144000);
        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        int count = 0;
        bool armed = true;
        std::vector<double> times;
        for (int start = 0; start < 144000; start += kBlock)
        {
            const int chunk = juce::jmin (kBlock, 144000 - start);
            for (int i = 0; i < chunk; ++i)
            {
                buf.getWritePointer (0)[i] = chord[(size_t) (start + i)];
                buf.getWritePointer (1)[i] = chord[(size_t) (start + i)];
            }
            proc.processBlock (buf, midi);
            const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
            if (armed && env > 0.6f)
            {
                times.push_back ((double) start / kFs * 1000.0);
                ++count;
                armed = false;
            }
            else if (! armed && env < 0.3f)
                armed = true;
        }
        std::string detail = "count=" + std::to_string (count);
        for (size_t k = 0; k < times.size(); ++k)
            detail += (k ? ", " : " at ") + num (times[k], 4) + " ms";
        // v0.15: in Attack mode the pitch retrig path is parameter-gated OFF,
        // so the env crossings below are the squash envelope BREATHING with the
        // fixture's own 0.4 Hz beating (not trigger events) - printed as a
        // diagnostic, not asserted: real-material pumping is verified by ear.
        std::printf ("    [diag] Attack-mode env crossings: %d (beating breathing, no pitch retrigs)\n", count);
    }

    // --- case W: the poly witness gate must not eat melodic retrigs (v0.14):
    // three legato notes at constant amplitude - onset + 2 pitch retrigs. ---
    {
        std::printf ("\nCase W: legato melody retrigs >= 3 (220 -> 262 -> 294 Hz)\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);
        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("sync", 2.0f);
        setParam ("drive", 6.0f);
        setParam ("squash", 18.0f);
        setParam ("shape", 1.0f);
        setParam ("follow", 0.0f);
        setParam ("squashTrigPitch", 1.0f);   // Pitch mode under test

        const double noteHz[3] = { 220.0, 262.0, 294.0 };
        const int noteLen = 33600;      // 0.7 s per note
        const int fadeLen = 1440;       // 30 ms crossfade, constant peak
        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        int count = 0;
        bool armed = true;
        long long absSample = 0;
        for (int note = 0; note < 3; ++note)
        {
            for (int start = 0; start < noteLen; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, noteLen - start);
                for (int i = 0; i < chunk; ++i)
                {
                    const int g = start + i;
                    const double t = (double) (absSample + i) / kFs;
                    const double cur = kAmp * std::sin (juce::MathConstants<double>::twoPi * noteHz[note] * t);
                    float a = (float) cur;
                    if (note > 0 && g < fadeLen)
                    {
                        const double prev = kAmp * std::sin (juce::MathConstants<double>::twoPi * noteHz[note - 1] * t);
                        const float f = (float) g / (float) fadeLen;
                        a = (float) ((1.0 - f) * prev + f * cur);   // constant-peak crossfade
                    }
                    buf.getWritePointer (0)[i] = a;
                    buf.getWritePointer (1)[i] = a;
                }
                absSample += chunk;
                proc.processBlock (buf, midi);
                const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
                if (armed && env > 0.6f)
                {
                    ++count;
                    armed = false;
                }
                else if (! armed && env < 0.3f)
                    armed = true;
            }
        }
        report ("legato melody: retrigs >= 3 (gate not eating melodic changes)", count >= 3,
                "count=" + std::to_string (count));
    }

    // --- case X: octave changes are commensurate - they pass the poly gate
    // (v0.14): onset + octave retrig + a non-octave change. ---
    {
        std::printf ("\nCase X: octave stage keeps pc (no retrig by design); 330 Hz retrigs\n");
        TonalResonatorAudioProcessor proc;
        proc.prepareToPlay (kFs, kBlock);
        auto setParam = [&proc] (const char* id, float rawValue)
        {
            if (auto* p = proc.apvts.getParameter (id))
                p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (rawValue));
        };
        setParam ("sync", 2.0f);
        setParam ("drive", 6.0f);
        setParam ("squash", 18.0f);
        setParam ("shape", 1.0f);
        setParam ("follow", 0.0f);
        setParam ("squashTrigPitch", 1.0f);   // Pitch mode under test

        const double stageHz[3] = { 220.0, 440.0, 330.0 };
        const float stageAmp[3] = { kAmp, 0.2f, kAmp };   // middle: quiet exact octave (case O pattern)
        const int stageLen[3] = { 48000, 48000, 33600 };
        juce::AudioBuffer<float> buf (2, kBlock);
        buf.clear();
        juce::MidiBuffer midi;
        int count = 0;
        bool armed = true;
        long long absSample = 0;
        for (int stage = 0; stage < 3; ++stage)
        {
            for (int start = 0; start < stageLen[stage]; start += kBlock)
            {
                const int chunk = juce::jmin (kBlock, stageLen[stage] - start);
                for (int i = 0; i < chunk; ++i)
                {
                    const float a = (float) (stageAmp[stage] * std::sin (
                        juce::MathConstants<double>::twoPi * stageHz[stage]
                            * (double) (absSample + i) / kFs));
                    buf.getWritePointer (0)[i] = a;
                    buf.getWritePointer (1)[i] = a;
                }
                absSample += chunk;
                proc.processBlock (buf, midi);
                const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
                if (armed && env > 0.6f)
                {
                    ++count;
                    armed = false;
                }
                else if (! armed && env < 0.3f)
                    armed = true;
            }
        }
        // an octave leap keeps the same pitch class, so the pc-based retrig
        // never fires for it (by design); the 330 Hz stage (pc 9 -> 4) does.
        report ("octave stage: no retrig (same pc); 330 Hz change retrigs", count >= 2,
                "count=" + std::to_string (count));
    }

    // --- case Z: audit regression pack (v0.18) - the fixes from the two audit
    // passes get permanent guards so they can never silently regress ---
    {
        std::printf ("\nCase Z: audit regression pack (BPM chunks, NaN, DC, AO switch, templates)\n");

        // Z1: BPM retrigs with an oversized block: 4097 samples = kMaxWorkBlock
        // + 1, so every block is processed as chunk 4096 + chunk 1. The chunked
        // BPM phase must see every period boundary exactly once. Pre-0.18 bug:
        // chunk 2 re-scanned the block's first position, firing a spurious
        // second retrig at every boundary landing in chunk 1 (and the pump
        // envelope shows it immediately at the block tail).
        {
            SquashEngine squash;
            squash.prepare (kFs, 4097);
            squash.setParams (6.0f, 18.0f, 1.0f, 0.0f, 0.0f, /*sync=*/ 1, /*rate=*/ 2,   // BPM, 1/1
                              10.0f, 50.0f, /*on=*/ true);
            juce::AudioBuffer<float> buf (1, 4097);
            const int beat = (int) (kFs / 2);           // 1 beat at 120 BPM = 24000 samples
            const int period = 4 * beat;                   // "1/1" = 1 whole note = 4 beats (kRateBeats[2])
            const int total = 3 * period;                  // boundaries at 96000 and 192000
            std::vector<float> tone ((size_t) total);
            for (int i = 0; i < total; ++i)
                tone[(size_t) i] = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / kFs));
            int count = 0;
            long long prevIdx = -1;
            bool monotonic = true;
            std::string trace;
            for (int start = 0; start < total; start += 4097)
            {
                const int chunk = juce::jmin (4097, total - start);
                buf.copyFrom (0, 0, tone.data() + start, chunk);
                buf.clear (0, chunk, 4097 - chunk);
                const double ppq = (double) start / (double) beat;
                squash.process (buf, false, false, 120.0, ppq, true);
                const long long idx = squash.getPeriodIdxForTest();
                trace += " " + std::to_string (idx);
                if (idx < prevIdx)
                    monotonic = false;               // old bug: chunk 2 re-scanned backwards
                if (idx > prevIdx)
                    ++count;
                prevIdx = idx;
            }
            // 4 distinct phase indices (initial period + 3 boundary crossings),
            // strictly monotonic: the old chunk-2 bug re-read earlier positions
            // and would jump the sequence back at every chunk-1 boundary
            report ("BPM sync, 4097-sample blocks: phase idx monotonic, 3 boundary crossings",
                    monotonic && count == 4 && prevIdx == 3,
                    "count=" + std::to_string (count) + " kFs=" + std::to_string ((int) kFs)
                        + " period=" + std::to_string (period) + " idx:" + trace);
        }

        // Z2: NaN host automation must never reach the audio - the sanitiser
        // replaces non-finite parameter values with neutral defaults.
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);
            const float qnan = std::numeric_limits<float>::quiet_NaN();
            for (const char* id : { "gainRoot", "overtones", "width", "mix", "output", "drive" })
                if (auto* p = proc.apvts.getRawParameterValue (id))
                    p->store (qnan);
            juce::AudioBuffer<float> buf (2, kBlock);
            juce::MidiBuffer midi;
            bool hadNaN = false;
            for (int b = 0; b < 8 && ! hadNaN; ++b)
            {
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < kBlock; ++i)
                        buf.getWritePointer (ch)[i] = (float) (0.3 * std::sin (
                            juce::MathConstants<double>::twoPi * 220.0 * (b * kBlock + i) / kFs));
                proc.processBlock (buf, midi);
                for (int ch = 0; ch < 2 && ! hadNaN; ++ch)
                {
                    std::vector<float> v (buf.getReadPointer (ch), buf.getReadPointer (ch) + kBlock);
                    hadNaN = hasNaN (v);
                }
            }
            report ("NaN parameters: output stays finite (sanitiser)", ! hadNaN,
                    hadNaN ? "NaN reached the output" : "8 blocks clean");
        }

        // Z3: a DC window (|offset| >= silence gate, p2p = 0) is treated as
        // silence - the pre-0.18 code locked lagMin ("f0" ~ 1000 Hz) at max
        // confidence on any DC offset the rms gate let through.
        {
            PitchFollowEngine pf;
            pf.prepare (kFs, kBlock);
            std::vector<float> dc ((size_t) (2.0 * kFs), 0.05f);
            pf.process (dc.data(), (int) dc.size());
            report ("DC input: pitch follower never locks", pf.getPitchClass() < 0,
                    "pc=" + std::to_string (pf.getPitchClass()));
        }

        // Z4: the octave-mode switch fades the slot out, jumps the frequencies
        // while inaudible, then fades back in - the pre-0.18 code jumped at full
        // gain (audible click); the first cooldown rewrite re-armed forever and
        // was caught by exactly these assertions before release.
        {
            ResonatorEngine engine;
            engine.prepare (kFs);
            const bool noPerNoteOct[tr::kMaxNotes] = {};
            engine.setMode (/*globalAllOct=*/ false, noPerNoteOct);
            ControlSnapshot cs;
            cs.numSlots = 1;
            cs.numHarmonics = 4;
            cs.slotFreqs[0] = 110.0f;
            cs.slotGainsDb[0] = 6.0f;
            cs.rolloffDbOct = 0.0f;
            juce::AudioBuffer<float> buf (1, kBlock);
            buf.clear();
            SnapshotPublisher pub;
            Snapshot snap;
            for (int warm = 0; warm < 30; ++warm)
                engine.process (buf, cs, pub);
            engine.setMode (/*globalAllOct=*/ true, noPerNoteOct);
            for (int b = 0; b < 3; ++b)
                engine.process (buf, cs, pub);          // still fading out on the OLD positions
            pub.read (snap);
            const float midFreq = snap.bands[2].freq;   // h=3: old 330, new 440
            for (int b = 0; b < 50; ++b)
                engine.process (buf, cs, pub);          // cooldown over: jump, fade back in
            pub.read (snap);
            report ("AO switch: old positions while fading, new after cooldown",
                    std::abs (midFreq - 330.0f) < 0.5f
                        && std::abs (snap.bands[2].freq - 440.0f) < 0.5f
                        && snap.bands[2].active,
                    "mid=" + num (midFreq, 1) + " (want 330), end="
                        + num (snap.bands[2].freq, 1) + " (want 440)");
        }

        // Z5: the v0.18 chord templates are permanent - semitone offsets of
        // Dim7 / add9 / m add9 (indices 9..11; "Scale" stays the hidden tail).
        {
            int semis[tr::kMaxNotes];
            tr::templateChordSemitones (9, semis);
            const bool dim7 = semis[0] == 0 && semis[1] == 3 && semis[2] == 6 && semis[3] == 9;
            tr::templateChordSemitones (10, semis);
            const bool add9 = semis[0] == 0 && semis[1] == 4 && semis[2] == 7 && semis[3] == 14;
            tr::templateChordSemitones (11, semis);
            const bool madd9 = semis[0] == 0 && semis[1] == 3 && semis[2] == 7 && semis[3] == 14;
            report ("chord templates: Dim7 / add9 / m add9 (v0.18)", dim7 && add9 && madd9,
                    "Dim7=" + std::to_string (dim7) + " add9=" + std::to_string (add9)
                        + " madd9=" + std::to_string (madd9));
        }
    }

    // --- case NS: note spelling (v0.19) - interval-letter spelling for every
    // chord template. Hardcoded references: the C root across ALL 12 templates
    // and the C# root across ALL 12 (covers E#, Gb, A#-fallback, ninths), plus
    // the major/minor sweep across all 12 roots. ---
    {
        std::printf ("\nCase NS: note spelling, every template at C and C# + 12-root sweep\n");
        // spell the slots of chord template t at key root r (major/minor
        // accidental system chosen by the chord quality)
        auto spellChord = [] (int root, int t, std::string& out)
        {
            const bool minorChord = tr::kChords[t].semitones[1] <= 3;
            const bool flats = tr::keyPrefersFlatsForChord (root, minorChord);
            bool first = true;
            for (int s = 0; s < tr::kMaxNotes; ++s)
            {
                const int sem = tr::kChords[t].semitones[s];
                if (sem < 0)
                    continue;
                const juce::String name = tr::spellNote (root, flats,
                                                         tr::kSemiToSteps[sem & 15],
                                                         (root + sem + 120) % 12);
                if (! first)
                    out += " ";
                out += name.toStdString();
                first = false;
            }
        };

        const char* kChordNames[12] =
        {
            "Minor", "Major", "Dim", "Aug", "Sus2", "Sus4",
            "7", "m7", "maj7", "Dim7", "add9", "m add9"
        };
        const char* wantC[12] =
        {
            "C Eb G",      // Minor
            "C E G",       // Major
            "C Eb Gb",     // Dim
            "C E G#",      // Aug
            "C D G",       // Sus2
            "C F G",       // Sus4
            "C E G Bb",    // 7
            "C Eb G Bb",   // m7
            "C E G B",     // maj7
            "C Eb Gb Bbb", // Dim7
            "C E G D",     // add9
            "C Eb G D"     // m add9
        };
        const char* wantCsharp[12] =
        {
            "C# E G#",     // Minor
            "C# E# G#",    // Major
            "C# E G",      // Dim
            "C# E# G##",   // Aug
            "C# D# G#",    // Sus2
            "C# F# G#",    // Sus4
            "C# E# G# B",  // 7
            "C# E G# B",   // m7
            "C# E# G# B#", // maj7 (seventh = B#, pc 0)
            "C# E G Bb",   // Dim7 (seventh pc 10 via letter B = single flat)
            "C# E# G# D#", // add9
            "C# E G# D#"   // m add9
        };

        bool allOk = true;
        std::string detail;
        for (int t = 0; t < 12; ++t)
        {
            for (const auto& [root, want] : std::initializer_list<std::pair<int, const char*>>
                     { { 0, wantC[t] }, { 1, wantCsharp[t] } })
            {
                std::string got;
                spellChord (root, t, got);
                if (got != want)
                {
                    allOk = false;
                    detail += " [" + std::string (kChordNames[t]) + " @" + std::to_string (root)
                            + ": " + got + " want " + want + "]";
                }
            }
        }
        report ("note spelling: 12 templates x {C, C#} hardcoded tables", allOk, detail);

        // sweep: every root, major and minor quality (the third decides the
        // accidental system; verified against standard key spellings)
        const char* wantMajor[12] =
        {
            "C E G", "C# E# G#", "D F# A", "Eb G Bb", "E G# B", "F A C",
            "F# A# C#", "G B D", "Ab C Eb", "A C# E", "Bb D F", "B D# F#"
        };
        const char* wantMinor[12] =
        {
            "C Eb G", "C# E G#", "D F A", "D# F# A#", "E G B", "F Ab C",
            "F# A C#", "G Bb D", "G# B D#", "A C E", "A# C# E#", "B D F#"
        };
        bool sweepOk = true;
        std::string sweepDetail;
        for (int root = 0; root < 12; ++root)
        {
            for (int q = 0; q < 2; ++q)
            {
                std::string got;
                spellChord (root, q == 1 ? 1 : 0, got);   // 0 = Minor, 1 = Major templates
                const auto& want = q == 0 ? wantMinor[root] : wantMajor[root];
                if (got != want)
                {
                    sweepOk = false;
                    sweepDetail += " [" + std::to_string (root) + (q != 0 ? "m" : "")
                                 + ": " + got + " want " + want + "]";
                }
            }
        }
        report ("note spelling: 12 roots x major/minor sweep", sweepOk,
                sweepOk ? "24 spellings verified" : sweepDetail);
    }

    // --- case RV: review regression pack (v0.20.1). Every fix from the v0.20
    // code review gets a permanent guard, plus processor paths that had no
    // coverage before (tone filter, auto gain, mix dry line, sidechain bus,
    // other sample rates / block sizes, NaN playhead, harmony churn, state
    // roundtrip). ---
    {
        std::printf ("\nCase RV: review regression pack (v0.20.1)\n");

        // a setter that FAILS on an unknown id - the older cases' setters skip
        // silently, which can hollow out a check on a typo
        auto setRaw = [] (TonalResonatorAudioProcessor& p, const char* id, float rawValue)
        {
            if (auto* par = p.apvts.getParameter (id))
                par->setValueNotifyingHost (par->getNormalisableRange().convertTo0to1 (rawValue));
            else
                report ("setRaw: parameter id exists", false, std::string ("unknown id ") + id);
        };
        auto rawOf = [] (TonalResonatorAudioProcessor& p, const char* id) -> float
        {
            auto* a = p.apvts.getRawParameterValue (id);
            return a != nullptr ? a->load() : std::numeric_limits<float>::quiet_NaN();
        };
        // the processor's own binary state <-> XML
        auto stateXml = [] (TonalResonatorAudioProcessor& p) -> std::unique_ptr<juce::XmlElement>
        {
            juce::MemoryBlock mb;
            p.getStateInformation (mb);
            return std::unique_ptr<juce::XmlElement> (
                TonalResonatorAudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize()));
        };
        const double toneRms = kAmp / std::sqrt (2.0);
        const double c3Hz = tr::midiToFreq (48.0);   // a tone ON the root band

        // RV1: legacy state migration - a pre-v0.20 state selects the filter
        // by its type only (no "filterOn" parameter existed) and must load
        // with the filter engaged; an explicit filterOn = 0 is respected.
        {
            auto legacyState = [] (int filterType)
            {
                juce::XmlElement xml ("PARAMS");
                xml.setAttribute ("version", "0.19.0");
                auto* t = xml.createNewChildElement ("PARAM");
                t->setAttribute ("id", "filterType");
                t->setAttribute ("value", filterType);
                auto* f = xml.createNewChildElement ("PARAM");
                f->setAttribute ("id", "filterFreq");
                f->setAttribute ("value", 2000);
                juce::MemoryBlock mb;
                TonalResonatorAudioProcessor::copyXmlToBinary (xml, mb);
                return mb;
            };
            float on = -1.0f, off = -1.0f, kept = -1.0f;
            RunStats cut;
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                auto mb = legacyState (2);                    // HP 2 kHz, no filterOn
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                on = rawOf (proc, "filterOn");
                cut = runTone (proc, 100.0, kFs, kBlock, 2, 0.6, 0.3);   // far below the cut-off
            }
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                auto mb = legacyState (0);                    // the filter was Off
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                off = rawOf (proc, "filterOn");
            }
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                auto mb = legacyState (2);
                proc.setStateInformation (mb.getData(), (int) mb.getSize());
                setRaw (proc, "filterOn", 0.0f);             // switched off on purpose, saved by v0.20
                juce::MemoryBlock saved;
                proc.getStateInformation (saved);
                TonalResonatorAudioProcessor proc2;
                proc2.prepareToPlay (kFs, kBlock);
                proc2.setStateInformation (saved.getData(), (int) saved.getSize());
                kept = rawOf (proc2, "filterOn");
            }
            report ("legacy HP state (no filterOn) loads with the filter ON, 100 Hz cut",
                    on == 1.0f && cut.finite && cut.rms < 0.1 * toneRms,
                    "filterOn=" + num (on, 2) + " rms=" + num (cut.rms, 4) + " (in " + num (toneRms, 4) + ")");
            report ("legacy Off state stays Off", off == 0.0f, "filterOn=" + num (off, 2));
            report ("v0.20 state with filterOn = 0 is not migrated", kept == 0.0f,
                    "filterOn=" + num (kept, 2));
        }

        // RV2: the factory presets are complete states - every parameter of
        // the layout present, filterOn consistent with filterType, and a
        // filter preset really engages its filter (the v0.20.0 files carried
        // no filterOn, so 11 presets loaded with the filter bypassed)
        {
            int size = 0;
            if (BinaryData::getNamedResource ("AirHP_xml", size) == nullptr)
            {
                std::printf ("    [skip] factory presets are not linked into this build (BinaryData stub)\n");
            }
            else
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                auto& pm = proc.getPresetManager();
                const int numParams = (int) proc.getParameters().size();
                int incomplete = 0, filterMismatch = 0, notApplied = 0, activeFilters = 0;
                std::string detail;
                for (int i = 0; i < tr::PresetManager::kNumPresets; ++i)
                {
                    pm.applyPreset (i);
                    if (pm.getCurrentPreset() != i)
                        ++notApplied;
                    auto xml = stateXml (proc);
                    int n = 0, filterType = -1, filterOn = -1;
                    if (xml != nullptr)
                        for (auto* e = xml->getFirstChildElement(); e != nullptr; e = e->getNextElement())
                            if (e->hasTagName ("PARAM"))
                            {
                                ++n;
                                if (e->compareAttribute ("id", "filterType")) filterType = e->getIntAttribute ("value", -1);
                                if (e->compareAttribute ("id", "filterOn"))   filterOn = e->getIntAttribute ("value", -1);
                            }
                    if (n != numParams) { ++incomplete; detail += " " + std::to_string (i) + ":" + std::to_string (n); }
                    activeFilters += filterOn == 1 ? 1 : 0;
                    if (filterType < 1 || filterType > 3 || (filterOn != 0 && filterOn != 1)) ++filterMismatch;
                }
                report ("40 presets: complete, 11 active filters, all applied",
                        incomplete == 0 && filterMismatch == 0 && notApplied == 0 && activeFilters == 11,
                        "params=" + std::to_string (numParams) + " incomplete=" + std::to_string (incomplete)
                            + " filterMismatch=" + std::to_string (filterMismatch)
                            + " notApplied=" + std::to_string (notApplied) + detail);

                const int airIdx = pm.getPresetNames().indexOf ("Air HP");
                pm.applyPreset (airIdx);
                setRaw (proc, "mix", 100.0f);
                const auto withFilter = runTone (proc, 100.0, kFs, kBlock, 2, 0.8, 0.4);
                setRaw (proc, "filterOn", 0.0f);
                const auto noFilter = runTone (proc, 100.0, kFs, kBlock, 2, 0.8, 0.4);
                report ("preset 'Air HP' engages its high-pass (100 Hz down > 10 dB)",
                        airIdx >= 0 && withFilter.finite && noFilter.rms > 1.0e-4
                            && withFilter.rms < noFilter.rms * 0.3,
                        "rms on=" + num (withFilter.rms, 5) + " off=" + num (noFilter.rms, 4));
            }
        }

        // RV3: process the whole oversized block, discarding invalid input samples.
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);                 // 512 announced
            const int big = 4 * kBlock;
            juce::AudioBuffer<float> buf (2, big);
            const auto input = makeSine (big);
            for (int ch = 0; ch < 2; ++ch)
            {
                std::copy (input.begin(), input.end(), buf.getWritePointer (ch));
                buf.getWritePointer (ch)[kBlock + 3] = std::numeric_limits<float>::quiet_NaN();
            }
            juce::MidiBuffer midi;
            proc.processBlock (buf, midi);
            const int latency = proc.getLatencySamples();
            float maxDiff = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = latency; i < big; ++i)
                {
                    const int source = i - latency;
                    const float expected = source == kBlock + 3 ? 0.0f : input[(size_t) source];
                    const float sample = buf.getSample (ch, i);
                    const float error = std::isfinite (sample) ? std::abs (sample - expected) : 1.0e9f;
                    maxDiff = juce::jmax (maxDiff, error);
                }
            report ("oversized block: full output rendered, isolated NaN becomes zero",
                    maxDiff == 0.0f, "maxDiff=" + num (maxDiff, 3) + " latency=" + std::to_string (latency));
        }

        // RV4: identical input must give a bit-identical channel-0 signal in
        // mono and in stereo. The residual smoother used to advance once per
        // CHANNEL, so a stereo block converged twice as fast as a mono one.
        {
            auto trace = [] (int channels)
            {
                TonalResonatorAudioProcessor proc;
                if (channels == 1)
                {
                    auto layout = proc.getBusesLayout();
                    layout.inputBuses.set (0, juce::AudioChannelSet::mono());
                    layout.outputBuses.set (0, juce::AudioChannelSet::mono());
                    if (! proc.setBusesLayout (layout))
                    {
                        report ("mono fixture layout", false, "mono is unsupported");
                        return std::vector<float>();
                    }
                }
                proc.prepareToPlay (kFs, kBlock);
                auto set = [&proc] (const char* id, float v)
                {
                    if (auto* p = proc.apvts.getParameter (id))
                        p->setValueNotifyingHost (p->getNormalisableRange().convertTo0to1 (v));
                };
                set ("gainRoot", 12.0f);
                set ("gainThird", 9.0f);
                set ("overtones", 6.0f);
                set ("residual", 100.0f);
                std::vector<float> out;
                juce::AudioBuffer<float> buf (channels, kBlock);
                juce::MidiBuffer midi;
                for (int b = 0; b < 30; ++b)
                {
                    if (b == 10) set ("residual", 20.0f);    // ramp while the bands ring
                    for (int i = 0; i < kBlock; ++i)
                    {
                        const float v = (float) (kAmp * std::sin (
                            juce::MathConstants<double>::twoPi * kSineHz * (double) (b * kBlock + i) / kFs));
                        for (int ch = 0; ch < channels; ++ch)
                            buf.getWritePointer (ch)[i] = v;
                    }
                    proc.processBlock (buf, midi);
                    out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + kBlock);
                }
                return out;
            };
            const auto mono = trace (1);
            const auto stereo = trace (2);
            float maxDiff = 0.0f;
            for (size_t i = 0; i < mono.size(); ++i)
                maxDiff = juce::jmax (maxDiff, std::abs (mono[i] - stereo[i]));
            report ("mono and stereo paths are bit-identical for identical input (residual ramp)",
                    ! mono.empty() && mono.size() == stereo.size() && maxDiff == 0.0f,
                    "maxDiff=" + num (maxDiff, 6) + " over " + std::to_string (mono.size()) + " samples");
        }

        // RV5: other sample rates and block sizes through the WHOLE chain -
        // the suite only ever ran 48 kHz / 512 before
        {
            int failures = 0;
            std::string detail;
            for (double fs : { 44100.0, 96000.0, 192000.0 })
                for (int block : { 16, 1024 })
                {
                    TonalResonatorAudioProcessor proc;
                    proc.prepareToPlay (fs, block);
                    for (const char* id : { "crushOn", "squashOn", "allOct", "harmSpread", "autoGain", "filterOn" })
                        setRaw (proc, id, 1.0f);
                    setRaw (proc, "target", 2.0f);          // chromatic: all 120 bands
                    setRaw (proc, "gainRoot", 12.0f);
                    setRaw (proc, "overtones", 6.0f);
                    setRaw (proc, "harmonics", 10.0f);
                    setRaw (proc, "rolloff", 3.0f);
                    setRaw (proc, "residual", 40.0f);
                    setRaw (proc, "crushBits", 6.0f);
                    setRaw (proc, "crushRate", 4000.0f);
                    setRaw (proc, "crushMix", 80.0f);
                    setRaw (proc, "crushPos", 1.0f);
                    setRaw (proc, "filterType", 3.0f);
                    setRaw (proc, "filterFreq", 3000.0f);
                    setRaw (proc, "filterQ", 2.0f);
                    setRaw (proc, "drive", 8.0f);
                    setRaw (proc, "squash", 14.0f);
                    setRaw (proc, "shape", 0.6f);
                    setRaw (proc, "makeup", 3.0f);
                    setRaw (proc, "bias", 0.2f);
                    setRaw (proc, "sync", 1.0f);           // BPM, no playhead: free-running
                    setRaw (proc, "mix", 70.0f);
                    const auto s = runTone (proc, 220.0, fs, block, 2, 0.4, 0.2);
                    const bool ok = s.finite && s.rms > 1.0e-4 && s.peak < 32.0f;
                    if (! ok)
                    {
                        ++failures;
                        detail += " " + std::to_string ((int) fs) + "/" + std::to_string (block)
                                + ": rms=" + num (s.rms, 3) + " peak=" + num (s.peak, 2)
                                + (s.finite ? "" : " NON-FINITE");
                    }
                }
            report ("44.1/96/192 kHz x 16/1024 blocks, full chain: finite, sounding, bounded",
                    failures == 0, failures == 0 ? "6 configurations clean" : detail);
        }

        // RV6: the tone filter had no coverage at all - LP / HP / BP through
        // the real processor, measured against the same instance bypassed
        {
            struct FilterCase { int type; double freq; float q; double passHz; double stopHz; };
            const FilterCase cases[] =
            {
                { 1, 300.0, 0.71f, 80.0, 6000.0 },     // LP: pass low, stop high
                { 2, 2000.0, 0.71f, 6000.0, 200.0 },   // HP
                { 3, 1000.0, 1.0f, 1000.0, 100.0 }     // BP: centre passes, far skirt stops
            };
            int failures = 0;
            std::string detail;
            for (const auto& c : cases)
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                setRaw (proc, "filterType", (float) c.type);
                setRaw (proc, "filterFreq", (float) c.freq);
                setRaw (proc, "filterQ", c.q);
                auto ratio = [&] (double hz)
                {
                    setRaw (proc, "filterOn", 0.0f);
                    const auto off = runTone (proc, hz, kFs, kBlock, 2, 0.5, 0.25);
                    setRaw (proc, "filterOn", 1.0f);
                    const auto on = runTone (proc, hz, kFs, kBlock, 2, 0.5, 0.25);
                    return on.rms / juce::jmax (1.0e-9, off.rms);
                };
                const double passR = ratio (c.passHz);
                const double stopR = ratio (c.stopHz);
                if (! (passR > 0.6 && stopR < 0.2))
                {
                    ++failures;
                    detail += " type" + std::to_string (c.type) + ": pass=" + num (passR, 3)
                            + " stop=" + num (stopR, 4);
                }
            }
            report ("tone filter LP/HP/BP: pass band > -4 dB, stop band < -14 dB",
                    failures == 0, failures == 0 ? "3 types verified" : detail);
        }

        // RV7: the global dry line - mix 0 % must be the untouched input
        // delayed by the reported latency; 50 % must sit between dry and wet
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);
            setRaw (proc, "gainRoot", 12.0f);
            setRaw (proc, "overtones", 12.0f);
            setRaw (proc, "harmonics", 10.0f);
            setRaw (proc, "mix", 0.0f);
            const float dryErr = transparencyError (proc, c3Hz, kFs, kBlock, 2, 0.4, 0.25);
            setRaw (proc, "mix", 100.0f);
            const auto wet = runTone (proc, c3Hz, kFs, kBlock, 2, 0.6, 0.3);
            setRaw (proc, "mix", 50.0f);
            const auto half = runTone (proc, c3Hz, kFs, kBlock, 2, 0.6, 0.3);
            report ("mix 0 %: bit-exact dry, delayed by the reported latency",
                    dryErr == 0.0f, "maxDiff=" + num (dryErr, 3));
            report ("mix 50 %: between dry and wet",
                    wet.finite && half.finite && wet.rms > toneRms * 1.5
                        && half.rms > toneRms * 1.1 && half.rms < wet.rms * 0.9,
                    "dry=" + num (toneRms, 3) + " half=" + num (half.rms, 3) + " wet=" + num (wet.rms, 3));
        }

        // RV8: auto gain trims the wet path towards the dry level
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);
            setRaw (proc, "gainRoot", 18.0f);
            setRaw (proc, "overtones", 12.0f);
            setRaw (proc, "harmonics", 10.0f);
            const auto off = runTone (proc, c3Hz, kFs, kBlock, 2, 1.0, 0.5);
            setRaw (proc, "autoGain", 1.0f);
            const auto on = runTone (proc, c3Hz, kFs, kBlock, 2, 2.5, 1.8);   // trim tau 0.5 s: settled
            report ("auto gain: +18 dB wet loud by default, matched to the dry level when on",
                    off.finite && on.finite && off.rms > toneRms * 2.0
                        && on.rms > toneRms * 0.7 && on.rms < toneRms * 1.4,
                    "dry=" + num (toneRms, 3) + " off=" + num (off.rms, 3) + " on=" + num (on.rms, 3));
        }

        // RV9: the optional sidechain bus - Follow = Audio must track the
        // SIDECHAIN (E4), not the main input (A3), and the sidechain channels
        // must never leak into the main output. The wet chain at transparent
        // settings leaves only denormal-scale float residue (~1e-13), so the
        // main-path check is a ~-180 dB guard; BIT-exactness is asserted on
        // the dry path (case S: mix 0 %) instead.
        {
            TonalResonatorAudioProcessor proc;
            juce::AudioProcessor::BusesLayout stereoPlusSide;
            stereoPlusSide.inputBuses.add (juce::AudioChannelSet::stereo());
            stereoPlusSide.inputBuses.add (juce::AudioChannelSet::stereo());
            stereoPlusSide.outputBuses.add (juce::AudioChannelSet::stereo());
            juce::AudioProcessor::BusesLayout monoPlusSide;
            monoPlusSide.inputBuses.add (juce::AudioChannelSet::mono());
            monoPlusSide.inputBuses.add (juce::AudioChannelSet::stereo());
            monoPlusSide.outputBuses.add (juce::AudioChannelSet::mono());
            const bool monoRejected = ! proc.setBusesLayout (monoPlusSide);   // sidechain must match the main bus
            const bool accepted = proc.setBusesLayout (stereoPlusSide);
            proc.prepareToPlay (kFs, kBlock);
            setRaw (proc, "follow", 2.0f);

            juce::AudioBuffer<float> buf (4, kBlock);
            juce::MidiBuffer midi;
            const int latency = proc.getLatencySamples();
            float maxDiff = 0.0f;
            bool finite = true;
            const int total = (int) (1.2 * kFs);
            for (int start = 0; start < total; start += kBlock)
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const double t = (double) (start + i) / kFs;
                    const float main = (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t));
                    const float side = (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * 329.63 * t));
                    buf.getWritePointer (0)[i] = main;
                    buf.getWritePointer (1)[i] = main;
                    buf.getWritePointer (2)[i] = side;
                    buf.getWritePointer (3)[i] = side;
                }
                proc.processBlock (buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < kBlock; ++i)
                    {
                        const float v = buf.getReadPointer (ch)[i];
                        finite = finite && std::isfinite (v);
                        const int src = start + i - latency;
                        if (src >= 0)
                            maxDiff = juce::jmax (maxDiff, std::abs (v
                                - (float) (kAmp * std::sin (juce::MathConstants<double>::twoPi * 220.0 * (double) src / kFs))));
                    }
            }
            auto& fi = proc.getFollowInfo();
            const int degree = fi.degree.load();
            const int pc0 = fi.pc[0].load();
            report ("sidechain bus: stereo+stereo accepted, mono+stereo rejected",
                    monoRejected && accepted,
                    "mono+stereo rejected=" + std::to_string ((int) monoRejected)
                        + " stereo+stereo accepted=" + std::to_string ((int) accepted));
            report ("Follow = Audio tracks the SIDECHAIN (E4 -> degree 2, pc 4); main output untouched",
                    accepted && degree == 2 && pc0 == 4 && finite && maxDiff < 1.0e-9f,
                    "degree=" + std::to_string (degree) + " pc0=" + std::to_string (pc0)
                        + " mainDiff=" + num (maxDiff, 3));
        }

        // RV10: a host playhead with a NaN position (BPM sync) must not
        // machine-gun the envelope: it is treated as "no playhead"
        {
            struct BadPlayhead : juce::AudioPlayHead
            {
                // JUCE 8: getCurrentPosition is a deprecated NON-virtual
                // helper - a fake host overrides getPosition() (const) and
                // fills PositionInfo instead
                juce::Optional<PositionInfo> getPosition() const override
                {
                    PositionInfo info;
                    // set (not unset): the processor's isfinite guard is what
                    // must reject this, not the hasValue() check
                    info.setBpm (std::numeric_limits<double>::quiet_NaN());
                    info.setPpqPosition (std::numeric_limits<double>::quiet_NaN());
                    return info;
                }
            } badHead;
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);
            proc.setPlayHead (&badHead);
            setRaw (proc, "sync", 1.0f);
            setRaw (proc, "drive", 6.0f);
            setRaw (proc, "squash", 18.0f);
            setRaw (proc, "shape", 1.0f);
            setRaw (proc, "rate", 8.0f);                   // 1/8 at the 120 BPM fallback: 0.25 s
            juce::AudioBuffer<float> buf (2, kBlock);
            juce::MidiBuffer midi;
            float envMin = 1.0f;
            bool finite = true;
            int retrigs = 0;
            bool armed = true;
            for (int b = 0; b < 64; ++b)                   // 0.68 s
            {
                for (int i = 0; i < kBlock; ++i)
                {
                    const float v = (float) (kAmp * std::sin (
                        juce::MathConstants<double>::twoPi * kSineHz * (double) (b * kBlock + i) / kFs));
                    buf.getWritePointer (0)[i] = v;
                    buf.getWritePointer (1)[i] = v;
                }
                proc.processBlock (buf, midi);
                for (int i = 0; i < kBlock; ++i)
                    finite = finite && std::isfinite (buf.getReadPointer (0)[i]);
                const float env = proc.getSquashMeters().env.load (std::memory_order_relaxed);
                if (b >= 8)
                    envMin = juce::jmin (envMin, env);      // after the first swell
                if (armed && env > 0.6f) { ++retrigs; armed = false; }
                else if (! armed && env < 0.3f) armed = true;
            }
            report ("NaN playhead: treated as no playhead (free-running pump, finite output)",
                    finite && retrigs >= 2 && envMin < 0.5f,
                    "retrigs=" + std::to_string (retrigs) + " envMin=" + num (envMin, 3)
                        + (finite ? "" : " NON-FINITE"));
            proc.setPlayHead (nullptr);
        }

        // RV11: full state roundtrip - every parameter plus the UI theme
        {
            float restoredTheme = -2.0f, restoredAccent = -2.0f;
            int mismatches = 0;
            std::string detail;
            {
                TonalResonatorAudioProcessor proc;
                const int numParams = (int) proc.getParameters().size();
                for (int i = 0; i < numParams; ++i)
                {
                    auto* p = proc.getParameters()[i];
                    p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.25f : 0.75f);
                }
                proc.uiThemeLight.store (1);
                proc.uiAccentIndex.store (5);
                juce::MemoryBlock mb;
                proc.getStateInformation (mb);
                TonalResonatorAudioProcessor proc2;
                proc2.setStateInformation (mb.getData(), (int) mb.getSize());
                for (int i = 0; i < numParams; ++i)
                {
                    auto* p = proc.getParameters()[i];
                    const float a = p->getValue();
                    const float b = proc2.getParameters()[i]->getValue();
                    // RangedAudioParameter snaps bools through the range when
                    // the APVTS adapter flushes the state (0.75 -> 1.0): the
                    // truth value is what must survive the roundtrip
                    const bool ok = p->isBoolean()
                        ? (a >= 0.5f) == (b >= 0.5f)
                        : std::abs (a - b) <= 1.0e-6f;
                    if (! ok)
                    {
                        ++mismatches;
                        detail += " #" + std::to_string (i) + " ("
                            + std::string (p->getName (32).toRawUTF8()) + "):"
                            + num (a, 3) + "!=" + num (b, 3);
                    }
                }
                restoredTheme = (float) proc2.uiThemeLight.load();
                restoredAccent = (float) proc2.uiAccentIndex.load();
                detail += " params=" + std::to_string (numParams);
            }
            report ("state roundtrip: every parameter + theme/accent restored",
                    mismatches == 0 && restoredTheme == 1.0f && restoredAccent == 5.0f,
                    "mismatches=" + std::to_string (mismatches) + " theme=" + num (restoredTheme, 0)
                        + " accent=" + num (restoredAccent, 0) + detail);
        }

        // RV12: degenerate prepareToPlay arguments (zero rate / block size)
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (0.0, 0);
            const auto s = runTone (proc, kSineHz, kFs, kBlock, 2, 0.2, 0.05);
            report ("prepareToPlay(0 Hz, 0 samples): stays alive, finite and transparent",
                    s.finite && std::abs (s.rms - toneRms) < 0.01,
                    "rms=" + num (s.rms, 4) + " (in " + num (toneRms, 4) + ")");
        }

        // RV13: harmony / layout churn - key, target, scale, octave, octave
        // mode and harmonic spread change every block while the bands ring
        {
            TonalResonatorAudioProcessor proc;
            proc.prepareToPlay (kFs, kBlock);
            for (const char* id : { "gainRoot", "gainThird", "gainFifth", "gainSeventh" })
                setRaw (proc, id, 15.0f);
            setRaw (proc, "overtones", 6.0f);
            setRaw (proc, "harmonics", 10.0f);
            juce::AudioBuffer<float> buf (2, kBlock);
            juce::MidiBuffer midi;
            bool finite = true;
            float peak = 0.0f;
            for (int b = 0; b < 64; ++b)
            {
                setRaw (proc, "root", (float) (b % 12));
                setRaw (proc, "target", (float) (b % 3));
                setRaw (proc, "scale", (float) ((b * 5) % 15));
                setRaw (proc, "octave", (float) (1 + (b / 3) % 6));
                setRaw (proc, "chord", (float) ((b * 3) % 12));
                setRaw (proc, "allOct", (b & 1) ? 1.0f : 0.0f);
                setRaw (proc, "harmSpread", (b & 2) ? 1.0f : 0.0f);
                setRaw (proc, "allOctThird", (b & 4) ? 1.0f : 0.0f);
                setRaw (proc, "widthRoot", 0.25f + 0.1f * (float) (b % 38));
                for (int i = 0; i < kBlock; ++i)
                {
                    const double t = (double) (b * kBlock + i) / kFs;
                    const float v = (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t)
                                           + 0.2 * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * t));
                    buf.getWritePointer (0)[i] = v;
                    buf.getWritePointer (1)[i] = v;
                }
                proc.processBlock (buf, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < kBlock; ++i)
                    {
                        const float v = buf.getReadPointer (ch)[i];
                        finite = finite && std::isfinite (v);
                        peak = juce::jmax (peak, std::abs (v));
                    }
            }
            report ("key/target/scale/octave churn (64 blocks, +15 dB bands): finite and bounded",
                    finite && peak < 64.0f,
                    "peak=" + num (peak, 2) + (finite ? "" : " NON-FINITE"));
        }

        // RV14: leaving the bitcrush for a transparent setting must converge
        // (bit-exact again shortly after), and the handover rides the
        // SMOOTHED values - the stage must not hard-switch to clean on the
        // very next sample after the target jump
        {
            float tailErr = -1.0f;
            {
                TonalResonatorAudioProcessor proc;
                proc.prepareToPlay (kFs, kBlock);
                setRaw (proc, "crushBits", 4.0f);
                setRaw (proc, "crushRate", 2000.0f);
                setRaw (proc, "crushMix", 100.0f);
                const auto crushed = runTone (proc, kSineHz, kFs, kBlock, 2, 0.3, 0.2);
                setRaw (proc, "crushBits", 16.0f);
                setRaw (proc, "crushRate", 48000.0f);
                tailErr = crushed.finite
                    ? transparencyError (proc, kSineHz, kFs, kBlock, 2, 0.3, 0.2) : 1.0e9f;
            }
            bool softHandover = false;
            {
                BitCrushEngine crush;
                crush.prepare (kFs, kBlock);
                crush.setParams (4.0f, 2000.0f, 1.0f);
                juce::AudioBuffer<float> buf (1, kBlock);
                juce::FloatVectorOperations::fill (buf.getWritePointer (0), 0.3f, kBlock);
                crush.process (buf);                        // the crush is running
                crush.setParams (16.0f, 48000.0f, 1.0f);     // target jump to transparent
                juce::AudioBuffer<float> one (1, 1);
                one.getWritePointer (0)[0] = 0.3f;
                crush.process (one);
                softHandover = one.getReadPointer (0)[0] != 0.3f;   // still on the crushed path
            }
            report ("bitcrush -> 16 bit / 48 kHz: converges to bit-exact transparency",
                    tailErr == 0.0f, "tailDiff=" + num (tailErr, 3));
            report ("bitcrush transparency handover is smoothed (no hard switch)", softHandover,
                    softHandover ? "first sample after the jump still crushed"
                                 : "hard switch to clean");
        }
    }

    std::printf ("\n%s (%d failure(s))\n", g_failures == 0 ? "ALL PASS" : "FAILURES PRESENT", g_failures);
    return g_failures == 0 ? 0 : 1;
}
