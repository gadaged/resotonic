#include "SpectrumView.h"

#include "LookAndFeel.h"

#include <cmath>
#include <cstring>

namespace
{
    constexpr float pixelSmoothPrev = 0.55f;  // EMA weights: fast response, low smear
    constexpr float pixelSmoothNew  = 0.45f;

    constexpr float decadeFreqs[10] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f,
                                        1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const char* const decadeLabels[10] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };

    // Node-drag parameter IDs per role (root / 3rd / 5th / 7th)
    constexpr const char* nodeGainIds[tr::kMaxNotes]  = { tr::ids::gainRoot,  tr::ids::gainThird,  tr::ids::gainFifth,  tr::ids::gainSeventh };
    constexpr const char* nodeFineIds[tr::kMaxNotes]  = { tr::ids::fineRoot,  tr::ids::fineThird,  tr::ids::fineFifth,  tr::ids::fineSeventh };
    constexpr const char* nodeWidthIds[tr::kMaxNotes] = { tr::ids::widthRoot, tr::ids::widthThird, tr::ids::widthFifth, tr::ids::widthSeventh };
}

//==============================================================================
SpectrumView::SpectrumView (tr::SpectrumFifo& fifo, tr::SpectrumFifo& inputFifo,
                            tr::SnapshotPublisher& publisher,
                            juce::AudioProcessorValueTreeState& apvtsRef_,
                            const std::atomic<float>* targetParamPtr)
    : fifoRef (fifo), inputFifoRef (inputFifo), publisherRef (publisher),
      apvtsRef (apvtsRef_), targetParam (targetParamPtr)
{
    for (auto* chain : { &output, &inputGhost })
    {
        juce::FloatVectorOperations::fill (chain->binDb, spectrumMinDb, fftSize / 2 + 1);
        juce::FloatVectorOperations::fill (chain->pixelDb, spectrumMinDb, numPlotPoints);
    }

    for (int i = 0; i < tr::kMaxNotes; ++i)
    {
        gainParams[i]   = apvtsRef.getParameter (nodeGainIds[i]);
        fineParams[i]   = apvtsRef.getParameter (nodeFineIds[i]);
        widthParams[i]  = apvtsRef.getParameter (nodeWidthIds[i]);
    }
    residualAtomic = apvtsRef.getRawParameterValue (tr::ids::residual);   // v0.13 fill

    colTotalDb.assign ((size_t) numPlotPoints, 0.0f);
    for (auto& v : colRoleDb)
        v.assign ((size_t) numPlotPoints, 0.0f);

    setOpaque (true);
    setInterceptsMouseClicks (true, false);
    setTooltip ("coloured curves: resonance bands; grey trace: input; shaded area: removed by Residual");
}

SpectrumView::~SpectrumView()
{
    // A host can destroy the editor mid-drag (no mouseUp is delivered): close
    // any automation gesture still open, or the host's write latch stays on.
    if (dragNode >= 0)
    {
        if (gainParams[dragNode] != nullptr)
            gainParams[dragNode]->endChangeGesture();
        if (fineGestureActive && fineParams[dragNode] != nullptr)
            fineParams[dragNode]->endChangeGesture();
    }
    stopTimer();
}

void SpectrumView::visibilityChanged()
{
    if (isVisible())
        startTimerHz (30);
    else
        stopTimer();
}

void SpectrumView::resized()
{
    plotRect = getLocalBounds().toFloat().reduced (1.0f);

    bakeGridImage();
    lastCurveHash = 0;   // force curve rebuild
    curvesDirty = true;
}

void SpectrumView::themeChanged()
{
    bakeGridImage();
    repaint();
}

