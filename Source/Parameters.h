#pragma once

#include <algorithm>
#include <atomic>
#include <cstring>

#include <juce_audio_processors/juce_audio_processors.h>

//==============================================================================
// Shared contract between the audio engine and the GUI.
// All cross-thread structures here are lock-free (atomics / triple buffer / fifo).
namespace tr
{

constexpr int   kMaxNotes         = 4;   // chord slots: root / 3rd / 5th / 7th
constexpr int   kMaxSlots         = 12;  // resonator slots: 4 (chord), 7 (scale), 12 (chromatic)
constexpr int   kMaxHarmonics     = 10;
constexpr int   kMaxBands         = kMaxSlots * kMaxHarmonics;  // only active pairs are processed
constexpr float kGateEpsDb        = 0.1f;    // bands within this of 0 dB are bypassed
constexpr float kNyquistGate      = 0.45f;   // band target freq must stay below this fraction of fs
constexpr float kFreqClamp        = 0.475f;  // hard clamp fraction of fs inside Biquad
constexpr int   kCoeffUpdateBlock = 128;     // max samples between coefficient refreshes
constexpr float kSmoothingTauSec  = 0.02f;   // smoothing time constant, seconds
constexpr int   kNumScales        = 15;
constexpr int   kNumChords        = 13;      // indices 0/1 (Minor/Major) must not move: v0.1 state compat
constexpr float kSquashFadeDb     = 12.0f;   // wet path fades in over the first N dB of squash depth

inline constexpr const char* kNoteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
inline constexpr const char* kNoteNamesFlat[12] = { "C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B" };

// v0.18: accidental spelling preference follows the key - minor-ish scales lean
// on their relative major's accidentals (C minor -> Eb major -> flats: Eb, not D#)
inline bool isMinorishScale (int scaleIdx) noexcept
{
    switch (scaleIdx)
    {
        case 1: case 2: case 3: case 4: case 5:      // natural/harmonic/melodic minor, dorian, phrygian
        case 8: case 11: case 12:                    // locrian, minor pentatonic, blues
            return true;
        default:                                     // major, lydian, mixolydian, harmonic major, maj pent, whole tone, dim
            return false;
    }
}

inline bool keyPrefersFlatsForChord (int rootPc, bool minorQuality) noexcept
{
    const int tonic = ((rootPc % 12) + 12) % 12;
    // The accidental system must keep every chord tone within a single #/b:
    // minor chords lean on their relative major's key signature (C minor ->
    // Eb major -> flats; C# minor -> E major -> sharps); major chords go flat
    // only where the sharp spelling would need double sharps (D#/G#/A# major
    // are played as Eb/Ab/Bb major), while C#/F# major spell fine in sharps.
    if (minorQuality)
    {
        const int relMaj = (tonic + 3) % 12;
        return relMaj == 3 || relMaj == 5 || relMaj == 8 || relMaj == 10;
    }
    return tonic == 3 || tonic == 8 || tonic == 10;
}

//==============================================================================
// v0.19: interval-letter spelling. A chord tone's NAME = the root's letter
// advanced by the interval (third = 2 letters up, fifth = 4, seventh = 6,
// ninth = 8), with an accidental adjusted so the pitch class matches. This is
    // the classical spelling: C# major -> C# E# G# (not "C# F G#"); minor
    // chords spell through their relative major's signature, so Eb minor ->
    // D# F# A# and Db minor -> C Eb G (single accidentals everywhere). Double
    // accidentals fall back to the chromatic name in the chosen system (they
    // need glyphs the pixel font does not have).
inline juce::String spellNote (int rootPc, bool flats, int letterSteps, int targetPc)
{
    static constexpr int kRootLetterSharp[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    static constexpr int kRootLetterFlat[12]  = { 0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6 };
    static constexpr const char* kLetters[7]  = { "C", "D", "E", "F", "G", "A", "B" };
    static constexpr int kLetterPc[7]         = { 0, 2, 4, 5, 7, 9, 11 };

    const int rootLetter = (flats ? kRootLetterFlat : kRootLetterSharp)[((rootPc % 12) + 12) % 12];
    const int letterIdx  = (rootLetter + letterSteps) % 7;
    const int natural    = kLetterPc[letterIdx];
    int acc = ((targetPc - natural) % 12 + 12) % 12;
    if (acc > 6)
        acc -= 12;                     // wrap into [-5..6]

    if (acc == 0)
        return kLetters[letterIdx];
    if (acc == 1)
        return juce::String (kLetters[letterIdx]) + "#";
    if (acc == -1)
        return juce::String (kLetters[letterIdx]) + "b";
    // double/triple accidentals: the chromatic name in this system is the
    // best the 5x7 pixel font can render (dim7 sevenths land here)
    return flats ? kNoteNamesFlat[((targetPc % 12) + 12) % 12]
                 : kNoteNames[((targetPc % 12) + 12) % 12];
}

// v0.19: semitone interval -> diatonic letter steps above the root letter
// (0 = the root itself, 2 = a third, 4 = a fifth, 6 = a seventh, 8 = a ninth)
inline constexpr int kSemiToSteps[16] = { 0, 0, 1, 2, 2, 3, 4, 4, 4, 6, 6, 6, 7, 7, 8, 8 };

// Resonator role colours (root / third / fifth) used by the GUI curves and labels
inline constexpr juce::uint32 kRoleColours[kMaxNotes] = { 0xffe8a33d, 0xff5aa9e6, 0xff7bc47f, 0xffb678e0 };

//==============================================================================
// Scales: pitch classes relative to the key root
struct ScaleDef
{
    const char* name;
    int numDegrees;
    const int* degrees;
};

inline constexpr int kMajorDegrees[]    = { 0, 2, 4, 5, 7, 9, 11 };
inline constexpr int kNatMinorDegrees[] = { 0, 2, 3, 5, 7, 8, 10 };
inline constexpr int kHarMinorDegrees[] = { 0, 2, 3, 5, 7, 8, 11 };
inline constexpr int kMelMinorDegrees[] = { 0, 2, 3, 5, 7, 9, 11 };
inline constexpr int kDorianDegrees[]   = { 0, 2, 3, 5, 7, 9, 10 };
inline constexpr int kPhrygianDegrees[] = { 0, 1, 3, 5, 7, 8, 10 };
inline constexpr int kLydianDegrees[]   = { 0, 2, 4, 6, 7, 9, 11 };
inline constexpr int kMixoDegrees[]     = { 0, 2, 4, 5, 7, 9, 10 };
inline constexpr int kLocrianDegrees[]  = { 0, 1, 3, 5, 6, 8, 10 };
inline constexpr int kHarMajorDegrees[] = { 0, 2, 4, 5, 7, 8, 11 };
inline constexpr int kMajPentDegrees[]  = { 0, 2, 4, 7, 9 };
inline constexpr int kMinPentDegrees[]  = { 0, 3, 5, 7, 10 };
inline constexpr int kBluesDegrees[]    = { 0, 3, 5, 6, 7, 10 };
inline constexpr int kWholeToneDegrees[] = { 0, 2, 4, 6, 8, 10 };
inline constexpr int kDimDegrees[]      = { 0, 1, 3, 4, 6, 7, 9, 10 };

inline constexpr ScaleDef kScales[kNumScales] =
{
    { "Major",          7, kMajorDegrees },
    { "Natural Minor",  7, kNatMinorDegrees },
    { "Harmonic Minor", 7, kHarMinorDegrees },
    { "Melodic Minor",  7, kMelMinorDegrees },
    { "Dorian",         7, kDorianDegrees },
    { "Phrygian",       7, kPhrygianDegrees },
    { "Lydian",         7, kLydianDegrees },
    { "Mixolydian",     7, kMixoDegrees },
    { "Locrian",        7, kLocrianDegrees },
    { "Harmonic Major", 7, kHarMajorDegrees },
    { "Major Pentatonic",  5, kMajPentDegrees },
    { "Minor Pentatonic",  5, kMinPentDegrees },
    { "Blues",             6, kBluesDegrees },
    { "Whole Tone",        6, kWholeToneDegrees },
    { "Diminished (h/w)",  8, kDimDegrees },
};

// Chords: semitone offsets for the 4 resonator slots (root / 3rd / 5th / 7th).
// -1 marks an unused slot (triads have no 7th slot). 7th chords use all 4.
// add9 variants put the NINTH in the fourth slot (root + 14 semitones) - fine
// detune (+/-50 ct) can never reach it. The last entry ("Scale", the trailing
// index) is diatonic: built from scale degrees at runtime and NOT selectable
// from the UI.
struct ChordDef
{
    const char* name;
    bool is7th;      // uses the fourth slot (GUI labels it "7TH")
    bool diatonic;   // built from the selected scale, semitones[] ignored
    int numNotes;    // 3 for triads, 4 for sevenths/add9s
    int semitones[4];
};

inline constexpr ChordDef kChords[kNumChords] =
{
    { "Minor", false, false, 3, { 0, 3, 7, -1 } },
    { "Major", false, false, 3, { 0, 4, 7, -1 } },
    { "Dim",   false, false, 3, { 0, 3, 6, -1 } },
    { "Aug",   false, false, 3, { 0, 4, 8, -1 } },
    { "Sus2",  false, false, 3, { 0, 2, 7, -1 } },
    { "Sus4",  false, false, 3, { 0, 5, 7, -1 } },
    { "7",     true,  false, 4, { 0, 4, 7, 10 } },
    { "m7",    true,  false, 4, { 0, 3, 7, 10 } },
    { "maj7",  true,  false, 4, { 0, 4, 7, 11 } },
    { "Dim7",  true,  false, 4, { 0, 3, 6, 9 } },
    { "add9",  true,  false, 4, { 0, 4, 7, 14 } },
    { "m add9", true, false, 4, { 0, 3, 7, 14 } },
    { "Scale", false, true,  3, { 0, 3, 7, -1 } },
};

//==============================================================================
// Parameter IDs (existing v0.1 IDs are never renamed)
namespace ids
{
    constexpr const char* root       = "root";
    constexpr const char* octave     = "octave";
    constexpr const char* scale      = "scale";
    constexpr const char* chord      = "chord";
    constexpr const char* follow     = "follow";

    constexpr const char* gainRoot    = "gainRoot";
    constexpr const char* gainThird   = "gainThird";
    constexpr const char* gainFifth   = "gainFifth";
    constexpr const char* gainSeventh = "gainSeventh";
    constexpr const char* fineRoot    = "fineRoot";
    constexpr const char* fineThird   = "fineThird";
    constexpr const char* fineFifth   = "fineFifth";
    constexpr const char* fineSeventh = "fineSeventh";
    constexpr const char* widthRoot   = "widthRoot";
    constexpr const char* widthThird  = "widthThird";
    constexpr const char* widthFifth  = "widthFifth";
    constexpr const char* widthSeventh = "widthSeventh";

    constexpr const char* overtones  = "overtones";
    constexpr const char* harmonics  = "harmonics";
    constexpr const char* rolloff    = "rolloff";
    constexpr const char* width      = "width";

    constexpr const char* output     = "output";
    constexpr const char* mix        = "mix";

    constexpr const char* drive      = "drive";
    constexpr const char* squash     = "squash";
    constexpr const char* shape      = "shape";
    constexpr const char* bias       = "bias";    // curve asymmetry: even harmonics, saw-ish
    constexpr const char* makeup     = "makeup";
    constexpr const char* sync       = "sync";    // Free / BPM / Note
    constexpr const char* rate       = "rate";    // BPM note division (only in BPM mode)
    constexpr const char* attack     = "attack";  // ms
    constexpr const char* release    = "release"; // ms

    constexpr const char* crushBits  = "crushBits"; // 16 = off
    constexpr const char* crushRate  = "crushRate"; // Hz of the zero-order hold
    constexpr const char* crushMix   = "crushMix";  // 0 = off
    constexpr const char* crushPos   = "crushPos";  // Pre resonator / Post squash

    constexpr const char* filterType = "filterType"; // Off / LP / HP / BP
    constexpr const char* filterFreq = "filterFreq";
    constexpr const char* filterQ    = "filterQ";

    constexpr const char* target     = "target";     // Chord / Scale / Chromatic

    constexpr const char* allOct     = "allOct";     // harmonics = octave series (f, 2f, 4f, ...) - all notes
    constexpr const char* allOctRoot    = "allOctRoot";    // per-note octave-series toggles
    constexpr const char* allOctThird   = "allOctThird";
    constexpr const char* allOctFifth   = "allOctFifth";
    constexpr const char* allOctSeventh = "allOctSeventh";
    constexpr const char* squashOn   = "squashOn";
    constexpr const char* crushOn    = "crushOn";
    constexpr const char* residual   = "residual";
    constexpr const char* squashTrigPitch = "squashTrigPitch";
    constexpr const char* harmSpread = "harmSpread";  // v0.18: every harmonic into its own octave band
    constexpr const char* autoGain   = "autoGain";    // v0.18: match wet loudness to the dry input
    constexpr const char* keyAccidental = "keyAccidental"; // v0.20: key/chord spelling override (0 auto, 1 sharps, 2 flats)
    constexpr const char* filterOn   = "filterOn";     // v0.20: the filter has its own on switch
}

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

//==============================================================================
// Musical helpers (header-only, allocation-free)
inline double midiToFreq (double midi) noexcept
{
    return 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
}

inline int degreeToSemitone (int scaleIdx, int degree) noexcept
{
    const auto& s = kScales[scaleIdx];
    const int d = ((degree % s.numDegrees) + s.numDegrees) % s.numDegrees;
    const int octave = (degree - d) / s.numDegrees;
    return 12 * octave + s.degrees[d];
}

// Largest degree whose semitone (searched over two octaves) does not exceed pc.
inline int quantizePcToDegree (int scaleIdx, int pc) noexcept
{
    const auto& s = kScales[scaleIdx];
    pc = ((pc % 12) + 12) % 12;
    int best = 0, bestSemi = -1;
    for (int k = 0; k < 2 * s.numDegrees; ++k)
    {
        const int semi = degreeToSemitone (scaleIdx, k);
        if (semi <= pc && semi > bestSemi)
        {
            bestSemi = semi;
            best = k;
        }
    }
    return best;
}

// Diatonic chord degrees for a scale degree: d, d+2, d+4 (+d+6 for 7ths).
// -1 in outDegrees[3] means the 7th slot is unused (triad).
inline void diatonicChordDegrees (int degree, bool want7th, int outDegrees[kMaxNotes]) noexcept
{
    outDegrees[0] = degree;
    outDegrees[1] = degree + 2;
    outDegrees[2] = degree + 4;
    outDegrees[3] = want7th ? degree + 6 : -1;
}

inline void templateChordSemitones (int chordIdx, int outSemitones[kMaxNotes]) noexcept
{
    std::copy_n (kChords[chordIdx].semitones, kMaxNotes, outSemitones);
}

//==============================================================================
// Control snapshot filled by the processor, consumed by ResonatorEngine.
// TARGET=CHORD: 4 slots (root/3rd/5th/7th, per-note gain/fine/width).
// TARGET=SCALE: numDegrees slots (all share gainRoot/fineRoot/global width).
// TARGET=CHROMATIC: 12 slots (same shared params).
// A slot with freq <= 0 is off; harmonics are capped so slots*numHarmonics <= kMaxBands.
struct ControlSnapshot
{
    int   numSlots                  = 4;
    float slotFreqs[kMaxSlots]      = {};   // fundamentals incl. fine (Hz); <= 0 = slot off
    float slotGainsDb[kMaxSlots]    = {};
    float slotWidthMults[kMaxSlots] = {};
    float overtonesDb               = 0.0f;
    float rolloffDbOct              = 0.0f;
    float widthSt                   = 1.0f;
    float residual                  = 1.0f;   // 0..1 linear, 1 = off (v0.12)
    int   numHarmonics              = 6;
};

//==============================================================================
// Band layout snapshot published to the GUI (triple-buffered)
struct BandSnapshot
{
    float freq    = 0.0f;
    float gainDb  = 0.0f;
    float q       = 1.0f;
    int   role    = 0;      // 0..2 -> note role (colour)
    bool  active  = false;
};

struct Snapshot
{
    BandSnapshot bands[kMaxBands];
    float  noteFreqs[kMaxNotes] = {};
    double sampleRate = 44100.0;
};

//==============================================================================
// Audio-thread -> GUI snapshot handoff (seqlock). The audio thread never
// blocks: it flips a sequence counter odd, copies the payload and flips it
// back even. The GUI retries when it raced a mid-copy write. A plain
// triple-buffer here could hand the reader a slot the writer wrapped onto
// (torn copy -> garbage frequencies reaching juce::Path).
class SnapshotPublisher
{
public:
    void publish (const Snapshot& s) noexcept
    {
        const int s1 = seq.load (std::memory_order_relaxed);
        seq.store (s1 + 1, std::memory_order_relaxed);      // odd: copy in progress
        std::atomic_thread_fence (std::memory_order_release);
        data = s;
        std::atomic_thread_fence (std::memory_order_release);
        seq.store (s1 + 2, std::memory_order_relaxed);      // even: stable
    }

    bool read (Snapshot& out) const noexcept
    {
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const int s1 = seq.load (std::memory_order_acquire);
            if (s1 < 2 || (s1 & 1) != 0)
                continue;                                    // never published / mid-copy
            out = data;                                      // may tear, checked below
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_relaxed) == s1)
                return true;
        }
        return false;
    }

    // v0.20: raw sequence value - an unchanged sequence between two GUI ticks
    // means the audio thread stopped publishing (the host bypassed the plugin)
    int seqValue() const noexcept { return seq.load (std::memory_order_relaxed); }

