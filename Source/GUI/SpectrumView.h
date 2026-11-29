#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <limits>
#include <vector>

#include "../Parameters.h"

// Log-frequency spectrum analyser with resonator band curve overlay, a ghost
// trace of the raw input signal and interactive note nodes (Chord target only).
// Runs its own 30 Hz timer while visible; all buffers are members (no
// allocations in the per-tick path). Every plot point maps through the
// log-frequency axis onto the raw FFT bins - interpolating linearly in dB
// below ~1 bin per point and peak-holding above - so the trace has uniform
// resolution across the whole graph.
//
// Per-frame cost control: the grid (lines + labels + border) is baked once
// into gridImage (rebaked on resize, theme or device-scale change), the
// pixel->bin mapping and the
// per-point cos/sin table are cached (rebuilt on resize / fs change only),
// the band curves are rebuilt only when the band snapshot actually changes
// (hash of the snapshot vs lastCurveHash) and the spectrum fill path is
// skipped entirely while the frame is below the silence gate. Paths are built
// from a fixed number of points (2 px steps, EMA-smoothed data).
//
// Note nodes: hovering the plot shows semi-transparent circles at the
// fundamental frequencies of the 4 chord slots (snapshot.noteFreqs). Dragging
// a node changes the role's gain (vertical); Shift+drag adjusts the role's
// fine detune (horizontal - Shift required, plain horizontal moves are
// ignored); the mouse wheel over a node adjusts the role's spread (width
// multiplier).
class SpectrumView : public juce::Component,
                     public juce::SettableTooltipClient,
                     private juce::Timer
{
public:
    SpectrumView (tr::SpectrumFifo& fifo, tr::SpectrumFifo& inputFifo,
                  tr::SnapshotPublisher& publisher,
                  juce::AudioProcessorValueTreeState& apvtsRef,
                  const std::atomic<float>* targetParamPtr);
    ~SpectrumView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Theme/accent switch (editor calls it): the baked grid image caches
    // palette colours, so it must be rebuilt before the next paint.
    void themeChanged();

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&,
                         const juce::MouseWheelDetails&) override;

