#pragma once

#include "Music.h"

#include <juce_events/juce_events.h>

#include <array>
#include <cmath>
#include <optional>
#include <vector>

using music::Staff;

/** A note on one staff, in one of the score's parts, starting on a beat or on a 64th note between beats. */
struct Note
{
    Staff staff;
    int measure;
    double beat;        // from the start of the measure, in steps of a 64th note: 0, 0.0625, 0.125...
    music::Pitch pitch;
    int part = 0;
    double length = 1;  // in beats: 0.0625 for a 64th note, 0.125 for a 32nd, 0.25 for a 16th, 0.5 for an eighth, 0.75 for a dotted eighth, 1 for a quarter,
                        // 1.5 for a dotted quarter, 2 for a half, 3 for a dotted half, 4 for a whole
    bool staccato = false;  // played short and detached, with a dot over or under it
    int voice = 0;          // 0 for its staff's first voice, 1 for its second, each with its own rhythm

    bool operator== (const Note& other) const
    {
        // Beats and lengths are whole numbers of 64th notes, so they're compared exactly.
        return staff == other.staff && measure == other.measure && juce::exactlyEqual (beat, other.beat)
            && pitch == other.pitch && part == other.part && juce::exactlyEqual (length, other.length) && staccato == other.staccato
            && voice == other.voice;
    }
};

/** A note to be written, and whether it's tied to the next note of its pitch on its staff, the
    one that starts as it ends.
*/
struct PlacedNote
{
    Note note;
    bool tiedToNext = false;

    bool operator== (const PlacedNote&) const = default;
};

/** From 2 to 10 notes played evenly in the time of a number of notes of their length, one after
    another on one staff of a part: a tuplet. A triplet, 3 in the time of 2, of eighths lasts a
    beat, as two eighths do, each of its notes a third of the beat. It's written with its notes'
    own length, beamed together if they're short enough, and its number over or under them.
*/
struct Tuplet
{
    static constexpr int minNotes = 2, maxNotes = 10;

    /** How many notes of their length a tuplet of so many notes takes the time of, as usual:
        2 in the time of 3, 3 of 2, 4 of 3, 5, 6 and 7 of 4, 8 of 6, and 9 and 10 of 8.
    */
    static constexpr int getNormalCount (int numNotes) noexcept
    {
        constexpr int counts[] { 0, 0, 3, 2, 3, 4, 4, 4, 6, 8, 8 };
        return numNotes >= minNotes && numNotes <= maxNotes ? counts[numNotes] : 0;
    }

    Staff staff;
    int measure;
    double beat;            // where it starts, from the start of the measure, on a 64th note
    int part = 0;
    double noteLength = 0.5;    // each note's written length, in beats: 2 for half notes, 1 for quarters, 0.5 for eighths, 0.25 for 16ths and 0.125 for 32nds
    std::vector<music::Pitch> pitches;  // one for each of its notes, from 2 to 10
    bool staccato = false;
    int voice = 0;          // which of its staff's voices it's in
    std::vector<juce::uint8> articulations {};  // each note's tenuto, accent and staccato, as Score::tenutoBit and the others, or none

    int getNumNotes() const noexcept { return (int) pitches.size(); }

    /** One of its notes' tenuto, accent and staccato bits */
    juce::uint8 getArticulations (int index) const noexcept { return juce::isPositiveAndBelow (index, (int) articulations.size()) ? articulations[(size_t) index] : 0; }

    /** How long it lasts, in beats: as long as its normal count of its notes */
    double getLength() const noexcept { return getNormalCount (getNumNotes()) * noteLength; }

    /** When one of its notes starts, in beats from the start of the measure */
    double getNoteOnset (int index) const noexcept { return beat + (double) index * getLength() / (double) juce::jmax (1, getNumNotes()); }

    bool operator== (const Tuplet& other) const
    {
        return staff == other.staff && measure == other.measure && juce::exactlyEqual (beat, other.beat) && part == other.part
            && juce::exactlyEqual (noteLength, other.noteLength) && pitches == other.pitches && staccato == other.staccato
            && voice == other.voice;
    }
};

/** Something written on one staff of a part that can be selected: a note, a rest, written in or
    filling a gap between notes, or a tuplet, all its notes together, by where it starts.
*/
struct WrittenItem
{
    enum class Kind { note, rest, tuplet };

    Kind kind = Kind::note;
    Staff staff = Staff::treble;
    int measure = 0;
    double beat = 0.0;          // from the start of the measure, on a 64th note
    music::Pitch pitch {};      // a note's
    double length = 0.0;        // a rest's, in beats, for one filling a gap
    int voice = 0;              // which of its staff's voices it's in

    bool operator== (const WrittenItem& other) const
    {
        return kind == other.kind && staff == other.staff && measure == other.measure && juce::exactlyEqual (beat, other.beat)
            && (kind != Kind::note || pitch == other.pitch) && voice == other.voice;
    }
};

/** Notes, rests and tuplets taken from a part's staves, to be written again somewhere else, by
    when they start, in 64ths from when the first starts.
*/
struct Passage
{
    struct NoteItem
    {
        Staff staff;
        int start, length;
        music::Pitch pitch;
        bool staccato = false;
        bool tiedToNext = false;    // to the next of the passage's notes of its pitch
        int voice = 0;
        juce::uint8 articulations = 0;      // its tenuto and accent, as Measure::articulations has them
    };

    struct RestItem
    {
        Staff staff;
        int start, length;
        bool written = true;    // or just a gap between notes, left empty
        int voice = 0;
    };

    struct TupletItem
    {
        Staff staff;
        int start, noteLength;
        std::vector<music::Pitch> pitches;
        bool staccato = false;
        int voice = 0;
        std::vector<juce::uint8> articulations {};  // each note's
    };

    /** A slur over the passage's notes, from where its first note starts to where its last does */
    struct SlurItem
    {
        Staff staff;
        int start, length;
        int voice = 0;
    };

    std::vector<NoteItem> notes;
    std::vector<RestItem> rests;
    std::vector<TupletItem> tuplets;
    std::vector<SlurItem> slurs;
    int origin = 0;     // where it was taken from, in 64ths from the start of the score
    int length = 0;     // in 64ths, from when the first starts to when the last ends

    bool isEmpty() const noexcept { return notes.empty() && rests.empty() && tuplets.empty(); }
};

/** A crescendo or decrescendo in one of a score's parts, starting on a beat or halfway through one. */
struct HairpinMark
{
    int measure;
    double beat;            // from the start of the measure, in steps of a 64th note
    music::Hairpin type;
    double length;          // in beats, a whole number of 64th notes, which can run on into later measures

    bool operator== (const HairpinMark& other) const
    {
        return measure == other.measure && juce::exactlyEqual (beat, other.beat) && type == other.type
            && juce::exactlyEqual (length, other.length);
    }
};

/** A slur in one of a score's parts: over or under the notes on one of its staves, in one of its
    voices, from the first note's start to the last's, which can be in a later measure.
*/
struct SlurMark
{
    Staff staff;
    int voice = 0;
    int measure;
    double beat;            // where its first note starts, from the start of the measure, in steps of a 64th note
    double length;          // in beats, to where its last note starts

    bool operator== (const SlurMark& other) const
    {
        return staff == other.staff && voice == other.voice && measure == other.measure && juce::exactlyEqual (beat, other.beat)
            && juce::exactlyEqual (length, other.length);
    }
};

/** A time the sustain pedal is held down in one of a score's parts, from when it goes down to when
    it comes up, in beats from the start of the score.
*/
/** The notes a rolled chord's mark covers, of those starting where it is: by their lines and
    spaces, as music::Pitch::step has them, from the lowest to the highest, on either staff, or
    all of them.
*/
struct RollRange
{
    int low = std::numeric_limits<int>::min(), high = std::numeric_limits<int>::max();

    bool coversAll() const noexcept { return low == std::numeric_limits<int>::min() && high == std::numeric_limits<int>::max(); }
    bool covers (int step) const noexcept { return step >= low && step <= high; }

    bool operator== (const RollRange&) const = default;
};

struct PedalSpan
{
    double start;
    double end;
    bool lifted = true;     // whether it's marked as coming up, rather than held to the next pedal mark or the end of the score

    bool operator== (const PedalSpan& other) const
    {
        return juce::exactlyEqual (start, other.start) && juce::exactlyEqual (end, other.end) && lifted == other.lifted;
    }
};