private:
    std::atomic<int> seq { 0 };
    Snapshot data {};
};

//==============================================================================
// Level meter (values written by the audio thread, read by the GUI)
class LevelMeterSource
{
public:
    void push (float rmsL_, float rmsR_, float peakL_, float peakR_) noexcept
    {
        rmsL.store (rmsL_, std::memory_order_relaxed);
        rmsR.store (rmsR_, std::memory_order_relaxed);
        peakL.store (peakL_, std::memory_order_relaxed);
        peakR.store (peakR_, std::memory_order_relaxed);
    }

    float getRmsL()  const noexcept { return rmsL.load (std::memory_order_relaxed); }
    float getRmsR()  const noexcept { return rmsR.load (std::memory_order_relaxed); }
    float getPeakL() const noexcept { return peakL.load (std::memory_order_relaxed); }
    float getPeakR() const noexcept { return peakR.load (std::memory_order_relaxed); }

private:
    std::atomic<float> rmsL { 0.0f }, rmsR { 0.0f }, peakL { 0.0f }, peakR { 0.0f };
};

//==============================================================================
// Lock-free mono sample fifo feeding the spectrum analyzer
class SpectrumFifo
{
public:
    static constexpr int capacity = 8192;

    void write (const float* data, int num) noexcept
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToWrite (num, start1, size1, start2, size2);
        if (size1 > 0) std::copy_n (data, size1, buffer + start1);
        if (size2 > 0) std::copy_n (data + size1, size2, buffer + start2);
        fifo.finishedWrite (size1 + size2);
    }

    bool read (float* dest, int num) noexcept
    {
        int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
        fifo.prepareToRead (num, start1, size1, start2, size2);
        if (size1 + size2 < num)
            return false;
        if (size1 > 0) std::copy_n (buffer + start1, size1, dest);
        if (size2 > 0) std::copy_n (buffer + start2, size2, dest + size1);
        fifo.finishedRead (size1 + size2);
        return true;
    }

