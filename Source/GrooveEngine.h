#pragma once
#include <array>
#include <map>
#include <vector>

#include "EditModel.h"

namespace pflow {

// ── Groove engine ────────────────────────────────────────────────────────────
// Non-destructive timing/velocity transform over resolveClip() output.
// Modelled on Ableton Groove Pool + Logic Q-Swing / Humanize conventions:
//
//   Swing     — delay offbeats at a chosen base (1/8 or 1/16); 0 = straight
//   Pocket    — tight<->loose feel (- push / + laid-back); strong beats move less
//   Humanize  — deterministic per-note timing jitter (Ableton Random)
//   Dynamics  — metric accent contrast; bipolar (- inverts, like Ableton Velocity)
//   Length    — note duration scale; 100 = unchanged (center default)
//   Intensity — velocity scale; 100 = file velocities unchanged (center default)
//   Quantize  — snap starts toward a grid (incl. triplets); strength 0 = off
//   Articulation — phrasing shape (length/velocity); strength 0 = off
//   Sustain   — pedal automation for export/preview

struct KnobDef
{
    const char* key;
    const char* label;
    int min, max, def;
    /** Arc fills from 0 (bipolar knobs). */
    bool bipolar() const { return min < 0; }
    /** Arc fills from def when def sits mid-range (Length, Intensity). */
    bool fillFromDefault() const { return !bipolar() && def > min && def < max; }
};

enum class SwingBase { Eighth = 0, Sixteenth = 1 };

/** Quantize grid labels: 1/4, 1/4t, 1/8, 1/8t, 1/16, 1/16t, 1/32, 1/32t. */
enum class QuantizeGrid : int
{
    Quarter = 0,
    QuarterT,
    Eighth,
    EighthT,
    Sixteenth,
    SixteenthT,
    ThirtySecond,
    ThirtySecondT,
    Count
};

enum class Articulation : int
{
    Off = 0,
    Legato,
    Staccato,
    Tenuto,
    Pianissimo,
    Sforzando,
    Slur,
    Count
};

enum class SustainPedalMode : int
{
    Off = 0,
    StartOfClip,
    Auto,
    Count
};

enum class DelayTime : int
{
    Quarter = 0,
    DottedEighth,
    Eighth,
    EighthT,
    Sixteenth,
    SixteenthT,
    ThirtySecond,
    Count
};

enum class ArpDirection : int
{
    Up = 0,
    Down,
    UpDown,
    Random,
    Count
};

enum class ArpShape : int
{
    Walk = 0,
    Skip,
    Pedal,
    Arch,
    Climb,
    /** Ascending/descending spiral across octaves with overlapping gates. */
    Rolling,
    /** 303-style line: low pool, octave jumps and slides (overlapping notes) on the rate grid. */
    Acid,
    Count
};

/** Clip length for every generator part. */
enum class GeneratorLength : int
{
    TwoBars = 0,
    FourBars,
    EightBars,
    SixteenBars,
    Count
};

/** Phrase tiling for 8 / 16-bar clips (Auto picks from the seed). */
enum class GeneratorForm : int
{
    Auto = 0,
    AAAB,
    ABAB,
    ABAC,
    ABCA,
    AABA,
    Count
};

enum class MelodyStyle : int
{
    March = 0,
    Arch,
    Call,
    Turn,
    Hold,
    Drift,
    Count
};

enum class MelodyContour : int
{
    Even = 0,
    Rise,
    Fall,
    Leap,
    Count
};

enum class MelodySpeed : int
{
    Slow = 0,
    Medium,
    Fast,
    Count
};

/** Shared generator Type: which pitch set the part is built from. */
enum class PhraseType : int
{
    Scale = 0,
    Chord,
    Pentatonic,
    Chromatic,
    Count
};

enum class MelodyPhrase : int
{
    OneBar = 0,
    TwoBars,
    FourBars,
    EightBars,
    SixteenBars,
    Count
};

enum class ChordVoicing : int
{
    Close = 0,
    Open,
    Drop,
    Count
};

enum class ChordColor : int
{
    Triad = 0,
    Seventh,
    Count
};

enum class ChordRhythm : int
{
    Block = 0,
    Pulse,
    Strum,
    Count
};

enum class BassMotion : int
{
    Pulse = 0,
    Half,
    Shuffle,
    Sparse,
    Count
};

/** Shared generator Genre (House / Breakbeat / …) for every part. */
enum class DrumStyle : int
{
    House = 0,
    Breakbeat,
    Dub,
    Techno,
    Funk,
    Reggae,
    DubTechno,
    Dnb,
    Count
};
using GeneratorGenre = DrumStyle;

enum class StrumDirection : int
{
    Up = 0,
    Down,
    Alternate,
    Count
};

constexpr int kNumKnobs = 6;
constexpr int kMaxVariations = 25;
constexpr int kMaxRevoice = 25;
extern const std::array<KnobDef, kNumKnobs> kKnobDefs;

inline const char* quantizeGridLabel(QuantizeGrid g)
{
    switch (g)
    {
        case QuantizeGrid::Quarter:       return "1/4";
        case QuantizeGrid::QuarterT:      return "1/4t";
        case QuantizeGrid::Eighth:        return "1/8";
        case QuantizeGrid::EighthT:       return "1/8t";
        case QuantizeGrid::Sixteenth:     return "1/16";
        case QuantizeGrid::SixteenthT:    return "1/16t";
        case QuantizeGrid::ThirtySecond:  return "1/32";
        case QuantizeGrid::ThirtySecondT: return "1/32t";
        case QuantizeGrid::Count:         break;
    }
    return "1/8";
}

inline const char* articulationLabel(Articulation a)
{
    switch (a)
    {
        case Articulation::Off:        return "Off";
        case Articulation::Legato:     return "Legato";
        case Articulation::Staccato:   return "Staccato";
        case Articulation::Tenuto:     return "Tenuto";
        case Articulation::Pianissimo: return "Pianissimo";
        case Articulation::Sforzando:  return "Sforzando";
        case Articulation::Slur:       return "Slur";
        case Articulation::Count:      break;
    }
    return "Off";
}

inline const char* sustainPedalLabel(SustainPedalMode m)
{
    switch (m)
    {
        case SustainPedalMode::Off:         return "Off";
        case SustainPedalMode::StartOfClip: return "Start of Clip";
        case SustainPedalMode::Auto:        return "Auto";
        case SustainPedalMode::Count:       break;
    }
    return "Off";
}

inline const char* delayTimeLabel(DelayTime t)
{
    switch (t)
    {
        case DelayTime::Quarter:       return "1/4";
        case DelayTime::DottedEighth:  return "1/8.";
        case DelayTime::Eighth:        return "1/8";
        case DelayTime::EighthT:       return "1/8t";
        case DelayTime::Sixteenth:     return "1/16";
        case DelayTime::SixteenthT:    return "1/16t";
        case DelayTime::ThirtySecond:  return "1/32";
        case DelayTime::Count:         break;
    }
    return "1/8";
}

inline const char* arpDirectionLabel(ArpDirection d)
{
    switch (d)
    {
        case ArpDirection::Up:     return "Up";
        case ArpDirection::Down:   return "Down";
        case ArpDirection::UpDown: return "Up/Down";
        case ArpDirection::Random: return "Random";
        case ArpDirection::Count:  break;
    }
    return "Up";
}

inline const char* arpShapeLabel(ArpShape s)
{
    switch (s)
    {
        case ArpShape::Walk:    return "Walk";
        case ArpShape::Skip:    return "Skip";
        case ArpShape::Pedal:   return "Pedal";
        case ArpShape::Arch:    return "Arch";
        case ArpShape::Climb:   return "Climb";
        case ArpShape::Rolling: return "Rolling";
        case ArpShape::Acid:    return "Acid";
        case ArpShape::Count:   break;
    }
    return "Walk";
}

inline const char* melodyStyleLabel(MelodyStyle s)
{
    switch (s)
    {
        case MelodyStyle::March: return "March";
        case MelodyStyle::Arch:  return "Arch";
        case MelodyStyle::Call:  return "Call";
        case MelodyStyle::Turn:  return "Turn";
        case MelodyStyle::Hold:  return "Hold";
        case MelodyStyle::Drift: return "Drift";
        case MelodyStyle::Count: break;
    }
    return "March";
}

inline const char* melodyContourLabel(MelodyContour c)
{
    switch (c)
    {
        case MelodyContour::Even: return "Even";
        case MelodyContour::Rise: return "Rise";
        case MelodyContour::Fall: return "Fall";
        case MelodyContour::Leap: return "Leap";
        case MelodyContour::Count: break;
    }
    return "Even";
}

inline const char* phraseTypeLabel(PhraseType t)
{
    switch (t)
    {
        case PhraseType::Scale:      return "Scale";
        case PhraseType::Chord:      return "Chord";
        case PhraseType::Pentatonic: return "Pentatonic";
        case PhraseType::Chromatic:  return "Chromatic";
        case PhraseType::Count:      break;
    }
    return "Scale";
}

inline const char* melodySpeedLabel(MelodySpeed s)
{
    switch (s)
    {
        case MelodySpeed::Slow:   return "Slow";
        case MelodySpeed::Medium: return "Medium";
        case MelodySpeed::Fast:   return "Fast";
        case MelodySpeed::Count:  break;
    }
    return "Medium";
}

inline const char* melodyPhraseLabel(MelodyPhrase p)
{
    switch (p)
    {
        case MelodyPhrase::OneBar:      return "1 Bar";
        case MelodyPhrase::TwoBars:     return "2 Bars";
        case MelodyPhrase::FourBars:    return "4 Bars";
        case MelodyPhrase::EightBars:   return "8 Bars";
        case MelodyPhrase::SixteenBars: return "16 Bars";
        case MelodyPhrase::Count:       break;
    }
    return "4 Bars";
}

inline const char* generatorLengthLabel(GeneratorLength len)
{
    switch (len)
    {
        case GeneratorLength::TwoBars:     return "2 Bars";
        case GeneratorLength::FourBars:    return "4 Bars";
        case GeneratorLength::EightBars:   return "8 Bars";
        case GeneratorLength::SixteenBars: return "16 Bars";
        case GeneratorLength::Count:       break;
    }
    return "4 Bars";
}

inline int generatorLengthBars(GeneratorLength len)
{
    switch (len)
    {
        case GeneratorLength::TwoBars:     return 2;
        case GeneratorLength::FourBars:    return 4;
        case GeneratorLength::EightBars:   return 8;
        case GeneratorLength::SixteenBars: return 16;
        case GeneratorLength::Count:       break;
    }
    return 4;
}

inline const char* generatorFormLabel(GeneratorForm f)
{
    switch (f)
    {
        case GeneratorForm::Auto: return "Auto";
        case GeneratorForm::AAAB: return "AAAB";
        case GeneratorForm::ABAB: return "ABAB";
        case GeneratorForm::ABAC: return "ABAC";
        case GeneratorForm::ABCA: return "ABCA";
        case GeneratorForm::AABA: return "AABA";
        case GeneratorForm::Count: break;
    }
    return "Auto";
}

inline const char* chordVoicingLabel(ChordVoicing v)
{
    switch (v)
    {
        case ChordVoicing::Close: return "Close";
        case ChordVoicing::Open:  return "Open";
        case ChordVoicing::Drop:  return "Drop";
        case ChordVoicing::Count: break;
    }
    return "Close";
}

inline const char* chordColorLabel(ChordColor c)
{
    switch (c)
    {
        case ChordColor::Triad:   return "Triad";
        case ChordColor::Seventh: return "7th";
        case ChordColor::Count:   break;
    }
    return "Triad";
}

inline const char* chordRhythmLabel(ChordRhythm r)
{
    switch (r)
    {
        case ChordRhythm::Block: return "Block";
        case ChordRhythm::Pulse: return "Pulse";
        case ChordRhythm::Strum: return "Strum";
        case ChordRhythm::Count: break;
    }
    return "Block";
}

inline const char* bassMotionLabel(BassMotion m)
{
    switch (m)
    {
        case BassMotion::Pulse:   return "Pulse";
        case BassMotion::Half:    return "Half";
        case BassMotion::Shuffle: return "Shuffle";
        case BassMotion::Sparse:  return "Sparse";
        case BassMotion::Count:   break;
    }
    return "Pulse";
}

inline const char* drumStyleLabel(DrumStyle s)
{
    switch (s)
    {
        case DrumStyle::House:      return "House";
        case DrumStyle::Breakbeat:  return "Breakbeat";
        case DrumStyle::Dub:        return "Dub";
        case DrumStyle::Techno:     return "Techno";
        case DrumStyle::Funk:       return "Funk";
        case DrumStyle::Reggae:     return "Reggae";
        case DrumStyle::DubTechno:  return "Dub Techno";
        case DrumStyle::Dnb:        return "DNB";
        case DrumStyle::Count:      break;
    }
    return "House";
}
inline const char* generatorGenreLabel(GeneratorGenre g) { return drumStyleLabel(g); }

inline const char* strumDirectionLabel(StrumDirection d)
{
    switch (d)
    {
        case StrumDirection::Up:        return "Up";
        case StrumDirection::Down:      return "Down";
        case StrumDirection::Alternate: return "Alternate";
        case StrumDirection::Count:     break;
    }
    return "Up";
}

struct GrooveParams
{
    int swing     = 0;      // 0..100     offbeat delay amount
    int pocket    = 0;      // -100..100  - push / + lay back (metric-weighted)
    int humanize  = 0;      // 0..100     timing jitter
    int dynamics  = 0;      // -100..100  metric accent (- inverts)
    int length    = 100;    // 25..200    duration % (100 = original)
    int intensity = 100;    // 0..200     velocity % (100 = original)