/** How the beats of a score are spread out in time as it plays: at its tempo, but slowing down
    after a rit. until an a tempo, or a repeat sign, puts it back. Beats and seconds are counted
    from the start of the score.
*/
class TempoMap
{
public:
    /** A steady tempo, in quarter notes per minute. */
    explicit TempoMap (double beatsPerMinute = 120.0);

    /** How long after the start a beat comes. */
    double getSeconds (double beat) const;

    /** The beat reached a number of seconds after the start. */
    double getBeat (double seconds) const;

    /** The tempo at a beat, in quarter notes per minute. */
    double getBeatsPerMinute (double beat) const;

    /** From a beat on, it carries on at a steady tempo, or slows down, by a proportion of the
        tempo each measure, of a number of beats, as a rit. does, until it reaches the slowest
        tempo there can be. What came after the beat is replaced.
    */
    void steadyFrom (double beat, double beatsPerMinute);
    void slowFrom (double beat, double beatsPerMeasure);

    /** Puts another map's beats on the end of this one's, from a beat and number of seconds. */
    void append (const TempoMap&, double beat, double seconds);

    /** Makes the beats from one to another take some times as long, as a fermata does, and
        everything after them come that much later, the tempo carrying on after them as it was.
    */
    void hold (double from, double to, double factor);

    /** How much a rit. slows the tempo each measure, and the slowest it goes. */
    static constexpr double slowingPerMeasure = 0.25, slowestBeatsPerMinute = 20.0;

private:
    /** A stretch from a beat to the next one's: at a steady tempo, or with the tempo falling by a
        proportion of itself every so many beats, its log falling by a rate each beat.
    */
    struct Segment
    {
        double beat, seconds, beatsPerMinute;
        double slowing = 0.0;       // the log of how much faster the tempo was a beat before, or 0 when steady
    };

    const Segment& getSegmentAt (double beat) const;

    /** Starts a segment at a beat, going on as the one it's in does, unless one starts there already. */
    void splitAt (double beat);
    static double getSecondsInto (const Segment&, double beats);

    std::vector<Segment> segments;
};

/** A rhythm saved to use again, in this score or another, to write notes in, or chords: when the
    notes written on each staff of some measures start, how long each is, whether it's staccato,
    and whether it's tied to the next, whatever their pitches. The rests are the gaps between
    them. A rhythm that had notes on both staves keeps them on their own staves, in step with
    each other.
*/
struct Rhythm
{
    /** A note, or notes starting together, in 64ths from the rhythm's start, or a tuplet: its
        notes evenly through its length, never tied.
    */
    struct Hit
    {
        int onset = 0;
        int length = 8;
        bool staccato = false;
        bool tiedToNext = false;
        int tupletNoteLength = 0;      // for a tuplet, its notes' written length, in 64ths
        int tupletNotes = 0;           // and how many notes it has

        bool isTuplet() const noexcept { return tupletNoteLength > 0; }

        /** How many notes it is: one, or a tuplet's */
        int getNumNotes() const noexcept { return isTuplet() ? tupletNotes : 1; }

        bool operator== (const Hit&) const = default;
    };

    static constexpr int maxNameLength = 80;
    static constexpr const char* settingsKey = "savedRhythms";

    juce::String name;
    int beatsPerMeasure = 4;        // of the measures it was saved from
    int numMeasures = 1;
    std::array<std::vector<Hit>, 2> staves;     // the treble staff's and the bass staff's, in order

    /** How long it is, in 64ths: as long as its measures */
    int getLength() const noexcept;

    bool hasNotes (music::Staff staff) const noexcept { return ! staves[(size_t) staff].empty(); }
    bool hasNotes() const noexcept { return hasNotes (music::Staff::treble) || hasNotes (music::Staff::bass); }

    /** The hits a chord on a staff goes in: the staff's own, or for a rhythm on one staff, that one's. */
    const std::vector<Hit>& getHitsFor (music::Staff staff) const noexcept
    {
        return staves[(size_t) (hasNotes (staff) ? staff : music::getOtherStaff (staff))];
    }

    /** e.g. "2 measures of 4/4: 6 notes on the treble staff, 4 on the bass" */
    juce::String describe() const;

    juce::var toJSON() const;

    /** A rhythm from JSON, or nothing if it isn't one, or has no notes. */
    static std::optional<Rhythm> fromJSON (const juce::var&);

    bool operator== (const Rhythm&) const = default;
};

/** A note a rhythm gives in one of the measures it's written in, in 64ths from the measure's start */
struct RhythmNote
{
    int onset = 0;
    int length = 8;
    bool staccato = false;
    bool tiedToNext = false;
    int attack = 0;         // which of the notes that start afresh it is, from the rhythm's first: notes tied on from it are the same one
    int tupletNoteLength = 0;  // for one of a tuplet's notes, their written length in 64ths; its onset and length are the tuplet's
    int tupletIndex = 0;       // which of its notes it is
    int tupletNotes = 0;       // and how many it has

    bool isTuplet() const noexcept { return tupletNoteLength > 0; }

    bool operator== (const RhythmNote&) const = default;
};

/** How many measures of so many 64ths a rhythm takes, one after another, its notes running on
    over the barlines: as many as its length needs, and at least one.
*/
int getRhythmMeasureCount (const Rhythm&, int slotsPerMeasure);

/** The notes some of a rhythm's hits give in one of the measures it takes, counting from 0: those
    that start or are still sounding in it, each cut into notes of the lengths there are, tied
    together, where it won't go in one, and at the barline.
*/
std::vector<RhythmNote> layOutRhythm (const std::vector<Rhythm::Hit>&, int slotsPerMeasure, int measureIndex);

/** How many of some hits start afresh, not tied on from the one before */
int countRhythmAttacks (const std::vector<Rhythm::Hit>&);

/** How a measure's chord is written: which staff it's on, as what type of chord, and in notes
    how long, or in a rhythm. What the other staff shows is up to the score, for every chord alike.
*/
struct ChordStyle
{
    Staff staff = Staff::treble;
    music::ChordType type = music::ChordType::block;

    /** How long the chord's notes are written, in 64ths, as chosen in the chord window. Without
        one chosen, they're as long as the chord type makes them: see Score::getChordNoteLength().
    */
    std::optional<int> noteLength;

    /** A saved rhythm the chord's notes go in, in place of the note length: a block or rolled
        chord's notes all together for each of its notes, as long as it, and an arpeggio's or Random
        chord's one at a time, the next for each that starts afresh, a tied note holding it on. It
        takes as many measures as it needs, the chord going in each of them.
    */
    std::optional<Rhythm> rhythm;

    /** How many measures a block or rolled chord lasts, as chosen in the chord window: 1, or 2
        for Two measures, the chord lasting each of them, tied over from the first to the second.
    */
    int measures = 1;

    /** How many chords share the chord's measure, as chosen with its length in the chord window:
        1 for a chord lasting a measure or two, 2 for one lasting half a measure, in 2/4 or 4/4,
        3 for one lasting a third of a 3/4 measure, and 4 for one lasting a quarter of a 4/4
        measure. Each has its own numeral, chord type,
        note length and staff. Such a chord isn't written in a rhythm. In a time signature they
        don't fit, the measure shows its first chord, lasting the measure, and the others are kept
        for when they fit again.
    */
    int division = 1;

    /** Whether it shares its measure with other chords */
    bool isDivided() const noexcept { return division > 1; }

    /** Whether a chord written this way in several measures, one after another, is tied over from
        each to the next: a block chord with its note length left to its type, or a block or
        rolled chord lasting two measures.
    */
    bool canTieOver() const noexcept
    {
        return ! rhythm.has_value() && ! isDivided()
            && ((type == music::ChordType::block && ! noteLength.has_value())
                || (measures > 1 && (type == music::ChordType::block || type == music::ChordType::rolled)));
    }

    bool operator== (const ChordStyle&) const = default;
};

/** A measure's chord, as the chord panel describes it. */
struct MeasureChord
{
    music::ChordSpec spec;

    /** Notes set on the piano, when they're not simply the spec's own voicing. */
    std::optional<std::vector<music::KeyboardNote>> keyboardNotes;

    ChordStyle style;

    /** The order the Random chord type plays the notes in, as MIDI note numbers. */
    std::vector<int> randomOrder;

    /** The alternate staff's notes, when they've been changed by hand from what the chord gives it. */
    std::optional<std::vector<music::KeyboardNote>> alternateNotes;

    /** An arpeggio's or Random chord's notes as they've been moved by hand, with the Edit tool, to
        others of its notes: a MIDI note number for each note it writes, in order. Empty while
        they're as its chord type writes them.
    */
    std::vector<int> movedNotes {};