// Grid lines, decade labels and the border are static per size: bake them into
// an image once here, paint() just blits it (no per-frame line/text work).
void SpectrumView::bakeGridImage()
{
    const auto bounds = getLocalBounds();
    if (bounds.isEmpty() || gridBakeScale <= 0.0f)
    {
        gridImage = {};   // no device scale known before the first paint
        return;
    }

    // v0.20.1: baked at the resolution the component is DISPLAYED at. A 1x
    // raster is stretched by the context transform (HiDPI, Retina, canvas
    // zoom), which blurred the grid lines and the frequency labels while the
    // curves painted above them stayed crisp vectors.
    const int pw = juce::jmax (1, (int) std::ceil ((float) bounds.getWidth() * gridBakeScale));
    const int ph = juce::jmax (1, (int) std::ceil ((float) bounds.getHeight() * gridBakeScale));
    gridImage = juce::Image (juce::Image::ARGB, pw, ph, true);
    juce::Graphics g (gridImage);
    g.addTransform (juce::AffineTransform::scale ((float) pw / (float) bounds.getWidth(),
                                                  (float) ph / (float) bounds.getHeight()));
    const auto& pal = trgui::pal (*this);
    g.fillAll (juce::Colour (pal.plotBg));
    g.setColour (juce::Colour (pal.frame));
    g.drawRect (bounds, 1);

    float markX[10] = {};
    for (int i = 0; i < 10; ++i)
    {
        markX[i] = xForFreq (decadeFreqs[i]);
        g.fillRect (juce::Rectangle<float> (markX[i] - 0.5f, plotRect.getY(),
                                            1.0f, plotRect.getHeight()));
    }
    // Horizontal curve-scale lines (0 dB sits at curveZeroYFrac of the height).
    for (int d = 0; d <= (int) curveMaxDb; d += 10)
    {
        const float y = yForCurveDb ((float) d);
        if (y < plotRect.getY() + 0.5f || y > plotRect.getBottom() - 0.5f)
            continue;
        g.fillRect (juce::Rectangle<float> (plotRect.getX(), y - 0.5f,
                                            plotRect.getWidth(), 1.0f));
    }

    g.setFont (juce::Font (juce::FontOptions (10.0f)));
    g.setColour (juce::Colour (pal.faint));
    for (int i = 0; i < 10; ++i)
        g.drawText (decadeLabels[i],
                    juce::Rectangle<float> (markX[i] - 24.0f, plotRect.getBottom() - 14.0f,
                                            48.0f, 12.0f),
                    juce::Justification::centred);
}

// FNV-1a over the raw bit patterns of everything rebuildCurves() depends on
// (band layout incl. role, note marker freqs, sample rate). An unchanged
// snapshot hashes identically, so the curves are rebuilt only when bands move.
juce::uint32 SpectrumView::computeSnapshotHash() const noexcept
{
    juce::uint32 h = 2166136261u;
    auto mix = [&h] (const void* data, size_t numBytes)
    {
        const auto* bytes = static_cast<const unsigned char*> (data);
        for (size_t i = 0; i < numBytes; ++i)
        {
            h ^= bytes[i];
            h *= 16777619u;
        }
    };

    for (int i = 0; i < tr::kMaxBands; ++i)
    {
        const auto& b = snapshot.bands[i];
        mix (&b.freq,   sizeof (float));
        mix (&b.gainDb, sizeof (float));
        mix (&b.q,      sizeof (float));
        mix (&b.role,   sizeof (int));
        mix (&b.active, sizeof (bool));
    }
    for (int i = 0; i < tr::kMaxNotes; ++i)
        mix (&snapshot.noteFreqs[i], sizeof (float));
    mix (&snapshot.sampleRate, sizeof (double));
    return h;
}

void SpectrumView::timerCallback()
{
    if (plotRect.isEmpty())
        return;

    bool changed = false;

    // v0.13: the RESID fill tracks the knob live
    const float r = residualAtomic != nullptr
        ? juce::jlimit (0.0f, 100.0f, residualAtomic->load (std::memory_order_relaxed)) / 100.0f
        : 1.0f;
    if (std::abs (r - lastResidualLin) > 0.002f)
    {
        lastResidualLin = r;
        curvesDirty = true;
    }

    tr::Snapshot next;
    if (publisherRef.read (next)) snapshot = next;
    const auto hash = computeSnapshotHash();
    if (curvesDirty || hash != lastCurveHash)
    {
        lastCurveHash = hash;
        curvesDirty = false;
        rebuildCurves();
        changed = true;
    }

    if (processFifo (fifoRef, output))
    {
        buildSpectrumPaths (output, spectrumLinePath, &spectrumFillPath);
        changed = true;
    }
    if (processFifo (inputFifoRef, inputGhost))
    {
        buildSpectrumPaths (inputGhost, ghostLinePath, nullptr);
        changed = true;
    }

    if (changed)
        repaint();   // nothing moved -> keep the previous frame, skip the paint
}