    SwingBase swingBase = SwingBase::Eighth;
    /** Swing grid: 0=1/16 ... 5=2 (see kSwingGridLabels). */
    int swingGridIndex = 1;

    int quantizeGridIndex = (int) QuantizeGrid::Eighth;
    int quantizeStrength = 0;       // 0..100
    int articulationIndex = (int) Articulation::Off;
    int articulationStrength = 0;   // 0..100 (ignored when Articulation::Off)
    int sustainPedalMode = (int) SustainPedalMode::Off;

    /** -1 = follow clip baseline (no morph). Else 0..100 target complexity. */
    int complexityTarget = -1;
    int delayTimeIndex = (int) DelayTime::Eighth;
    int delayAmount = 0;            // 0..100
    int delayFeedback = 40;         // 0..100

    bool arpEnabled = false;
    /** Legacy (XML compat). The Arp Input row is gone: LiveMidiFx sets this on its own
        copy so effect mode arpeggiates held notes and generate mode never does. */
    bool arpInput = false;
    int arpDirectionIndex = (int) ArpDirection::Up;   // legacy / lock compat
    int arpShapeIndex = (int) ArpShape::Walk;         // morphs toward classic phrasing (Sting Type)
    int arpRateIndex = (int) DelayTime::Sixteenth;
    /** Legacy (XML compat) — Gate / Intensity / Dynamics have no UI; the arp uses fixed values. */
    int arpGate = 70;               // 10..100 %
    int arpOctaves = 2;             // 1..3 span for pattern octave lane
    /** 0..100 → 1..16 sounding steps in the pattern, spaced evenly on Speed. */
    int arpDensity = 100;
    /** Melody-style phrasing for the arp (Style). */
    int arpStyleIndex = (int) MelodyStyle::March;
    /** Genre flavour (House / Breakbeat / …) shared with drums. */
    int arpGenreIndex = (int) GeneratorGenre::House;
    /** Rise / fall / leap across the pattern (Motion). */
    int arpMotionIndex = (int) MelodyContour::Even;
    int arpIntensity = 70;          // legacy, unused
    int arpDynamics = 55;           // legacy, unused
    int arpLengthIndex = (int) GeneratorLength::FourBars;
    int arpFormIndex = (int) GeneratorForm::Auto;
    int arpVariation = 1;           // 1..16 seed
    int arpNonce = 0;

