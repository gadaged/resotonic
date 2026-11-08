#include "SpectrumView.h"

#include "LookAndFeel.h"

#include <cmath>

namespace
{
    constexpr float pixelSmoothPrev = 0.55f;  // EMA weights: fast response, low smear
    constexpr float pixelSmoothNew  = 0.45f;

    constexpr float decadeFreqs[10] = { 20.0f, 50.0f, 100.0f, 200.0f, 500.0f,
                                        1000.0f, 2000.0f, 5000.0f, 10000.0f, 20000.0f };
    const char* const decadeLabels[10] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
}

//==============================================================================
SpectrumView::SpectrumView (tr::SpectrumFifo& fifo, tr::SnapshotPublisher& publisher)
    : fifoRef (fifo), publisherRef (publisher)
{
    juce::FloatVectorOperations::fill (fftBinDb, spectrumMinDb, fftSize / 2 + 1);
    juce::FloatVectorOperations::fill (pixelDb, spectrumMinDb, maxPlotWidth);

    setOpaque (true);
    setInterceptsMouseClicks (false, false);
}

SpectrumView::~SpectrumView()
{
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

    const int numCols = juce::jmax (2, (int) plotRect.getWidth());
    colTotalDb.assign ((size_t) numCols, 0.0f);
    for (auto& v : colRoleDb)
        v.assign ((size_t) numCols, 0.0f);

    bakeGridImage();
    lastCurveHash = 0;   // force curve rebuild
    curvesDirty = true;
}