//==============================================================================
float SpectrumView::xForFreq (float f) const noexcept
{
    const float t = std::log (juce::jlimit (minFreq, maxFreq, f) / minFreq)
                  / std::log (maxFreq / minFreq);
    return plotRect.getX() + plotRect.getWidth() * t;
}

float SpectrumView::freqForPixelFrac (float frac) const noexcept
{
    return minFreq * std::pow (maxFreq / minFreq, juce::jlimit (0.0f, 1.0f, frac));
}

float SpectrumView::yForSpectrumDb (float db) const noexcept
{
    return plotRect.getY() + plotRect.getHeight() * (juce::jlimit (spectrumMinDb, 0.0f, db) / spectrumMinDb);
}

float SpectrumView::curveZeroY() const noexcept
{
    return plotRect.getY() + curveZeroYFrac * plotRect.getHeight();
}

float SpectrumView::yForCurveDb (float db) const noexcept
{
    return curveZeroY() - juce::jlimit (-curveMaxDb, curveMaxDb, db)
                        * (curveZeroY() - plotRect.getY()) / curveMaxDb;
}

// pixel->bin mapping: each plot point covers [f0, f1) on the log axis; the
// table caches the fractional FFT-bin edges so the per-frame loop only does
// the interpolation / peak-hold math (no pow() per point per frame).
void SpectrumView::rebuildPointTable (float binHz)
{
    lastBinHz = binHz;
    for (int i = 0; i < numPlotPoints; ++i)
    {
        const float fb0 = freqForPixelFrac ((float) i / (float) numPlotPoints) / binHz;
        const float fb1 = freqForPixelFrac ((float) (i + 1) / (float) numPlotPoints) / binHz;
        pointBin0[i] = fb0;
        pointBinSpan[i] = fb1 - fb0;
    }
}

// Sliding-window FFT: drain the fifo in fifoChunk-sample chunks (up to a full
// window per tick), append them to the rolling window and re-run the FFT once
// any chunk landed. Waiting for a whole fftSize of new audio capped the
// refresh at ~12 fps at 48 kHz; with 512-sample chunks a single chunk per tick
// already refreshes the frame and consecutive windows overlap, so the trace
// moves at the full timer rate regardless of the host buffer size.
bool SpectrumView::processFifo (tr::SpectrumFifo& fifo, FftChain& chain)
{
    // At 192 kHz a 30 Hz GUI tick receives about 6400 samples. Drain up to
    // one FIFO capacity per tick, retaining only the latest FFT window.
    int remaining = tr::SpectrumFifo::capacity / fifoChunk;
    bool received = false;
    while (remaining > 0)
    {
        int numChunks = 0;
        while (numChunks < fftSize / fifoChunk && remaining > 0
               && fifo.read (staging + numChunks * fifoChunk, fifoChunk))
        {
            ++numChunks;
            --remaining;
        }
        if (numChunks == 0) break;
        received = true;
        const int numNew = numChunks * fifoChunk;
        std::memmove (chain.window, chain.window + numNew, (size_t) (fftSize - numNew) * sizeof (float));
        std::memcpy (chain.window + fftSize - numNew, staging, (size_t) numNew * sizeof (float));
        if (numChunks < fftSize / fifoChunk) break;
    }
    if (! received) return false;

    std::memcpy (chain.fftData, chain.window, (size_t) fftSize * sizeof (float));
    juce::FloatVectorOperations::clear (chain.fftData + fftSize, fftSize);  // FFT scratch area
    window.multiplyWithWindowingTable (chain.fftData, (size_t) fftSize);
    fft.performRealOnlyForwardTransform (chain.fftData, true);

    const double fs = snapshot.sampleRate > 0.0 ? snapshot.sampleRate : 44100.0;
    const float binHz = (float) (fs / (double) fftSize);
    if (binHz != lastBinHz)
        rebuildPointTable (binHz);
    const int lastBin = fftSize / 2;

    // Raw FFT-bin magnitudes in dB: every plot point reads these directly, so
    // the curve resolution is uniform across the log axis.
    for (int k = 1; k <= lastBin; ++k)
    {
        const float f = (float) k * binHz;
        if (f < minFreq || f > maxFreq)
        {
            chain.binDb[k] = spectrumMinDb;
            continue;
        }
        const float re = chain.fftData[2 * k];
        const float im = chain.fftData[2 * k + 1];
        chain.binDb[k] = juce::jlimit (spectrumMinDb, 0.0f,
            20.0f * std::log10 (juce::jmax (std::sqrt (re * re + im * im), 1.0e-12f)
                                * 2.0f / (float) fftSize) + spectrumNormDb);
    }

    // Map each point through the cached log-frequency table onto the FFT bins:
    // below ~1 bin per point interpolate linearly in dB between the straddling
    // bins, above that keep the peak of the bins covered. One EMA per point
    // then smooths the trace in time.
    float maxDb = spectrumMinDb;
    for (int i = 0; i < numPlotPoints; ++i)
    {
        const float fb0 = pointBin0[i];
        float db = spectrumMinDb;
        if (pointBinSpan[i] < 1.0f)   // interpolate between the straddling bins
        {
            const int i0 = juce::jlimit (1, lastBin, (int) fb0);
            const int i1 = juce::jlimit (1, lastBin, i0 + 1);
            db = chain.binDb[i0] + (chain.binDb[i1] - chain.binDb[i0]) * (fb0 - (float) i0);
        }
        else                          // peak-hold over the bins covered by this point
        {
            const int kEnd = juce::jlimit (1, lastBin, (int) std::ceil (fb0 + pointBinSpan[i]));
            for (int k = juce::jlimit (1, lastBin, (int) fb0); k <= kEnd; ++k)
                db = juce::jmax (db, chain.binDb[k]);
        }

        chain.pixelDb[i] = chain.pixelDb[i] * pixelSmoothPrev + db * pixelSmoothNew;
        maxDb = juce::jmax (maxDb, chain.pixelDb[i]);
    }

    chain.silent = maxDb < silenceGateDb;
    return true;
}