    /** Which of its rhythm's measures this is, counting from 0, when its rhythm takes more than
        one: the same chord goes in each of them, one after another.
    */
    int rhythmMeasure = 0;

    /** Whether a block chord with its note length left to its type, lasting the whole measure,
        is tied over the barline to the same chord in the next measure, as when a progression puts
        it in several measures one after another. It's tied only while the next measure has the
        same chord.
    */
    bool tiedToNext = false;

    bool hasNotes() const { return ! spec.isEmpty() || keyboardNotes.has_value(); }

    bool operator== (const MeasureChord&) const = default;
};

/** A piece of music in any number of parts, two to start with, each on its own grand staff and
    played on its own instrument. The parts share the key, time signature, tempo and measures, but
    each has its own notes, chords, dynamics and alternate staff. Listeners hear about every change.

    Parts are numbered from 0, from the top, and the numbers move up when one's taken out. Each
    also has an id, which stays the same as long as it's in the score, for keeping track of it.
*/
class Score : public juce::ChangeBroadcaster
{
public:
    static constexpr int maxBeatsPerMeasure = 4;
    static constexpr int maxChordsPerMeasure = 4;      // quarters of a 4/4 measure

    /** What one of a measure's chords is called, by where it is among so many: "first half",
        "second third", "last quarter"...
    */
    static juce::String getChordPartName (int index, int numChords)
    {
        const auto ordinal = index == 0 ? "first" : numChords > 2 && index == numChords - 1 ? "last" : index == 1 ? "second" : "third";
        const auto fraction = numChords == 2 ? "half" : numChords == 3 ? "third" : "quarter";
        return juce::String (ordinal) + " " + fraction;
    }

    /** Notes start on 64th notes: on a beat, or a number of 64ths through one. Positions and
        lengths are counted in these slots, a 64th each.
    */
    static constexpr int slotsPerBeat = 16;
    static constexpr int maxSlotsPerMeasure = maxBeatsPerMeasure * slotsPerBeat;

    /** How many voices each staff has: the first, and a second with its own rhythm, its stems
        down where it has anything and the first's up.
    */
    static constexpr int numVoices = 2;

    /** Whether a staff of a part has anything in its second voice in a measure: notes, a tuplet or
        a written rest, where the time signature has room for them.
    */
    bool hasSecondVoice (int part, Staff, int measure) const;

    /** What's being added where a click or a step puts it, for chooseVoice() */
    enum class Adding { note, tuplet, rest };

    /** Which voice something added at a point goes in, worked out from what's there, and whether
        the first voice's notes there move to the second to make room for it.
    */
    struct VoiceChoice
    {
        int voice = 0;
        bool firstMovesDown = false;

        bool operator== (const VoiceChoice&) const = default;
    };

    /** Which voice a note, tuplet or rest goes in, lasting so many beats from a point, there
        being no buttons to choose one. It's the first voice, as it always was, unless the first
        has something else starting just then, of another length, or a note under a rest or a rest
        under a note. Then it goes in the second voice, below, unless it's higher than the first's
        notes there, when they move down to the second voice, and it goes in the first, if the
        second has room for them. Once a measure has a second voice, a note that starts while the
        first voice's note is held goes in the second, rather than cutting the held note short.
        Where both voices have something else there, it's the one it's on the side of: under the
        first voice's notes, the second. A pitch is the note's, or for a rest, how high it's put.
        As played, recording, a note also makes a second voice with notes it starts during, or
        that start while it lasts, as a key held while others are played does.
    */
    VoiceChoice chooseVoice (int part, Staff, int measure, double beat, double length, Adding, std::optional<music::Pitch>,
                             bool asPlayed = false) const;

    /** Adds a note as addNote() does, in the voice chooseVoice() gives it, moving the first
        voice's notes down first if it says to. Returns the voice it went in, or nothing if it
        changed nothing.
    */
    std::optional<int> addNoteInItsVoice (Note, bool asPlayed = false);

    /** Adds a rest as addRest() does, in the voice chooseVoice() gives it, as high as a pitch. */
    std::optional<int> addRestInItsVoice (int part, Staff, int measure, double beat, double length, std::optional<music::Pitch>);

    /** Adds a tuplet as addTuplet() does, in the voice chooseVoice() gives it, for its first note. */
    std::optional<int> addTupletInItsVoice (Tuplet);
    static constexpr int initialMeasures = 4;
    static constexpr int initialParts = 2;

    Score();

    //==============================================================================
    /** The key's signature, as an index into music::getMajorKeys(): the major key, or for a minor
        key, the relative major, with the same signature.
    */
    int getKeyIndex() const noexcept { return keyIndex; }

    /** The key: its tonic, major or minor. Chords and their numerals are in it, counting from its
        tonic up its scale, the natural minor in a minor key; the key signature is its relative
        major's in a minor key.
    */
    music::Key getKey() const;

    /** Whether the key is minor: the relative minor of the major key the signature's for. */
    bool isMinor() const noexcept { return minor; }

    /** The key's tonic: the major key's, or the relative minor's. */
    music::Spelling getTonic() const;

    /** Changes the key signature. Chords follow their numerals into the new key, but notes keep their pitches. */
    void setKeyIndex (int);

    /** Makes the key major or minor, keeping its tonic: C major becomes C minor, with three flats.
        A tonic without a key in the other mode, such as G♭ minor, takes the one that sounds the
        same, F♯ minor. The chords keep their notes, their numerals written again for the new key:
        C major in D major is ♭VII, and in D minor, VII.
    */
    void setMinor (bool);

    /** The time signature the score starts in: the number of quarter-note beats in its first
        measure, 2, 3 or 4.
    */
    int getOpeningBeatsPerMeasure() const noexcept { return openingBeatsPerMeasure; }

    /** Changes the time signature the score starts in, which lasts until a change of time
        signature, if there is one. Notes on beats that no longer fit are kept, and come back if
        the measures grow again.
    */
    void setBeatsPerMeasure (int);

    /** The number of quarter-note beats in a measure: 2, 3 or 4, by the time signature it's in,
        the opening one's, or the last change's at or before it. Past the end, the last measure's.
    */
    int getBeatsPerMeasure (int measure) const noexcept;
    int getSlotsPerMeasure (int measure) const noexcept { return getBeatsPerMeasure (measure) * slotsPerBeat; }

    /** The time signature a measure changes to as it starts, if it does: its number of beats.
        The first measure's is the opening time signature, never a change.
    */
    std::optional<int> getTimeSignatureChange (int measure) const noexcept;

    /** Changes the time signature from a measure on, to the next change, or takes the change
        out, the measure going back to the time signature before it. Changing the first measure's
        changes the opening time signature. A change to the time signature already in force is
        taken out, as it wouldn't change anything. Notes on beats that no longer fit are kept, as
        with setBeatsPerMeasure().
    */
    void setTimeSignatureChange (int measure, std::optional<int> beats);

    /** Whether the time signature changes anywhere after the first measure. */
    bool hasTimeSignatureChanges() const noexcept;

    /** The beat, counted from the start of the score, a measure starts on; past the end, as if
        the measures went on in the last one's time signature.
    */
    int getMeasureStart (int measure) const noexcept;
    int getMeasureStartSlot (int measure) const noexcept { return getMeasureStart (measure) * slotsPerBeat; }

    /** The number of beats in the score, from the start of the first measure to the end of the last. */
    int getTotalBeats() const noexcept { return getMeasureStart (getNumMeasures()); }

    /** The measure a beat, counted from the start of the score, is in, and how far into it it
        is. Before the start, it's the first measure; past the end, it carries on as
        getMeasureStart() does.
    */
    std::pair<int, double> findMeasure (double scoreBeat) const noexcept;

    /** As findMeasure(), for a 64th counted from the start: the measure, and the 64th in it. */
    std::pair<int, int> findMeasureSlot (int scoreSlot) const noexcept;

    /** The tempo, in quarter notes per minute. */
    double getBeatsPerMinute() const noexcept { return beatsPerMinute; }
    void setBeatsPerMinute (double);

    static constexpr double minBeatsPerMinute = 20.0, maxBeatsPerMinute = 300.0;

    /** What the staff a chord isn't on shows, for every chord in a part. */
    music::AlternateStaff getAlternateStaff (int part) const noexcept { return parts[(size_t) part].alternateStaff; }

    /** Changes what the alternate staff shows, for every chord in a part. Notes set by hand on
        the alternate staff go back to what their chords give it. Quarter notes on the alternate
        staff in a chord's measure are hidden rather than lost, and come back with None.
    */
    void setAlternateStaff (int part, music::AlternateStaff);