private:
    // Constants first: the nested FftChain below indexes arrays by them.
    static constexpr int fftOrder = 12;
    static constexpr int fftSize  = 1 << fftOrder;   // 4096
    static constexpr int numPlotPoints = 470;        // 2 px steps over the plot
    static constexpr float minFreq = 20.0f;
    static constexpr float maxFreq = 20000.0f;
    static constexpr float spectrumMinDb = -90.0f;
    static constexpr float spectrumNormDb = 6.0f;    // window-compensation trim
    static constexpr float curveMaxDb = 30.0f;
    static constexpr float curveZeroYFrac = 0.75f;   // 0 dB line of the curves
    static constexpr float silenceGateDb = -80.0f;
    static constexpr float nodeHitRadius = 12.0f;
    static constexpr float nodeRadius = 4.0f;
    static constexpr float fineCentsPerPx = 0.5f;    // node Shift+drag: 200 px = 100 ct
    static constexpr int   fifoChunk = 512;          // sliding-window refill granularity

    void visibilityChanged() override;
    void timerCallback() override;

    // Per-source FFT state: one chain for the processed signal, one for the
    // raw input ghost trace. Fixed-size members, no per-frame allocation.
    // window keeps the last fftSize samples: every frame appends the fresh
    // fifo chunk(s) at the tail, so consecutive frames overlap and the trace
    // refreshes at the timer rate even when the host delivers small buffers.
    struct FftChain
    {
        float window[fftSize] = {};
        float fftData[2 * fftSize] = {};
        float binDb[fftSize / 2 + 1] = {};
        float pixelDb[numPlotPoints] = {};
        bool silent = true;   // last frame peaked below the silence gate
    };

    bool processFifo (tr::SpectrumFifo& fifo, FftChain& chain);   // true = new frame
    void buildSpectrumPaths (const FftChain& chain, juce::Path& linePath,
                             juce::Path* fillPath);
    void rebuildCurves();
    void rebuildTrigCache (double fs);
    void rebuildPointTable (float binHz);   // pixel->bin mapping cache
    void bakeGridImage();     // grid lines + labels + border -> gridImage
    juce::uint32 computeSnapshotHash() const noexcept;

    // plot-space helpers (shared by grid baking, curves, spectrum and nodes)
    float xForFreq (float f) const noexcept;
    float freqForPixelFrac (float frac) const noexcept;
    float yForSpectrumDb (float db) const noexcept;
    float curveZeroY() const noexcept;
    float yForCurveDb (float db) const noexcept;

    // note nodes
    bool nodesAllowed() const noexcept;    // Chord target (target param == 0)
    int nodeAt (juce::Point<float> pos) const noexcept;
    void setHoveredNode (int index);
    float dbAtX (float x) const noexcept;  // sample colTotalDb at plot x
    float paramValue (juce::RangedAudioParameter* p) const;
    float clampParam (juce::RangedAudioParameter* p, float v) const;
    void setParamValue (juce::RangedAudioParameter* p, float v);
    // v0.13: right-click on a node shows the host context menu for its GAIN
    // param (same editor-relative position convention as Knob)
    void showHostMenu (int node, const juce::MouseEvent& e);

    tr::SpectrumFifo& fifoRef;
    tr::SpectrumFifo& inputFifoRef;
    tr::SnapshotPublisher& publisherRef;
    juce::AudioProcessorValueTreeState& apvtsRef;
    const std::atomic<float>* targetParam = nullptr;

    // Per-role parameters for the node drag/wheel editing (may be null).
    juce::RangedAudioParameter* gainParams[tr::kMaxNotes] = {};
    juce::RangedAudioParameter* fineParams[tr::kMaxNotes] = {};
    juce::RangedAudioParameter* widthParams[tr::kMaxNotes] = {};

    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize,
                                                 juce::dsp::WindowingFunction<float>::hann,
                                                 false };  // unnormalised: full-scale sine ~= 0 dB

    FftChain output, inputGhost;
    float staging[fftSize] = {};   // fifo chunk scratch (message thread only, shared)

    tr::Snapshot snapshot = {};

    juce::Rectangle<float> plotRect;
    std::vector<float> colTotalDb;     // one curve sample per plot point
    std::vector<float> colRoleDb[tr::kMaxNotes];
    bool roleActive[tr::kMaxNotes] = {};
    float nodeX[tr::kMaxNotes] = {};   // node positions (cached by rebuildCurves)
    float nodeY[tr::kMaxNotes] = {};

    // pixel->bin mapping (fb0 / span per point; rebuilt on resize / fs change)
    float pointBin0[numPlotPoints] = {};
    float pointBinSpan[numPlotPoints] = {};
    float lastBinHz = 0.0f;
    // per-point cos/sin/cos2/sin2 for rebuildCurves (rebuilt on resize / fs change)
    std::vector<double> trigCache;
    double trigFs = 0.0;

    juce::Path spectrumFillPath, spectrumLinePath, ghostLinePath;
    juce::Path totalCurvePath, roleCurvePath[tr::kMaxNotes];
    juce::Path residualFillPath;   // v0.13: region removed by the RESID duck
    juce::Path residualEdgePath;   // v0.13: the effective (post-duck) curve
    // baked grid + labels. gridBakeScale = device pixels per logical pixel the
    // image was baked for (quantised to quarter steps, so a zoom drag does not
    // rebake every frame); 0 = no scale known yet - the first paint() supplies
    // it, because only the paint context knows the real display scale.
    juce::Image gridImage;
    float gridBakeScale = 0.0f;
    // FNV-1a over the band layout; curves rebuild only when it changes.
    juce::uint32 lastCurveHash = 0;
    bool curvesDirty = true;

    // RESID visualisation (v0.13): the effective response is the chain
    // response with its unity baseline pulled down to r (out = chain + (r-1)*in);
    // the fill between the two curves is exactly what gets ducked.
    const std::atomic<float>* residualAtomic = nullptr;   // raw 0..100 % value
    float residualLin = 1.0f;
    float lastResidualLin = -1.0f;

    // node interaction state (no allocations)
    bool mouseOver = false;
    int hoveredNode = -1;
    int dragNode = -1;
    bool fineGestureActive = false;   // fine gesture opens lazily on the first Shift+drag
    bool fineShiftDown = false;       // Shift state of the previous drag event (re-anchor on press)
    float dragStartX = 0.0f, dragStartY = 0.0f;
    float dragStartGainDb = 0.0f;
    float dragStartFineCt = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumView)
};