// One sample per point, joined with single lineTo steps (2 px at the fixed
// layout size): the curves stay smooth while the per-frame path cost drops by
// half vs per-pixel sampling. The fill path is only built for the main
// spectrum and only above the silence gate.
void SpectrumView::buildSpectrumPaths (const FftChain& chain, juce::Path& linePath,
                                       juce::Path* fillPath)
{
    linePath.clear();
    if (fillPath != nullptr)
        fillPath->clear();
    if (plotRect.isEmpty())
        return;

    const auto r = plotRect;
    const float dx = r.getWidth() / (float) (numPlotPoints - 1);
    const bool buildFill = fillPath != nullptr && ! chain.silent;

    float y = yForSpectrumDb (chain.pixelDb[0]);
    linePath.startNewSubPath (r.getX(), y);
    if (buildFill)
        fillPath->startNewSubPath (r.getX(), y);

    for (int i = 1; i < numPlotPoints; ++i)
    {
        y = yForSpectrumDb (chain.pixelDb[i]);
        const float x = r.getX() + dx * (float) i;
        linePath.lineTo (x, y);
        if (buildFill)
            fillPath->lineTo (x, y);
    }

    if (buildFill)
    {
        fillPath->lineTo (r.getRight(), y);
        fillPath->lineTo (r.getRight(), r.getBottom());
        fillPath->lineTo (r.getX(), r.getBottom());
        fillPath->closeSubPath();
    }
}

// cos/sin per plot point, cached: rebuildCurves only re-evaluates the band
// sums when the snapshot changes, the trig table only on fs changes.
void SpectrumView::rebuildTrigCache (double fs)
{
    trigCache.assign ((size_t) (4 * numPlotPoints), 0.0);
    trigFs = fs;
    for (int col = 0; col < numPlotPoints; ++col)
    {
        const double f = (double) minFreq * std::pow (1000.0, ((double) col + 0.5) / (double) numPlotPoints);
        const double w = juce::MathConstants<double>::twoPi * f / fs;
        trigCache[(size_t) (4 * col)]     = std::cos (w);
        trigCache[(size_t) (4 * col + 1)] = std::sin (w);
        trigCache[(size_t) (4 * col + 2)] = std::cos (2.0 * w);
        trigCache[(size_t) (4 * col + 3)] = std::sin (2.0 * w);
    }
}