    //==============================================================================
    /** How many parts there are: always at least one. */
    int getNumParts() const noexcept { return (int) parts.size(); }

    /** Adds an empty part after the last, with as many measures as the others. Returns its number. */
    int addPart();

    /** Takes a part out, with everything in it, unless it's the only one. The parts after it move up. */
    void removePart (int part);

    /** A part's id, which stays the same while it's in the score, wherever it moves to. */
    int getPartId (int part) const noexcept { return parts[(size_t) part].id; }

    /** The number of the part with an id, or -1 if it's not in the score any more. */
    int findPart (int id) const noexcept;

    /** The parts' ids, in order. */
    std::vector<int> getPartIds() const;

    /** Gives this score the same parts as another, by their ids, in the same order: parts it
        has keep their music, ones it hasn't are added empty, and ones the other hasn't go.
    */
    void matchParts (const Score&);

    /** Gives this score's parts the other's ids, place by place, as for a page loaded from a
        file, whose parts are known by their places.
    */
    void takePartIdsFrom (const Score&);

    //==============================================================================
    /** Makes this score a copy of another: its parts, with their ids and music, its measures,
        key, time signature, repeats, tempo and name.
    */
    void copyFrom (const Score&);

    /** Makes this score a blank page to go with another: the same parts, with no music, in as
        many measures as a new score has, in the other's key and time signature, with its parts'
        alternate staffs, and at its tempo, without a name.
    */
    void makeBlankPageLike (const Score&);

    //==============================================================================
    /** The name it's been given as a page of a piece, or nothing, for a page shown by its number.
        It goes with the page's music wherever the page goes, and is saved with it.
    */
    const juce::String& getName() const noexcept { return name; }

    /** Gives it a name, or with an empty one, takes its name away. */
    void setName (const juce::String&);

    /** A name as it's kept: on one line, without spaces at either end, and no longer than
        maxNameLength characters.
    */
    static juce::String tidyName (const juce::String&);

    static constexpr int maxNameLength = 32;

    //==============================================================================
    /** The number of measures, which every part has. */
    int getNumMeasures() const noexcept { return (int) parts[0].measures.size(); }
    void addMeasure();

    /** Removes the last measure and everything in it, in every part, unless it's the only one. */
    void removeLastMeasure();

    /** Repeats all the measures after the last one, in every part, with everything in them:
        4 measures become 8, the second 4 a copy of the first, to be edited on their own.
    */
    void cloneMeasures();

    /** Takes out some measures, one after another, in every part, with everything in them and
        their repeat signs; the measures after them move up. Endings left without their other
        half are taken out. Returns false, changing nothing, if the score doesn't have them all,
        or they're all it has, as it keeps at least one.
    */
    bool removeMeasures (int first, int count);

    /** Puts empty measures in, in every part, before a barline: 0 for the start, getNumMeasures()
        for the end. The measures after them move on. Endings split by them are taken out. Returns
        false, changing nothing, if the score doesn't have the barline.
    */
    bool insertMeasures (int toBarline, int count);

    /** Moves some measures, one after another, in every part, with everything in them and their
        repeat signs, to before a barline: 0 for the start, getNumMeasures() for the end, counted
        as the measures are before they move. Endings left without their other half are taken
        out. Returns false, changing nothing, if the score doesn't have them all, or the barline's
        one of theirs, where they are already.
    */
    bool moveMeasures (int first, int count, int toBarline);

    /** The same, for some of the parts, by their numbers, or for all of them if they're all
        given. In some of the parts, measures go in, come out and move in just those parts, the
        others and the repeat signs staying as they are, and the score keeps its length: measures
        taken out leave empty ones at the end of those parts, and measures put in push those
        parts' last measures on, past the end, so the score gets as many more, empty in the other parts.
    */
    bool removeMeasures (int first, int count, const std::vector<int>& parts);
    bool insertMeasures (int toBarline, int count, const std::vector<int>& parts);
    bool moveMeasures (int first, int count, int toBarline, const std::vector<int>& parts);

    //==============================================================================
    /** Adds a note, as long as it asks, or as long as fits in what's left of the measure: the
        longest of a whole, dotted half, half, dotted quarter, quarter, dotted eighth, eighth, 16th
        32nd or 64th note that does. It takes the place
        of any notes it covers, and cuts short a longer note it starts during. The notes starting
        together all have the same length, and are all staccato or none are, so they take the new
        one's. Returns false if the score already has it, or its staff is taken by the measure's chord.

        Beats are counted from 0, and notes start on them or on a 64th note between them.
    */
    bool addNote (const Note&);

    /** Writes notes in one go, with ties to the notes they say, in place of everything on each of
        their staves for a stretch, in 64ths from the start of the score: notes starting in it are
        taken out, and one held over into it ends where it starts. Adds measures at the end, in
        every part, for any that go past it. Measures where a chord has the staff are left alone.
        What's cleared is in one of the staves' voices.
    */
    void placeNotes (int part, const std::array<std::optional<juce::Range<int>>, 2>& clearedByStaff, const std::vector<PlacedNote>&, int voice = 0);

    /** The notes starting at one point of one staff, lowest first. */
    const std::vector<music::Pitch>& getNotes (int part, Staff, int measure, double beat, int voice = 0) const;

    /** How many beats the notes starting at a point last, as they were added. A shorter time
        signature can leave less room than this, and they're shortened to fit when they're shown.
    */
    double getNoteLength (int part, Staff, int measure, double beat, int voice = 0) const;

    static constexpr double maxNoteLength = 4.0;

    /** Whether the notes starting at a point are staccato: played short and detached, with a dot
        over or under them. The notes starting together are all staccato, or none are.
    */
    bool isStaccato (int part, Staff, int measure, double beat, int voice = 0) const;

    /** Makes the notes starting at a point staccato, or not. Returns false, changing nothing, if
        no notes start there, or they're that way already.
    */
    bool setStaccato (int part, Staff, int measure, double beat, bool, int voice = 0);

    /** Whether the notes starting at a point have an articulation: tenuto, staccato or an accent.
        The notes starting together share them, as they do staccato, which for written notes is
        the same as isStaccato(). A tuplet's notes each have their own, and so do the notes a
        chord puts on a staff, by when they start.
    */
    bool hasArticulation (int part, Staff, int measure, double beat, int voice, music::Articulation) const;

    /** Marks the notes starting at a point with an articulation, or takes it off. Returns false,
        changing nothing, if no notes start there, or they're that way already.
    */
    bool setArticulation (int part, Staff, int measure, double beat, int voice, music::Articulation, bool);

    /** The tenuto and accent on the notes starting where a note does, which go with it when it's
        moved, as staccato does with the note itself.
    */
    std::vector<music::Articulation> getMovingArticulations (int part, const Note&) const;

    /** Puts articulations on the notes starting where a note does. */
    void addArticulations (int part, const Note&, const std::vector<music::Articulation>&);

    /** The bits of Measure::articulations, and of tuplets' and chords' notes, which have staccato
        among them too
    */
    static constexpr juce::uint8 tenutoBit = 1, accentBit = 2, staccatoBit = 4;

    /** The articulation bits of the notes a chord puts on a staff, starting at a beat */
    juce::uint8 getChordArticulations (int part, Staff, int measure, double beat) const;

    /** The longest note that's no longer than asked, and fits in the room there is, both in
        64th notes: a whole, dotted half, half, dotted quarter, quarter, dotted eighth, eighth, 16th,
        32nd or 64th note.
    */
    static int fitNoteLength (int slots, int room);

    //==============================================================================
    /** Where the notes starting at a point end: the measure and beat the next notes would start
        on, or nothing if that's past the end of the score.
    */
    std::optional<std::pair<int, double>> getFollowingBeat (int part, Staff, int measure, double beat, int voice = 0) const;

    /** Whether a note is tied to the note of the same pitch that starts just as it ends, which
        it's held on through. A tie can cross a barline.
    */
    bool isTied (int part, Staff, int measure, double beat, music::Pitch, int voice = 0) const;

    /** Ties two notes of the same pitch together, either way round, or unties them if they're
        tied. They have to follow one another: the second starting just as the first ends.
        Returns false, changing nothing, if they can't be tied.
    */
    bool toggleTie (int part, Staff, int measure, double beat, int otherMeasure, double otherBeat, music::Pitch, int voice = 0);

    //==============================================================================
    /** The lengths a tuplet's notes can be, in beats: half notes, quarters, eighths, 16ths and 32nds. */
    static constexpr std::array<double, 5> tupletNoteLengths { 2.0, 1.0, 0.5, 0.25, 0.125 };