    bool melodyEnabled = false;
    bool melodyInput = false;
    int melodyTypeIndex = (int) PhraseType::Scale;
    int melodyStyleIndex = (int) MelodyStyle::March;
    int melodyGenreIndex = (int) GeneratorGenre::House;
    int melodyContourIndex = (int) MelodyContour::Even;
    int melodySpeedIndex = (int) MelodySpeed::Medium;
    /** 0..100 → how many of the 16 steps may play, spaced evenly. 100 keeps the style. */
    int melodyDensity = 100;
    int melodyPhraseIndex = (int) MelodyPhrase::FourBars;
    int melodyLengthIndex = (int) GeneratorLength::FourBars;
    int melodyFormIndex = (int) GeneratorForm::Auto;
    int melodyVariation = 1;        // 1..16 seed
    /** Bumped by Generate so the live engine restarts the phrase. */
    int melodyNonce = 0;

    bool chordsEnabled = false;
    bool chordsInput = false;
    int chordVoicingIndex = (int) ChordVoicing::Close;
    int chordColorIndex = (int) ChordColor::Triad;
    int chordGenreIndex = (int) GeneratorGenre::House;
    int chordTypeIndex = (int) PhraseType::Chord;
    int chordSpeedIndex = (int) MelodySpeed::Medium;
    /** 0..100 → how many of the 16 steps may play, spaced evenly. 100 keeps the style. */
    int chordDensity = 100;
    int chordMotionIndex = (int) MelodyContour::Even;
    int chordRhythmIndex = (int) ChordRhythm::Block;
    int chordLengthIndex = (int) GeneratorLength::FourBars;
    int chordFormIndex = (int) GeneratorForm::Auto;
    int chordVariation = 1;
    int chordNonce = 0;