void SpectrumView::rebuildCurves()
{
    const double fs = snapshot.sampleRate > 0.0 ? snapshot.sampleRate : 44100.0;
    if (trigFs != fs || (int) trigCache.size() != 4 * numPlotPoints)
        rebuildTrigCache (fs);

    struct BandCoeffs { float b0, b1, b2, a1, a2; int role; };
    BandCoeffs coeffs[tr::kMaxBands];
    int numCoeffs = 0;
    for (int role = 0; role < tr::kMaxNotes; ++role)
        roleActive[role] = false;

    for (const auto& band : snapshot.bands)
    {
        if (! band.active || band.freq <= 0.0f)
            continue;
        // RBJ peaking coefficients, normalised by a0 = 1 + alpha/A
        const float A = std::pow (10.0f, band.gainDb * 0.025f);
        const double w0 = juce::MathConstants<double>::twoPi
                        * juce::jlimit (10.0, fs * 0.475, (double) band.freq) / fs;
        const float cw = (float) std::cos (w0);
        const float alpha = (float) std::sin (w0) / (2.0f * juce::jmax (band.q, 0.05f));
        const float invA0 = 1.0f / (1.0f + alpha / A);
        const float b1 = -2.0f * cw * invA0;
        coeffs[numCoeffs++] = { (1.0f + alpha * A) * invA0, b1, (1.0f - alpha * A) * invA0,
                                b1, (1.0f - alpha / A) * invA0, band.role };
        if (band.role >= 0 && band.role < tr::kMaxNotes)
            roleActive[band.role] = true;
    }

    float effectiveDb[numPlotPoints] {};
    for (int col = 0; col < numPlotPoints; ++col)
    {
        const double c  = trigCache[(size_t) (4 * col)];
        const double s  = trigCache[(size_t) (4 * col + 1)];
        const double c2 = trigCache[(size_t) (4 * col + 2)];
        const double s2 = trigCache[(size_t) (4 * col + 3)];

        double chainR = 1.0, chainI = 0.0;
        float totalDb = 0.0f;
        float roleDb[tr::kMaxNotes] = {};
        for (int i = 0; i < numCoeffs; ++i)
        {
            const auto& cf = coeffs[i];
            const double numR = (double) cf.b0 + (double) cf.b1 * c + (double) cf.b2 * c2;
            const double numI = (double) cf.b1 * s + (double) cf.b2 * s2;
            const double denR = 1.0 + (double) cf.a1 * c + (double) cf.a2 * c2;
            const double denI = (double) cf.a1 * s + (double) cf.a2 * s2;
            const double den = denR * denR + denI * denI + 1.0e-30;
            const double mag2 = (numR * numR + numI * numI) / den;
            if (lastResidualLin < 0.999f)
            {
                const double re = (numR * denR + numI * denI) / den;
                const double im = (numI * denR - numR * denI) / den;
                const double nextR = chainR * re - chainI * im;
                chainI = chainR * im + chainI * re;
                chainR = nextR;
            }
            const float db = 10.0f * (float) std::log10 (juce::jmax (mag2, 1.0e-12));
            totalDb += db;
            if (cf.role >= 0 && cf.role < tr::kMaxNotes)
                roleDb[cf.role] += db;
        }
        colTotalDb[(size_t) col] = totalDb;
        if (lastResidualLin < 0.999f)
        {
            const double re = chainR + lastResidualLin - 1.0;
            effectiveDb[col] = juce::jlimit (-60.0f, curveMaxDb,
                (float) (10.0 * std::log10 (juce::jmax (re * re + chainI * chainI, 1.0e-6))));
        }
        for (int role = 0; role < tr::kMaxNotes; ++role)
            colRoleDb[role][(size_t) col] = roleDb[role];
    }

    auto buildSmooth = [this] (juce::Path& path, const std::vector<float>& vals)
    {
        path.clear();
        if (vals.size() < 2)
            return;
        const float dx = plotRect.getWidth() / (float) (vals.size() - 1);
        path.startNewSubPath (plotRect.getX(), yForCurveDb (vals.front()));
        for (int i = 1; i < (int) vals.size(); ++i)
            path.lineTo (plotRect.getX() + dx * (float) i, yForCurveDb (vals[(size_t) i]));
    };

    buildSmooth (totalCurvePath, colTotalDb);
    for (int role = 0; role < tr::kMaxNotes; ++role)
        buildSmooth (roleCurvePath[role], colRoleDb[role]);

    // v0.13: the RESID duck fill - between the chain response and the response
    // after the duck. out = chain + (r - 1) * in, so every frequency lands on
    // exactly h + r - 1 in linear terms. At r = 1 the curves coincide.
    residualLin = lastResidualLin;
    residualFillPath.clear();
    residualEdgePath.clear();
    if (residualLin < 0.999f)
    {
        const float dx = plotRect.getWidth() / (float) (numPlotPoints - 1);
        residualEdgePath.startNewSubPath (plotRect.getX(), yForCurveDb (effectiveDb[0]));
        for (int i = 1; i < numPlotPoints; ++i)
            residualEdgePath.lineTo (plotRect.getX() + dx * (float) i,
                                     yForCurveDb (effectiveDb[i]));
        residualFillPath = residualEdgePath;
        for (int i = numPlotPoints - 1; i >= 0; --i)
            residualFillPath.lineTo (plotRect.getX() + dx * (float) i,
                                     yForCurveDb (colTotalDb[(size_t) i]));
        residualFillPath.closeSubPath();
    }

    // Node positions: fundamental frequency + the curve height there, so the
    // hover circles ride the response curve.
    for (int role = 0; role < tr::kMaxNotes; ++role)
    {
        nodeX[role] = roleActive[role] ? xForFreq (snapshot.noteFreqs[role]) : 0.0f;
        nodeY[role] = roleActive[role] ? yForCurveDb (dbAtX (nodeX[role])) : 0.0f;
    }
}

