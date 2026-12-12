#pragma once

#include "Score.h"

enum class Duration { whole, dottedHalf, half, quarter, eighth, sixteenth, thirtySecond, dottedQuarter, dottedEighth, sixtyFourth };

/** Whether a note or rest is written with a dot after it, making it half as long again. */
bool isDotted (Duration);

/** A note, chord or rest on one staff. */
struct StaffEvent
{
    double onset = 0.0;                 // in beats from the start of the measure
    Duration duration = Duration::quarter;
    std::vector<music::Tone> tones;     // empty for a rest
    bool rolled = false;
    bool centred = false;               // written in the middle of the measure rather than at its onset
    bool staccato = false;              // played short and detached, with a dot over or under it
    std::optional<double> tupletStart; // for one of a tuplet's notes, when the tuplet starts, in beats
    int tupletNotes = 0;                // and how many notes it has
    bool writtenRest = false;           // a rest written in, rather than one filling a gap between notes
    bool tenuto = false;                // held a little longer and louder, with a line over or under it
    bool accent = false;                // played a dynamic louder, with a wedge over or under it

    bool isRest() const noexcept { return tones.empty(); }

    /** How many beats it lasts as it's played: as long as its duration, or for a tuplet's
        note, its share of the tuplet: two thirds as long for a triplet's.
    */
    double getPlayedBeats() const noexcept;
};

/** What one staff has in one measure. */
struct StaffContent
{
    /** Quarter notes, the measure's chord, or the notes its chord puts on the alternate staff. */
    enum class Source { notes, chord, alternate };

    Source source = Source::notes;

    /** Where a measure's halves or thirds have chords on different staves, what the staff has
        from where each changes, by when that is, in beats: the chord's in some, and the
        alternate staff's, or rests, in the others.
    */
    std::vector<std::pair<double, Source>> laterSources;

    /** What the staff has at a point in the measure, in beats */
    Source getSourceAt (double beat) const noexcept
    {
        auto result = source;

        for (const auto& [from, later] : laterSources)
            if (beat >= from - 1.0e-9)
                result = later;

        return result;
    }
    std::vector<StaffEvent> events;     // in time order
    int notesPerBeat = 1;               // 2 for eighths, 4 for 16ths, 8 for 32nds and 16 for 64ths

    /** The notes tied to the next note of the same pitch, by when they start, in beats. */
    std::vector<std::pair<double, music::Pitch>> tiedNotes;

    /** The tuplets written on it, in order. Their notes are among the events. */
    std::vector<Tuplet> tuplets;

    /** Which of the staff's voices it is: 0 for the first, 1 for the second. */
    int voice = 0;

    /** Which way its stems go, where the staff has two voices in the measure: up for the first,
        and down for the second, whose rests go lower, the first's higher. Nothing for a staff
        with one voice, its stems going whichever way suits its notes.
    */
    std::optional<bool> stemsUp;

    /** Whether it shares its staff with another voice */
    bool hasOtherVoice() const noexcept { return stemsUp.has_value(); }
};

/** Everything written in a measure, worked out from the score. */
struct MeasureContent
{
    /** One of the measure's chords with notes, and when it plays */
    struct ChordPlayed
    {
        music::Chord chord;
        ChordStyle style;
        double onset = 0.0;     // in beats from the start of the measure
        double beats = 4.0;     // how long it lasts: the measure, or half of it
        int index = 0;          // which of the measure's chords it is: 1 for the second half's
    };

    std::array<StaffContent, 2> staves;

    /** Each staff's second voice, where it has anything in the measure: notes, tuplets or rests
        written in, with rests in the gaps between them. A staff whose measure has a chord has
        none shown.
    */
    std::array<std::optional<StaffContent>, 2> secondVoices;

    /** A staff's voices, the first, and the second if it has one in the measure */
    std::vector<const StaffContent*> getVoices (Staff staff) const
    {
        std::vector<const StaffContent*> voices { &staves[(size_t) staff] };

        if (const auto& second = secondVoices[(size_t) staff])
            voices.push_back (&*second);

        return voices;
    }
    std::vector<ChordPlayed> chords;     // the measure's chord, or its two halves', those with notes

    /** The chord playing at a beat, if there's one with notes then. */
    const ChordPlayed* getChordAt (double beat) const;
};

/** What one part has in one measure. */
MeasureContent getMeasureContent (const Score&, int part, int measure);

/** The notes an arpeggio's or Random chord's notes can be moved to with the Edit tool, in order of
    pitch: the chord's own, in every octave. None for a block or rolled chord, or a measure
    without a chord. For a measure with two chords, the first half's, or the second's.
*/
std::vector<music::Tone> getChordNoteChoices (const Score&, int part, int measure, int index = 0);

/** A chord written as one note filling the measure: a whole note in 4/4, a dotted half in 3/4
    and a half in 2/4.
*/
Duration getFullMeasureDuration (int beatsPerMeasure);

/** The longest note that lasts no longer than this many beats: a 64th, 32nd, 16th, eighth, dotted
    eighth, quarter, dotted quarter, half, dotted half or whole note.
*/
Duration getDurationForBeats (double beats);

/** How many quarter-note beats a note or rest lasts. */
double getBeats (Duration);