    /** Writes a tuplet, in place of whatever's on its staff for as long as it lasts: notes
        starting then, and other tuplets it overlaps, are taken out, and a note held over into it
        ends where it starts. It has to start on a 64th note and end by the end of the measure, and
        its notes' length has to be one of tupletNoteLengths, and it has to have from
        Tuplet::minNotes to Tuplet::maxNotes notes. Returns false, changing nothing, if
        it can't go there, if the measure's chord has the staff, or if it's there already.
    */
    bool addTuplet (const Tuplet&);

    /** The tuplet on a staff that's playing at a point, from where it starts to where it ends,
        if one is: as long as the time signature has room for it.
    */
    std::optional<Tuplet> getTuplet (int part, Staff, int measure, double beat, int voice = 0) const;

    /** A staff's tuplets in a measure, in order, those the time signature has room for. */
    std::vector<Tuplet> getTuplets (int part, Staff, int measure, int voice = 0) const;

    /** Takes out the tuplet playing at a point. Returns false if there isn't one. */
    bool removeTuplet (int part, Staff, int measure, double beat, int voice = 0);

    //==============================================================================
    /** Writes a rest, as long as it asks, or as long as fits in what's left of the measure, the
        same lengths a note can be. It takes the place of whatever's on its staff while it lasts:
        notes and rests starting then, and tuplets it overlaps, are taken out, and a note or rest
        held over into it ends where it starts. Gaps between notes show rests anyway; one written
        this way shows as itself. Returns false, changing nothing, if it's there already, or the
        measure's chord has the staff.
    */
    bool addRest (int part, Staff, int measure, double beat, double length, int voice = 0);

    /** How many beats the rest written at a point lasts, as it was added, if one starts there. */
    std::optional<double> getRestLength (int part, Staff, int measure, double beat, int voice = 0) const;

    /** Takes out the rest written at a point. Returns false if there isn't one. */
    bool removeRest (int part, Staff, int measure, double beat, int voice = 0);

    /** Whether a staff has a note starting at a point on this line or space, whatever its sharp or flat. */
    bool hasNoteAt (int part, Staff, int measure, double beat, int step, int voice = 0) const;

    /** Removes the notes starting at a point on a line or space. Returns false if there weren't any. */
    bool removeNotesAt (int part, Staff, int measure, double beat, int step, int voice = 0);

    /** Removes one note starting at a point, of exactly this pitch, leaving any others on its line
        or space with another sharp or flat. Returns false if it wasn't there.
    */
    bool removeNote (int part, Staff, int measure, double beat, music::Pitch, int voice = 0);

    //==============================================================================
    /** Whether something selectable is written in a part, as it was selected. */
    bool hasItem (int part, const WrittenItem&) const;

    /** What's written of a part's selected notes, rests and tuplets, to write again elsewhere:
        each as long as it's shown, and notes tied to others of them still tied.
    */
    Passage getPassage (int part, const std::vector<WrittenItem>&) const;

    /** Takes out a part's selected notes, rests and tuplets. */
    void removeItems (int part, const std::vector<WrittenItem>&);

    /** Writes a passage into a part, starting at a point, in place of whatever's on each of the
        staves it has anything on for as long as it lasts. A note going over a barline goes on
        into the next measure, tied; a tuplet that would has to be left out. Measures are added
        at the end, in every part, for any of it that goes past it, and measures where a chord
        has the staff are left alone. Returns what it wrote, to select.
    */
    std::vector<WrittenItem> writePassage (int part, const Passage&, int measure, double beat);

    /** A passage with its notes moved up or down by lines and spaces, on their own staves,
        taking the key signature's sharps and flats where they go. Nothing if any would go
        outside the MIDI notes.
    */
    static std::optional<Passage> transpose (Passage, int steps, music::Key);

    /** A passage with its notes moved up or down by semitones, on their own staves, spelled in
        the key. Nothing if any would go outside the MIDI notes.
    */
    static std::optional<Passage> transposeSemitones (Passage, int semitones, music::Key);

    //==============================================================================
    /** The dynamic marked at a point of a part, if there's one there. Each part has its own
        dynamics, written between its staves, on a beat or halfway through one.
    */
    std::optional<music::Dynamic> getDynamic (int part, int measure, double beat) const;

    /** Marks a dynamic at a point of a part, replacing any already there, or takes it out. */
    void setDynamic (int part, int measure, double beat, std::optional<music::Dynamic>);

    /** The dynamic a part plays at, at a point: the last one marked there or before it, or none
        if there isn't one. Dynamics on beats a shorter time signature leaves out don't count.
    */
    std::optional<music::Dynamic> getDynamicInForce (int part, int measure, double beat) const;

    /** A part's crescendos and decrescendos, in order, as long as the score has room for: one
        running on past the end stops there. Ones starting on beats a shorter time signature
        leaves out aren't included, but are kept.
    */
    std::vector<HairpinMark> getHairpins (int part) const;

    /** Marks a crescendo or decrescendo, at least an eighth note long and no longer than the
        score has room for. It takes the place of the part's other hairpins it overlaps, including
        one starting at the same point.
    */
    void setHairpin (int part, const HairpinMark&);

    /** Takes out the hairpin starting at a point, if there is one. */
    void removeHairpin (int part, int measure, double beat);

    /** A part's slurs, in order, those whose last notes the score has room for. Ones starting
        on beats a shorter time signature leaves out aren't included, but are kept.
    */
    std::vector<SlurMark> getSlurs (int part) const;

    /** Marks a slur, from one note to a later one. It takes the place of the part's other slurs on
        its staff and in its voice that it overlaps, though one can end on the note the next
        starts on. Returns false, changing nothing, if it's no longer than nothing, or goes past
        the end of the score.
    */
    bool setSlur (int part, const SlurMark&);

    /** Takes out the slur starting at a point on a staff, in a voice, if there is one. */
    bool removeSlur (int part, Staff, int measure, double beat, int voice = 0);

    /** When a part's sustain pedal is down, in order. One put down and not lifted is held until
        it's put down again, or to the end of the score. Marks on beats a shorter time signature
        leaves out aren't included, but are kept.
    */
    std::vector<PedalSpan> getPedals (int part) const;

    /** Replaces a part's pedal marks, where the time signature shows them, with these. They're
        put down on a beat or a 64th note, and those lifted come up on one, or at the end of the
        score. One lifted where the next goes down is lifted and put straight down again.
    */
    void setPedals (int part, const std::vector<PedalSpan>&);

    /** How hard a part's notes are played at a point, as MIDI velocity. A dynamic sets it, until
        the next one. A hairpin moves it steadily from wherever it was to the next dynamic after
        it, getting there at the hairpin's end, or the dynamic, if that comes first. With no
        dynamic to aim for, one that's the wrong way, or another hairpin before it, it moves each
        beat towards the loudest or softest instead. After the hairpin it stays where the hairpin
        left it. Before any dynamic it's music::unmarkedVelocity.
    */
    int getVelocity (int part, int measure, double beat) const;

    //==============================================================================
    /** Whether a measure starts with a start repeat sign, or ends with an end repeat sign. Repeat
        signs are the score's, for every part alike, so the parts stay together.
    */
    bool hasRepeatStart (int measure) const;
    bool hasRepeatEnd (int measure) const;
    void setRepeatStart (int measure, bool);
    void setRepeatEnd (int measure, bool);

    /** Whether there are any repeat signs. */
    bool hasRepeats() const;

    /** Which ending a measure is in: 1 for a first ending, 2 for a second, or 0 for neither.
        Endings, like repeat signs, are the score's, for every part alike.
    */
    int getEnding (int measure) const;

    /** Whether there are any first and second endings. */
    bool hasEndings() const;

    /** The first and last measures of the ending a measure is in, if it's in one. */
    std::optional<std::pair<int, int>> getEndingSpan (int measure) const;

    /** The measures a first ending starting at a measure would take in: from it to the end repeat
        at or after it, or if there isn't one, to the end of the score, where an end repeat would
        be added. Nothing if they'd run into an ending already there.
    */
    std::optional<std::pair<int, int>> getFirstEndingFrom (int measure) const;

    /** Makes the measures from one to the end repeat after it a first ending, adding an end repeat
        at the end of the score if there isn't one, and puts a second ending just after it: as
        many new measures, in every part, with the first ending's music copied into them, to be
        edited on their own. The second time through, the music skips the first ending and plays
        the second. Returns false, changing nothing, if there's no room for one there.
    */
    bool addEndings (int firstMeasure);