//==============================================================================
// Note nodes: visible while the mouse is over the plot and only in the Chord
// target. Ghost circles sit at the slot fundamentals; hover/drag highlights
// one at full role colour and 1.3x size.
bool SpectrumView::nodesAllowed() const noexcept
{
    return targetParam == nullptr
        || juce::roundToInt (targetParam->load (std::memory_order_relaxed)) == 0;
}

float SpectrumView::dbAtX (float x) const noexcept
{
    if (colTotalDb.empty() || plotRect.getWidth() <= 0.0f)
        return 0.0f;
    const float t = juce::jlimit (0.0f, 1.0f, (x - plotRect.getX()) / plotRect.getWidth());
    const float idx = t * (float) (colTotalDb.size() - 1);
    const int i0 = (int) idx;
    const int i1 = juce::jmin ((int) colTotalDb.size() - 1, i0 + 1);
    return colTotalDb[(size_t) i0]
         + (colTotalDb[(size_t) i1] - colTotalDb[(size_t) i0]) * (idx - (float) i0);
}

int SpectrumView::nodeAt (juce::Point<float> pos) const noexcept
{
    const float r2 = nodeHitRadius * nodeHitRadius;
    for (int i = 0; i < tr::kMaxNotes; ++i)
    {
        if (! roleActive[i] || snapshot.noteFreqs[i] <= 0.0f)
            continue;
        const float dx = pos.x - nodeX[i];
        const float dy = pos.y - nodeY[i];
        if (dx * dx + dy * dy <= r2)
            return i;
    }
    return -1;
}

void SpectrumView::setHoveredNode (int index)
{
    if (index != hoveredNode)
    {
        hoveredNode = index;
        repaint();
    }
}

void SpectrumView::mouseEnter (const juce::MouseEvent& e)
{
    mouseOver = true;
    setHoveredNode (nodesAllowed() ? nodeAt (e.position) : -1);
    repaint();
}

void SpectrumView::mouseMove (const juce::MouseEvent& e)
{
    if (dragNode >= 0)
        return;
    const int hovered = nodesAllowed() ? nodeAt (e.position) : -1;
    setHoveredNode (hovered);
    // context-aware tooltip: over a node = the editing gestures, anywhere else
    // = what the plot actually shows (the old single tooltip described all of
    // it at once, which was wrong for both audiences)
    if (hovered >= 0)
        setTooltip ("drag: gain | Shift+drag: fine detune | wheel: width");
    else
        setTooltip ("coloured curves: resonance bands; grey trace: input; shaded area: removed by Residual");
}