    bool bassEnabled = false;
    bool bassInput = false;
    int bassTypeIndex = (int) PhraseType::Scale;
    int bassStyleIndex = (int) MelodyStyle::March;
    int bassGenreIndex = (int) GeneratorGenre::House;
    int bassSpeedIndex = (int) MelodySpeed::Medium;
    /** 0..100 → how many of the 16 steps may play, spaced evenly. 100 keeps the style. */
    int bassDensity = 100;
    int bassMotionIndex = (int) BassMotion::Pulse;
    int bassLengthIndex = (int) GeneratorLength::FourBars;
    int bassFormIndex = (int) GeneratorForm::Auto;
    int bassVariation = 1;
    int bassNonce = 0;

    bool drumsEnabled = false;
    int drumStyleIndex = (int) DrumStyle::House; // Genre for drums
    int drumSpeedIndex = (int) MelodySpeed::Medium;
    int drumDensity = 50;           // 0..100
    int drumFill = 35;              // 0..100 end-of-phrase fill amount
    int drumLengthIndex = (int) GeneratorLength::FourBars;
    int drumFormIndex = (int) GeneratorForm::Auto;
    int drumVariation = 1;          // 1..16 seed
    int drumNonce = 0;

    int strumDirectionIndex = (int) StrumDirection::Up;
    int strumSpeed = 40;            // 0..100 spread
    int strumAmount = 0;            // 0..100 (0 = off)