private:
    juce::AbstractFifo fifo { capacity };
    float buffer[capacity] {};
};

//==============================================================================
// Squash meters published to the GUI
struct SquashMeters
{
    std::atomic<float> grDb { 0.0f };       // effective press depth right now (depth * envelope)
    std::atomic<float> env  { 0.0f };       // envelope value 0..1
    std::atomic<float> t        { 1.0f };   // current ceiling (linear)
    std::atomic<float> shape    { 0.3f };   // smoothed shape 0..1
    std::atomic<float> driveGain{ 1.0f };   // smoothed drive gain (linear)
};

//==============================================================================
// MIDI-follow state published to the GUI (-1 = nothing)
struct FollowInfo
{
    FollowInfo() { for (auto& p : pc) p.store (-1, std::memory_order_relaxed); }

    std::atomic<int> degree { -1 };   // scale degree of the followed note
    std::atomic<int> pc[kMaxNotes];   // pitch class of each resonator slot
    std::atomic<int> midiIdleMs { 9999 }; // ms since the last incoming MIDI message
    std::atomic<int> octShiftSemi { 0 }; // v0.11: audio-follow register shift, semitones (0 / +/-12)
};

//==============================================================================
// Crush scope: short input/crushed waveform pair for the GUI mini-view.
// Triple-buffered like Snapshot; the crushed tap is taken after the crush
// stage (pre or post position as configured).
struct CrushScopeFrame
{
    float input[kMaxBands == 0 ? 1 : 160] = {};   // 160 samples ~= 3.3 ms @48k
    float crushed[160] = {};
};