    /** Takes out the first and second endings a measure is in, leaving their measures, and their
        music, as they are.
    */
    void removeEndings (int measure);

    /** The measures in the order they're played. The first time an end repeat is reached, the
        music goes back to the last start repeat before it, or if there isn't one since the last
        end repeat it went on past, to just after that, or the beginning; the second time, it
        goes on, skipping a first ending to its second ending.
    */
    std::vector<int> getPerformanceOrder() const;

    /** Makes another score this one as it's played: its measures in the order they're played,
        with what's repeated written out again, and no repeat signs, but its tempo going back to
        the score's where it went past one, as it does at them.
    */
    void writePerformance (Score&) const;

    //==============================================================================
    /** Where in a measure a rit. or an a tempo is marked, in beats, if it is. A measure can have
        one of each. They're the score's, over every part alike, as the parts keep together.
    */
    std::optional<double> getTempoMark (int measure, music::Tempo) const;

    /** Marks a rit. or an a tempo at a beat of a measure, moving it there if the measure has one,
        or takes it out.
    */
    void setTempoMark (int measure, music::Tempo, std::optional<double> beat);

    /** Whether there are any rit. or a tempo marks. */
    bool hasTempoMarks() const;

    /** How the score's beats are spread out in time as it plays. From a rit., it slows down
        steadily, by TempoMap::slowingPerMeasure each measure, until an a tempo, a repeat sign or
        the end puts it back to the score's tempo. An a tempo without a rit. before it changes
        nothing. While a note or rest with a fermata lasts, every part waits for it: the beats
        take music::fermataHold times as long.
    */
    TempoMap getTempoMap() const;

    //==============================================================================
    /** Whether a fermata's marked over what starts at a beat of a measure on a part's staff: a
        note, chord or rest, in either voice. One whose notes and rests there have gone doesn't
        count, and isn't shown, but is kept, as notes are in a shorter time signature.
    */
    bool hasFermata (int part, Staff, int measure, double beat) const;

    /** Marks a fermata over what starts at a beat on a staff, if anything does, or takes it out. */
    void setFermata (int part, Staff, int measure, double beat, bool);

    /** How many beats what starts at a beat on a staff lasts as it's played: the longest note,
        chord or rest starting there, in either voice, or 0 if nothing does.
    */
    double getLengthStartingAt (int part, Staff, int measure, double beat) const;

    /** Whether a part has any fermatas on a staff, in some measures. */
    bool hasFermatas (int part, Staff, juce::Range<int> measures) const;

    //==============================================================================
    /** The rolled chord marked at a beat of a measure in a part, if there is one: the notes
        starting there that it covers, on both staves, which are played one after another,
        from the bottom up. It's kept if the notes go, but only counts for the notes there.
    */
    std::optional<RollRange> getRoll (int part, int measure, double beat) const;

    /** The rolled chords marked in a measure, by beat */
    std::vector<std::pair<double, RollRange>> getRolls (int part, int measure) const;

    /** Marks a rolled chord at a beat, covering some of the notes there or all of them, or takes it out. */
    void setRoll (int part, int measure, double beat, std::optional<RollRange>);

    //==============================================================================
    /** The measure's chord, or null if it doesn't have one. A measure whose chords last half or
        a third of it has two or three, in order: the first's index 0, the second's 1, and the
        third's 2. One kept for a time signature it fits isn't there till then.
    */
    const MeasureChord* getChord (int part, int measure, int index = 0) const;

    /** How many chords a measure has, one after another: 1, or 2 halves, or 3 thirds. */
    int getNumChords (int part, int measure) const;

    /** Whether a measure has two or three chords, each lasting part of it */
    bool hasSeveralChords (int part, int measure) const { return getNumChords (part, measure) > 1; }

    /** How many chords share a measure with one dividing it so in the time signature: its
        division, or 1, if they don't fit
    */
    int getDivision (const MeasureChord&, int measure) const noexcept;

    /** Whether measures can be divided into so many chords in the time signature: halves in 2/4
        and 4/4, thirds in 3/4
    */
    bool canDivide (int division, int measure) const noexcept;

    /** Which of a measure's chords is playing at a beat: 0 for the first, 1 for the second... */
    int getChordIndexAt (int part, int measure, double beat) const;

    /** How long a chord lasts in its measure, in 64ths: all of it, half or a third. */
    int getChordSlots (const MeasureChord&, int measure) const;

    /** Where one of a measure's chords starts, in 64ths from the start of the measure, of so
        many sharing it
    */
    int getChordStart (int measure, int index, int numChords) const noexcept { return index * getSlotsPerMeasure (measure) / juce::jmax (1, numChords); }

    /** Sets or removes a measure's chord, or one of its two halves'. A chord with notes replaces
        the quarter notes on its staff, and hides the ones on the alternate staff, if there is one.
    */
    void setChord (int part, int measure, std::optional<MeasureChord>, int index = 0);

    /** Sets a part's chords one after another, from one measure on, as setChord() does, each in
        a measure, or as many as its rhythm takes, if that's more, adding measures at the end, in
        every part, for any that don't fit. A chord's number in chordMeasures, if there is one,
        multiplies them, as for a chord saved tied over that many measures, which is tied over all
        of them if it can be, the rhythm starting again in each.
        A chord lasting half, a third or a quarter of a measure, where the time signature has
        them, goes in that part of a measure, its position in chordPositions, the next ones
        going on in the same measure while they're later parts of it; parts none go in are rests.
        Where the time signature doesn't have them, it lasts a measure, as others do.
    */
    void setChords (int part, int firstMeasure, const std::vector<MeasureChord>&,
                    const std::vector<int>& chordMeasures = {}, const std::vector<int>& chordPositions = {});

    /** How many measures chords take, one after another, as setChords() writes them from a measure */
    int getChordsLength (int firstMeasure, const std::vector<MeasureChord>&, const std::vector<int>& chordMeasures = {},
                         const std::vector<int>& chordPositions = {}) const;

    /** Sets the chord that starts in a measure, or in one of its halves, as the chord window
        does: with a rhythm that takes more than one measure, in as many, one after another,
        adding measures at the end, in every part, if they're needed; and one tied over several
        measures in all of them, still tied, if it can be. With none, takes it out of all the
        measures it was in, or leaves its half with rests, or with nothing in the other half
        either, leaves the measure without a chord.

        Its length can change. Made shorter, the measures or halves it no longer takes keep it,
        each as a chord of its own, as long as it is now; so does the other half, for the first
        chord given notes in a measure split in two. Made longer, it takes the place of the
        chords in the halves or measures it takes now.
    */
    void writeChord (int part, int firstMeasure, std::optional<MeasureChord>, int index = 0);

    /** Whether writing a chord in place of one of a measure's chords, as writeChord() does, would
        take out other chords with notes, in the other half or in measures it now takes, that
        aren't the same as the one it replaces. The measures with them, in order.
    */
    std::vector<int> getChordsReplacedBy (int part, int measure, int index, const MeasureChord&) const;

    /** The measures the chord in a measure is in, as the first and how many: those its rhythm
        takes, from the first of them, as far as they all have it, or those it's tied over from
        and to; or just the measure, for one lasting half of it. Changing the chord changes it in
        all of them.
    */
    std::pair<int, int> getChordSpan (int part, int measure, int index = 0) const;

    /** Whether a measure's chord is tied over to the next measure's, which has the same chord,
        written the same way, so they're one chord.
    */
    bool isChordTiedOver (int part, int measure) const;

    /** Whether chords written on a staff in some of a part's measures would take the place of
        anything there: a chord with notes, or notes on that staff, or, while the part's alternate
        staff shows something, on the other one, which they'd hide. Notes past the end of a
        shorter time signature's measures count too. Measures past the end don't.
    */
    bool chordsWouldReplace (int part, int firstMeasure, int count, Staff) const;

    /** Takes out a measure's chord, and puts these notes on its staves instead of anything they
        had, e.g. to write the chord's notes out one by one, so they can be changed on their own.
    */
    void replaceChordWithNotes (int part, int measure, const std::vector<Note>&);

    /** The notes and names of a measure's chord in the current key, if it has any notes. */
    std::optional<music::Chord> getChordNotes (int part, int measure, int index = 0) const;

    /** How long a chord's notes are written, in 64ths, in this time signature: the length chosen
        for it, if it fits in the chord, or the longest that does. Without one chosen, a block or
        rolled chord lasts the chord, a measure or half of one, and the others' notes are
        quarters, or eighths or 16ths if there are too many notes for quarters to fit.
    */
    int getChordNoteLength (const MeasureChord&, int measure) const;