    /** Compress clip velocities into this MIDI window (1..127). */
    int velocityRangeLo = 1;
    int velocityRangeHi = 127;

    /** 0 = original. 1..kMaxVariations = alternate jam takes of the same clip. */
    int variationIndex = 0;
    /** 0 = original voicing. 1..kMaxRevoice puts the third, then the fifth, in the bass,
        and opens the chord at the top of the range. Pitch classes stay; only octaves move. */
    int revoice = 0;

    int  get(int knobIndex) const;
    void set(int knobIndex, int value);
    bool isDefault() const;
    int  activeCount() const;   // knobs/toggles off default (badge count)

    /** Write Length / Intensity / Dynamics from articulation type + strength. */
    void applyArticulationToKnobs();

    QuantizeGrid quantizeGrid() const
    {
        return (QuantizeGrid) juce::jlimit(0, (int) QuantizeGrid::Count - 1, quantizeGridIndex);
    }
    Articulation articulation() const
    {
        return (Articulation) juce::jlimit(0, (int) Articulation::Count - 1, articulationIndex);
    }
    SustainPedalMode sustainMode() const
    {
        return (SustainPedalMode) juce::jlimit(0, (int) SustainPedalMode::Count - 1, sustainPedalMode);
    }
    DelayTime delayTime() const
    {
        return (DelayTime) juce::jlimit(0, (int) DelayTime::Count - 1, delayTimeIndex);
    }
    ArpDirection arpDirection() const
    {
        return (ArpDirection) juce::jlimit(0, (int) ArpDirection::Count - 1, arpDirectionIndex);
    }
    ArpShape arpShape() const
    {
        return (ArpShape) juce::jlimit(0, (int) ArpShape::Count - 1, arpShapeIndex);
    }
    DelayTime arpRate() const
    {
        return (DelayTime) juce::jlimit(0, (int) DelayTime::Count - 1, arpRateIndex);
    }
    MelodyStyle arpStyle() const
    {
        return (MelodyStyle) juce::jlimit(0, (int) MelodyStyle::Count - 1, arpStyleIndex);
    }
    GeneratorGenre arpGenre() const
    {
        return (GeneratorGenre) juce::jlimit(0, (int) GeneratorGenre::Count - 1, arpGenreIndex);
    }
    MelodyContour arpMotion() const
    {
        return (MelodyContour) juce::jlimit(0, (int) MelodyContour::Count - 1, arpMotionIndex);
    }
    PhraseType melodyType() const
    {
        return (PhraseType) juce::jlimit(0, (int) PhraseType::Count - 1, melodyTypeIndex);
    }
    PhraseType chordType() const
    {
        return (PhraseType) juce::jlimit(0, (int) PhraseType::Count - 1, chordTypeIndex);
    }
    MelodySpeed chordSpeed() const
    {
        return (MelodySpeed) juce::jlimit(0, (int) MelodySpeed::Count - 1, chordSpeedIndex);
    }
    MelodyContour chordMotion() const
    {
        return (MelodyContour) juce::jlimit(0, (int) MelodyContour::Count - 1, chordMotionIndex);
    }
    PhraseType bassType() const
    {
        return (PhraseType) juce::jlimit(0, (int) PhraseType::Count - 1, bassTypeIndex);
    }
    MelodyStyle bassStyle() const
    {
        return (MelodyStyle) juce::jlimit(0, (int) MelodyStyle::Count - 1, bassStyleIndex);
    }
    GeneratorGenre bassGenre() const
    {
        return (GeneratorGenre) juce::jlimit(0, (int) GeneratorGenre::Count - 1, bassGenreIndex);
    }
    MelodySpeed bassSpeed() const
    {
        return (MelodySpeed) juce::jlimit(0, (int) MelodySpeed::Count - 1, bassSpeedIndex);
    }
    MelodySpeed drumSpeed() const
    {
        return (MelodySpeed) juce::jlimit(0, (int) MelodySpeed::Count - 1, drumSpeedIndex);
    }
    GeneratorLength arpLength() const
    {
        return (GeneratorLength) juce::jlimit(0, (int) GeneratorLength::Count - 1, arpLengthIndex);
    }
    GeneratorForm arpForm() const
    {
        return (GeneratorForm) juce::jlimit(0, (int) GeneratorForm::Count - 1, arpFormIndex);
    }
    MelodyStyle melodyStyle() const
    {
        return (MelodyStyle) juce::jlimit(0, (int) MelodyStyle::Count - 1, melodyStyleIndex);
    }
    GeneratorGenre melodyGenre() const
    {
        return (GeneratorGenre) juce::jlimit(0, (int) GeneratorGenre::Count - 1, melodyGenreIndex);
    }
    MelodyContour melodyContour() const
    {
        return (MelodyContour) juce::jlimit(0, (int) MelodyContour::Count - 1, melodyContourIndex);
    }
    MelodySpeed melodySpeed() const
    {
        return (MelodySpeed) juce::jlimit(0, (int) MelodySpeed::Count - 1, melodySpeedIndex);
    }
    MelodyPhrase melodyPhrase() const
    {
        return (MelodyPhrase) juce::jlimit(0, (int) MelodyPhrase::Count - 1, melodyPhraseIndex);
    }
    GeneratorLength melodyLength() const
    {
        return (GeneratorLength) juce::jlimit(0, (int) GeneratorLength::Count - 1, melodyLengthIndex);
    }
    GeneratorForm melodyForm() const
    {
        return (GeneratorForm) juce::jlimit(0, (int) GeneratorForm::Count - 1, melodyFormIndex);
    }
    ChordVoicing chordVoicing() const
    {
        return (ChordVoicing) juce::jlimit(0, (int) ChordVoicing::Count - 1, chordVoicingIndex);
    }
    ChordColor chordColor() const
    {
        return (ChordColor) juce::jlimit(0, (int) ChordColor::Count - 1, chordColorIndex);
    }
    GeneratorGenre chordGenre() const
    {
        return (GeneratorGenre) juce::jlimit(0, (int) GeneratorGenre::Count - 1, chordGenreIndex);
    }
    ChordRhythm chordRhythm() const
    {
        return (ChordRhythm) juce::jlimit(0, (int) ChordRhythm::Count - 1, chordRhythmIndex);
    }
    GeneratorLength chordLength() const
    {
        return (GeneratorLength) juce::jlimit(0, (int) GeneratorLength::Count - 1, chordLengthIndex);
    }
    GeneratorForm chordForm() const
    {
        return (GeneratorForm) juce::jlimit(0, (int) GeneratorForm::Count - 1, chordFormIndex);
    }
    BassMotion bassMotion() const
    {
        return (BassMotion) juce::jlimit(0, (int) BassMotion::Count - 1, bassMotionIndex);
    }
    GeneratorLength bassLength() const
    {
        return (GeneratorLength) juce::jlimit(0, (int) GeneratorLength::Count - 1, bassLengthIndex);
    }
    GeneratorForm bassForm() const
    {
        return (GeneratorForm) juce::jlimit(0, (int) GeneratorForm::Count - 1, bassFormIndex);
    }
    DrumStyle drumStyle() const
    {
        return (DrumStyle) juce::jlimit(0, (int) DrumStyle::Count - 1, drumStyleIndex);
    }
    GeneratorLength drumLength() const
    {
        return (GeneratorLength) juce::jlimit(0, (int) GeneratorLength::Count - 1, drumLengthIndex);
    }
    GeneratorForm drumForm() const
    {
        return (GeneratorForm) juce::jlimit(0, (int) GeneratorForm::Count - 1, drumFormIndex);
    }
    StrumDirection strumDirection() const
    {
        return (StrumDirection) juce::jlimit(0, (int) StrumDirection::Count - 1, strumDirectionIndex);
    }