class CrushScopePublisher
{
public:
    // seqlock, see SnapshotPublisher
    void publish (const CrushScopeFrame& f) noexcept
    {
        const int s1 = seq.load (std::memory_order_relaxed);
        seq.store (s1 + 1, std::memory_order_relaxed);      // odd: copy in progress
        std::atomic_thread_fence (std::memory_order_release);
        data = f;
        std::atomic_thread_fence (std::memory_order_release);
        seq.store (s1 + 2, std::memory_order_relaxed);      // even: stable
    }

    bool read (CrushScopeFrame& out) const noexcept
    {
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const int s1 = seq.load (std::memory_order_acquire);
            if (s1 < 2 || (s1 & 1) != 0)
                continue;                                    // never published / mid-copy
            out = data;                                      // may tear, checked below
            std::atomic_thread_fence (std::memory_order_acquire);
            if (seq.load (std::memory_order_relaxed) == s1)
                return true;
        }
        return false;
    }

private:
    std::atomic<int> seq { 0 };
    CrushScopeFrame data {};
};

//==============================================================================
// Factory presets (implementation: Presets/PresetManager.cpp)
class PresetManager
{
public:
    explicit PresetManager (juce::AudioProcessorValueTreeState& state);

    juce::StringArray getPresetNames() const;   // index 0 = "Default"
    int getCurrentPreset() const;               // last applied index, -1 = external/user state
    void applyPreset (int index);               // loads BinaryData XML via replaceState
    void markExternalState() noexcept { current = -1; }   // host loaded a state: no factory preset matches

private:
    juce::AudioProcessorValueTreeState& apvts;
    int current = 0;
};

} // namespace tr