    /** The notes and names a chord would have in this score's key, if it has any notes. */
    std::optional<music::Chord> getChordNotes (const MeasureChord&) const;

    /** Adds a note to a chord, or takes it out, in this score's key, as setting the chord's notes
        on the piano does.
    */
    void toggleChordNote (MeasureChord&, int midiNote) const;

    /** Whether a measure's chord puts notes on a staff, as the chord or the alternate staff. */
    bool chordUsesStaff (int part, int measure, Staff) const;

    /** Adds a note to a measure's chord, or one of its halves', or takes it out if it's already
        there, as setting the chord's notes on the piano does. A measure without a chord gets one
        in the given style.
    */
    void toggleChordNote (int part, int measure, int midiNote, const ChordStyle& styleForNewChord, int index = 0);

    /** Adds a note to the notes a measure's chord puts on its alternate staff, or takes it out if
        it's already there. From then on the alternate staff keeps these notes, until the chord changes.
    */
    void toggleAlternateNote (int part, int measure, const music::KeyboardNote&, int index = 0);

    /** The notes a measure's chord puts on its alternate staff. */
    std::vector<music::Tone> getAlternateTones (int part, int measure, int index = 0) const;

    /** Picks a new order for a measure's chord to play its notes in, if it's a Random chord. */
    void reshuffle (int part, int measure, int index = 0);

    //==============================================================================
    /** Whether a part has any quarter notes, even ones hidden by the time signature or the
        alternate staff, or any chords with notes.
    */
    bool hasNotes (int part) const;

    /** Whether a measure shows only rests, in every part: no notes where the time signature
        shows them, and no chord with notes.
    */
    bool isMeasureEmpty (int measure) const;

    /** Whether a part has nothing in it at all: no notes, chords, dynamics, hairpins or pedal marks. */
    bool isPartEmpty (int part) const;

    /** Whether a part has any chords with notes. */
    bool hasChords (int part) const;

    /** Gives one part the other's chord progression: measure by measure, the same chords, or
        none, and no quarter notes of its own. Its alternate staff setting and its dynamics stay
        as they are; notes set by hand on the alternate staff come too if both parts' alternate
        staffs are the same.
    */
    void copyChords (int fromPart, int toPart);

    //==============================================================================
    /** Replaces the score with a new, empty one, with two empty parts. They keep the ids the
        first two parts had, as being the same parts, emptied.
    */
    void clear();

    /** The whole score, as JSON to save in a file. With the parts' ids, it's the score exactly
        as it is, e.g. for undoing back to it; a file doesn't need them.
    */
    juce::var toJSON (bool withPartIds = false) const;

    /** Replaces the score with one saved by toJSON(). Anything missing or out of range falls
        back to its default, so a damaged file loads as much as it can.

        Parts saved with their ids get them back. Ones without, as in a file, take the id of the
        part that was at their place, as being the same parts with new music, or new ones.
    */
    juce::Result loadJSON (const juce::var&);

private:
    /** What happens to the sustain pedal at a 64th note: it comes up, then goes down, or both. */
    static constexpr juce::uint8 pedalUp = 1, pedalDown = 2;

    /** A hairpin, where it starts: which it is and how many 64th notes it lasts. */
    struct HairpinStart
    {
        music::Hairpin type;
        int length;

        bool operator== (const HairpinStart&) const = default;
    };

    /** A slur, where it starts: which voice it's over, and how many 64th notes it is to where its last note starts. */
    struct SlurStart
    {
        int voice = 0;
        int length;

        bool operator== (const SlurStart&) const = default;
    };

    /** Where a staff's voice is kept in a measure's notes, lengths, ties, staccato, rests and
        tuplets: the treble's first voice, the bass's, the treble's second, then the bass's.
    */
    static constexpr int numLanes = 2 * numVoices;

    static size_t getLane (Staff staff, int voice) noexcept
    {
        return (size_t) staff + 2 * (size_t) juce::jlimit (0, numVoices - 1, voice);
    }

    struct Measure
    {
        Measure()
        {
            for (auto& staffLengths : lengths)
                staffLengths.fill (slotsPerBeat);
        }

        // By 64th note: the notes starting there, how many 64ths they last, which are tied to the
        // next, and whether they're staccato
        std::array<std::array<std::vector<music::Pitch>, maxSlotsPerMeasure>, numLanes> notes;
        std::array<std::array<int, maxSlotsPerMeasure>, numLanes> lengths;
        std::array<std::array<std::vector<music::Pitch>, maxSlotsPerMeasure>, numLanes> ties;
        std::array<std::array<bool, maxSlotsPerMeasure>, numLanes> staccato {};
        std::array<std::array<juce::uint8, maxSlotsPerMeasure>, numLanes> articulations {};     // tenutoBit and accentBit, for the notes starting there
        std::array<std::array<juce::uint8, maxSlotsPerMeasure>, 2> chordArticulations {};      // by staff, for the notes the chord puts there, starting at each 64th
        std::array<std::array<int, maxSlotsPerMeasure>, numLanes> rests {};      // how many 64ths a rest written there lasts, or 0
        std::array<std::optional<music::Dynamic>, maxSlotsPerMeasure> dynamics;      // by 64th note, for both staves
        std::array<std::optional<HairpinStart>, maxSlotsPerMeasure> hairpins;      // starting at each 64th
        std::array<std::array<std::optional<SlurStart>, maxSlotsPerMeasure>, 2> slurs;     // by staff, starting at each 64th
        std::array<juce::uint8, maxSlotsPerMeasure> pedalMarks {};                 // at each 64th: pedalUp, then pedalDown, or neither
        std::array<std::array<bool, maxSlotsPerMeasure>, 2> fermatas {};          // by staff, over what starts at each 64th
        std::array<std::optional<RollRange>, maxSlotsPerMeasure> rolls {};       // a rolled chord's mark, at each 64th
        std::optional<MeasureChord> chord;          // the measure's, or its first half's or third's
        std::optional<MeasureChord> secondChord;    // the second half's or third's, when the first lasts half or a third of the measure
        std::optional<MeasureChord> thirdChord;     // the last third's, or the third quarter's
        std::optional<MeasureChord> fourthChord;    // the last quarter's, when the first lasts a quarter

        static constexpr int maxChords = maxChordsPerMeasure;

        std::optional<MeasureChord>& getChord (int index) noexcept { return *getChords()[(size_t) juce::jlimit (0, maxChords - 1, index)]; }
        const std::optional<MeasureChord>& getChord (int index) const noexcept { return *getChords()[(size_t) juce::jlimit (0, maxChords - 1, index)]; }

        /** All three, in order, whether they're there or not */
        std::array<std::optional<MeasureChord>*, maxChords> getChords() noexcept { return { &chord, &secondChord, &thirdChord, &fourthChord }; }
        std::array<const std::optional<MeasureChord>*, maxChords> getChords() const noexcept { return { &chord, &secondChord, &thirdChord, &fourthChord }; }

        /** Whether any of its chords has notes */
        bool hasChordNotes() const
        {
            const auto chords = getChords();
            return std::any_of (chords.begin(), chords.end(), [] (const auto* c) { return c->has_value() && (*c)->hasNotes(); });
        }

        /** Takes out all its chords */
        void clearChords() noexcept
        {
            chord.reset();
            secondChord.reset();
            thirdChord.reset();
            fourthChord.reset();
            chordArticulations = {};
        }

        /** A tuplet, where it starts: its notes' length in 64ths, their pitches and whether they're staccato */
        struct TupletNotes
        {
            int noteLength = 4;
            std::vector<music::Pitch> pitches;
            bool staccato = false;
            std::vector<juce::uint8> articulations;     // each note's, or none

            /** How many 64ths it lasts */
            int getLength() const noexcept { return Tuplet::getNormalCount ((int) pitches.size()) * noteLength; }

            bool operator== (const TupletNotes&) const = default;
        };

        std::array<std::array<std::optional<TupletNotes>, maxSlotsPerMeasure>, numLanes> tuplets;     // by the 64th each starts at

        /** Takes out a staff's tuplets that play during a stretch, in 64ths from the start of the measure. */
        void removeTuplets (Staff staff, int from, int to, int voice = 0)
        {
            auto& staffTuplets = tuplets[getLane (staff, voice)];

            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (const auto& tuplet = staffTuplets[(size_t) slot]; tuplet.has_value() && slot < to && slot + tuplet->getLength() > from)
                    staffTuplets[(size_t) slot].reset();
        }

