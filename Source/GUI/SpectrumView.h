#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <limits>
#include <vector>

#include "../Parameters.h"

// Log-frequency spectrum analyser with resonator band curve overlay.
// Runs its own 30 Hz timer while visible; all buffers are members (no
// allocations in the per-tick path). Every plot pixel maps through the
// log-frequency axis onto the raw FFT bins - interpolating linearly in dB
// below ~1 bin per pixel and peak-holding above - so the trace has uniform
// resolution across the whole graph.
//
// Per-frame cost control: the grid (lines + labels + border) is baked once
// into gridImage (rebuilt on resize only) and the band curves are rebuilt
// only when the band snapshot actually changes (hash of the snapshot vs
// lastCurveHash) - otherwise the cached Paths are re-stroked as-is.
class SpectrumView : public juce::Component, private juce::Timer
{
public:
    SpectrumView (tr::SpectrumFifo& fifo, tr::SnapshotPublisher& publisher);
    ~SpectrumView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void visibilityChanged() override;
    void timerCallback() override;

    bool processSpectrum();   // true when a new FFT frame was plotted
    void rebuildCurves();
    void bakeGridImage();     // grid lines + labels + border -> gridImage
    juce::uint32 computeSnapshotHash() const noexcept;

    static constexpr int fftOrder = 12;
    static constexpr int fftSize  = 1 << fftOrder;   // 4096
    static constexpr int maxPlotWidth = 1024;        // per-pixel spectrum buffer
    static constexpr float minFreq = 20.0f;
    static constexpr float maxFreq = 20000.0f;
    static constexpr float spectrumMinDb = -90.0f;
    static constexpr float spectrumNormDb = 6.0f;    // window-compensation trim
    static constexpr float curveMaxDb = 30.0f;
    static constexpr float curveZeroYFrac = 0.75f;   // 0 dB line of the curves

    float xForFreq (float f) const noexcept;
    float freqForPixelFrac (float frac) const noexcept;   // inverse of xForFreq (normalised x)
    float yForSpectrumDb (float db) const noexcept;
    float curveZeroY() const noexcept;
    float yForCurveDb (float db) const noexcept;

    tr::SpectrumFifo& fifoRef;
    tr::SnapshotPublisher& publisherRef;

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize,
                                                 juce::dsp::WindowingFunction<float>::hann,
                                                 false };  // unnormalised: full-scale sine ~= 0 dB

    float fftData[2 * fftSize] = {};       // input samples + FFT scratch
    float fftBinDb[fftSize / 2 + 1] = {};  // raw FFT-bin magnitudes, dB
    float pixelDb[maxPlotWidth] = {};      // per-pixel spectrum, EMA-smoothed dB

    tr::Snapshot snapshot = {};

    juce::Rectangle<float> plotRect;
    std::vector<float> colTotalDb;     // one curve sample per pixel
    std::vector<float> colRoleDb[tr::kMaxNotes];
    bool roleActive[tr::kMaxNotes] = {};
    float noteMarkerX[tr::kMaxNotes] = {};

    juce::Path spectrumFillPath, spectrumLinePath;
    juce::Path totalCurvePath, roleCurvePath[tr::kMaxNotes];
    juce::Image gridImage;   // baked grid + labels (rebuilt on resize only)
    // FNV-1a over the band layout; curves rebuild only when it changes.
    juce::uint32 lastCurveHash = 0;
    bool curvesDirty = true;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumView)
};