    /** Effective complexity for the UI slider (falls back to clip baseline). */
    int resolvedComplexityTarget(int clipComplexity) const
    {
        if (complexityTarget >= 0)
            return juce::jlimit(0, 100, complexityTarget);
        return juce::jlimit(0, 100, clipComplexity);
    }
};

/** Per-section browse locks in the Toolkit pane. */
namespace toolkitLock
{
    constexpr uint32_t Playback     = 1u << 0; // tempo mult + extend
    constexpr uint32_t Timing       = 1u << 1;
    constexpr uint32_t Performance  = 1u << 2;
    constexpr uint32_t Pitch        = 1u << 3;
    constexpr uint32_t Effects      = 1u << 4;
    constexpr uint32_t Scale        = 1u << 5; // key, mode, fit, map, filter
    constexpr uint32_t All = Playback | Timing | Performance | Pitch | Scale | Effects;
    constexpr uint32_t AnyGroove = Timing | Performance | Effects;
}

/** Overlay Timing / Performance / Effects fields from `locked` when those bits are set. */
void applyGrooveSectionLock(const GrooveParams& locked, GrooveParams& target, uint32_t locks);
/** Copy those section fields from `src` into `locked`.
    clipComplexity >= 0 freezes a follow-clip complexity (-1) to that absolute value
    so a locked Effects section does not track each file. */
void captureGrooveSectionLock(const GrooveParams& src, GrooveParams& locked, uint32_t locks,
                              int clipComplexity = -1);

/** Timing + generative transforms. sourceComplexity is the clip's baseline (1..100).
    kind / root / mode steer complexity morph and variation so edits stay musical. */
std::vector<RollNote> applyGroove(const std::vector<RollNote>& notes, const GrooveParams& k,
                                  int sourceComplexity = -1,
                                  ClipKind kind = ClipKind::Lead,
                                  int rootPc = -1,
                                  Mode mode = Mode::Ionian,
                                  NoteProcessScope scope = {});

/** Clip-effect fields only (swing through revoice). Generator seeds are left alone. */
NoteGroove noteGrooveFrom(const GrooveParams& g);
void applyNoteGroove(GrooveParams& g, const NoteGroove& stored);
bool clipFxIsDefault(const GrooveParams& g);

/** Apply each note's stored clip effect. Notes missing from `stored` stay dry.
    `base` supplies generator fields that are not stored per note. */
std::vector<RollNote> applyStoredGrooves(const std::vector<RollNote>& notes,
                                         const std::map<int, NoteGroove>& stored,
                                         const GrooveParams& base,
                                         int sourceComplexity = -1,
                                         ClipKind kind = ClipKind::Lead,
                                         int rootPc = -1,
                                         Mode mode = Mode::Ionian);

/** Per-note grooves when the clip has any, otherwise the single groove + scope. */
inline std::vector<RollNote> applyClipGroove(const std::vector<RollNote>& notes,
                                             const ClipEdit& edit,
                                             const GrooveParams& groove,
                                             int sourceComplexity,
                                             ClipKind kind,
                                             int rootPc,
                                             Mode mode,
                                             NoteProcessScope scope = {})
{
    if (edit.noteGroove.empty())
        return applyGroove(notes, groove, sourceComplexity, kind, rootPc, mode, scope);
    return applyStoredGrooves(notes, edit.noteGroove, groove, sourceComplexity, kind, rootPc, mode);
}

/** Re-snap complexity ornaments. Per-note fit uses the settings stored on that note. */
inline void refitClipGroove(std::vector<RollNote>& notes, const ClipEdit& edit,
                            const NoteProcessScope& scope = {})
{
    if (!edit.notePitch.empty())
    {
        for (auto& n : notes)
        {
            const auto it = edit.notePitch.find(n.id);
            if (it == edit.notePitch.end() || !it->second.fitScale || it->second.root < 0)
                continue;
            n.pitch = juce::jlimit(0, 127, fitToScale(n.pitch, it->second.root, it->second.mode));
        }
        return;
    }
    if (edit.fitScale && edit.root >= 0)
        refitNotesToScale(notes, edit.root, edit.mode, scope);
}

/** Build CC64 sustain points (beat domain) for export/preview. Empty when Off. */
std::vector<AutomationPoint> buildSustainPedalAutomation(const std::vector<RollNote>& notes,
                                                         double lengthBeats,
                                                         const GrooveParams& k);

/** Deterministic per-note base velocity, 0.45–1.0 (hashed from note id). */
double baseVel(int id);

/** Effective velocity 0.04–1.0. Intensity scales the whole performance;
    Dynamics widens (or inverts) contrast by metric position. */
double noteVelocity(const RollNote& n, const GrooveParams& k);

/** noteVelocity with an explicit base — used for real MIDI files so the
    file's own velocities survive as the base performance. */
double noteVelocityWithBase(double base, const RollNote& n, const GrooveParams& k);

/** Formatted knob readout (e.g. "50%", "+12", "100%"). */
juce::String grooveValueText(const KnobDef& def, int value);

} // namespace pflow