        /** Whether one of its staves' voices has any notes, tuplets or rests written in, kept or not */
        bool hasAnythingIn (size_t lane) const
        {
            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (! notes[lane][(size_t) slot].empty() || rests[lane][(size_t) slot] > 0 || tuplets[lane][(size_t) slot].has_value())
                    return true;

            return false;
        }

        /** Takes out all of a staff's notes, in both its voices. */
        void clearNotes (Staff staff)
        {
            for (int voice = 0; voice < numVoices; ++voice)
            {
                const auto lane = getLane (staff, voice);

                for (auto& slot : notes[lane])
                    slot.clear();

                for (auto& slot : ties[lane])
                    slot.clear();

                lengths[lane].fill (slotsPerBeat);
                staccato[lane].fill (false);
                articulations[lane].fill (0);
                rests[lane].fill (0);

                for (auto& tuplet : tuplets[lane])
                    tuplet.reset();
            }
        }

        /** Makes room on a staff for something lasting from one 64th to another: rests starting
            then go, and one held over into it ends where it starts.
        */
        void clearRests (Staff staff, int from, int to, int voice = 0)
        {
            auto& staffRests = rests[getLane (staff, voice)];

            for (int slot = 0; slot < juce::jmin (to, maxSlotsPerMeasure); ++slot)
            {
                if (staffRests[(size_t) slot] == 0)
                    continue;

                if (slot >= from)
                    staffRests[(size_t) slot] = 0;
                else if (slot + staffRests[(size_t) slot] > from)
                    staffRests[(size_t) slot] = fitNoteLength (from - slot, from - slot);
            }
        }
    };

    /** The repeat signs at a measure's start and end, the ending it's in, and its tempo marks. */
    struct RepeatSigns
    {
        bool start = false, end = false;
        int ending = 0;             // 1 for a first ending, 2 for a second
        int ritardando = -1;        // the 64th of the measure a rit. is marked at, or -1
        int aTempo = -1;            // and an a tempo
        bool tempoResets = false;   // in a performance, whether the tempo goes back to the score's as the measure starts, as it went past a repeat sign
        int beatsPerMeasure = 0;    // the time signature it changes to, as it starts, or 0
    };

    struct Part
    {
        int id = 0;
        std::vector<Measure> measures = std::vector<Measure> (initialMeasures);
        music::AlternateStaff alternateStaff = music::AlternateStaff::none;
    };

    Measure& getMeasure (int part, int measure);
    const Measure& getMeasure (int part, int measure) const;

    /** Adds a note as addNote() does, without saying so. */
    bool putNote (const Note&);

    /** Writes a chord in so many measures, or as many as its rhythm takes, if that's more, from
        one, its rhythm starting again in the measures after it takes, adding measures at the end
        for any that don't fit, without saying so. Returns how many it took.
    */
    int putChord (int part, int firstMeasure, const MeasureChord&, int numMeasures = 1);

    /** How many measures setChords() puts a chord in, as the index'th of them: one, or its
        rhythm's measures if that's more, for each of the measures it was tied over.
    */
    int getChordMeasures (const MeasureChord&, int measure, const std::vector<int>& chordMeasures, size_t index) const;

    /** Where setChords() puts each chord: how many measures from the first, and in how many, or
        for one in part of a measure, which part
    */
    struct PlacedChord
    {
        int measure = 0;
        int numMeasures = 1;
        std::optional<int> position;
    };

    std::vector<PlacedChord> placeChords (int firstMeasure, const std::vector<MeasureChord>&, const std::vector<int>& chordMeasures,
                                          const std::vector<int>& chordPositions, int& length) const;

    /** How many measures a chord takes in its rhythm, or one without one */
    int getRhythmMeasureCount (const MeasureChord&, int measure) const;

    /** How many of a measure's chords show in the time signature */
    int getNumChords (const Measure&, int measure) const noexcept;

    /** Keeps a measure's chords as they can be: two halves or three thirds, each on its own staff, or one chord, and
        each as its type and length allow. One's Random order is made again, if it's asked for.
    */
    void tidyMeasureChords (Measure&, int measure, int reshuffleIndex = -1);
    void tidyOneChord (MeasureChord&, int measure, bool reshuffleRandomOrder);

    /** A measure's chord made to last a measure again, and not tied, when the measure before it
        that it was tied over from, or that it lasted two measures with, has another chord now.
    */
    void untieOrphanedChord (int part, int measure);

    /** After the key changes: chords follow their numerals, or with the key they were in, keep
        their notes, their numerals written again for the new key; and notes set on the piano keep
        their pitches, described again in the new key.
    */
    void followKeyChange (std::optional<music::Key> keepNotesFrom = {});

    /** Lets go of ties whose notes aren't there any more, or don't follow one another now,
        after tidying the voices.
    */
    void pruneTies();

    /** Moves what's in a staff's second voice up into its first, wherever the first has nothing
        while it lasts: a note, a tuplet or a rest written in. So a second voice is only where
        it's needed, and goes once what it was under is taken out. A note tied from the second
        voice stays with the one it's tied from.
    */
    void tidyVoices();

    /** Whether some of a part's notes and tuplets have a slur's first and last notes among them */
    bool hasSlurEnds (int part, const std::vector<WrittenItem>&, const SlurMark&) const;

    /** Moves the notes and tuplets in a staff's first voice that play during a stretch of a
        measure, in 64ths, to its second, without saying so.
    */
    void moveFirstVoiceDown (int part, Staff, int measure, int from, int to);

    /** Moves a staff's note, tuplet or rest written in, starting at a 64th of a measure, from one
        voice to the other, with its ties and staccato.
    */
    static void moveToVoice (Measure&, Staff, int slot, int fromVoice, int toVoice);

    /** Takes out endings that aren't paired any more: a first ending that doesn't end with an end
        repeat, or doesn't have a second ending just after it, and a second ending without a first
        just before it. Their measures stay as they are.
    */
    void tidyEndings();

    /** Takes out changes of time signature to the one already in force, and tidies each
        measure's chords for its time signature. A change marked on the first measure becomes
        the opening time signature.
    */
    void tidyTimeSignatures();

    /** Where the articulation bits are kept for the notes starting at a point, and whether
        staccato is among them, rather than kept as written notes' is, or nothing if no notes
        start there.
    */
    struct ArticulationBits
    {
        juce::uint8* bits = nullptr;                        // a written note's or a chord's
        std::vector<juce::uint8>* tupletBits = nullptr;     // or a tuplet's notes', with which this is
        int tupletIndex = 0, tupletNotes = 0;
        bool* tupletStaccato = nullptr;                     // and whether it's staccato all through

        bool keepsStaccato() const noexcept { return tupletBits != nullptr || tupletStaccato != nullptr || isChord; }
        bool isChord = false;

        juce::uint8 get() const noexcept
        {
            return bits != nullptr ? *bits
                 : juce::isPositiveAndBelow (tupletIndex, (int) tupletBits->size()) ? (*tupletBits)[(size_t) tupletIndex] : (juce::uint8) 0;
        }

        void set (juce::uint8 value) const
        {
            if (bits != nullptr)
                *bits = value;
            else
            {
                tupletBits->resize ((size_t) tupletNotes);
                (*tupletBits)[(size_t) tupletIndex] = value;
            }
        }
    };
    std::optional<ArticulationBits> findArticulationBits (int part, Staff, int measure, double beat, int voice);

    /** Marks every measure with its time signature, as a change, so each keeps it as measures
        move, come and go; tidyTimeSignatures() takes the ones that change nothing out again.
    */
    void spellOutTimeSignatures();

    static int toSlot (double beat) { return (int) std::lround (beat * slotsPerBeat); }
    static double toBeats (int slots) { return (double) slots / slotsPerBeat; }
    std::optional<std::pair<int, int>> getFollowingSlot (int part, Staff, int measure, int slot, int voice = 0) const;

    /** Clears a stretch of a staff, in 64ths from the start of the score, for something to be
        written there: what starts in it is taken out, and a note, rest or tuplet held over into
        it ends where it starts, or goes.
    */
    void clearStretch (int part, Staff, juce::Range<int>, int voice = 0);

    std::vector<Part> parts;
    std::vector<RepeatSigns> repeats = std::vector<RepeatSigns> (initialMeasures);     // for each measure
    int nextPartId = 1;
    int keyIndex = 0;
    bool minor = false;
    int openingBeatsPerMeasure = 4;
    double beatsPerMinute = 120.0;
    juce::String name;
    juce::Random random;
};
