#include "PitchFollow.h"

#include <cmath>

namespace tr
{
// v0.14 poly witness helper: a lag is commensurate with the picked period
// when it sits within centsTol of k*L1 (period multiples) or L1/k
// (subharmonics) - those peaks belong to the note itself, not to a partner.
static bool isCommensurateLag (int L, int L1, double centsTol, int hiLimit) noexcept
{
    for (int k = 1; k * L1 <= hiLimit + L1; ++k)
        if (std::abs (1200.0 * std::log2 ((double) L / ((double) k * (double) L1))) <= centsTol)
            return true;
    for (int k = 2; k <= 4; ++k)
        if (std::abs (1200.0 * std::log2 ((double) (k * L) / (double) L1)) <= centsTol)
            return true;
    return false;
}

void PitchFollowEngine::prepare (double sampleRate, int maxBlockSize)
{
    juce::ignoreUnused (maxBlockSize);   // all buffers are fixed-size members

    fs = sampleRate;
    decimFactor = juce::jmax (1, (int) std::lround (fs / 12000.0));
    detectInterval = juce::jmax (1, (int) std::lround (256.0 * fs / 48000.0));

    // A single pole does not reject frequencies near multiples of the
    // decimated rate: a 11945 Hz sine aliases to 55 Hz at 12 kHz.
    const double cutoff = juce::jmin ((double) kLpCutoffHz, 0.4 * fs / decimFactor);
    const double w = 6.2831853071795864769 * cutoff / fs;
    const double c = std::cos (w);
    constexpr double qs[2] = { 0.541196100146197, 1.306562964876377 };
    for (int i = 0; i < 2; ++i)
    {
        auto& f = antiAlias[i];
        const double alpha = std::sin (w) / (2.0 * qs[i]);
        const double inv = 1.0 / (1.0 + alpha);
        f.b0 = (1.0 - c) * 0.5 * inv;
        f.b1 = 2.0 * f.b0;
        f.b2 = f.b0;
        f.a1 = -2.0 * c * inv;
        f.a2 = (1.0 - alpha) * inv;
    }

    const float fsDecim = (float) (fs / (double) decimFactor);
    lagMin = juce::jmax (2, (int) std::floor (fsDecim / 1000.0f));            // f0 <= 1000 Hz
    lagMax = juce::jmin (kWindow / 2, (int) std::ceil (fsDecim / 55.0f));     // f0 >= 55 Hz
    // the peak picker reads nsdf[lag +/- 1], keep one guard lag on each side
    lagMin = juce::jmax (lagMin, 1);
    lagMax = juce::jmin (lagMax, kWindow - 2);

    reset();
}

void PitchFollowEngine::reset() noexcept
{
    juce::zeromem (window, sizeof (window));
    for (auto& f : antiAlias) f.z1 = f.z2 = 0.0;
    decimPhase = 0;
    windowPos = 0;
    windowFill = 0;
    baseCount = 0;

    activePc = -1;
    candidatePc = -1;
    candidateHits = 0;
    candidateSec = 0.0;
    candidateF0 = 0.0;
    ambigPublish = 0.0;
    polyHighSec = 0.0;
    pcHoldSec = 0.0;
    silenceSec = 0.0;
    activeF0 = 0.0;
    activeConf = 0.0;
    lockSinceSec = 0.0;
    cleanChange = true;
}

void PitchFollowEngine::process (const float* mono, int numSamples, bool fastLegato) noexcept
{
    if (mono == nullptr || numSamples <= 0)
        return;

    for (int i = 0; i < numSamples; ++i)
    {
        const double x = std::isfinite (mono[i]) ? mono[i] : 0.0;
        const double filtered = antiAlias[1].process (antiAlias[0].process (x));

        if (++decimPhase >= decimFactor)
        {
            decimPhase = 0;
            window[windowPos] = (float) filtered;                       // take every decimFactor-th filtered sample
            windowPos = (windowPos + 1) & kWindowMask;
            if (windowFill < kWindow)
                ++windowFill;
        }

        if (++baseCount >= detectInterval)
        {
            baseCount = 0;
            // detection only starts once a full window is available (~85 ms)
            if (windowFill == kWindow)
                runDetection (fastLegato);
        }
    }
}

float PitchFollowEngine::computeNsdf (int lo, int hi) noexcept
{
    // --- NSDF (McLeod): nsdf[L] = 2*sum(x[i]*x[i+L]) / (sum x[i]^2 + sum x[i+L]^2) ---
    // Amplitude-independent, so the first harmonic period wins over multiples;
    // the denominator sums come from prefix sums of squares (O(1) per lag).
    // float sums: the ~1e-6 relative error is far below every decision gate.
    cumSq[0] = 0.0f;
    for (int i = 0; i < kWindow; ++i)
        cumSq[i + 1] = cumSq[i] + linBuf[i] * linBuf[i];

    float globalMax = 0.0f;
    for (int lag = lo; lag <= hi; ++lag)
    {
        float sum = 0.0f;
        const int n = kWindow - lag;
        for (int i = 0; i < n; ++i)
            sum += linBuf[i] * linBuf[i + lag];
        const float den = cumSq[n] + (cumSq[kWindow] - cumSq[lag]);
        nsdf[lag] = den > 1.0e-12f ? 2.0f * sum / den : 0.0f;
        globalMax = juce::jmax (globalMax, nsdf[lag]);
    }
    return globalMax;
}

void PitchFollowEngine::pickPeak (int plo, int phi, float thresh,
                                  int& peakLag, float& peakVal) noexcept
{
    // --- peak picking (MPM v3): scan lags SMALL -> LARGE (high -> low
    // frequencies) and take the FIRST local maximum >= 0.85 * global max.
    // A small lag is a high frequency, so period multiples (subharmonics,
    // e.g. the G2 ghost of a G2+D3+G3 chord) can never win over an equally
    // strong shorter-period reading.
    int bestLag = -1;
    float bestVal = 0.0f;
    peakLag = -1;
    peakVal = 0.0f;
    for (int lag = plo; lag <= phi; ++lag)
    {
        const float v = nsdf[lag];
        if (v > bestVal)
        {
            bestVal = v;
            bestLag = lag;                       // global argmax as the fallback
        }
        const bool isLocalMax = v > nsdf[lag - 1] && v >= nsdf[lag + 1];
        if (isLocalMax && v >= thresh)
        {
            peakLag = lag;
            peakVal = v;
            break;
        }
    }
    if (peakLag < 0)
    {
        peakLag = bestLag;                       // noisy frame: keep the best effort
        peakVal = bestVal;
    }
}

void PitchFollowEngine::runDetection (bool fastLegato) noexcept
{
    // linear copy of the ring (prefix sums need a linear layout)
    for (int i = 0; i < kWindow; ++i)
        linBuf[i] = window[(windowPos + i) & kWindowMask];

    // window energy (silence gate) + peak-to-peak (constant-window gate)
    float energy = 0.0f;
    float wMin = 0.0f, wMax = 0.0f;
    for (int i = 0; i < kWindow; ++i)
    {
        const float v = linBuf[i];
        energy += v * v;
        if (i == 0) { wMin = wMax = v; }
        else        { wMin = juce::jmin (wMin, v); wMax = juce::jmax (wMax, v); }
    }
    const float rms = std::sqrt (energy / (float) kWindow);

    // A DC window with |offset| >= kSilenceRms passes the rms gate but makes
    // the NSDF identically 1.0: no local maxima, the fallback picker latches
    // the smallest lag at max confidence. Gate on peak-to-peak RELATIVE to the
    // rms as well: a real tone has p2p ~= 2.8 * rms, a DC-dominated window
    // (offset >> signal) has p2p << rms. Treat it exactly like the rms gate.
    auto rejectFrame = [&]
    {
        silenceSec += (double) detectInterval / fs;
        activeConf = 0.0;
        candidatePc = -1;
        candidateHits = 0;
        candidateSec = 0.0;
        candidateF0 = 0.0;
        if (silenceSec > 1.0)
        {
            activePc = -1;
            activeF0 = 0.0;
            pcHoldSec = 0.0;
            lockSinceSec = 0.0;
            ambigPublish = polyHighSec = 0.0;
        }
    };
    if (rms < kSilenceRms || wMax - wMin < juce::jmax (1.0e-3f, 0.05f * rms))
    {
        rejectFrame();
        return;
    }

    // full nominal lag range; the +1/-1 guards keep the picker's nsdf[lag +/- 1]
    // reads and the parabolic refinement inside the computed range
    const int fullLo = juce::jmax (1, lagMin - 1);
    const int fullHi = juce::jmin (kWindow - 2, lagMax + 1);

    // locked with a confident reading: restrict the search to +/- 1 octave
    // around the previous f0 (lag range [fsDecim/(2*f0), fsDecim/(f0/2)]). The
    // octave guard and first-peak logic are untouched; when the restricted
    // window finds nothing usable the FULL range is re-scanned below, so large
    // interval jumps still track (one extra pass only in that rare case).
    int lo = fullLo, hi = fullHi;
    bool restricted = false;
    if (activePc >= 0 && activeF0 > 0.0 && activeConf >= (double) kConfidenceGate)
    {
        const double fsDecim = fs / (double) decimFactor;
        const int lagLo = (int) std::floor (fsDecim / (activeF0 * 2.0));   // f0 max = 2*f0
        const int lagHi = (int) std::ceil  (fsDecim / (activeF0 * 0.5));   // f0 min = f0/2
        const int rLo = juce::jmax (fullLo, lagLo - 1);
        const int rHi = juce::jmin (fullHi, lagHi + 1);
        if (juce::jmax (lagMin, rLo + 1) <= juce::jmin (lagMax, rHi - 1))
        {
            lo = rLo;
            hi = rHi;
            restricted = true;
        }
    }
    bool nsdfIsFull = ! restricted;   // v0.14: is nsdf[] covering the full range?

    float globalMax = computeNsdf (lo, hi);
    auto completeNsdf = [&]
    {
        if (nsdfIsFull) return;
        if (lo > fullLo) globalMax = juce::jmax (globalMax, computeNsdf (fullLo, lo - 1));
        if (hi < fullHi) globalMax = juce::jmax (globalMax, computeNsdf (hi + 1, fullHi));
        nsdfIsFull = true;
    };
    int peakLag;
    float peakVal;
    pickPeak (juce::jmax (lagMin, lo + 1), juce::jmin (lagMax, hi - 1),
              kPeakThreshold * globalMax, peakLag, peakVal);

    if (restricted && peakVal < (float) kConfidenceGate)
    {
        // escape: nothing usable near the locked f0 - rescan the full range
        completeNsdf();
        pickPeak (lagMin, lagMax, kPeakThreshold * globalMax, peakLag, peakVal);
    }
    else if (restricted && (peakLag >= hi - 1 || peakLag <= lo + 1))
    {
        // v0.11 escape: the restricted window only offered a window-edge
        // argmax. An input below half the locked f0 yields a boundary-clamped
        // ~f0/2 artifact; the octave guard would then hold the stale lock
        // forever (case R). An edge-clamped fallback is not a usable peak.
        completeNsdf();
        pickPeak (lagMin, lagMax, kPeakThreshold * globalMax, peakLag, peakVal);
    }

    if (peakLag <= 0 || peakVal < (double) kConfidenceGate)
    {
        rejectFrame();
        return;
    }
    silenceSec = 0.0;

    // --- parabolic interpolation around the integer lag (sub-lag precision) ---
    const double y0 = nsdf[peakLag - 1], y1 = nsdf[peakLag], y2 = nsdf[peakLag + 1];
    const double denom = y0 - 2.0 * y1 + y2;     // negative at a maximum
    double delta = 0.0;
    if (denom < -1.0e-9)
        delta = juce::jlimit (-0.5, 0.5, 0.5 * (y0 - y2) / denom);
    const double refinedLag = (double) peakLag + delta;

    const float fsDecim = (float) (fs / (double) decimFactor);
    const double f0 = (double) fsDecim / refinedLag;

    // --- octave guard (v0.11): a reading one octave below/above the locked
    // note (within +/- 30 cents) is a candidate, not an instant update - it
    // needs kOctaveConfirmHits consecutive readings (below). v0.9 required
    // 2x the lock's confidence as well; that made genuine octave leaps of a
    // clean input untrackable (the same NSDF peak on both sides), which the
    // new register follow needs. The flicker protection now lives entirely in
    // the consecutive-reading count: alternating readings never reach it. ---
    bool octaveCandidate = false;
    if (activePc >= 0 && activeF0 > 0.0)
    {
        const double centsDown = std::abs (1200.0 * std::log2 (f0 / (activeF0 * 0.5)));
        const double centsUp   = std::abs (1200.0 * std::log2 (f0 / (activeF0 * 2.0)));
        if (centsDown <= kOctaveCents || centsUp <= kOctaveCents)
            octaveCandidate = true;
    }

    const int pc = ((int) std::lround (69.0 + 12.0 * std::log2 (f0 / 440.0)) % 12 + 12) % 12;

    // --- pin (v0.9): a freshly changed pitch class cannot change again for
    // >= 300 ms, so an ambiguous reading can never flip the note straight back
    const double measureSec = (double) detectInterval / fs;

    // v0.14 poly witness: the strongest NSDF local maximum at a lag
    // incommensurate with the picked period. While locked the search above ran
    // on the restricted window - rescan the full range (peakLag/peakVal are
    // already captured, overwriting nsdf[] is safe) so a wide-voiced chord's
    // partner peak is always seen. A held chord keeps a partner peak >= ~0.765
    // (the flip bound); a mono tone has only commensurate peaks.
    completeNsdf();   // fill only missing lags; denominator is the full-range max
    float ambig = 0.0f;
    if (globalMax > 0.05f)
        for (int L = juce::jmax (1, fullLo) + 1; L <= fullHi - 1; ++L)
            if (nsdf[L] > nsdf[L - 1] && nsdf[L] >= nsdf[L + 1]
                && ! isCommensurateLag (L, peakLag, kAmbigCents, fullHi))
                ambig = juce::jmax (ambig, (float) (nsdf[L] / globalMax));
    ambigPublish = ambig;   // instant value of this reading
    if (ambig >= kAmbigHighLevel)
        polyHighSec += measureSec;   // v0.14: continuous high-ambiguity duration
    else if (ambig < kAmbigPolyLowLevel)
        polyHighSec = 0.0;           // clearly mono: reset; the 0.45-0.60 band holds (beating dips)

    if (activePc >= 0)
        lockSinceSec += measureSec;   // v0.12: age of the current lock, read on the next confirmed change
    if (pcHoldSec > 0.0)
    {
        pcHoldSec = juce::jmax (0.0, pcHoldSec - measureSec);
        // A new non-octave pitch can start its usual three-frame confirmation
        // early when the complete analysis window is strongly monophonic.
        const bool strongMonophonic = fastLegato && ! octaveCandidate && peakVal >= 0.97f
            && ambig < 0.32f && polyHighSec <= 0.0 && lockSinceSec >= 0.075;
        if (pc != activePc && ! strongMonophonic)
        {
            if (fastLegato)
            {
                candidatePc = -1;
                candidateHits = 0;
                candidateSec = candidateF0 = 0.0;
            }
            return;
        }
    }

    // --- confirmation / hold (v0.7): the published pitch class changes only
    // when the same new pc is measured 3 times in a row, or when one pc has
    // been the measurement for >= 150 ms in total (gappy but consistent input).
    // Flickering input (chords, alternating readings) reaches neither and the
    // previous lock is HELD: the harmonised degree never flutters. Octave
    // candidates (same pitch class one octave off included - v0.11) always
    // need 5 consecutive readings.
    if (pc == activePc && ! octaveCandidate)
    {
        activeF0 = f0;                           // keep tracking small pitch drift
        activeConf = peakVal;
        candidatePc = -1;
        candidateHits = 0;
        candidateSec = 0.0;
    }
    else
    {
        if (pc != candidatePc
            || (std::abs (1200.0 * std::log2 (f0 / candidateF0)) > kCandidateSlideCents))
        {
            // v0.12: a sliding candidate (two pitches inside one analysis
            // window) restarts instead of confirming - its f0 drifts through
            // the transition, a real note change is stable from the start
            candidatePc = pc;
            candidateHits = 1;
            candidateSec = measureSec;
            candidateF0 = f0;
        }
        else
        {
            ++candidateHits;
            candidateSec += measureSec;
        }

        if (candidateHits >= (octaveCandidate ? kOctaveConfirmHits : 3)
            || (! octaveCandidate && candidateSec >= kCandidateHoldSec))
        {
            // v0.12: the change is "clean" when it comes off a stable lock (or
            // the very first lock) - a flip chain never re-marks clean until a
            // real hold happens, which is what the Note-mode retrig consumes
            cleanChange = activePc < 0 || lockSinceSec >= kCleanChangeSec;
            activePc = candidatePc;
            activeF0 = f0;
            activeConf = peakVal;
            candidatePc = -1;
            candidateHits = 0;
            candidateSec = 0.0;
            pcHoldSec = kPcHoldSec;
            lockSinceSec = 0.0;
        }
    }
}

} // namespace tr