void SpectrumView::mouseExit (const juce::MouseEvent&)
{
    mouseOver = false;
    setHoveredNode (-1);
    repaint();
}

float SpectrumView::paramValue (juce::RangedAudioParameter* p) const
{
    return p == nullptr ? 0.0f : p->convertFrom0to1 (p->getValue());
}

float SpectrumView::clampParam (juce::RangedAudioParameter* p, float v) const
{
    if (p == nullptr)
        return v;
    const auto& range = p->getNormalisableRange();
    return juce::jlimit (range.start, range.end, v);
}

void SpectrumView::setParamValue (juce::RangedAudioParameter* p, float v)
{
    if (p != nullptr)
        p->setValueNotifyingHost (p->convertTo0to1 (v));
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    if (! nodesAllowed())
        return;
    const int n = nodeAt (e.position);
    if (n < 0)
        return;

    // Right-click: host parameter context menu for the node's gain, never a
    // drag or an automation gesture (mirrors the knob behaviour).
    if (e.mods.isRightButtonDown())
    {
        showHostMenu (n, e);
        return;
    }
    if (! e.mods.isLeftButtonDown())
        return;

    dragNode = n;
    dragStartX = e.position.x;
    dragStartY = e.position.y;
    dragStartGainDb = paramValue (gainParams[n]);
    dragStartFineCt = paramValue (fineParams[n]);
    fineGestureActive = false;
    if (gainParams[n] != nullptr)
        gainParams[n]->beginChangeGesture();
    repaint();
}

void SpectrumView::showHostMenu (int node, const juce::MouseEvent& e)
{
    if (gainParams[node] == nullptr)
        return;
    if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
        if (auto* host = editor->getHostContext())
            if (auto menu = host->getContextMenuForParameter (gainParams[node]))
                menu->showNativeMenu (e.getEventRelativeTo (editor).getPosition());
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragNode < 0 || ! e.mods.isLeftButtonDown())
        return;
    // Vertical: gain in dB, 1:1 with the curve scale. Horizontal: fine detune,
    // only while Shift is held - a plain horizontal move must never detune.
    const float dbPerPx = curveMaxDb / juce::jmax (1.0f, curveZeroY() - plotRect.getY());
    const float gainDb = clampParam (gainParams[dragNode],
                                     dragStartGainDb + (dragStartY - e.position.y) * dbPerPx);
    setParamValue (gainParams[dragNode], gainDb);

    const bool shiftDown = e.mods.isShiftDown();
    if (shiftDown && ! fineShiftDown)
    {
        // (Re-)anchor on every Shift press: releasing Shift, moving sideways
        // and pressing it again must not jump from the stale anchor.
        if (! fineGestureActive)
        {
            fineGestureActive = true;
            if (fineParams[dragNode] != nullptr)
                fineParams[dragNode]->beginChangeGesture();
        }
        dragStartX = e.position.x;
        dragStartFineCt = paramValue (fineParams[dragNode]);
    }
    fineShiftDown = shiftDown;

    if (shiftDown)
    {
        const float fineCt = clampParam (fineParams[dragNode],
                                         dragStartFineCt + (e.position.x - dragStartX) * fineCentsPerPx);
        setParamValue (fineParams[dragNode], fineCt);
    }
}

void SpectrumView::mouseUp (const juce::MouseEvent&)
{
    if (dragNode < 0)
        return;
    if (gainParams[dragNode] != nullptr)
        gainParams[dragNode]->endChangeGesture();
    if (fineGestureActive)
    {
        if (fineParams[dragNode] != nullptr)
            fineParams[dragNode]->endChangeGesture();
        fineGestureActive = false;
    }
    fineShiftDown = false;
    dragNode = -1;
    repaint();
}