// Grid lines, decade labels and the border are static per size: bake them into
// an image once here, paint() just blits it (no per-frame line/text work).
void SpectrumView::bakeGridImage()
{
    const auto bounds = getLocalBounds();
    if (bounds.isEmpty())
    {
        gridImage = {};
        return;
    }

    gridImage = juce::Image (juce::Image::ARGB, bounds.getWidth(), bounds.getHeight(), true);
    juce::Graphics g (gridImage);
    g.fillAll (juce::Colour (trgui::plotBg));
    g.setColour (juce::Colour (trgui::frame));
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
    g.setColour (juce::Colour (trgui::faint));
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

    publisherRef.read (snapshot);
    const auto hash = computeSnapshotHash();
    if (curvesDirty || hash != lastCurveHash)
    {
        lastCurveHash = hash;
        curvesDirty = false;
        rebuildCurves();
        changed = true;
    }

    if (processSpectrum())
        changed = true;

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

bool SpectrumView::processSpectrum()
{
    if (! fifoRef.read (fftData, fftSize))
        return false;  // not enough new audio yet — keep the previous frame

    juce::FloatVectorOperations::clear (fftData + fftSize, fftSize);  // FFT scratch area
    window.multiplyWithWindowingTable (fftData, (size_t) fftSize);
    fft.performRealOnlyForwardTransform (fftData, true);

    const double fs = snapshot.sampleRate > 0.0 ? snapshot.sampleRate : 44100.0;
    const float binHz = (float) (fs / (double) fftSize);
    const int lastBin = fftSize / 2;

    // Raw FFT-bin magnitudes in dB: every plot pixel reads these directly, so
    // the curve resolution is uniform across the log axis.
    for (int k = 1; k <= lastBin; ++k)
    {
        const float f = (float) k * binHz;
        if (f < minFreq || f > maxFreq)
        {
            fftBinDb[k] = spectrumMinDb;
            continue;
        }
        const float re = fftData[2 * k];
        const float im = fftData[2 * k + 1];
        fftBinDb[k] = juce::jlimit (spectrumMinDb, 0.0f,
            20.0f * std::log10 (juce::jmax (std::sqrt (re * re + im * im), 1.0e-12f)
                                * 2.0f / (float) fftSize) + spectrumNormDb);
    }

    // Map each pixel through the log-frequency axis onto the FFT bins: below
    // ~1 bin per pixel interpolate linearly in dB between the straddling bins,
    // above that keep the peak of the bins the pixel covers. One EMA per
    // pixel then smooths the trace in time.
    const int numPixels = juce::jlimit (2, (int) maxPlotWidth, (int) plotRect.getWidth());
    for (int px = 0; px < numPixels; ++px)
    {
        const float fb0 = freqForPixelFrac ((float) px / (float) numPixels) / binHz;
        const float fb1 = freqForPixelFrac ((float) (px + 1) / (float) numPixels) / binHz;
        const int b0 = (int) fb0;

        float db = spectrumMinDb;
        if (fb1 - fb0 < 1.0f)   // interpolate between the straddling bins
        {
            const int i0 = juce::jlimit (1, lastBin, b0);
            const int i1 = juce::jlimit (1, lastBin, b0 + 1);
            db = fftBinDb[i0] + (fftBinDb[i1] - fftBinDb[i0]) * (fb0 - (float) b0);
        }
        else                    // peak-hold over the bins covered by this pixel
        {
            for (int k = juce::jlimit (1, lastBin, b0);
                 k <= juce::jlimit (1, lastBin, (int) std::ceil (fb1)); ++k)
                db = juce::jmax (db, fftBinDb[k]);
        }

        pixelDb[px] = pixelDb[px] * pixelSmoothPrev + db * pixelSmoothNew;
    }

    const auto r = plotRect;
    const float dx = r.getWidth() / (float) (numPixels - 1);
    spectrumFillPath.clear();
    spectrumLinePath.clear();
    float prevY = yForSpectrumDb (pixelDb[0]);
    spectrumFillPath.startNewSubPath (r.getX(), prevY);
    spectrumLinePath.startNewSubPath (r.getX(), prevY);
    for (int px = 1; px < numPixels; ++px)
    {
        prevY = yForSpectrumDb (pixelDb[px]);
        const float x = r.getX() + dx * (float) px;   // 1 px steps
        spectrumFillPath.lineTo (x, prevY);
        spectrumLinePath.lineTo (x, prevY);
    }
    spectrumFillPath.lineTo (r.getRight(), prevY);
    spectrumFillPath.lineTo (r.getRight(), r.getBottom());
    spectrumFillPath.lineTo (r.getX(), r.getBottom());
    spectrumFillPath.closeSubPath();
    return true;
}

void SpectrumView::rebuildCurves()
{
    const double fs = snapshot.sampleRate > 0.0 ? snapshot.sampleRate : 44100.0;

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

    const int numCols = (int) colTotalDb.size();
    for (int col = 0; col < numCols; ++col)
    {
        const double f = (double) minFreq * std::pow (1000.0, ((double) col + 0.5) / (double) numCols);
        const double w = juce::MathConstants<double>::twoPi * f / fs;
        const double c  = std::cos (w);
        const double s  = std::sin (w);
        const double c2 = std::cos (2.0 * w);
        const double s2 = std::sin (2.0 * w);

        float totalDb = 0.0f;
        float roleDb[tr::kMaxNotes] = {};
        for (int i = 0; i < numCoeffs; ++i)
        {
            const auto& cf = coeffs[i];
            const double numR = (double) cf.b0 + (double) cf.b1 * c + (double) cf.b2 * c2;
            const double numI = (double) cf.b1 * s + (double) cf.b2 * s2;
            const double denR = 1.0 + (double) cf.a1 * c + (double) cf.a2 * c2;
            const double denI = (double) cf.a1 * s + (double) cf.a2 * s2;
            const double mag2 = (numR * numR + numI * numI) / (denR * denR + denI * denI + 1.0e-30);
            const float db = 10.0f * (float) std::log10 (juce::jmax (mag2, 1.0e-12));
            totalDb += db;
            if (cf.role >= 0 && cf.role < tr::kMaxNotes)
                roleDb[cf.role] += db;
        }
        colTotalDb[(size_t) col] = totalDb;
        for (int role = 0; role < tr::kMaxNotes; ++role)
            colRoleDb[role][(size_t) col] = roleDb[role];
    }

    // One sample per pixel, joined with single lineTo steps: the curves stay
    // smooth (no 2 px columns) while keeping the same RBJ math per pixel.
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

    for (int role = 0; role < tr::kMaxNotes; ++role)
        noteMarkerX[role] = roleActive[role] ? xForFreq (snapshot.noteFreqs[role]) : 0.0f;
}

//==============================================================================
void SpectrumView::paint (juce::Graphics& g)
{
    if (gridImage.isValid())
        g.drawImageAt (gridImage, 0, 0);   // baked grid + labels + border
    else
        g.fillAll (juce::Colour (trgui::plotBg));
    if (plotRect.isEmpty())
        return;

    g.setColour (juce::Colour (0x33e8a33d));
    g.fillPath (spectrumFillPath);
    g.setColour (juce::Colour (0x66e8a33d));
    g.strokePath (spectrumLinePath, juce::PathStrokeType (1.0f));

    for (int role = 0; role < tr::kMaxNotes; ++role)
    {
        if (! roleActive[role])
            continue;
        g.setColour (juce::Colour (tr::kRoleColours[role]).withAlpha (0.9f));
        g.strokePath (roleCurvePath[role], juce::PathStrokeType (1.0f));
        g.fillRect (noteMarkerX[role] - 0.5f, plotRect.getY(), 1.0f, 14.0f);
    }

    g.setColour (juce::Colour (trgui::accent));
    g.strokePath (totalCurvePath, juce::PathStrokeType (2.0f));
}