void SpectrumView::mouseWheelMove (const juce::MouseEvent& e,
                                   const juce::MouseWheelDetails& wheel)
{
    if (! nodesAllowed())
        return;
    const int n = dragNode >= 0 ? dragNode : nodeAt (e.position);
    if (n < 0 || widthParams[n] == nullptr)
        return;

    // Wheel over a node = spread (width multiplier), multiplicative steps.
    auto* p = widthParams[n];
    const auto& range = p->getNormalisableRange();
    const float current = p->convertFrom0to1 (p->getValue());
    const float factor = std::pow (1.2f, juce::jlimit (-1.0f, 1.0f, wheel.deltaY * 2.0f));
    p->setValueNotifyingHost (p->convertTo0to1 (
        juce::jlimit (range.start, range.end, current * factor)));
}

//==============================================================================
void SpectrumView::paint (juce::Graphics& g)
{
    const auto& pal = trgui::pal (*this);

    // v0.20.1: the grid raster must match the device scale of THIS context
    // (DPI change, window moved to another monitor, canvas zoom). Rounded UP
    // in quarter steps: never below the device resolution, and a resize drag
    // rebakes at most a few times instead of on every frame.
    const float deviceScale = juce::jlimit (0.25f, 4.0f,
                                            g.getInternalContext().getPhysicalPixelScaleFactor());
    const float wantScale = juce::jmax (1.0f, std::ceil (deviceScale * 4.0f) * 0.25f);
    if (wantScale != gridBakeScale)
    {
        gridBakeScale = wantScale;
        bakeGridImage();
    }

    if (gridImage.isValid())
        g.drawImage (gridImage, getLocalBounds().toFloat());   // baked grid + labels + border
    else
        g.fillAll (juce::Colour (pal.plotBg));
    if (plotRect.isEmpty())
        return;

    // Raw input ghost trace, behind everything (subtle grey).
    g.setColour (juce::Colour (pal.muted).withAlpha (0.25f));
    g.strokePath (ghostLinePath, juce::PathStrokeType (1.0f));

    // v0.13: the region the RESID duck removes (visible only while the knob
    // is below 100 %) - sits under the spectrum, over the ghost.
    if (residualLin < 0.999f)
    {
        g.setColour (juce::Colour (pal.muted).withAlpha (0.22f));
        g.fillPath (residualFillPath);
        g.setColour (juce::Colour (pal.muted).withAlpha (0.50f));
        g.strokePath (residualEdgePath, juce::PathStrokeType (1.0f));
    }

    g.setColour (juce::Colour (pal.accent).withAlpha (0.20f));
    g.fillPath (spectrumFillPath);
    g.setColour (juce::Colour (pal.accent).withAlpha (0.40f));
    g.strokePath (spectrumLinePath, juce::PathStrokeType (1.0f));

    for (int role = 0; role < tr::kMaxNotes; ++role)
    {
        if (! roleActive[role])
            continue;
        g.setColour (juce::Colour (tr::kRoleColours[role]).withAlpha (0.9f));
        g.strokePath (roleCurvePath[role], juce::PathStrokeType (1.0f));
        g.fillRect (nodeX[role] - 0.5f, plotRect.getY(), 1.0f, 14.0f);
    }

    g.setColour (juce::Colour (pal.accent));
    g.strokePath (totalCurvePath, juce::PathStrokeType (2.0f));

    // Hover note nodes (Chord target only): ghost circles on the slot
    // fundamentals, the hovered/dragged one lit at full role colour, 1.3x.
    if (mouseOver || dragNode >= 0)
    {
        for (int role = 0; role < tr::kMaxNotes; ++role)
        {
            if (! roleActive[role] || snapshot.noteFreqs[role] <= 0.0f)
                continue;
            const bool hot = role == hoveredNode || role == dragNode;
            const float rad = nodeRadius * (hot ? 1.3f : 1.0f);
            const auto col = juce::Colour (tr::kRoleColours[role]);
            g.setColour (col.withAlpha (hot ? 1.0f : 0.35f));
            g.fillEllipse (nodeX[role] - rad, nodeY[role] - rad, rad * 2.0f, rad * 2.0f);
            g.setColour (col.withAlpha (hot ? 0.9f : 0.5f));
            g.drawEllipse (nodeX[role] - rad - 1.0f, nodeY[role] - rad - 1.0f,
                           rad * 2.0f + 2.0f, rad * 2.0f + 2.0f, 1.0f);
        }
    }
}
