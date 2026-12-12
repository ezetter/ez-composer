#include "StaffView.h"

#include "EraserButton.h"
#include "NoteLengthPicker.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace
{
    // The size of a staff space in pixels. All the other dimensions here are in staff spaces.
    constexpr float staffSpace = 12.0f;

    // Clicking on a note written in, or a little above or below it. In lines and spaces up or
    // down from the middle of its notehead (half a staff space each): this near selects it, and
    // from there out to semitoneReach puts in the note a semitone above or below it. Across, the
    // point has to be this many staff spaces from the middle of the notehead, or nearer.
    constexpr float noteheadReach = 0.6f;
    constexpr float semitoneReach = 1.2f;
    constexpr float noteheadReachAcross = 0.8f;

    // Horizontal layout
    constexpr float systemLeft = 3.0f;          // where the staff lines start, just right of the brace
    constexpr float clefLeft = systemLeft + 0.8f;
    constexpr float keySignatureLeft = clefLeft + 3.6f;
    constexpr float measurePadding = 2.5f;      // from a barline to the first beat's centre (at least), and after the last slot
    constexpr float minMeasureWidth = 12.0f;
    constexpr float rightMargin = 2.0f;

    // Vertical layout
    constexpr float staffHeight = 4.0f;
    constexpr float staffGap = 7.0f;            // from the treble staff's bottom line to the bass staff's top line
    constexpr float tempoFontHeight = 15.0f;
    constexpr float fermataRoom = 2.0f;         // made over the treble staff, or under the bass, for fermatas, in staff spaces
    constexpr float noteRoom = 6.0f;            // above and below the system, for clicking in notes on ledger lines

    // Above the staves: the chord names, just clear of the notes, with the chord buttons over them.
    // The margins grow when the music reaches further, and are always tall enough to click in
    // ledger-line notes.
    constexpr float minMarginAbove = noteRoom + 1.0f;
    constexpr float minMarginBelow = noteRoom;
    constexpr float chordNameHeight = 1.2f;     // from the chord name's baseline to just over its top
    constexpr float chordButtonHeight = 2.0f;
    constexpr float pageLineMarginAbove = 5.5f, pageLineMarginBelow = 5.0f;     // on the score page, so its lines are closer
    constexpr float compactPageLineMargin = 3.4f;
    constexpr float compactMargin = 4.5f;       // above and below the system without the chord buttons and numerals, still with room for notes on two ledger lines

    // Line thicknesses and notehead metrics, from Bravura's metadata
    constexpr float staffLineThickness = 0.13f;
    constexpr float thinBarlineThickness = 0.16f;
    constexpr float thickBarlineThickness = 0.5f;
    constexpr float thinThickBarlineSeparation = 0.4f;
    constexpr float repeatDotRadius = 0.22f;
    constexpr float repeatDotSeparation = 0.45f;       // between the dots and the thin line
    constexpr float repeatSignWidth = thickBarlineThickness + thinThickBarlineSeparation + thinBarlineThickness
                                    + repeatDotSeparation + 2.0f * repeatDotRadius + 0.5f;     // and room after it
    constexpr float timeSignatureChangeWidth = 3.0f;   // a change of time signature at the start of a measure, before any start repeat
    constexpr float timeSignatureChangeInset = 0.7f;   // from the barline to the time signature's left
    constexpr float legerLineThickness = 0.16f;
    constexpr float legerLineExtension = 0.4f;
    constexpr float stemThickness = 0.12f;
    constexpr float stemAttachmentOffset = 0.168f;    // from a notehead's centre to where its stem joins
    constexpr float stemLength = 3.5f;
    constexpr float beamThickness = 0.5f;
    constexpr float beamSpacing = 0.25f;

    // A staff position counts lines and spaces up from the staff's bottom line: 0 is the bottom
    // line, 1 the space above it, 8 the top line, and negative positions are below the staff.
    constexpr int middleLine = 4;
    constexpr int topLine = 8;

    // How far clicks can reach on each staff. There's room for five ledger lines above and below
    // the system, and clicks between the staves go to the nearer one.
    constexpr int maxLedgerLines = 5;
    constexpr int highestTreblePosition = topLine + 2 * maxLedgerLines;    // B6
    constexpr int lowestTreblePosition = -(int) staffGap;                   // E3
    constexpr int highestBassPosition = topLine + (int) staffGap;           // A4
    constexpr int lowestBassPosition = -2 * maxLedgerLines;                 // D1

    const juce::Colour inkColour { 0xff1b1b1b };
    const juce::Colour hoverColour { 0x992f7de1 };
    const juce::Colour removalColour { 0xffd8413a };
    const juce::Colour editColour { 0xff2f7de1 };
    const juce::Colour playbackColour { 0x2e4a8fe0 };
    const juce::Colour selectionColour { 0xff2f5fd0 };
    const juce::Colour numeralColour { 0xff2848b0 };
    const juce::Colour measureNumberColour { 0xff8c8c8c };

    int getBottomLineStep (Staff staff)
    {
        return staff == Staff::treble ? 30     // E4
                                      : 18;    // G2
    }

    float getBeatWidth (int notesPerBeat)
    {
        return notesPerBeat >= 16 ? 30.0f : notesPerBeat >= 12 ? 23.0f : notesPerBeat >= 8 ? 17.0f : notesPerBeat >= 6 ? 13.0f : notesPerBeat >= 4 ? 10.0f : notesPerBeat == 3 ? 8.0f : notesPerBeat == 2 ? 6.4f : 5.0f;
    }

    /** How wide a measure is, but for room for an end repeat: as wide as its beats need, with room
        before the first, including any for a start repeat, and at least the narrowest a measure
        goes, with that room too.
    */
    float getMeasureWidth (int beatsPerMeasure, int notesPerBeat, float padding, float startRoom)
    {
        return juce::jmax (minMeasureWidth * staffSpace + startRoom,
                           padding + measurePadding * staffSpace
                               + ((float) beatsPerMeasure - 1.0f / (float) notesPerBeat) * getBeatWidth (notesPerBeat) * staffSpace);
    }

    bool isLine (int staffPosition)
    {
        return music::mod (staffPosition, 2) == 0;
    }

    /** Where a staccato dot goes on notes from one staff position to another, with their stem
        up or down: on the side away from the stem, a space past the notehead at that end, but in
        a space rather than on a line, whether it's one of the staff's or a ledger line the notes
        need, so a dot past a note on a line goes in the space beyond the one the notehead's in.
    */
    int getStaccatoDotPosition (int lowest, int highest, bool stemUp)
    {
        const auto direction = stemUp ? -1 : 1;
        const auto position = (stemUp ? lowest : highest) + 2 * direction;
        const auto onLine = isLine (position) && position >= juce::jmin (0, lowest) && position <= juce::jmax (topLine, highest);
        return onLine ? position + direction : position;
    }

    bool hasStem (Duration duration)
    {
        return duration != Duration::whole;
    }

    /** How many flags a note has on its own, or beams when it's beamed: 1 for an eighth, 2 for a 16th, 3 for a 32nd and 4 for a 64th. */
    int getFlagCount (Duration duration)
    {
        return duration == Duration::eighth || duration == Duration::dottedEighth ? 1
             : duration == Duration::sixteenth ? 2
             : duration == Duration::thirtySecond ? 3
             : duration == Duration::sixtyFourth ? 4
                                                  : 0;
    }

    /** How much longer than usual a stem with flags is, in staff spaces, so they fit */
    float getExtraStemLength (int flags)
    {
        return flags == 4 ? 2.0f : flags == 3 ? 1.25f : flags == 2 ? 0.5f : 0.0f;
    }

    juce::juce_wchar getNoteheadGlyph (Duration duration)
    {
        switch (duration)
        {
            case Duration::whole:        return Smufl::noteheadWhole;
            case Duration::dottedHalf:
            case Duration::half:         return Smufl::noteheadHalf;
            case Duration::dottedQuarter:
            case Duration::quarter:
            case Duration::dottedEighth:
            case Duration::eighth:
            case Duration::sixteenth:
            case Duration::thirtySecond:
            case Duration::sixtyFourth: break;
        }

        return Smufl::noteheadBlack;
    }

    float getNoteheadWidth (Duration duration)
    {
        return duration == Duration::whole ? 1.688f : 1.18f;
    }

    juce::juce_wchar getRestGlyph (Duration duration)
    {
        switch (duration)
        {
            case Duration::whole:        return Smufl::restWhole;
            case Duration::dottedHalf:
            case Duration::half:         return Smufl::restHalf;
            case Duration::dottedQuarter:
            case Duration::quarter:      return Smufl::restQuarter;
            case Duration::dottedEighth:
            case Duration::eighth:       return Smufl::rest8th;
            case Duration::sixteenth:    return Smufl::rest16th;
            case Duration::thirtySecond: return Smufl::rest32nd;
            case Duration::sixtyFourth:  return Smufl::rest64th;
        }

        return Smufl::restQuarter;
    }

    juce::juce_wchar getAccidentalGlyph (int alter)
    {
        switch (alter)
        {
            case -2:  return Smufl::accidentalDoubleFlat;
            case -1:  return Smufl::accidentalFlat;
            case 1:   return Smufl::accidentalSharp;
            case 2:   return Smufl::accidentalDoubleSharp;
            default:  return Smufl::accidentalNatural;
        }
    }

}

//==============================================================================
struct StaffView::NoteLayout
{
    /** Lays out a note or chord. An accidental lasts to the end of the measure on its line or
        space, so a note there only shows one if it's different from what's in force.
    */
    NoteLayout (const StaffEvent& event, Staff staff, float centre, std::map<int, int>& alterationsInForce,
                const std::array<int, 7>& keyAlterations)
        : centreX (centre),
          onset (event.onset),
          duration (event.duration),
          headWidth (getNoteheadWidth (event.duration) * staffSpace),
          staccato (event.staccato),
          tenuto (event.tenuto),
          accent (event.accent)
    {
        auto tones = event.tones;
        std::sort (tones.begin(), tones.end(), [] (const music::Tone& a, const music::Tone& b)
        {
            return a.pitch.step != b.pitch.step ? a.pitch.step < b.pitch.step : a.pitch.alter < b.pitch.alter;
        });

        for (const auto& tone : tones)
        {
            const auto inForce = alterationsInForce.find (tone.pitch.step);
            const auto current = inForce != alterationsInForce.end() ? inForce->second
                                                                     : keyAlterations[(size_t) tone.pitch.getLetter()];

            // Two notes on one line or space, such as F and F sharp, each show theirs, natural and all.
            const auto shared = std::count_if (tones.begin(), tones.end(), [&] (const music::Tone& t) { return t.pitch.step == tone.pitch.step; }) > 1;

            positions.push_back (tone.pitch.step - getBottomLineStep (staff));
            alters.push_back (tone.pitch.alter);
            accidentals.push_back (tone.pitch.alter != current || shared ? std::optional<int> (tone.pitch.alter) : std::nullopt);
        }

        for (const auto& tone : tones)
            alterationsInForce[tone.pitch.step] = tone.pitch.alter;

        chooseStemDirection();
        placeNoteheads();
        placeAccidentals();
    }

    float centreX = 0.0f;
    double onset = 0.0;
    Duration duration = Duration::quarter;
    float headWidth = 0.0f;
    bool staccato = false;
    bool tenuto = false;
    bool accent = false;
    std::vector<int> positions;                     // low to high
    std::vector<int> alters;                        // each note's sharp or flat
    std::vector<std::optional<int>> accidentals;    // the alteration to show beside each note, if any
    std::vector<int> accidentalColumns;             // which column each accidental goes in, counting leftwards
    std::vector<float> headLefts;
    bool stemUp = true;
    bool toMiddleLine = true;                       // whether its stem reaches at least to the middle line, as it does unless it's one voice's of two
    bool beamed = false;
    float stemEnd = 0.0f;                           // the y where a beamed note's stem meets its beam

    float getNormalLeft() const  { return centreX - headWidth / 2.0f; }
    float getHeadsLeft() const   { return *std::min_element (headLefts.begin(), headLefts.end()); }

    /** The right edge of a column of accidentals. */
    float getAccidentalRight (int column) const
    {
        return getHeadsLeft() - (0.2f + 1.2f * (float) column) * staffSpace;
    }

    /** Roughly how far the note reaches left of its centre, with its accidentals and roll. */
    float getLeftReach (bool rolled) const
    {
        auto left = getHeadsLeft();

        if (const auto columns = *std::max_element (accidentalColumns.begin(), accidentalColumns.end()) + 1; columns > 0)
            left = getAccidentalRight (columns - 1) - staffSpace;

        if (rolled && positions.size() > 1)
            left -= 0.8f * staffSpace;

        return centreX - left;
    }

    float getStemLeft() const
    {
        return stemUp ? getNormalLeft() + headWidth - stemThickness * staffSpace : getNormalLeft();
    }

    /** A staccato dot's place: centred on the notehead at the end away from the stem, which is
        never one moved across for a second, and a space past it.
    */
    float getStaccatoX() const   { return (stemUp ? headLefts.front() : headLefts.back()) + headWidth / 2.0f; }
    int getStaccatoPosition() const { return getStaccatoDotPosition (positions.front(), positions.back(), stemUp); }

    /** Where the nth of its articulations goes, counting out from the notes: the staccato dot,
        then the tenuto, then the accent, each a space further out.
    */
    int getArticulationPosition (int index) const { return getStaccatoPosition() + 2 * index * (stemUp ? -1 : 1); }

    /** The stem points away from whichever note is furthest from the middle line. */
    void chooseStemDirection()
    {
        stemUp = middleLine - positions.front() > positions.back() - middleLine;
    }

    /** The two notes of a second can't share a column: the lower goes left of the stem and the
        upper goes right. So with the stem up the upper note moves across, and with it down the
        lower one does. Whole notes, with no stem, move the upper note. Two notes on the same line
        or space, such as F and F sharp, are treated the same way, the sharper as the upper.
    */
    void placeNoteheads()
    {
        const auto upwards = stemUp || ! hasStem (duration);
        std::vector<bool> moved (positions.size(), false);

        if (upwards)
        {
            for (size_t i = 1; i < positions.size(); ++i)
                moved[i] = positions[i] - positions[i - 1] <= 1 && ! moved[i - 1];
        }
        else
        {
            for (auto i = positions.size() - 1; i-- > 0;)
                moved[i] = positions[i + 1] - positions[i] <= 1 && ! moved[i + 1];
        }

        const auto shift = ! hasStem (duration) ? headWidth
                         : stemUp ? headWidth - stemThickness * staffSpace
                                  : stemThickness * staffSpace - headWidth;

        headLefts.clear();

        for (size_t i = 0; i < positions.size(); ++i)
            headLefts.push_back (getNormalLeft() + (moved[i] ? shift : 0.0f));
    }

    /** Accidentals go in columns to the left, from the top note down, each in the first column
        where it clears the accidentals already there by at least a seventh.
    */
    void placeAccidentals()
    {
        std::vector<size_t> order;

        for (size_t i = 0; i < positions.size(); ++i)
            if (accidentals[i].has_value())
                order.push_back (i);

        std::sort (order.begin(), order.end(), [this] (size_t a, size_t b) { return positions[a] > positions[b]; });

        std::vector<std::vector<int>> columns;
        accidentalColumns.assign (positions.size(), -1);

        for (auto index : order)
        {
            const auto position = positions[index];
            size_t column = 0;

            while (column < columns.size()
                   && std::any_of (columns[column].begin(), columns[column].end(), [position] (int p) { return std::abs (p - position) < 6; }))
                ++column;

            if (column == columns.size())
                columns.emplace_back();

            columns[column].push_back (position);
            accidentalColumns[index] = (int) column;
        }
    }
};

//==============================================================================
StaffView::StaffView (Score& scoreToShow, int partToShow)
    : score (scoreToShow),
      partId (scoreToShow.getPartId (partToShow)),
      part (partToShow),
      glyphs (staffSpace)
{
    setOpaque (true);
    score.addChangeListener (this);
    updateLayout();
    setSize (getContentWidth(), getContentHeight());
}

StaffView::~StaffView()
{
    score.removeChangeListener (this);
}

int StaffView::getContentWidth() const
{
    const auto& last = measureLayouts[(size_t) juce::jmax (0, getShownMeasures().getEnd() - 1)];
    const auto width = (int) std::ceil (last.x + last.width + rightMargin * staffSpace);
    return pageLine.has_value() ? juce::jmax (width, pageLine->width) : width;
}

juce::Range<int> StaffView::getShownMeasures() const
{
    const auto numMeasures = (int) measureLayouts.size();

    if (! pageLine.has_value())
        return { 0, numMeasures };

    const auto first = juce::jlimit (0, juce::jmax (0, numMeasures - 1), pageLine->firstMeasure);
    return { first, juce::jlimit (first, numMeasures, first + pageLine->numMeasures) };
}

void StaffView::setLine (std::optional<Line> newLine)
{
    if (newLine == pageLine)
        return;

    pageLine = newLine;
    updateLayout();
    setSize (getContentWidth(), getContentHeight());
    updateChordButtons();
    repaint();
}

int StaffView::getContentHeight() const
{
    return (int) std::ceil ((getMarginAbove() + staffHeight + staffGap + staffHeight + getMarginBelow()) * staffSpace);
}

juce::Range<int> StaffView::getStavesRange() const
{
    return { juce::roundToInt (getStaffTop (Staff::treble)), juce::roundToInt (getStaffTop (Staff::bass) + staffHeight * staffSpace) };
}

float StaffView::getSymbolOffset() const
{
    // Over the endings' brackets, if there are any, and the fermatas
    if (score.hasEndings())
        return getEndingOffset() + 0.7f;

    return juce::jmax (2.0f, reachAbove + 1.8f + (fermatasAbove ? fermataRoom : 0.0f));
}

float StaffView::getEndingOffset() const
{
    // Clear of the notes, the fermatas, and the measure numbers
    return juce::jmax (3.1f, reachAbove + 2.0f + (fermatasAbove ? fermataRoom : 0.0f));
}

float StaffView::getChordButtonOffset() const
{
    // Without the chord buttons, their row's only there for the title, if there is one.
    const auto buttonRow = chordControlsShown || title.isNotEmpty() ? chordButtonHeight : 0.0f;
    return getSymbolOffset() + chordNameHeight + buttonRow;
}

float StaffView::getNumeralOffset() const
{
    // Without the numerals, the pedal marks go just under the notes, and the fermatas.
    const auto below = reachBelow + (fermatasBelow ? fermataRoom : 0.0f);
    return chordControlsShown ? juce::jmax (4.0f, below + 3.4f)
                              : juce::jmax (1.0f, below + 0.6f);
}

float StaffView::getMarginAbove() const
{
    // A line of the score page leaves less room, so the lines are closer together.
    const auto minimum = chordControlsShown ? (pageLine.has_value() ? pageLineMarginAbove : minMarginAbove)
                                            : (pageLine.has_value() ? compactPageLineMargin : compactMargin);
    return juce::jmax (minimum, getChordButtonOffset() + 0.4f);
}

float StaffView::getMarginBelow() const
{
    // Room for the numerals, and the pedal marks below them
    const auto minimum = chordControlsShown ? (pageLine.has_value() ? pageLineMarginBelow : minMarginBelow)
                                            : (pageLine.has_value() ? compactPageLineMargin : compactMargin);
    return juce::jmax (minimum, getNumeralOffset() + (pageLine.has_value() ? 2.0f : 2.4f));
}

void StaffView::setChordControlsShown (bool shown)
{
    if (shown == chordControlsShown)
        return;

    chordControlsShown = shown;
    setSize (getContentWidth(), getContentHeight());
    updateChordButtons();
    repaint();
}

void StaffView::setNoteLength (double beats)
{
    noteLength = juce::jlimit (1.0 / Score::slotsPerBeat, Score::maxNoteLength, beats);
    setHoverNote ({});
    setHoverRest ({});
}

void StaffView::setStaccato (bool shouldBeStaccato)
{
    staccato = shouldBeStaccato;
    endTuplet();
    setHoverNote ({});
}

void StaffView::setTuplet (std::optional<double> noteBeats, int numNotes)
{
    tupletNoteLength = noteBeats;
    tupletNotes = juce::jlimit (Tuplet::minNotes, Tuplet::maxNotes, numNotes);
    endTuplet();
    setHoverNote ({});
}

void StaffView::setRests (bool shouldPlaceRests)
{
    endTuplet();
    placingRests = shouldPlaceRests;
    setHoverNote ({});
    setHoverRest ({});
}

void StaffView::endTuplet()
{
    if (tupletProgress.has_value())
    {
        tupletProgress.reset();
        repaint();
    }
}

void StaffView::setMarking (std::optional<music::Marking> newMarking)
{
    endTuplet();
    marking = newMarking;
    erasing = false;
    hoverErasable = {};
    hoverHairpin.reset();
    hoverSlur.reset();
    slurDrag.reset();
    hoverRepeat.reset();
    hoverFermata.reset();
    hoverArticulation.reset();
    hoverRoll.reset();
    rollDrag.reset();
    setMouseCursor (juce::MouseCursor::NormalCursor);
    setHoverNote ({});
    setHoverRest ({});
    setHoverMarkPoint ({});
    repaint();
}

void StaffView::setScalePlacement (std::optional<ScaleSettings> settings)
{
    endTuplet();
    scalePlacement = settings;
    scaleHover.reset();
    setHoverNote ({});

    if (isPlacingNotes())
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else
        setMouseCursor (erasing ? EraserButton::createCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));

    repaint();
}

std::vector<Note> StaffView::planScale (const Note& start, juce::Random* randomToUse) const
{
    const auto& settings = *scalePlacement;
    const auto keyAlterations = music::getKeyAlterations (score.getKey());

    // Random notes come from the staff and a little either side of it, any of them any time.
    const auto lowest = getBottomLineStep (start.staff) - 2;
    const auto highest = getBottomLineStep (start.staff) + topLine + 2;

    std::vector<Note> notes;
    auto measure = start.measure;
    auto slot = (int) std::lround (start.beat * Score::slotsPerBeat);

    for (int i = 0; i < settings.numNotes; ++i)
    {
        auto step = start.pitch.step + (settings.ascending ? i : -i);

        if (settings.random && randomToUse == nullptr)
            step = getBottomLineStep (start.staff) + middleLine;
        else if (settings.random)
            step = lowest + randomToUse->nextInt (highest - lowest + 1);

        // The scale's notes are the key signature's.
        const auto slotsPerMeasure = score.getSlotsPerMeasure (measure);
        const auto length = Score::fitNoteLength (settings.length, slotsPerMeasure - slot);
        notes.push_back ({ start.staff, measure, (double) slot / Score::slotsPerBeat, { step, keyAlterations[(size_t) music::mod (step, 7)] },
                           part, (double) length / Score::slotsPerBeat, start.staccato, start.voice });

        if ((slot += length) >= slotsPerMeasure)
        {
            ++measure;
            slot = 0;
        }
    }

    return notes;
}

void StaffView::placeScale (const Note& start)
{
    const auto notes = planScale (start, &random);

    while (notes.back().measure >= score.getNumMeasures())
        score.addMeasure();

    for (const auto& note : notes)
    {
        if (score.chordUsesStaff (part, note.measure, note.staff))
            continue;

        // In place of whatever starts where it goes
        const auto from = (int) std::lround (note.beat * Score::slotsPerBeat);
        const auto to = from + (int) std::lround (note.length * Score::slotsPerBeat);

        for (auto slot = from; slot < to; ++slot)
        {
            const auto beat = (double) slot / Score::slotsPerBeat;
            const auto existing = score.getNotes (part, note.staff, note.measure, beat, note.voice);

            for (const auto& pitch : existing)
                score.removeNotesAt (part, note.staff, note.measure, beat, pitch.step, note.voice);
        }

        score.addNote (note);
    }

    if (onScalePlaced != nullptr)
        onScalePlaced();
}

void StaffView::setRhythmPlacement (std::optional<RhythmPlacement> placement)
{
    endTuplet();
    rhythmPlacement = std::move (placement);
    scaleHover.reset();
    setHoverNote ({});

    if (isPlacingNotes())
        setMouseCursor (juce::MouseCursor::CrosshairCursor);
    else
        setMouseCursor (erasing ? EraserButton::createCursor() : juce::MouseCursor (juce::MouseCursor::NormalCursor));

    repaint();
}

RhythmPlan StaffView::planRhythmInVoice (const Note& start) const
{
    // In the voice of the note it starts from
    auto plan = planRhythm (rhythmPlacement->rhythm, rhythmPlacement->times, start, score);

    for (auto& placed : plan.notes)
        placed.note.voice = start.voice;

    for (auto& tuplet : plan.tuplets)
        tuplet.voice = start.voice;

    return plan;
}

void StaffView::placeRhythm (const Note& start)
{
    const auto plan = planRhythmInVoice (start);
    score.placeNotes (part, plan.spans, plan.notes, start.voice);

    for (const auto& tuplet : plan.tuplets)
        score.addTuplet (tuplet);

    if (onRhythmPlaced != nullptr)
        onRhythmPlaced();
}

void StaffView::drawRhythmHint (juce::Graphics& g) const
{
    if (! rhythmPlacement.has_value() || ! scaleHover.has_value())
        return;

    // Faint notes where they'd go, with faint ties, in the measures there are, but those a chord
    // has the staff in
    const auto plan = planRhythmInVoice (*scaleHover);
    const auto& notes = plan.notes;
    const auto shown = [&] (const Note& note) { return note.measure < score.getNumMeasures() && ! score.chordUsesStaff (part, note.measure, note.staff); };

    for (const auto& tuplet : plan.tuplets)
        for (int i = 0; i < tuplet.getNumNotes(); ++i)
            if (const Note note { tuplet.staff, tuplet.measure, tuplet.getNoteOnset (i), tuplet.pitches[(size_t) i], part, tuplet.noteLength, tuplet.staccato, tuplet.voice };
                shown (note))
                drawGhostNote (g, note);

    for (size_t i = 0; i < notes.size(); ++i)
    {
        const auto& note = notes[i].note;

        if (! shown (note))
            continue;

        drawGhostNote (g, note);

        if (notes[i].tiedToNext && i + 1 < notes.size() && notes[i + 1].note.staff == note.staff && shown (notes[i + 1].note))
            drawFaintTie (g, note, notes[i + 1].note);
    }
}

void StaffView::drawFaintTie (juce::Graphics& g, const Note& from, const Note& to) const
{
    const auto position = from.pitch.step - getBottomLineStep (from.staff);
    const auto upwards = position >= middleLine;
    const auto y = getY (from.staff, position) + 0.45f * staffSpace * (upwards ? -1.0f : 1.0f);
    const auto halfWidth = 0.6f * staffSpace;

    g.setColour (hoverColour);
    drawTie (g, { getOnsetX (from.measure, from.beat) + halfWidth + 0.15f * staffSpace, y },
             { getOnsetX (to.measure, to.beat) - halfWidth - 0.15f * staffSpace, y }, upwards);
    g.setColour (inkColour);
}

void StaffView::drawScaleHint (juce::Graphics& g) const
{
    if (! scalePlacement.has_value() || ! scaleHover.has_value())
        return;

    g.setColour (hoverColour);

    for (const auto& note : planScale (*scaleHover, nullptr))
    {
        if (note.measure >= score.getNumMeasures())
            break;

        // Measures a chord has the staff in are left alone.
        if (score.chordUsesStaff (part, note.measure, note.staff))
            continue;

        const auto duration = getDurationForBeats (note.length);
        const auto width = getNoteheadWidth (duration) * staffSpace;
        const auto position = note.pitch.step - getBottomLineStep (note.staff);
        const auto left = getOnsetX (note.measure, note.beat) - width / 2.0f;

        drawLedgerLines (g, note.staff, { position }, { left }, width);
        glyphs.draw (g, getNoteheadGlyph (duration), { left, getY (note.staff, position) });

        if (note.staccato)
            drawStaccatoDot (g, note.staff, left + width / 2.0f, getStaccatoDotPosition (position, position, position < middleLine));
    }

    g.setColour (inkColour);
}

void StaffView::setErasing (bool shouldErase)
{
    setMarking ({});
    erasing = shouldErase;

    if (erasing)
        setMouseCursor (EraserButton::createCursor());
}

void StaffView::setSelecting (bool shouldSelect)
{
    endTuplet();
    selecting = shouldSelect;
    selectionAnchor.reset();
    finishDraggingSelection();
    setHoverNote ({});
    setHoverMarkPoint ({});
    setEditHover ({});

    if (! erasing && ! isPlacingNotes())
        setMouseCursor (juce::MouseCursor::NormalCursor);

    repaint();
}

void StaffView::setMeasureSelection (std::optional<MeasureSelection> measures)
{
    if (measures != measureSelection)
    {
        measureSelection = measures;
        repaint();
    }
}

void StaffView::setMovingMeasures (bool shouldMove)
{
    movingMeasures = shouldMove;
    finishDraggingSelection();
}

void StaffView::finishDraggingSelection()
{
    measuresPushed = 0;

    if (std::exchange (draggingSelection, false) && onSelectionDragFinished != nullptr)
        onSelectionDragFinished();
}

void StaffView::pushSelection (const StaffView& mouseView, float x)
{
    // With nothing after them, the selected measures follow the mouse on past the end, from where
    // it took hold of them, an empty measure going in before them for each one's width they go,
    // and coming out again as they come back, as long as it's one put in by this drag.
    while (measureSelection.has_value() && onSelectionPushed != nullptr)
    {
        const auto [first, last] = measureSelection->measures;
        const auto& layouts = mouseView.measureLayouts;

        if (last >= (int) layouts.size())
            return;

        const auto start = x - selectionHold;
        const auto selectionX = layouts[(size_t) first].x;
        const auto emptyWidth = getMeasureWidth (score.getBeatsPerMeasure (first), 1, measurePadding * staffSpace, 0.0f);
        auto change = 0;

        if (last == score.getNumMeasures() - 1 && start - selectionX > emptyWidth / 2.0f)
            change = 1;
        else if (measuresPushed > 0 && first > 0 && selectionX - start > layouts[(size_t) first - 1].width / 2.0f)
            change = -1;

        if (change == 0)
            return;

        onSelectionPushed (change);

        // Unless it didn't happen
        if (! measureSelection.has_value() || measureSelection->measures.first != first + change)
            return;

        measuresPushed += change;
    }
}

void StaffView::setMoveTarget (std::optional<int> barline)
{
    if (barline != moveTarget)
    {
        moveTarget = barline;
        repaint();
    }
}

int StaffView::getBarlineAt (float x) const
{
    const auto shown = getShownMeasures();
    auto nearest = shown.getStart();
    auto nearestDistance = std::numeric_limits<float>::max();

    for (int barline = shown.getStart(); barline <= shown.getEnd(); ++barline)
    {
        const auto barlineX = barline < (int) measureLayouts.size() ? measureLayouts[(size_t) barline].x : (float) getFinalBarlineX();

        if (const auto distance = std::abs (x - barlineX); distance < nearestDistance)
        {
            nearest = barline;
            nearestDistance = distance;
        }
    }

    return nearest;
}

std::optional<int> StaffView::getMoveTargetAt (float x) const
{
    if (! measureSelection.has_value())
        return {};

    // Not one of their own barlines, where they are already
    const auto barline = getBarlineAt (x);
    const auto [first, last] = measureSelection->measures;
    return barline >= first && barline <= last + 1 ? std::nullopt : std::optional (barline);
}

int StaffView::findNearestMeasure (float x) const
{
    if (const auto measure = findMeasure (x); measure >= 0)
        return measure;

    const auto shown = getShownMeasures();

    if (shown.isEmpty())
        return 0;

    return x < measureLayouts[(size_t) shown.getStart()].x ? shown.getStart() : shown.getEnd() - 1;
}

StaffView& StaffView::getViewAt (const juce::MouseEvent& e, float& x)
{
    auto* view = findViewAt != nullptr ? findViewAt (e.getScreenPosition()) : nullptr;

    if (view == nullptr)
        view = this;

    x = view->getLocalPoint (nullptr, e.getScreenPosition()).toFloat().x;
    return *view;
}

bool StaffView::isAddingNotes() const noexcept
{
    return ! marking.has_value() && ! erasing && ! selecting && ! isPlacingNotes() && ! placingRests && ! isPlacingTuplets();
}

void StaffView::setTying (bool shouldTie, std::optional<Note> from)
{
    tying = shouldTie;
    tieAnchor = shouldTie && from.has_value() && from->part == part ? from : std::nullopt;
}

void StaffView::tieFromLast (const Note& note, bool toggle)
{
    if (! tying)
        return;

    if (const auto from = std::exchange (tieAnchor, note); from.has_value() && from->staff == note.staff && from->voice == note.voice
                                                          && from->pitch == note.pitch && (from->measure != note.measure || ! juce::exactlyEqual (from->beat, note.beat)))
    {
        // The earlier of them, the one the other starts as it ends
        using Point = std::optional<std::pair<int, double>>;
        const auto follows = [&] (const Note& a, const Note& b) { return score.getFollowingBeat (part, a.staff, a.measure, a.beat, a.voice) == Point ({ b.measure, b.beat }); };
        const auto* first = follows (*from, note) ? &*from : follows (note, *from) ? &note : nullptr;
        const auto* second = first == &note ? &*from : &note;

        if (first != nullptr && (toggle || ! score.isTied (part, first->staff, first->measure, first->beat, first->pitch, first->voice)))
            score.toggleTie (part, first->staff, first->measure, first->beat, second->measure, second->beat, first->pitch, first->voice);
    }
}

void StaffView::clickWrittenNote (const Note& note)
{
    if (onNoteSelected == nullptr)
        return;

    if (tying)
    {
        tieFromLast (note, true);
        onNoteSelected (note);
        return;
    }

    onNoteSelected (selectedNote == note ? std::nullopt : std::optional (note));
}

void StaffView::setSelectedNote (std::optional<Note> note)
{
    if (note == selectedNote)
        return;

    selectedNote = note;
    repaint();
}

void StaffView::setItemSelection (std::vector<WrittenItem> items)
{
    if (items == itemSelection)
        return;

    itemSelection = std::move (items);
    updateSelectionActions();
    repaint();
}

bool StaffView::isItemSelected (const WrittenItem& item) const
{
    return std::find (itemSelection.begin(), itemSelection.end(), item) != itemSelection.end()
        || std::find (boxItems.begin(), boxItems.end(), item) != boxItems.end();
}

bool StaffView::isRestSelected (Staff staff, int measure, double onset, int restVoice) const
{
    const auto covers = [&] (const WrittenItem& item)
    {
        return item.kind == WrittenItem::Kind::rest && item.staff == staff && item.voice == restVoice && item.measure == measure
            && (juce::exactlyEqual (item.beat, onset) || (onset > item.beat - 1.0e-9 && onset < item.beat + item.length - 1.0e-9));
    };

    return std::any_of (itemSelection.begin(), itemSelection.end(), covers) || std::any_of (boxItems.begin(), boxItems.end(), covers);
}

std::vector<std::pair<WrittenItem, juce::Point<float>>> StaffView::getItemPoints() const
{
    std::vector<std::pair<WrittenItem, juce::Point<float>>> points;

    if (part < 0)
        return points;

    const auto shown = getShownMeasures();

    for (auto measure = shown.getStart(); measure < juce::jmin (shown.getEnd(), score.getNumMeasures()); ++measure)
    {
        for (auto staff : { Staff::treble, Staff::bass })
        for (const auto* staffVoice : measureLayouts[(size_t) measure].content.getVoices (staff))
        {
            const auto& content = *staffVoice;
            const auto itemVoice = content.voice;

            // A chord's notes are the chord's, not to be selected one by one.
            if (content.source != StaffContent::Source::notes)
                continue;

            for (const auto& event : content.events)
            {
                // A rest filling a gap between notes, as long as it's shown, as well as one written in,
                // where it's drawn
                if (event.isRest())
                {
                    const auto length = event.writtenRest ? 0.0 : event.centred ? (double) score.getBeatsPerMeasure (measure) : getBeats (event.duration);
                    points.push_back ({ { WrittenItem::Kind::rest, staff, measure, event.onset, {}, length, itemVoice },
                                        { getEventX (measure, event), getY (staff, middleLine + getRestOffset (measure, staff, content, event)) } });
                    continue;
                }

                const auto layout = layOutEvent (event, staff, measure, content);

                for (size_t i = 0; i < layout.positions.size(); ++i)
                {
                    const juce::Point<float> head { layout.headLefts[i] + layout.headWidth / 2.0f, getY (staff, layout.positions[i]) };

                    if (event.tupletStart.has_value())
                        points.push_back ({ { WrittenItem::Kind::tuplet, staff, measure, *event.tupletStart, {}, 0.0, itemVoice }, head });
                    else
                        points.push_back ({ { WrittenItem::Kind::note, staff, measure, event.onset,
                                              { layout.positions[i] + getBottomLineStep (staff), layout.alters[i] }, 0.0, itemVoice }, head });
                }
            }
        }
    }

    return points;
}

std::vector<WrittenItem> StaffView::getItemsIn (juce::Rectangle<float> area) const
{
    std::vector<WrittenItem> items;

    for (const auto& [item, point] : getItemPoints())
        if (area.contains (point) && std::find (items.begin(), items.end(), item) == items.end())
            items.push_back (item);

    return items;
}

void StaffView::updateSelectionActions()
{
    // Only one line shows them: the one with the first of what's selected.
    std::optional<juce::Rectangle<float>> bounds;
    std::optional<std::pair<int, double>> first;

    for (const auto& item : itemSelection)
        if (! first.has_value() || std::pair { item.measure, item.beat } < *first)
            first = std::pair { item.measure, item.beat };

    if (first.has_value() && getShownMeasures().contains (first->first) && ! movingItems)
        for (const auto& [item, point] : getItemPoints())
            if (std::find (itemSelection.begin(), itemSelection.end(), item) != itemSelection.end())
                bounds = bounds.has_value() ? bounds->getUnion ({ point, point }) : juce::Rectangle<float> { point, point };

    for (auto* button : { &repeatButton, &copyButton, &cutButton, &moveButton })
    {
        if (button->getParentComponent() == nullptr)
        {
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, paperColour);
            button->setColour (juce::TextButton::buttonOnColourId, editColour);
            button->setColour (juce::TextButton::textColourOffId, editColour);
            button->setColour (juce::TextButton::textColourOnId, paperColour);
            addChildComponent (button);
        }

        button->setVisible (bounds.has_value());
    }

    repeatButton.setTooltip ("Repeat the notes selected straight after them");
    copyButton.setTooltip ("Copy the notes selected, then click where to paste them");
    cutButton.setTooltip ("Cut the notes selected, then click where to paste them");
    repeatButton.onClick = [this] { if (onSelectionAction != nullptr) onSelectionAction (SelectionAction::repeat); };
    copyButton.onClick = [this] { if (onSelectionAction != nullptr) onSelectionAction (SelectionAction::copy); };
    cutButton.onClick = [this] { if (onSelectionAction != nullptr) onSelectionAction (SelectionAction::cut); };
    moveButton.setTooltip ("Turn on to change the notes selected: drag them or use the arrow keys to move them in time or pitch, or choose a note length for them");
    moveButton.onClick = [this] { if (onSelectionAction != nullptr) onSelectionAction (SelectionAction::move); };
    moveButton.setToggleState (movingItems, juce::dontSendNotification);

    if (! bounds.has_value())
        return;

    // Side by side, over the highest of them, or under the lowest if there isn't room.
    constexpr int buttonWidth = 64, buttonHeight = 24, gap = 4;
    const auto width = 4 * buttonWidth + 3 * gap;
    auto x = juce::jlimit (0, juce::jmax (0, getWidth() - width), juce::roundToInt (bounds->getCentreX()) - width / 2);
    auto y = juce::roundToInt (bounds->getY() - 1.5f * staffSpace) - buttonHeight;

    if (y < 0)
        y = juce::roundToInt (bounds->getBottom() + 1.5f * staffSpace);

    y = juce::jlimit (0, juce::jmax (0, getHeight() - buttonHeight), y);

    for (auto* button : { &repeatButton, &copyButton, &cutButton, &moveButton })
    {
        button->setBounds (x, y, buttonWidth, buttonHeight);
        button->toFront (false);
        x += buttonWidth + gap;
    }
}

void StaffView::setPasting (std::optional<Passage> passage)
{
    pastePassage = std::move (passage);
    pasteHover.reset();
    pressedPaste.reset();
    setMouseCursor (pastePassage.has_value() ? juce::MouseCursor::CopyingCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

std::optional<std::pair<int, double>> StaffView::getPastePointAt (juce::Point<float> point) const
{
    if (const auto spot = getNoteAt (point, noteLength, false))
        return std::pair { spot->measure, spot->beat };

    return {};
}

void StaffView::setMovingItems (bool shouldMove)
{
    movingItems = shouldMove;
    moveButton.setToggleState (shouldMove, juce::dontSendNotification);
    itemMovePassage.reset();
    itemMoveHover.reset();
    updateSelectionActions();
    repaint();
}

std::optional<std::pair<int, int>> StaffView::getItemMoveAt (juce::Point<float> point) const
{
    const auto spot = getNoteAt (point, noteLength, false);

    if (! spot.has_value() || itemSelection.empty())
        return {};

    const auto passage = score.getPassage (part, itemSelection);

    if (passage.isEmpty())
        return {};

    // Its start goes to the beat clicked, and its first note, the lowest of the first if
    // they start together, to the line or space clicked. Without notes, it keeps its pitch.
    const auto slots = score.getMeasureStartSlot (spot->measure) + (int) std::lround (spot->beat * Score::slotsPerBeat) - passage.origin;
    std::optional<std::pair<int, int>> first;   // its start and line or space

    for (const auto& note : passage.notes)
        if (! first.has_value() || std::pair { note.start, note.pitch.step } < *first)
            first = std::pair { note.start, note.pitch.step };

    for (const auto& tuplet : passage.tuplets)
        if (! tuplet.pitches.empty() && (! first.has_value() || std::pair { tuplet.start, tuplet.pitches.front().step } < *first))
            first = std::pair { tuplet.start, tuplet.pitches.front().step };

    return std::pair { slots, first.has_value() ? spot->pitch.step - first->second : 0 };
}

void StaffView::drawPasteHint (juce::Graphics& g) const
{
    if (! pastePassage.has_value() || ! pasteHover.has_value())
        return;

    drawPassageHint (g, *pastePassage, score.getMeasureStartSlot (pasteHover->first) + (int) std::lround (pasteHover->second * Score::slotsPerBeat));
}

void StaffView::drawItemMoveHint (juce::Graphics& g) const
{
    // Being dragged, where it would go
    if (itemMovePassage.has_value())
    {
        if (itemMoveSlots == 0 && itemMoveSteps == 0)
            return;

        if (const auto moved = Score::transpose (*itemMovePassage, itemMoveSteps, score.getKey()))
            drawPassageHint (g, *moved, itemMovePassage->origin + itemMoveSlots);

        return;
    }

    // Otherwise, where a click would put it
    if (! movingItems || ! itemMoveHover.has_value())
        return;

    if (const auto move = getItemMoveAt (*itemMoveHover))
    {
        const auto passage = score.getPassage (part, itemSelection);

        if (const auto moved = Score::transpose (passage, move->second, score.getKey()); moved.has_value() && passage.origin + move->first >= 0)
            drawPassageHint (g, *moved, passage.origin + move->first);
    }
}

void StaffView::drawPassageHint (juce::Graphics& g, const Passage& passage, int start) const
{
    const auto shown = getShownMeasures();
    const auto locate = [&] (int at) -> std::optional<std::pair<int, double>>
    {
        if (const auto [measure, slot] = score.findMeasureSlot (at); shown.contains (measure) && measure < score.getNumMeasures())
            return std::pair { measure, (double) slot / Score::slotsPerBeat };

        return {};
    };

    // A line where it starts, and its notes and rests faintly where they'd go
    if (const auto at = locate (start))
    {
        const auto x = getOnsetX (at->first, at->second);
        const auto top = getStaffTop (Staff::treble) - 2.0f * staffSpace, bottom = getStaffTop (Staff::bass) + (staffHeight + 2.0f) * staffSpace;
        g.setColour (hoverColour);
        g.fillRect (juce::Rectangle<float> (x - 0.75f, top, 1.5f, bottom - top));
    }

    for (const auto& note : passage.notes)
        if (const auto at = locate (start + note.start))
            drawGhostNote (g, { note.staff, at->first, at->second, note.pitch, part, (double) note.length / Score::slotsPerBeat, note.staccato, note.voice });

    for (const auto& tuplet : passage.tuplets)
        for (int i = 0; i < (int) tuplet.pitches.size(); ++i)
        {
            const auto length = Tuplet::getNormalCount ((int) tuplet.pitches.size()) * tuplet.noteLength;

            if (const auto at = locate (start + tuplet.start + i * length / (int) tuplet.pitches.size()))
                drawGhostNote (g, { tuplet.staff, at->first, at->second, tuplet.pitches[(size_t) i], part,
                                    (double) tuplet.noteLength / Score::slotsPerBeat, tuplet.staccato, tuplet.voice });
        }

    // A staff's second voice in it puts the first's rests up and its own down.
    std::array<bool, 2> hasSecondVoice {};

    for (const auto& note : passage.notes)     hasSecondVoice[(size_t) note.staff] = hasSecondVoice[(size_t) note.staff] || note.voice > 0;
    for (const auto& rest : passage.rests)     hasSecondVoice[(size_t) rest.staff] = hasSecondVoice[(size_t) rest.staff] || rest.voice > 0;
    for (const auto& tuplet : passage.tuplets) hasSecondVoice[(size_t) tuplet.staff] = hasSecondVoice[(size_t) tuplet.staff] || tuplet.voice > 0;

    for (const auto& rest : passage.rests)
        if (const auto at = locate (start + rest.start))
        {
            const auto duration = getDurationForBeats ((double) Score::fitNoteLength (rest.length, score.getSlotsPerMeasure (at->first) - (int) std::lround (at->second * Score::slotsPerBeat))
                                                       / Score::slotsPerBeat);
            const auto isLong = duration == Duration::whole || duration == Duration::half || duration == Duration::dottedHalf;
            const auto offset = rest.voice > 0 ? (isLong ? -4 : -2) : hasSecondVoice[(size_t) rest.staff] ? 2 : 0;
            g.setColour (hoverColour);
            drawRest (g, rest.staff, getOnsetX (at->first, at->second), duration, offset);
        }

    g.setColour (inkColour);
}

std::optional<Note> StaffView::findTupletNoteAt (juce::Point<float> point) const
{
    const auto spot = getNoteAt (point);

    if (! spot.has_value() || score.chordUsesStaff (part, spot->measure, spot->staff))
        return {};

    for (const auto* content : getVoicesAt (spot->measure, spot->staff))
    for (const auto& event : content->events)
    {
        if (! event.tupletStart.has_value() || std::abs (point.x - getEventX (spot->measure, event)) > noteheadReachAcross * staffSpace)
            continue;

        if (const auto tuplet = score.getTuplet (part, spot->staff, spot->measure, event.onset, content->voice))
            for (int i = 0; i < tuplet->getNumNotes(); ++i)
                if (std::abs (tuplet->getNoteOnset (i) - event.onset) < 1.0e-9
                    && std::abs (getLinesAndSpacesUp (spot->staff, point.y) - (float) (tuplet->pitches[(size_t) i].step - getBottomLineStep (spot->staff))) <= noteheadReach)
                    return Note { spot->staff, spot->measure, event.onset, tuplet->pitches[(size_t) i], part, tuplet->noteLength, tuplet->staccato, content->voice };
    }

    return {};
}

std::optional<Note> StaffView::getTieTarget (const Note& from, juce::Point<float> point) const
{
    const auto to = getTieableNoteAt (point, from.voice);

    if (! to.has_value() || to->staff != from.staff || to->voice != from.voice || to->pitch != from.pitch)
        return {};

    using Point = std::optional<std::pair<int, double>>;

    if (score.getFollowingBeat (part, from.staff, from.measure, from.beat, from.voice) == Point ({ to->measure, to->beat })
        || score.getFollowingBeat (part, to->staff, to->measure, to->beat, to->voice) == Point ({ from.measure, from.beat }))
        return to;

    return {};
}

void StaffView::deleteAt (juce::Point<float> point)
{
    // A note of its own, a tuplet, all together, a rest written in, or a chord's note, as a click takes it out
    if (const auto note = findEditableNoteAt (point))
        score.removeNote (part, note->staff, note->measure, note->beat, note->pitch, note->voice);
    else if (const auto tupletNote = findTupletNoteAt (point))
        score.removeTuplet (part, tupletNote->staff, tupletNote->measure, tupletNote->beat, tupletNote->voice);
    else if (const auto spot = getNoteAt (point); spot.has_value() && findWrittenRestAt (spot->staff, spot->measure, point.x, point.y).has_value())
    {
        const auto rest = findWrittenRestAt (spot->staff, spot->measure, point.x, point.y);
        score.removeRest (part, rest->staff, rest->measure, rest->beat, rest->voice);
    }
    else if (const auto chordNote = getNoteToClickAt (point);
             chordNote.has_value() && score.chordUsesStaff (part, chordNote->measure, chordNote->staff) && findNoteUnder (*chordNote).has_value())
        clickNote (*chordNote);
}

void StaffView::setEditHover (std::optional<Note> note)
{
    if (note == editHover)
        return;

    // The notes tied to it are highlighted with it, as they'd move with it.
    editHover = note;
    editHoverChain = note.has_value() ? getTiedNotes (*note) : std::vector<Note>();
    repaint();
}

std::optional<Note> StaffView::findEditableNoteAt (juce::Point<float> point) const
{
    // A notehead on the line or space under the point, and near enough across, of a note clicked
    // into the staff rather than a chord's
    const auto spot = getNoteAt (point);

    if (! spot.has_value() || score.chordUsesStaff (part, spot->measure, spot->staff))
        return {};

    std::optional<Note> found;
    auto nearestDistance = std::numeric_limits<float>::max();
    const auto height = getLinesAndSpacesUp (spot->staff, point.y);

    // In either voice, the first winning where both have a note there
    for (const auto* content : getVoicesAt (spot->measure, spot->staff))
    for (const auto& event : content->events)
    {
        // A tuplet's notes go together, so they're not dragged one at a time.
        if (event.isRest() || event.tupletStart.has_value())
            continue;

        // Each notehead where it's drawn, the upper of a second, or of two notes on one line or
        // space, moved across beside the other. Not just its line or space: a little above or
        // below puts in a semitone instead.
        const auto layout = layOutEvent (event, spot->staff, spot->measure, *content);

        for (size_t i = 0; i < layout.positions.size(); ++i)
        {
            const auto across = std::abs (point.x - (layout.headLefts[i] + layout.headWidth / 2.0f));
            const auto upOrDown = std::abs (height - (float) layout.positions[i]);

            if (across > noteheadReachAcross * staffSpace || upOrDown > noteheadReach || across + upOrDown * staffSpace / 2.0f >= nearestDistance)
                continue;

            nearestDistance = across + upOrDown * staffSpace / 2.0f;
            found = Note { spot->staff, spot->measure, event.onset, { layout.positions[i] + getBottomLineStep (spot->staff), layout.alters[i] }, part,
                           score.getNoteLength (part, spot->staff, spot->measure, event.onset, content->voice),
                           score.isStaccato (part, spot->staff, spot->measure, event.onset, content->voice), content->voice };
        }
    }

    return found;
}

void StaffView::setChordNoteHover (std::optional<ChordNote> chordNote)
{
    if (chordNote == chordNoteHover)
        return;

    chordNoteHover = chordNote;
    repaint();
}

std::optional<StaffView::ChordNote> StaffView::findMovableChordNoteAt (juce::Point<float> point) const
{
    // A notehead on the line or space under the point, and near enough across, of the notes an
    // arpeggio or Random chord writes on its own staff
    const auto spot = getNoteAt (point);

    if (! spot.has_value() || score.getChord (part, spot->measure) == nullptr)
        return {};

    const auto& content = measureLayouts[(size_t) spot->measure].content.staves[(size_t) spot->staff];

    if (content.source == StaffContent::Source::notes)
        return {};

    // Each of a measure's two chords counts its own notes, and only an arpeggio's or Random chord's move.
    std::optional<ChordNote> found;
    auto nearestDistance = 1.4f * staffSpace;
    std::array<int, 2> indices {};

    for (const auto& event : content.events)
    {
        // Only the chord's own notes, not the alternate staff's in the other half
        if (event.isRest() || content.getSourceAt (event.onset) != StaffContent::Source::chord)
            continue;

        const auto chordIndex = score.getChordIndexAt (part, spot->measure, event.onset);
        auto& index = indices[(size_t) chordIndex];

        if (const auto distance = std::abs (point.x - getEventX (spot->measure, event));
            distance <= nearestDistance && event.tones.front().pitch.step == spot->pitch.step
            && ! getChordNoteChoices (score, part, spot->measure, chordIndex).empty())
        {
            found = ChordNote { { spot->staff, spot->measure, event.onset, event.tones.front().pitch, part, getBeats (event.duration) }, index };
            nearestDistance = distance;
        }

        ++index;
    }

    return found;
}

std::optional<music::Tone> StaffView::getChordNoteTarget (const ChordNote& chordNote, juce::Point<float> point) const
{
    // Whichever of the chord's notes, in any octave, is nearest the line or space at the point, on
    // the note's own staff, as high or low as a click there reaches
    const auto staff = chordNote.note.staff;
    const auto lowest = staff == Staff::treble ? lowestTreblePosition : lowestBassPosition;
    const auto highest = staff == Staff::treble ? highestTreblePosition : highestBassPosition;
    const auto position = juce::jlimit ((float) lowest, (float) highest, (getY (staff, 0) - point.y) / (staffSpace / 2.0f));
    std::optional<music::Tone> nearest;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (const auto& choice : getChordNoteChoices (score, part, chordNote.note.measure, score.getChordIndexAt (part, chordNote.note.measure, chordNote.note.beat)))
    {
        const auto choicePosition = choice.pitch.step - getBottomLineStep (staff);

        if (choicePosition < lowest || choicePosition > highest)
            continue;

        if (const auto distance = std::abs ((float) choicePosition - position); distance < nearestDistance)
        {
            nearest = choice;
            nearestDistance = distance;
        }
    }

    if (! nearest.has_value() || nearest->midi == chordNote.note.pitch.getMidiNoteNumber())
        return {};

    return nearest;
}

int StaffView::getChordToneOf (int measure, double beat, int midiNote) const
{
    // The chord's note itself, or the first of the same name
    const auto chord = score.getChordNotes (part, measure, score.getChordIndexAt (part, measure, beat));

    if (! chord.has_value())
        return midiNote;

    for (const auto& tone : chord->tones)
        if (tone.midi == midiNote)
            return midiNote;

    for (const auto& tone : chord->tones)
        if (music::mod (tone.midi - midiNote, 12) == 0)
            return tone.midi;

    return midiNote;
}

void StaffView::moveChordNote (const ChordNote& chordNote, int midiNote)
{
    const auto measure = chordNote.note.measure;
    const auto chordIndex = score.getChordIndexAt (part, measure, chordNote.note.beat);
    const auto* chord = score.getChord (part, measure, chordIndex);

    if (chord == nullptr)
        return;

    // The notes the chord writes, as they are, with the one moved: in a measure with two chords,
    // those of the half it's in
    const auto content = getMeasureContent (score, part, measure);
    std::vector<int> notes;

    for (const auto& event : content.staves[(size_t) chord->style.staff].events)
        if (! event.isRest() && score.getChordIndexAt (part, measure, event.onset) == chordIndex)
            notes.push_back (event.tones.front().midi);

    if (! juce::isPositiveAndBelow (chordNote.index, (int) notes.size()))
        return;

    notes[(size_t) chordNote.index] = midiNote;

    auto moved = *chord;
    moved.movedNotes = std::move (notes);
    score.setChord (part, measure, moved, chordIndex);
}

std::optional<Note> StaffView::getMoveTarget (const Note& note, juce::Point<float> point) const
{
    // Dragged, a note stays on the key's notes.
    auto target = getNoteAt (point, note.length, false, note.voice);

    if (! target.has_value() || score.chordUsesStaff (part, target->measure, target->staff))
        return {};

    target->length = note.length;

    if (target->pitch.step == note.pitch.step)
        target->pitch = note.pitch;

    return target;
}

std::vector<Note> StaffView::getTiedNotes (const Note& note) const
{
    const auto noteAt = [&] (int measure, double beat) -> std::optional<Note>
    {
        const auto& pitches = score.getNotes (part, note.staff, measure, beat, note.voice);

        if (std::find (pitches.begin(), pitches.end(), note.pitch) == pitches.end())
            return {};

        const auto slot = (int) std::lround (beat * Score::slotsPerBeat);
        const auto length = Score::fitNoteLength ((int) std::lround (score.getNoteLength (part, note.staff, measure, beat, note.voice) * Score::slotsPerBeat),
                                                  score.getSlotsPerMeasure (measure) - slot);
        return Note { note.staff, measure, beat, note.pitch, part, (double) length / Score::slotsPerBeat,
                      score.isStaccato (part, note.staff, measure, beat, note.voice), note.voice };
    };

    const auto first = noteAt (note.measure, note.beat);

    if (! first.has_value())
        return {};

    std::vector<Note> chain { *first };

    // Back: the note tied to the first, which ends as it starts, in its measure or the one before
    for (auto found = true; found;)
    {
        found = false;
        const auto front = chain.front();
        const auto frontSlot = (int) std::lround (front.beat * Score::slotsPerBeat);

        for (auto measure = front.measure; measure >= juce::jmax (0, front.measure - 1) && ! found; --measure)
        {
            for (int slot = 0; slot < (measure == front.measure ? frontSlot : score.getSlotsPerMeasure (measure)) && ! found; ++slot)
            {
                const auto beat = (double) slot / Score::slotsPerBeat;

                if (score.isTied (part, note.staff, measure, beat, note.pitch, note.voice)
                    && score.getFollowingBeat (part, note.staff, measure, beat, note.voice) == std::optional<std::pair<int, double>> ({ front.measure, front.beat }))
                {
                    if (const auto earlier = noteAt (measure, beat))
                    {
                        chain.insert (chain.begin(), *earlier);
                        found = true;
                    }
                }
            }
        }
    }

    // On: the notes the last is tied to
    while (score.isTied (part, note.staff, chain.back().measure, chain.back().beat, note.pitch, note.voice))
    {
        const auto next = score.getFollowingBeat (part, note.staff, chain.back().measure, chain.back().beat, note.voice);
        const auto later = next.has_value() ? noteAt (next->first, next->second) : std::nullopt;

        if (! later.has_value())
            break;

        chain.push_back (*later);
    }

    return chain;
}

std::vector<Note> StaffView::planMove (const Note& dragged, juce::Point<float> point) const
{
    const auto target = getMoveTarget (dragged, point);
    const auto chain = getTiedNotes (dragged);

    if (! target.has_value() || chain.empty())
        return {};

    const auto scoreSlots = score.getMeasureStartSlot (score.getNumMeasures());
    const auto toSlots = [&] (int measure, double beat) { return score.getMeasureStartSlot (measure) + (int) std::lround (beat * Score::slotsPerBeat); };
    const auto toLength = [] (const Note& note) { return (int) std::lround (note.length * Score::slotsPerBeat); };
    const auto shift = toSlots (target->measure, target->beat) - toSlots (dragged.measure, dragged.beat);
    const auto noteAt = [&] (int at, int length, bool isStaccato)
    {
        const auto [measure, slot] = score.findMeasureSlot (at);
        return Note { target->staff, measure, (double) slot / Score::slotsPerBeat,
                      target->pitch, part, (double) length / Score::slotsPerBeat, isStaccato, target->voice };
    };

    // Each note as far along as the dragged one goes, staccato or not as it was, if they all
    // still fit in their measures
    std::vector<Note> moved;

    for (const auto& note : chain)
    {
        const auto at = toSlots (note.measure, note.beat) + shift;

        if (at < 0 || at >= scoreSlots || score.findMeasureSlot (at).second + toLength (note) > score.getSlotsPerMeasure (score.findMeasureSlot (at).first))
        {
            moved.clear();
            break;
        }

        moved.push_back (noteAt (at, toLength (note), note.staccato));
    }

    // Otherwise, as one note as long as all of them, from where the first lands, filling each
    // measure up to the barline and tied over it, the last staccato if the last of them was, as
    // it's the last of tied notes that's let go early
    if (moved.empty())
    {
        auto at = toSlots (chain.front().measure, chain.front().beat) + shift;
        auto total = 0;

        for (const auto& note : chain)
            total += toLength (note);

        if (at < 0)
            return {};

        for (const auto end = juce::jmin (at + total, scoreSlots); at < end;)
        {
            const auto barline = score.getMeasureStartSlot (score.findMeasureSlot (at).first + 1);
            const auto length = Score::fitNoteLength (end - at, barline - at);
            moved.push_back (noteAt (at, length, false));
            at += length;
        }

        if (! moved.empty())
            moved.back().staccato = chain.back().staccato;
    }

    for (const auto& note : moved)
        if (score.chordUsesStaff (part, note.measure, note.staff))
            return {};

    return moved;
}

void StaffView::moveNotes (const std::vector<Note>& from, const std::vector<Note>& to)
{
    if (from == to || to.empty())
        return;

    // Its tenuto and accent go with it.
    const auto articulations = score.getMovingArticulations (part, from.front());

    for (const auto& note : from)
        score.removeNote (part, note.staff, note.measure, note.beat, note.pitch, note.voice);

    for (const auto& note : to)
        score.addNote (note);

    score.addArticulations (part, to.front(), articulations);

    // Tied together again, each to the next, where they follow one another
    for (size_t i = 1; i < to.size(); ++i)
    {
        const auto& note = to[i - 1];

        if (! score.isTied (part, note.staff, note.measure, note.beat, note.pitch, note.voice))
            score.toggleTie (part, note.staff, note.measure, note.beat, to[i].measure, to[i].beat, note.pitch, note.voice);
    }

    hoverHintHidden = true;
}

std::optional<music::Dynamic> StaffView::getChosenDynamic() const
{
    if (marking.has_value())
        if (const auto* dynamic = std::get_if<music::Dynamic> (&*marking))
            return *dynamic;

    return {};
}

std::optional<music::Tempo> StaffView::getChosenTempo() const
{
    if (marking.has_value())
        if (const auto* tempo = std::get_if<music::Tempo> (&*marking))
            return *tempo;

    return {};
}

bool StaffView::isFermataChosen() const
{
    return marking.has_value() && std::holds_alternative<music::Fermata> (*marking);
}

std::optional<music::Repeat> StaffView::getChosenRepeat() const
{
    if (marking.has_value())
        if (const auto* repeat = std::get_if<music::Repeat> (&*marking))
            return *repeat;

    return {};
}

bool StaffView::isPedalChosen() const
{
    return marking.has_value() && std::holds_alternative<music::Pedal> (*marking);
}

std::optional<music::Hairpin> StaffView::getChosenHairpin() const
{
    if (marking.has_value())
        if (const auto* hairpin = std::get_if<music::Hairpin> (&*marking))
            return *hairpin;

    return {};
}

void StaffView::setActive (bool shouldBeActive)
{
    if (shouldBeActive == active)
        return;

    active = shouldBeActive;

    // Clicking another part's staves leaves a tuplet here as it is.
    if (! active)
        endTuplet();

    repaint();
}

void StaffView::setTitle (const juce::String& newTitle)
{
    if (newTitle == title)
        return;

    title = newTitle;

    // Without the chord buttons, a title takes a row of its own.
    if (! chordControlsShown)
    {
        setSize (getContentWidth(), getContentHeight());
        updateChordButtons();
    }

    repaint();
}

void StaffView::setSelectedMeasure (std::optional<int> measure, int chordIndex)
{
    if (measure == selectedMeasure && chordIndex == selectedChordIndex)
        return;

    selectedChordIndex = chordIndex;

    if (selectedMeasure.has_value() && *selectedMeasure < (int) measureLayouts.size())
        repaint (getMeasureBox (*selectedMeasure).toNearestInt().expanded (2));

    selectedMeasure = measure;

    if (selectedMeasure.has_value())
        repaint (getMeasureBox (*selectedMeasure).toNearestInt().expanded (2));

    updateChordButtons();
}

//==============================================================================
namespace
{
    /** Where the time signature goes, in staff spaces, after the key signature's sharps or flats */
    float getTimeSignatureLeft (music::Key key)
    {
        const auto keyAlterations = music::getKeyAlterations (key);
        const auto numAccidentals = (int) std::count_if (keyAlterations.begin(), keyAlterations.end(), [] (int a) { return a != 0; });
        const auto sharps = std::any_of (keyAlterations.begin(), keyAlterations.end(), [] (int a) { return a > 0; });
        const auto keySignatureWidth = (float) numAccidentals * (sharps ? 1.05f : 0.95f);
        return keySignatureLeft + (numAccidentals > 0 ? keySignatureWidth + 0.9f : 0.4f);
    }

    /** Where the first measure starts, in staff spaces, with or without the time signature */
    float getFirstMeasureLeft (music::Key key, bool timeSignature)
    {
        return getTimeSignatureLeft (key) + (timeSignature ? 3.0f : 0.6f);
    }
}

float StaffView::getTimeSignatureRoom (const Score& score, int measure)
{
    return score.getTimeSignatureChange (measure).has_value() ? timeSignatureChangeWidth * staffSpace : 0.0f;
}

float StaffView::getLineMargins (const Score& score, bool timeSignature)
{
    return (getFirstMeasureLeft (score.getKey(), timeSignature) + rightMargin) * staffSpace;
}

StaffView::MeasureSpacing StaffView::getMeasureSpacing (const Score& score, int measure)
{
    const auto keyAlterations = music::getKeyAlterations (score.getKey());
    MeasureSpacing spacing;
    auto notesPerBeat = 1;
    spacing.padding = measurePadding * staffSpace;

    for (int part = 0; part < score.getNumParts(); ++part)
    {
        const auto content = getMeasureContent (score, part, measure);
        notesPerBeat = juce::jmax (notesPerBeat, content.staves[0].notesPerBeat, content.staves[1].notesPerBeat);

        for (const auto& second : content.secondVoices)
            if (second.has_value())
                notesPerBeat = juce::jmax (notesPerBeat, second->notesPerBeat);

        // Leave room after the barline for the accidentals, displaced notes and rolls of the
        // measure's first notes.
        for (auto staff : { Staff::treble, Staff::bass })
        {
            for (const auto* voice : content.getVoices (staff))
            {
                const auto& events = voice->events;

                if (! events.empty() && ! events.front().isRest() && ! events.front().centred)
                {
                    std::map<int, int> alterationsInForce;
                    const NoteLayout first (events.front(), staff, 0.0f, alterationsInForce, keyAlterations);
                    const auto rollMarked = score.getRoll (part, measure, events.front().onset).has_value();
                    spacing.padding = juce::jmax (spacing.padding, first.getLeftReach (events.front().rolled) + (rollMarked ? 1.2f : 0.0f) * staffSpace
                                                                       + 0.9f * staffSpace);
                }
            }
        }
    }

    spacing.beatWidth = getBeatWidth (notesPerBeat) * staffSpace;

    // A change of time signature and repeat signs take room at the start or end.
    const auto startRoom = getTimeSignatureRoom (score, measure) + (score.hasRepeatStart (measure) ? repeatSignWidth * staffSpace : 0.0f);
    const auto endRoom = score.hasRepeatEnd (measure) ? repeatSignWidth * staffSpace : 0.0f;
    spacing.padding += startRoom;
    spacing.width = getMeasureWidth (score.getBeatsPerMeasure (measure), notesPerBeat, spacing.padding, startRoom) + endRoom;
    return spacing;
}

void StaffView::updateLayout()
{
    timeSignatureLeft = getTimeSignatureLeft (score.getKey());
    firstMeasureLeft = getFirstMeasureLeft (score.getKey(), ! pageLine.has_value() || pageLine->timeSignature);
    const auto inLine = [this] (int measure) { return ! pageLine.has_value() || (measure >= pageLine->firstMeasure && measure < pageLine->firstMeasure + pageLine->numMeasures); };

    auto x = firstMeasureLeft * staffSpace;

    measureLayouts.clear();
    reachAbove = 0.0f;
    reachBelow = 0.0f;

    for (int measure = 0; measure < score.getNumMeasures(); ++measure)
    {
        MeasureLayout layout;

        // On a line, the measures away from it are out of view, so they're just given room,
        // without their music. The ones either side have theirs, for ties to and from them.
        if (pageLine.has_value() && (measure < pageLine->firstMeasure - 1 || measure > pageLine->firstMeasure + pageLine->numMeasures))
        {
            const auto startRoom = getTimeSignatureRoom (score, measure);
            layout.padding = measurePadding * staffSpace + startRoom;
            layout.beatWidth = getBeatWidth (1) * staffSpace;
            layout.width = getMeasureWidth (score.getBeatsPerMeasure (measure), 1, layout.padding, startRoom);
            layout.x = x;
            x += layout.width;
            measureLayouts.push_back (std::move (layout));
            continue;
        }

        layout.content = getMeasureContent (score, part, measure);

        // Every part's measure is spaced the same, to fit what's in all of them, so their beats line up.
        const auto spacing = getMeasureSpacing (score, measure);
        layout.padding = spacing.padding;
        layout.beatWidth = spacing.beatWidth;
        layout.width = spacing.width;
        layout.x = x;
        x += layout.width;

        // How far the notes and their stems reach past the outer staves, which sets where the
        // chord names and numerals go. Stems run an octave from the note furthest in their
        // direction, and arpeggios may be beamed either way, so they get room for both. On a
        // line, it's just its own measures'.
        for (auto staff : { Staff::treble, Staff::bass })
        {
            if (! inLine (measure))
                break;

            const auto& chords = layout.content.chords;
            const auto melodic = std::any_of (chords.begin(), chords.end(), [staff] (const auto& played)
                                              { return played.style.staff == staff && music::isMelodic (played.style.type); });

            for (const auto* content : layout.content.getVoices (staff))
            for (const auto& event : content->events)
            {
                // A voice's rest moved up or down past the other voice's notes
                if (event.isRest())
                {
                    if (const auto offset = getRestOffset (layout.content, staff, *content, event); offset != 0)
                    {
                        const auto position = (event.duration == Duration::whole ? middleLine + 2 : middleLine) + offset;

                        if (staff == Staff::treble)
                            reachAbove = juce::jmax (reachAbove, (float) (position + 4 - topLine) / 2.0f);
                        else
                            reachBelow = juce::jmax (reachBelow, (float) -(position - 4) / 2.0f);
                    }

                    continue;
                }

                auto highest = std::numeric_limits<int>::min();
                auto lowest = std::numeric_limits<int>::max();

                for (const auto& tone : event.tones)
                {
                    highest = juce::jmax (highest, tone.pitch.step - getBottomLineStep (staff));
                    lowest = juce::jmin (lowest, tone.pitch.step - getBottomLineStep (staff));
                }

                // A staccato dot goes past the notes, on the side away from the stem.
                const auto stemUp = content->stemsUp.value_or (middleLine - lowest > highest - middleLine);

                // So do a tenuto and an accent, past it, a space each.
                if (const auto marks = (event.staccato ? 1 : 0) + (event.tenuto ? 1 : 0) + (event.accent ? 1 : 0); marks > 0)
                {
                    const auto dot = getStaccatoDotPosition (lowest, highest, stemUp) + 2 * (marks - 1) * (stemUp ? -1 : 1) + (event.accent ? (stemUp ? -1 : 1) : 0);
                    highest = juce::jmax (highest, dot);
                    lowest = juce::jmin (lowest, dot);
                }

                // A tuplet's notes may have their stems either way, with its 3 past them.
                if (melodic || event.tupletStart.has_value())
                {
                    highest += event.tupletStart.has_value() ? 12 : 7;
                    lowest -= event.tupletStart.has_value() ? 12 : 7;
                }
                else if (hasStem (event.duration))
                {
                    if (stemUp)
                        highest += 7;
                    else
                        lowest -= 7;
                }

                if (staff == Staff::treble)
                    reachAbove = juce::jmax (reachAbove, (float) (highest - topLine) / 2.0f);
                else
                    reachBelow = juce::jmax (reachBelow, (float) -lowest / 2.0f);
            }
        }

        measureLayouts.push_back (std::move (layout));
    }

    // Room for the fermatas, over the treble staff and under the bass, on the measures shown
    fermatasAbove = score.hasFermatas (part, Staff::treble, getShownMeasures());
    fermatasBelow = score.hasFermatas (part, Staff::bass, getShownMeasures());

    if (pageLine.has_value())
        layOutLine();
}

void StaffView::layOutLine()
{
    const auto shown = getShownMeasures();

    if (shown.isEmpty())
        return;

    // A full line is stretched to fill its width, its beats evenly wider.
    const auto& last = measureLayouts[(size_t) shown.getEnd() - 1];
    const auto natural = last.x + last.width - measureLayouts[(size_t) shown.getStart()].x;
    const auto room = (float) pageLine->width - (firstMeasureLeft + rightMargin) * staffSpace;

    if (pageLine->full && room > natural)
    {
        const auto extraPerBeat = (room - natural) / (float) (score.getMeasureStart (shown.getEnd()) - score.getMeasureStart (shown.getStart()));

        for (auto measure = shown.getStart(); measure < shown.getEnd(); ++measure)
        {
            auto& layout = measureLayouts[(size_t) measure];
            layout.beatWidth += extraPerBeat;
            layout.width += extraPerBeat * (float) score.getBeatsPerMeasure (measure);
        }
    }

    // The line's measures start after the clefs, with those before it to the left, out of view,
    // and those after it to the right.
    auto x = firstMeasureLeft * staffSpace;

    for (auto measure = shown.getStart(); measure < (int) measureLayouts.size(); ++measure)
    {
        measureLayouts[(size_t) measure].x = x;
        x += measureLayouts[(size_t) measure].width;
    }

    x = firstMeasureLeft * staffSpace;

    for (auto measure = shown.getStart() - 1; measure >= 0; --measure)
    {
        x -= measureLayouts[(size_t) measure].width;
        measureLayouts[(size_t) measure].x = x;
    }
}

void StaffView::followPart()
{
    part = score.findPart (partId);
}

void StaffView::changeListenerCallback (juce::ChangeBroadcaster*)
{
    // A part that's been taken out shows nothing, until its view goes too.
    followPart();

    if (part < 0)
        return;

    updateLayout();

    if (selectedMeasure.has_value() && *selectedMeasure >= score.getNumMeasures())
        selectedMeasure.reset();

    // The tuplet being placed may have gone, e.g. undone, or been changed.
    if (tupletProgress.has_value() && ! getTupletInProgress().has_value())
        tupletProgress.reset();

    // The notes tied to the one under the pointer while editing may have changed.
    if (editHover.has_value())
        editHoverChain = getTiedNotes (*editHover);

    // The height follows how far the music reaches above and below the staves.
    setSize (getContentWidth(), getContentHeight());
    updateChordButtons();
    repaint();
}

//==============================================================================
float StaffView::getStaffTop (Staff staff) const
{
    const auto trebleTop = std::round ((float) juce::jmax (0, getHeight() - getContentHeight()) / 2.0f)
                         + getMarginAbove() * staffSpace;

    return staff == Staff::treble ? trebleTop
                                  : trebleTop + (staffHeight + staffGap) * staffSpace;
}

float StaffView::getY (Staff staff, int staffPosition) const
{
    return getStaffTop (staff) + (float) (topLine - staffPosition) * staffSpace / 2.0f;
}

float StaffView::getOnsetX (int measure, double onset) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    return layout.x + layout.padding + (float) onset * layout.beatWidth;
}

float StaffView::getEventX (int measure, const StaffEvent& event) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    return event.centred ? layout.x + layout.width / 2.0f : getOnsetX (measure, event.onset);
}

int StaffView::findMeasure (float x) const
{
    const auto after = std::upper_bound (measureLayouts.begin(), measureLayouts.end(), x,
                                         [] (float value, const MeasureLayout& layout) { return value < layout.x; });

    if (after == measureLayouts.begin())
        return -1;

    const auto measure = (int) std::distance (measureLayouts.begin(), after) - 1;
    const auto& layout = measureLayouts[(size_t) measure];
    return x < layout.x + layout.width && getShownMeasures().contains (measure) ? measure : -1;
}

juce::Rectangle<int> StaffView::getBeatArea (int measure, double beat) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return {};

    const auto width = measureLayouts[(size_t) measure].beatWidth;

    return juce::Rectangle<float> (getOnsetX (measure, beat) - width / 2.0f, 0.0f, width, (float) getHeight())
               .getSmallestIntegerContainer();
}

juce::Rectangle<float> StaffView::getMeasureBox (int measure) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    const auto top = getStaffTop (Staff::treble) - (getMarginAbove() - 0.4f) * staffSpace;
    const auto bottom = getStaffTop (Staff::bass) + (staffHeight + getMarginBelow() - 0.4f) * staffSpace;

    return { layout.x + 0.3f * staffSpace, top, layout.width - 0.6f * staffSpace, bottom - top };
}

float StaffView::getSymbolBaseline() const
{
    return getStaffTop (Staff::treble) - getSymbolOffset() * staffSpace;
}

float StaffView::getNumeralBaseline() const
{
    return getStaffTop (Staff::bass) + (staffHeight + getNumeralOffset()) * staffSpace;
}

//==============================================================================
std::optional<int> StaffView::getMeasureAt (juce::Point<float> point) const
{
    const auto top = getStaffTop (Staff::treble) - getMarginAbove() * staffSpace;
    const auto bottom = getStaffTop (Staff::bass) + (staffHeight + getMarginBelow()) * staffSpace;

    if (point.y < top || point.y >= bottom)
        return {};

    if (const auto measure = findMeasure (point.x); measure >= 0)
        return measure;

    return {};
}

juce::Rectangle<int> StaffView::getMeasureArea (int measure) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    return juce::Rectangle<float> (layout.x, 0.0f, layout.width, (float) getHeight()).getSmallestIntegerContainer();
}

int StaffView::getFinalBarlineX() const
{
    if (measureLayouts.empty())
        return 0;

    const auto& last = measureLayouts[(size_t) juce::jmax (0, getShownMeasures().getEnd() - 1)];
    return juce::roundToInt (last.x + last.width);
}

std::optional<Note> StaffView::getNoteAt (juce::Point<float> point) const
{
    // Adding from the scale, the notes going on are the ones of its length. Placing the scale or
    // a rhythm, they start on one of the key's notes.
    auto note = getNoteAt (point, scalePlacement.has_value() ? (double) scalePlacement->length / Score::slotsPerBeat : noteLength,
                           ! isPlacingNotes());

    if (note.has_value())
    {
        note->length = noteLength;
        note->staccato = staccato;
    }

    return note;
}

std::optional<Note> StaffView::getNoteAt (juce::Point<float> point, double length, bool chromatic, std::optional<int> inVoice) const
{
    const auto measure = findMeasure (point.x);

    if (measure < 0 || ! isInClickRange (point))
        return {};

    const auto staffDivide = getStaffTop (Staff::treble) + (staffHeight + staffGap / 2.0f) * staffSpace;
    const auto staff = point.y < staffDivide ? Staff::treble : Staff::bass;

    // How far up the staff, in lines and spaces from its bottom line, and the line or space below
    const auto height = (getY (staff, 0) - point.y) / (staffSpace / 2.0f);
    const auto lowestPosition = staff == Staff::treble ? lowestTreblePosition : lowestBassPosition;
    const auto highestPosition = staff == Staff::treble ? highestTreblePosition : highestBassPosition;
    const auto below = juce::jlimit (lowestPosition, highestPosition, (int) std::floor (height));
    const auto fraction = juce::jlimit (0.0f, 1.0f, height - (float) below);

    // The nearest beat, or for a shorter note, the nearest step of its length without its dot: an
    // eighth, 16th, 32nd or 64th. Notes already there can be clicked wherever they start.
    auto grid = Score::slotsPerBeat;

    while (grid > 1 && grid > (int) std::lround (length * Score::slotsPerBeat))
        grid /= 2;
    // In the voice asked for, or either
    const auto inVoices = [&] (auto&& check)
    {
        for (int each = 0; each < Score::numVoices; ++each)
            if ((! inVoice.has_value() || *inVoice == each) && check (each))
                return true;

        return false;
    };

    auto slot = getSlotAt (measure, point.x, grid, [&] (double beat)
    {
        return inVoices ([&] (int each) { return ! score.getNotes (part, staff, measure, beat, each).empty(); });
    });

    // Or where anything in the voice starts, a note or a rest, if that's nearer: so a note can go
    // just after a shorter one, or a rest, such as a dotted eighth after a 16th rest, off the
    // grid of its own length.
    auto nearest = std::abs (point.x - getOnsetX (measure, (double) slot / Score::slotsPerBeat));

    for (int each = 0; each < Score::numVoices; ++each)
    {
        const auto* content = inVoice.has_value() && *inVoice != each ? nullptr : getVoiceContent (measure, staff, each);

        if (content == nullptr)
            continue;

        for (const auto& event : content->events)
        {
            const auto onsetSlot = event.onset * Score::slotsPerBeat;

            if (event.tupletStart.has_value() || event.centred || std::abs (onsetSlot - std::round (onsetSlot)) > 1.0e-6)
                continue;

            if (const auto distance = std::abs (point.x - getOnsetX (measure, event.onset)); distance < nearest)
            {
                nearest = distance;
                slot = (int) std::lround (onsetSlot);
            }
        }
    }

    const auto beat = (double) slot / Score::slotsPerBeat;
    const auto lowerStep = getBottomLineStep (staff) + below;
    const music::Pitch lower { lowerStep, getAlterAt (staff, measure, beat, lowerStep) };

    // In the voice asked for, or the one it goes in, from what's there
    const auto inItsVoice = [&] (music::Pitch pitch)
    {
        Note note { staff, measure, beat, pitch, part, length, false, inVoice.value_or (0) };

        if (! inVoice.has_value())
            note.voice = getVoiceFor (note);

        return note;
    };

    if (below >= highestPosition)
        return inItsVoice (lower);

    const music::Pitch upper { lowerStep + 1, getAlterAt (staff, measure, beat, lowerStep + 1) };

    // A whole tone apart, the middle half of the way is the semitone between.
    if (! chromatic || upper.getMidiNoteNumber() - lower.getMidiNoteNumber() != 2 || fraction < 0.25f || fraction >= 0.75f)
        return inItsVoice (fraction < 0.5f ? lower : upper);

    const music::Pitch raised { lower.step, lower.alter + 1 }, lowered { upper.step, upper.alter - 1 };
    const auto keyAlterations = music::getKeyAlterations (score.getKey());
    const auto sharps = std::count_if (keyAlterations.begin(), keyAlterations.end(), [] (int a) { return a > 0; });
    const auto flats = std::count_if (keyAlterations.begin(), keyAlterations.end(), [] (int a) { return a < 0; });
    const auto pitchClass = music::mod (raised.getMidiNoteNumber(), 12);

    // A natural, if there's one; never a double sharp or flat; then as the key goes
    const auto between = raised.alter == 0                                      ? raised
                       : lowered.alter == 0                                     ? lowered
                       : std::abs (raised.alter) > 1                            ? lowered
                       : std::abs (lowered.alter) > 1                           ? raised
                       : sharps > 0                                             ? raised
                       : flats > 0                                              ? lowered
                       : pitchClass == 3 || pitchClass == 10                    ? lowered
                                                                                : raised;

    return inItsVoice (between);
}

int StaffView::getVoiceFor (const Note& note) const
{
    // A note written on its line or space, in a chord or a tuplet, is in its own voice.
    for (int each = 0; each < Score::numVoices; ++each)
    {
        const auto& written = score.getNotes (part, note.staff, note.measure, note.beat, each);

        if (std::any_of (written.begin(), written.end(), [&] (const music::Pitch& p) { return p.step == note.pitch.step; }))
            return each;

        if (const auto tuplet = score.getTuplet (part, note.staff, note.measure, note.beat, each))
            for (int i = 0; i < tuplet->getNumNotes(); ++i)
                if (std::abs (tuplet->getNoteOnset (i) - note.beat) < 1.0e-9 && tuplet->pitches[(size_t) i].step == note.pitch.step)
                    return each;
    }

    // Otherwise it's the voice a new note goes in there.
    return score.chooseVoice (part, note.staff, note.measure, note.beat, note.length, Score::Adding::note, note.pitch).voice;
}

int StaffView::getVoiceStartingAt (Staff staff, int measure, double beat) const
{
    // The second, where only it has a note, tuplet or rest written in starting there
    const auto startsThere = [&] (int each)
    {
        return ! score.getNotes (part, staff, measure, beat, each).empty() || score.getRestLength (part, staff, measure, beat, each).has_value()
            || [&] { const auto tuplet = score.getTuplet (part, staff, measure, beat, each); return tuplet.has_value() && juce::exactlyEqual (tuplet->beat, beat); }();
    };

    return startsThere (1) && ! startsThere (0) ? 1 : 0;
}

int StaffView::getAlterAt (Staff staff, int measure, double beat, int step) const
{
    for (int each = 0; each < Score::numVoices; ++each)
        if (const auto written = findNoteUnder (Note { staff, measure, beat, { step, 0 }, part, 1.0, false, each }))
            return written->pitch.alter;

    return music::getKeyAlterations (score.getKey())[(size_t) music::mod (step, 7)];
}

int StaffView::getAlterInForce (Staff staff, int measure, double beat, int step) const
{
    auto alter = music::getKeyAlterations (score.getKey())[(size_t) music::mod (step, 7)];

    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return alter;

    // The last before the point, in either voice, is what's in force.
    auto latest = -1.0;

    for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
        for (const auto& event : content->events)
            if (event.onset < beat && event.onset >= latest)
                for (const auto& tone : event.tones)
                    if (tone.pitch.step == step)
                    {
                        alter = tone.pitch.alter;
                        latest = event.onset;
                    }

    return alter;
}

std::optional<std::pair<int, double>> StaffView::getDynamicPointAt (juce::Point<float> point) const
{
    const auto measure = findMeasure (point.x);

    if (measure < 0 || ! isInClickRange (point))
        return {};

    // Between beats, only where a note starts, on either staff
    const auto slot = getSlotAt (measure, point.x, Score::slotsPerBeat, [&] (double beat) { return hasNoteStartingAt (measure, beat); });
    return std::pair { measure, (double) slot / Score::slotsPerBeat };
}

bool StaffView::hasNoteStartingAt (int measure, double beat) const
{
    for (auto staff : { Staff::treble, Staff::bass })
        for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
            for (const auto& event : content->events)
                if (! event.isRest() && juce::exactlyEqual (event.onset, beat))
                    return true;

    return false;
}

double StaffView::getHairpinEndAt (float x) const
{
    const auto measure = findMeasure (x);

    if (measure < 0)
    {
        const auto shown = getShownMeasures();
        return x < measureLayouts[(size_t) shown.getStart()].x ? (double) score.getMeasureStart (shown.getStart()) : (double) score.getMeasureStart (shown.getEnd());
    }

    const auto beats = score.getBeatsPerMeasure (measure);

    // The nearest beat, counting the barline after the last, or 64th note with a note starting there
    const auto& layout = measureLayouts[(size_t) measure];
    const auto inBeats = (x - layout.x - layout.padding) / layout.beatWidth;
    const auto slot = juce::jlimit (0, beats * Score::slotsPerBeat, juce::roundToInt (inBeats * (float) Score::slotsPerBeat));
    const auto between = (double) slot / Score::slotsPerBeat;
    const auto beat = slot % Score::slotsPerBeat != 0 && hasNoteStartingAt (measure, between)
                          ? between
                          : (double) juce::jlimit (0, beats, juce::roundToInt (inBeats));

    return toScoreBeats (measure, beat);
}

double StaffView::toScoreBeats (int measure, double beat) const
{
    return score.getMeasureStart (measure) + beat;
}

std::pair<int, double> StaffView::fromScoreBeats (double beats) const
{
    const auto measure = juce::jmin (score.findMeasure (beats).first, score.getNumMeasures());
    return { measure, beats - score.getMeasureStart (measure) };
}

std::optional<std::pair<HairpinMark, bool>> StaffView::findHairpinAt (juce::Point<float> point) const
{
    if (std::abs (point.y - getMarkingCentreY()) > 1.3f * staffSpace)
        return {};

    for (const auto& hairpin : score.getHairpins (part))
    {
        const auto span = getHairpinSpan (hairpin.measure, hairpin.beat, toScoreBeats (hairpin.measure, hairpin.beat) + hairpin.length);

        if (std::abs (point.x - span.getEnd()) <= 0.8f * staffSpace)
            return std::pair { hairpin, true };

        if (span.contains (point.x))
            return std::pair { hairpin, false };
    }

    return {};
}

bool StaffView::isInClickRange (juce::Point<float> point) const
{
    const auto trebleTop = getStaffTop (Staff::treble);
    const auto bassBottom = getStaffTop (Staff::bass) + staffHeight * staffSpace;

    return point.y >= trebleTop - noteRoom * staffSpace && point.y < bassBottom + noteRoom * staffSpace;
}

int StaffView::getSlotAt (int measure, float x, int grid, const std::function<bool (double beat)>& hasNotesAt) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    const auto slotWidth = layout.beatWidth / (float) Score::slotsPerBeat;
    const auto slots = score.getSlotsPerMeasure (measure);
    const auto inSlots = (x - layout.x - layout.padding) / slotWidth;

    // The nearest 64th note, if notes start there
    if (const auto slot = juce::jlimit (0, slots - 1, juce::roundToInt (inSlots)); hasNotesAt ((double) slot / Score::slotsPerBeat))
        return slot;

    // Or else the nearest step of the grid
    grid = juce::jlimit (1, Score::slotsPerBeat, grid);
    return juce::jlimit (0, slots - grid, juce::roundToInt (inSlots / (float) grid) * grid);
}

void StaffView::setPlaybackPosition (std::optional<double> beats)
{
    const auto beat = beats.has_value() ? std::optional<int> ((int) *beats) : std::nullopt;

    if (beat == playingBeat)
        return;

    repaint (getPlaybackArea());
    playingBeat = beat;
    repaint (getPlaybackArea());
}

void StaffView::setStepMarker (std::optional<double> beats)
{
    if (beats.has_value() == stepMarker.has_value() && (! beats.has_value() || juce::exactlyEqual (*beats, *stepMarker)))
        return;

    stepMarker = beats;
    repaint();
}

juce::Rectangle<int> StaffView::getPlaybackArea() const
{
    if (! playingBeat.has_value())
        return {};

    // Recording a step at a time, a beat's width centred where the next step goes, even part
    // way through a beat
    if (stepMarker.has_value() && ! measureLayouts.empty())
    {
        const auto measure = juce::jlimit (0, (int) measureLayouts.size() - 1, fromScoreBeats (*stepMarker).first);
        const auto width = measureLayouts[(size_t) measure].beatWidth;
        return juce::Rectangle<float> (getScoreBeatsX (*stepMarker) - width / 2.0f, 0.0f, width, (float) getHeight()).getSmallestIntegerContainer();
    }

    const auto [measure, beat] = score.findMeasure (*playingBeat);
    return getBeatArea (measure, beat);
}

//==============================================================================
void StaffView::paint (juce::Graphics& g)
{
    g.fillAll (paperColour);
    drawnArticulations.clear();

    if (part < 0)
        return;

    // Only the measures that need repainting are drawn, allowing for symbols that overhang a little.
    const auto clip = g.getClipBounds().toFloat().expanded (3.0f * staffSpace, 0.0f);
    const auto shown = getShownMeasures();
    const auto firstMeasure = juce::jmax (shown.getStart(), findMeasure (juce::jmax (clip.getX(), measureLayouts[(size_t) shown.getStart()].x)));
    auto lastMeasure = findMeasure (clip.getRight());

    if (lastMeasure < 0)
        lastMeasure = shown.getEnd() - 1;

    for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
    {
        if (measure == selectedMeasure)
        {
            const auto box = getMeasureBox (measure);
            g.setColour (selectionColour.withAlpha (0.07f));
            g.fillRoundedRectangle (box, 0.7f * staffSpace);
            g.setColour (selectionColour);
            g.drawRoundedRectangle (box.reduced (1.0f), 0.7f * staffSpace, 2.0f);
        }
    }

    // The selected measures, in one box, and a line where they'd go, if they're being moved, if
    // they're selected in this view's part. On a line of a page, the box is just its measures.
    const auto shownSelection = [this]() -> std::optional<std::pair<int, int>>
    {
        if (! measureSelection.has_value() || part < measureSelection->parts.first || part > measureSelection->parts.second
            || measureSelection->measures.second >= (int) measureLayouts.size())
            return {};

        const auto shown = getShownMeasures();
        const auto first = juce::jmax (measureSelection->measures.first, shown.getStart());
        const auto last = juce::jmin (measureSelection->measures.second, shown.getEnd() - 1);
        return first <= last ? std::optional (std::pair { first, last }) : std::nullopt;
    }();

    if (shownSelection.has_value())
    {
        const auto first = getMeasureBox (shownSelection->first), last = getMeasureBox (shownSelection->second);
        const auto box = first.withRight (last.getRight());
        g.setColour (selectionColour.withAlpha (0.12f));
        g.fillRoundedRectangle (box, 0.7f * staffSpace);
        g.setColour (selectionColour.withAlpha (0.8f));
        g.drawRoundedRectangle (box.reduced (1.0f), 0.7f * staffSpace, 2.0f);
    }

    if (moveTarget.has_value() && ! measureLayouts.empty() && measureSelection.has_value()
        && part >= measureSelection->parts.first && part <= measureSelection->parts.second
        && getShownMeasures().getStart() <= *moveTarget && *moveTarget <= getShownMeasures().getEnd())
    {
        const auto x = *moveTarget < (int) measureLayouts.size() ? measureLayouts[(size_t) *moveTarget].x : (float) getFinalBarlineX();
        const auto box = getMeasureBox (0);
        g.setColour (selectionColour);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, box.getHeight()).withCentre ({ x, box.getCentreY() }), 2.0f);
    }

    if (playingBeat.has_value())
    {
        const auto area = getPlaybackArea().toFloat()
                              .withTop (getStaffTop (Staff::treble) - 2.0f * staffSpace)
                              .withBottom (getStaffTop (Staff::bass) + (staffHeight + 2.0f) * staffSpace);

        g.setColour (playbackColour);
        g.fillRoundedRectangle (area.reduced (0.5f * staffSpace, 0.0f), 0.5f * staffSpace);

        // Recording a step at a time, a thin red line down through it where the next step goes
        if (stepMarker.has_value() && ! measureLayouts.empty())
        {
            const auto x = getScoreBeatsX (*stepMarker);
            g.setColour (removalColour);
            g.fillRect (juce::Rectangle<float> (1.5f, area.getHeight()).withCentre ({ x, area.getCentreY() }));
        }
    }

    g.setColour (inkColour);

    const auto lineThickness = staffLineThickness * staffSpace;
    const auto linesLeft = systemLeft * staffSpace;
    const auto linesRight = (float) getFinalBarlineX();

    for (auto staff : { Staff::treble, Staff::bass })
        for (int line = 0; line <= topLine; line += 2)
            g.fillRect (juce::Rectangle<float> (linesLeft, getY (staff, line) - lineThickness / 2.0f,
                                                linesRight - linesLeft, lineThickness));

    drawHeader (g);

    for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
        drawMeasure (g, measure);

    g.setColour (inkColour);
    drawTies (g, juce::jmax (0, firstMeasure - 1), lastMeasure);
    drawTieDrag (g);
    drawHoverNote (g);
    drawHoverRest (g);
    drawMoveHint (g);
    drawSlurs (g);
    drawHairpins (g);
    drawPedals (g);
    drawHoverDynamic (g);
    drawScaleHint (g);
    drawRhythmHint (g);
    drawPasteHint (g);
    drawItemMoveHint (g);

    // The box being dragged out to select notes
    if (selectionBox.has_value())
    {
        g.setColour (editColour.withAlpha (0.08f));
        g.fillRect (*selectionBox);
        g.setColour (editColour.withAlpha (0.7f));
        g.drawRect (*selectionBox, 1.0f);
    }

    drawEndings (g);
    drawTempoMarks (g);
    drawFermatas (g);

    // A repeat sign, faintly, where a click would mark it
    if (const auto type = getChosenRepeat(); type.has_value() && *type != music::Repeat::endings && hoverRepeat.has_value() && ! hoverHintHidden
        && *hoverRepeat < score.getNumMeasures()
        && ! (*type == music::Repeat::start ? score.hasRepeatStart (*hoverRepeat) : score.hasRepeatEnd (*hoverRepeat)))
    {
        g.setColour (hoverColour);
        drawRepeatSign (g, *hoverRepeat, *type);
        g.setColour (inkColour);
    }

    // A time signature, faintly, where a click would change to it, if it isn't in force there already
    if (const auto beats = getChosenTimeSignature(); beats.has_value() && hoverRepeat.has_value() && ! hoverHintHidden
        && *hoverRepeat < score.getNumMeasures() && score.getBeatsPerMeasure (*hoverRepeat) != *beats)
    {
        g.setColour (hoverColour);
        drawTimeSignatureChange (g, *hoverRepeat, *beats);
        g.setColour (inkColour);
    }

    // And a first ending, with the end repeat it'd add if there isn't one
    if (getChosenRepeat() == music::Repeat::endings && hoverRepeat.has_value() && ! hoverHintHidden && score.getEnding (*hoverRepeat) == 0)
    {
        if (const auto span = score.getFirstEndingFrom (*hoverRepeat))
        {
            g.setColour (hoverColour);
            drawEndingBracket (g, span->first, span->second, 1);

            if (! score.hasRepeatEnd (span->second))
                drawRepeatSign (g, span->second, music::Repeat::end);

            g.setColour (inkColour);
        }
    }
}

juce::Range<float> StaffView::getEndingBracketSpan (int firstMeasure, int lastMeasure) const
{
    const auto& first = measureLayouts[(size_t) firstMeasure];
    const auto& last = measureLayouts[(size_t) lastMeasure];
    return { first.x + 0.3f * staffSpace, last.x + last.width - 0.3f * staffSpace };
}

void StaffView::drawEndingBracket (juce::Graphics& g, int firstMeasure, int lastMeasure, int ending) const
{
    const auto span = getEndingBracketSpan (firstMeasure, lastMeasure);
    const auto y = getStaffTop (Staff::treble) - getEndingOffset() * staffSpace;
    const auto hook = 1.0f * staffSpace;
    const auto thickness = 0.13f * staffSpace;

    g.fillRect (juce::Rectangle<float> (span.getStart(), y, span.getLength(), thickness));
    g.fillRect (juce::Rectangle<float> (span.getStart(), y, thickness, hook));

    // A first ending's closed at its end; a second's left open, as the music goes on.
    if (ending == 1)
        g.fillRect (juce::Rectangle<float> (span.getEnd() - thickness, y, thickness, hook));

    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.drawText (juce::String (ending) + ".", juce::Rectangle<float> (span.getStart() + 0.45f * staffSpace, y + 0.15f * staffSpace, 3.0f * staffSpace, hook),
                juce::Justification::centredLeft, false);
}

juce::Rectangle<float> StaffView::getTempoMarkBounds (int measure, double beat, music::Tempo tempo) const
{
    // Between the staves, as the dynamics are, its middle on the halfway line, starting just
    // before the beat, or just after a dynamic marked there
    const auto font = juce::Font (juce::FontOptions (tempoFontHeight, juce::Font::bold | juce::Font::italic));
    const auto width = juce::GlyphArrangement::getStringWidth (font, music::getTempoText (tempo));
    const auto height = font.getAscent() + font.getDescent();
    auto left = getOnsetX (measure, beat) - 0.5f * staffSpace;

    if (const auto dynamic = score.getDynamic (part, measure, beat))
        left = getOnsetX (measure, beat) + glyphs.getPath (Smufl::dynamics[(size_t) *dynamic]).getBounds().getWidth() / 2.0f + 0.4f * staffSpace;

    return { left, getMarkingCentreY() - height / 2.0f, width, height };
}

void StaffView::drawTempoMarks (juce::Graphics& g) const
{
    const auto chosen = getChosenTempo();
    g.setFont (juce::FontOptions (tempoFontHeight, juce::Font::bold | juce::Font::italic));

    const auto draw = [&] (int measure, double beat, music::Tempo tempo)
    {
        const auto bounds = getTempoMarkBounds (measure, beat, tempo);
        g.drawText (music::getTempoText (tempo), bounds.withWidth (bounds.getWidth() + staffSpace), juce::Justification::centredLeft, false);
    };

    const auto shown = getShownMeasures();

    for (auto measure = shown.getStart(); measure < shown.getEnd() && measure < score.getNumMeasures(); ++measure)
    {
        for (auto tempo : { music::Tempo::ritardando, music::Tempo::aTempo })
        {
            if (const auto beat = score.getTempoMark (measure, tempo))
            {
                // Under the eraser, or where a click would take it out, it's red.
                const auto underEraser = erasing && hoverErasable.tempo == std::pair { measure, tempo };
                const auto hovered = chosen == tempo && ! hoverHintHidden && hoverMarkPoint == std::pair { measure, *beat };
                g.setColour (underEraser || hovered ? removalColour : inkColour);
                draw (measure, *beat, tempo);
            }
        }
    }

    // Faintly, where a click would mark it
    if (chosen.has_value() && hoverMarkPoint.has_value() && ! hoverHintHidden)
    {
        const auto [measure, beat] = *hoverMarkPoint;

        if (measure < score.getNumMeasures() && beat < score.getBeatsPerMeasure (measure) && score.getTempoMark (measure, *chosen) != beat)
        {
            g.setColour (hoverColour);
            draw (measure, beat, *chosen);
        }
    }

    g.setColour (inkColour);
}

std::optional<std::pair<int, music::Tempo>> StaffView::findTempoMarkAt (juce::Point<float> point, std::optional<music::Tempo> only) const
{
    const auto shown = getShownMeasures();

    for (auto measure = shown.getStart(); measure < shown.getEnd() && measure < score.getNumMeasures(); ++measure)
        for (auto tempo : { music::Tempo::ritardando, music::Tempo::aTempo })
            if (const auto beat = score.getTempoMark (measure, tempo); beat.has_value() && (! only.has_value() || *only == tempo))
                if (getTempoMarkBounds (measure, *beat, tempo).expanded (0.3f * staffSpace).contains (point))
                    return std::pair { measure, tempo };

    return {};
}

std::optional<std::pair<int, double>> StaffView::getTempoPointAt (juce::Point<float> point) const
{
    const auto chosen = getChosenTempo();

    if (! chosen.has_value())
        return {};

    // Over one marked, the click takes it out.
    if (const auto marked = findTempoMarkAt (point, chosen))
        return std::pair { marked->first, *score.getTempoMark (marked->first, marked->second) };

    // On or around the staves, as for a dynamic
    const auto measure = findMeasure (point.x);

    if (measure < 0 || ! isInClickRange (point))
        return {};

    const auto slot = getSlotAt (measure, point.x, Score::slotsPerBeat, [&] (double beat) { return hasNoteStartingAt (measure, beat); });
    return std::pair { measure, (double) slot / Score::slotsPerBeat };
}

void StaffView::clickTempo (std::pair<int, double> point)
{
    const auto [measure, beat] = point;

    if (const auto chosen = getChosenTempo())
        score.setTempoMark (measure, *chosen, score.getTempoMark (measure, *chosen) == beat ? std::nullopt : std::optional (beat));

    // Show what the click did, rather than what another click would do.
    hoverHintHidden = true;
    repaint();
}

juce::Rectangle<float> StaffView::getFermataBounds (const FermataPoint& point) const
{
    // Centred over the notehead, just clear of the notes it's over, and of their stems and marks,
    // and of the staff: over the treble staff, or under the bass, with the arc's open side
    // towards the notes.
    const auto above = point.staff == Staff::treble;
    const auto glyph = glyphs.getPath (above ? Smufl::fermataAbove : Smufl::fermataBelow).getBounds();
    const auto x = getOnsetX (point.measure, point.beat);
    const auto clearance = juce::jmax (0.8f, getFermataReach (point) + 0.6f);

    if (above)
    {
        const auto bottom = getStaffTop (Staff::treble) - clearance * staffSpace;
        return glyph.withPosition (x - glyph.getWidth() / 2.0f, bottom - glyph.getHeight());
    }

    const auto top = getStaffTop (Staff::bass) + (staffHeight + clearance) * staffSpace;
    return glyph.withPosition (x - glyph.getWidth() / 2.0f, top);
}

float StaffView::getFermataReach (const FermataPoint& point) const
{
    if (! juce::isPositiveAndBelow (point.measure, (int) measureLayouts.size()))
        return 0.0f;

    const auto above = point.staff == Staff::treble;
    const auto outward = above ? 1 : -1;
    auto reach = 0.0f;

    for (const auto* content : measureLayouts[(size_t) point.measure].content.getVoices (point.staff))
    {
        for (const auto& event : content->events)
        {
            if (event.isRest() || std::abs (event.onset - point.beat) > 1.0e-9)
                continue;

            const auto layout = layOutEvent (event, point.staff, point.measure, *content);
            auto extreme = above ? layout.positions.back() : layout.positions.front();

            // A stem going its way, a little longer if it may be beamed or have a tuplet's number
            if (hasStem (event.duration) && layout.stemUp == above)
                extreme += outward * (7 + (event.tupletStart.has_value() ? 3 : 0));

            // Its staccato dot, tenuto and accent, when they're on its side
            if (const auto marks = (event.staccato ? 1 : 0) + (event.tenuto ? 1 : 0) + (event.accent ? 1 : 0); marks > 0 && layout.stemUp != above)
                extreme = above ? juce::jmax (extreme, layout.getArticulationPosition (marks - 1) + (event.accent ? 1 : 0))
                                : juce::jmin (extreme, layout.getArticulationPosition (marks - 1) - (event.accent ? 1 : 0));

            reach = juce::jmax (reach, above ? (float) (extreme - topLine) / 2.0f : (float) -extreme / 2.0f);
        }
    }

    return reach;
}

void StaffView::drawFermatas (juce::Graphics& g) const
{
    const auto draw = [&] (const FermataPoint& point)
    {
        const auto glyph = point.staff == Staff::treble ? Smufl::fermataAbove : Smufl::fermataBelow;
        const auto bounds = getFermataBounds (point);
        const auto path = glyphs.getPath (glyph).getBounds();
        glyphs.draw (g, glyph, bounds.getPosition() - path.getPosition());
    };

    const auto shown = getShownMeasures();
    const auto chosen = isFermataChosen() && ! hoverHintHidden;

    for (auto measure = shown.getStart(); measure < shown.getEnd() && measure < score.getNumMeasures(); ++measure)
    {
        for (auto staff : { Staff::treble, Staff::bass })
        {
            for (int slot = 0; slot < score.getSlotsPerMeasure (measure); ++slot)
            {
                const FermataPoint point { staff, measure, (double) slot / Score::slotsPerBeat };

                if (! score.hasFermata (part, staff, measure, point.beat))
                    continue;

                // Under the eraser, or where a click would take it out, it's red.
                const auto underEraser = erasing && hoverErasable.fermata == std::tuple { staff, measure, point.beat };
                g.setColour (underEraser || (chosen && hoverFermata == point) ? removalColour : inkColour);
                draw (point);
            }
        }
    }

    // Faintly, where a click would mark one
    if (chosen && hoverFermata.has_value() && ! score.hasFermata (part, hoverFermata->staff, hoverFermata->measure, hoverFermata->beat))
    {
        g.setColour (hoverColour);
        draw (*hoverFermata);
    }

    g.setColour (inkColour);
}

std::optional<StaffView::FermataPoint> StaffView::findFermataAt (juce::Point<float> point) const
{
    const auto measure = findMeasure (point.x);

    for (auto m = juce::jmax (getShownMeasures().getStart(), measure - 1); measure >= 0 && m <= measure + 1 && m < getShownMeasures().getEnd(); ++m)
        for (auto staff : { Staff::treble, Staff::bass })
            for (int slot = 0; slot < score.getSlotsPerMeasure (m); ++slot)
                if (const FermataPoint at { staff, m, (double) slot / Score::slotsPerBeat }; score.hasFermata (part, staff, m, at.beat)
                    && getFermataBounds (at).expanded (0.3f * staffSpace).contains (point))
                    return at;

    return {};
}

std::optional<StaffView::FermataPoint> StaffView::getFermataPointAt (juce::Point<float> point) const
{
    // Over one marked, the click takes it out.
    if (const auto marked = findFermataAt (point))
        return marked;

    const auto measure = findMeasure (point.x);

    if (measure < 0 || ! isInClickRange (point))
        return {};

    // Over what starts nearest across the measure, on the staff nearer the point
    const auto staff = point.y < getMarkingCentreY() ? Staff::treble : Staff::bass;
    std::optional<FermataPoint> nearest;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
    {
        for (const auto& event : content->events)
        {
            if (event.onset >= score.getBeatsPerMeasure (measure))
                continue;

            if (const auto distance = std::abs (getOnsetX (measure, event.onset) - point.x); distance < nearestDistance)
            {
                nearest = FermataPoint { staff, measure, event.onset };
                nearestDistance = distance;
            }
        }
    }

    return nearest;
}

void StaffView::drawEndings (juce::Graphics& g) const
{
    // Red under the eraser, or where a click with the endings chosen would take them out
    const auto takingOut = [&] (int measure)
    {
        const auto under = erasing ? hoverErasable.ending
                                   : getChosenRepeat() == music::Repeat::endings && ! hoverHintHidden ? hoverRepeat : std::nullopt;

        if (! under.has_value() || score.getEnding (*under) == 0)
            return false;

        // The pair the measure's in goes together.
        const auto span = score.getEndingSpan (*under);
        const auto pairFirst = score.getEnding (*under) == 2 && score.getEnding (span->first - 1) == 1 ? score.getEndingSpan (span->first - 1)->first : span->first;
        const auto pairLast = score.getEnding (*under) == 1 && score.getEnding (span->second + 1) == 2 ? score.getEndingSpan (span->second + 1)->second : span->second;
        return measure >= pairFirst && measure <= pairLast;
    };

    for (int measure = 0; measure < (int) measureLayouts.size();)
    {
        const auto span = score.getEndingSpan (measure);

        if (! span.has_value())
        {
            ++measure;
            continue;
        }

        g.setColour (takingOut (measure) ? removalColour : inkColour);
        drawEndingBracket (g, span->first, juce::jmin (span->second, (int) measureLayouts.size() - 1), score.getEnding (measure));
        measure = span->second + 1;
    }

    g.setColour (inkColour);
}

void StaffView::drawHeader (juce::Graphics& g) const
{
    const auto top = getStaffTop (Staff::treble);
    const auto bottom = getStaffTop (Staff::bass) + staffHeight * staffSpace;

    // The part's name at the top left, over the clefs, and a bar beside the active part's staves
    const auto titleTop = top - getChordButtonOffset() * staffSpace;
    const auto* firstButton = chordButtons[getShownMeasures().getStart()];
    const auto titleRight = firstButton == nullptr ? firstMeasureLeft * staffSpace : (float) firstButton->getX() - 0.5f * staffSpace;
    g.setColour (active ? selectionColour : measureNumberColour);
    g.setFont (juce::FontOptions (13.0f, active ? juce::Font::bold : juce::Font::plain));
    g.drawFittedText (title, juce::Rectangle<float> (systemLeft * staffSpace, titleTop, titleRight - systemLeft * staffSpace, 2.0f * staffSpace).toNearestInt(),
                      juce::Justification::centredLeft, 1, 0.8f);

    if (active)
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (0.5f * staffSpace, top, 0.85f * staffSpace, bottom), 0.15f * staffSpace);

    g.setColour (inkColour);

    // The brace, scaled to reach from the top of the treble staff to the bottom of the bass
    const auto& brace = glyphs.getPath (Smufl::brace);
    const auto braceBounds = brace.getBounds();

    g.fillPath (brace, juce::AffineTransform::translation (-braceBounds.getRight(), -braceBounds.getBottom())
                           .scaled ((bottom - top) / braceBounds.getHeight())
                           .translated ((systemLeft - 0.4f) * staffSpace, bottom));

    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (systemLeft * staffSpace, top,
                                                            (systemLeft + thinBarlineThickness) * staffSpace, bottom));

    glyphs.draw (g, Smufl::gClef, { clefLeft * staffSpace, getY (Staff::treble, 2) });
    glyphs.draw (g, Smufl::fClef, { clefLeft * staffSpace, getY (Staff::bass, 6) });

    // The key signature, in the standard order and positions (these are the treble staff's;
    // the bass staff's are a third lower)
    const auto keyAlterations = music::getKeyAlterations (score.getKey());
    const auto sharps = std::any_of (keyAlterations.begin(), keyAlterations.end(), [] (int a) { return a > 0; });
    const std::array<int, 7> sharpLetters { 3, 0, 4, 1, 5, 2, 6 }, sharpPositions { 8, 5, 9, 6, 3, 7, 4 };
    const std::array<int, 7> flatLetters { 6, 2, 5, 1, 4, 0, 3 }, flatPositions { 4, 7, 3, 6, 2, 5, 1 };

    const auto& letters = sharps ? sharpLetters : flatLetters;
    const auto& positions = sharps ? sharpPositions : flatPositions;
    const auto advance = (sharps ? 1.05f : 0.95f) * staffSpace;

    for (auto staff : { Staff::treble, Staff::bass })
        for (size_t i = 0; i < letters.size() && keyAlterations[(size_t) letters[i]] != 0; ++i)
            glyphs.draw (g, sharps ? Smufl::accidentalSharp : Smufl::accidentalFlat,
                         { keySignatureLeft * staffSpace + (float) i * advance,
                           getY (staff, positions[i] - (staff == Staff::bass ? 2 : 0)) });

    for (auto staff : { Staff::treble, Staff::bass })
    {
        if (pageLine.has_value() && ! pageLine->timeSignature)
            break;

        glyphs.draw (g, (juce::juce_wchar) (Smufl::timeSig0 + score.getOpeningBeatsPerMeasure()), { timeSignatureLeft * staffSpace, getY (staff, 6) });
        glyphs.draw (g, (juce::juce_wchar) (Smufl::timeSig0 + 4), { timeSignatureLeft * staffSpace, getY (staff, 2) });
    }
}

void StaffView::drawMeasure (juce::Graphics& g, int measure) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    const auto top = getStaffTop (Staff::treble);
    const auto bottom = getStaffTop (Staff::bass) + staffHeight * staffSpace;
    const auto right = layout.x + layout.width;

    g.setColour (inkColour);

    // A change of time signature, red under the eraser or where a click would take it out
    if (const auto beats = score.getTimeSignatureChange (measure))
    {
        const auto underEraser = erasing && hoverErasable.timeSignature == measure;
        const auto clickWouldTakeOut = getChosenTimeSignature() == beats && hoverRepeat == measure && ! hoverHintHidden;
        g.setColour (underEraser || clickWouldTakeOut ? removalColour : inkColour);
        drawTimeSignatureChange (g, measure, *beats);
        g.setColour (inkColour);
    }

    // Repeat signs, red under the eraser or where a click would take them out
    for (auto type : { music::Repeat::start, music::Repeat::end })
    {
        const auto marked = type == music::Repeat::start ? score.hasRepeatStart (measure) : score.hasRepeatEnd (measure);
        const auto underEraser = erasing && hoverErasable.repeat == std::pair { measure, type };
        const auto clickWouldTakeOut = getChosenRepeat() == type && hoverRepeat == measure && ! hoverHintHidden;

        if (marked)
        {
            g.setColour (underEraser || clickWouldTakeOut ? removalColour : inkColour);
            drawRepeatSign (g, measure, type);
            g.setColour (inkColour);
        }
    }

    // A measure ending with a repeat sign has the sign for its barline.
    if (! score.hasRepeatEnd (measure) && measure == score.getNumMeasures() - 1)
    {
        // A final barline: a thin line, then a thick one
        const auto thickLeft = right - thickBarlineThickness * staffSpace;
        const auto thinRight = thickLeft - thinThickBarlineSeparation * staffSpace;

        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (thickLeft, top, right, bottom));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (thinRight - thinBarlineThickness * staffSpace, top,
                                                                thinRight, bottom));
    }
    else if (! score.hasRepeatEnd (measure))
    {
        const auto thickness = thinBarlineThickness * staffSpace;
        g.fillRect (juce::Rectangle<float> (right - thickness / 2.0f, top, thickness, bottom - top));
    }

    for (auto staff : { Staff::treble, Staff::bass })
        drawStaff (g, measure, staff);

    drawRolls (g, measure);
    drawLabels (g, measure);
    drawDynamics (g, measure);

    g.setColour (measureNumberColour);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (juce::String (measure + 1),
                juce::Rectangle<float> (layout.x + 2.0f, top - 1.7f * staffSpace, 40.0f, 1.4f * staffSpace),
                juce::Justification::bottomLeft, false);
}

std::vector<std::vector<size_t>> StaffView::groupBeams (const std::vector<const StaffEvent*>& notes)
{
    std::vector<std::vector<size_t>> groups;
    const auto beamable = [&] (size_t i) { return getFlagCount (notes[i]->duration) > 0; };
    const auto isEighth = [&] (size_t i) { return notes[i]->duration == Duration::eighth; };

    for (size_t first = 0; first < notes.size();)
    {
        if (! beamable (first))
        {
            ++first;
            continue;
        }

        // A run of eighths and shorter notes, each starting as the one before ends
        auto end = first + 1;

        while (end < notes.size() && beamable (end)
               && notes[end]->tupletStart == notes[end - 1]->tupletStart
               && std::abs (notes[end]->onset - (notes[end - 1]->onset + notes[end - 1]->getPlayedBeats())) < 1.0e-9)
            ++end;

        // A tuplet's notes are beamed together, and with nothing else.
        if (notes[first]->tupletStart.has_value())
        {
            std::vector<size_t> group;

            for (auto i = first; i < end; ++i)
                group.push_back (i);

            groups.push_back (group);
            first = end;
            continue;
        }

        // Every four eighths in a row share a beam, counting from the first of them; the rest of
        // the run is beamed a beat at a time.
        const auto startsFourEighths = [&] (size_t i)
        {
            if (i + 3 >= end || ! (isEighth (i) && isEighth (i + 1) && isEighth (i + 2) && isEighth (i + 3)))
                return false;

            auto stretchStart = i;

            while (stretchStart > first && isEighth (stretchStart - 1))
                --stretchStart;

            return (i - stretchStart) % 4 == 0;
        };

        auto addingToBeat = false;      // whether the last group is a beat's, which the next note may join

        for (auto i = first; i < end;)
        {
            if (startsFourEighths (i))
            {
                groups.push_back ({ i, i + 1, i + 2, i + 3 });
                i += 4;
                addingToBeat = false;
                continue;
            }

            if (addingToBeat && (int) std::floor (notes[i]->onset) == (int) std::floor (notes[groups.back().back()]->onset))
                groups.back().push_back (i);
            else
                groups.push_back ({ i });

            addingToBeat = true;
            ++i;
        }

        first = end;
    }

    return groups;
}

void StaffView::drawStaff (juce::Graphics& g, int measure, Staff staff) const
{
    for (const auto* staffVoice : measureLayouts[(size_t) measure].content.getVoices (staff))
        drawVoice (g, measure, staff, *staffVoice);
}

int StaffView::getRestOffset (int measure, Staff staff, const StaffContent& content, const StaffEvent& rest) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return 0;

    return getRestOffset (measureLayouts[(size_t) measure].content, staff, content, rest);
}

int StaffView::getRestOffset (const MeasureContent& measureContent, Staff staff, const StaffContent& content, const StaffEvent& rest) const
{
    // Sharing the staff, the first voice's rests go higher, and the second's lower, and further
    // still if that's what it takes to clear the other voice's notes while they last, with a
    // space between, staying on a line or in a space as they would.
    if (! content.hasOtherVoice())
        return 0;

    const auto duration = rest.duration;
    const auto isLong = duration == Duration::whole || duration == Duration::half || duration == Duration::dottedHalf;
    const auto first = content.voice == 0;
    auto offset = first ? 2 : isLong ? -4 : -2;

    // How far the rest reaches below and above where it's put, in lines and spaces
    const auto reach = duration == Duration::thirtySecond || duration == Duration::sixtyFourth ? 4 : 3;
    const auto below = duration == Duration::whole ? -1 : duration == Duration::half || duration == Duration::dottedHalf ? 0 : -reach;
    const auto above = duration == Duration::whole ? 0 : duration == Duration::half || duration == Duration::dottedHalf ? 1 : reach;
    const auto base = duration == Duration::whole ? middleLine + 2 : middleLine;
    const auto end = rest.onset + (rest.centred ? (double) Score::maxBeatsPerMeasure : getBeats (duration));      // a whole measure's, however long

    for (const auto* other : measureContent.getVoices (staff))
    {
        if (other == &content)
            continue;

        for (const auto& event : other->events)
        {
            if (event.isRest() || event.onset >= end - 1.0e-9 || event.onset + event.getPlayedBeats() <= rest.onset + 1.0e-9)
                continue;

            for (const auto& tone : event.tones)
            {
                const auto position = tone.pitch.step - getBottomLineStep (staff);

                if (first)
                    offset = juce::jmax (offset, position + 2 - below - base);
                else
                    offset = juce::jmin (offset, position - 2 - above - base);
            }
        }
    }

    // On a line or in a space as it would be: an even number of steps away
    if (offset % 2 != 0)
        offset += first ? 1 : -1;

    return offset;
}

std::optional<float> StaffView::getWrittenRestY (const RestSpot& spot) const
{
    if (const auto* content = getVoiceContent (spot.measure, spot.staff, spot.voice))
        for (const auto& event : content->events)
            if (event.writtenRest && juce::exactlyEqual (event.onset, spot.beat))
                return getY (spot.staff, (event.duration == Duration::whole ? middleLine + 2 : middleLine)
                                             + getRestOffset (spot.measure, spot.staff, *content, event));

    return {};
}

void StaffView::drawVoice (juce::Graphics& g, int measure, Staff staff, const StaffContent& content) const
{
    const auto keyAlterations = music::getKeyAlterations (score.getKey());
    const auto beamable = content.notesPerBeat > 1;

    std::map<int, int> alterationsInForce;
    std::vector<NoteLayout> notes;
    std::vector<bool> rolled;
    std::vector<const StaffEvent*> noteEvents;

    notes.reserve (content.events.size());

    // An accidental lasts to the end of the measure on its line or space whichever voice it's
    // in, so the other voice's notes before each of these count too.
    const StaffContent* otherVoice = nullptr;

    for (const auto* staffVoice : measureLayouts[(size_t) measure].content.getVoices (staff))
        if (staffVoice != &content)
            otherVoice = staffVoice;

    size_t otherApplied = 0;

    for (const auto& event : content.events)
    {
        for (; otherVoice != nullptr && otherApplied < otherVoice->events.size()
               && otherVoice->events[otherApplied].onset < event.onset - 1.0e-9; ++otherApplied)
            for (const auto& tone : otherVoice->events[otherApplied].tones)
                alterationsInForce[tone.pitch.step] = tone.pitch.alter;

        if (event.isRest())
        {
            // A rest written in is red when the eraser or a click would take it out.
            const auto underEraser = erasing && hoverErasable.rest.has_value() && hoverErasable.rest->voice == content.voice && hoverErasable.rest->staff == staff
                                  && hoverErasable.rest->measure == measure && juce::exactlyEqual (hoverErasable.rest->beat, event.onset);
            const auto clickRemoves = placingRests && ! hoverHintHidden && hoverRest.has_value() && event.writtenRest && hoverRest->voice == content.voice
                                   && hoverRest->staff == staff && hoverRest->measure == measure && juce::exactlyEqual (hoverRest->beat, event.onset)
                                   && score.getRestLength (part, staff, measure, event.onset, content.voice) == std::optional (hoverRest->length);

            if (event.writtenRest && (underEraser || clickRemoves))
                g.setColour (removalColour);
            else if (content.source == StaffContent::Source::notes && isRestSelected (staff, measure, event.onset, content.voice))
                g.setColour (editColour);

            drawRest (g, staff, getEventX (measure, event), event.duration, getRestOffset (measure, staff, content, event));
            g.setColour (inkColour);
            continue;
        }

        notes.emplace_back (event, staff, getEventX (measure, event), alterationsInForce, keyAlterations);
        rolled.push_back (event.rolled);
        noteEvents.push_back (&event);

        // Sharing the staff, each voice's stems go its own way, as far as its notes take them.
        if (content.stemsUp.has_value())
        {
            notes.back().stemUp = *content.stemsUp;
            notes.back().toMiddleLine = false;
            notes.back().placeNoteheads();
        }
    }

    const auto beamGroups = beamable ? groupBeams (noteEvents) : std::vector<std::vector<size_t>>();

    std::vector<std::vector<NoteLayout*>> beams;

    for (const auto& group : beamGroups)
    {
        if (group.size() < 2)
            continue;

        std::vector<NoteLayout*> beamed;

        for (auto index : group)
            beamed.push_back (&notes[index]);

        // The group's stems all point the same way, away from its note furthest from the middle
        // line, and the beam slopes at most a staff space.
        auto lowest = std::numeric_limits<int>::max();
        auto highest = std::numeric_limits<int>::min();

        for (const auto* note : beamed)
        {
            lowest = juce::jmin (lowest, note->positions.front());
            highest = juce::jmax (highest, note->positions.back());
        }

        const auto stemUp = content.stemsUp.value_or (middleLine - lowest > highest - middleLine);
        const auto direction = stemUp ? -1.0f : 1.0f;

        for (auto* note : beamed)
        {
            note->stemUp = stemUp;
            note->beamed = true;
            note->placeNoteheads();
        }

        const auto stemX = [] (const NoteLayout& note) { return note.getStemLeft() + stemThickness * staffSpace / 2.0f; };
        const auto nearestY = [&] (const NoteLayout& note)
        {
            return getY (staff, stemUp ? note.positions.back() : note.positions.front());
        };

        const auto& first = *beamed.front();
        const auto& last = *beamed.back();
        const auto x1 = stemX (first);
        const auto x2 = stemX (last);
        auto y1 = nearestY (first) + direction * stemLength * staffSpace;
        auto y2 = y1 + juce::jlimit (-staffSpace, staffSpace, nearestY (last) + direction * stemLength * staffSpace - y1);

        const auto beamY = [&] (float x) { return x2 > x1 ? y1 + (y2 - y1) * (x - x1) / (x2 - x1) : y1; };

        // Move the beam away from the notes until every stem is long enough, longer the more
        // beams there are.
        auto beamCount = 1;

        for (const auto* note : beamed)
            beamCount = juce::jmax (beamCount, getFlagCount (note->duration));

        const auto minStem = (beamCount > 1 ? 3.0f + 0.75f * (float) (beamCount - 2) : 2.5f) * staffSpace;
        auto shift = 0.0f;

        for (const auto* note : beamed)
            shift = juce::jmax (shift, minStem - (beamY (stemX (*note)) - nearestY (*note)) * direction);

        y1 += direction * shift;
        y2 += direction * shift;

        // A beam over notes far from the staff still reaches the middle line, unless it's one
        // voice's of two.
        const auto middleY = getY (staff, middleLine);
        const auto innerEdge = stemUp ? juce::jmax (y1, y2) - middleY : middleY - juce::jmin (y1, y2);

        if (innerEdge > 0.0f && ! content.hasOtherVoice())
        {
            y1 += direction * innerEdge;
            y2 += direction * innerEdge;
        }

        for (auto* note : beamed)
            note->stemEnd = beamY (stemX (*note));

        beams.push_back (beamed);
    }

    // Each tuplet's notes, together. Ones that aren't beamed have their stems the same way too,
    // away from the note furthest from the middle line, for the bracket on that side.
    std::vector<std::vector<NoteLayout*>> tuplets;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        if (! noteEvents[i]->tupletStart.has_value())
            continue;

        if (i > 0 && noteEvents[i - 1]->tupletStart == noteEvents[i]->tupletStart)
            tuplets.back().push_back (&notes[i]);
        else
            tuplets.push_back ({ &notes[i] });
    }

    for (auto& tuplet : tuplets)
    {
        if (tuplet.front()->beamed)
            continue;

        auto lowest = std::numeric_limits<int>::max();
        auto highest = std::numeric_limits<int>::min();

        for (const auto* note : tuplet)
        {
            lowest = juce::jmin (lowest, note->positions.front());
            highest = juce::jmax (highest, note->positions.back());
        }

        for (auto* note : tuplet)
        {
            note->stemUp = content.stemsUp.value_or (middleLine - lowest > highest - middleLine);
            note->placeNoteheads();
        }
    }

    // The note under the pointer is red, to show a click will take it out. A chord's
    // notes are taken out wherever they are in the measure; a quarter note only on its own beat.
    // While editing, the note under the pointer, or being moved, is blue instead.
    // The notes tied to it are blue too, as they move with it.
    // A chord's note being moved, or that would be, is blue on its own.
    const auto chordNote = movedChordNote.has_value() ? movedChordNote : chordNoteHover;
    const auto editChain = editedNote.has_value() ? editedChain
                         : chordNote.has_value() ? std::vector<Note> { chordNote->note }
                                                 : editHoverChain;

    if (! editChain.empty())
    {
        for (size_t i = 0; i < notes.size(); ++i)
        {
            std::optional<int> editedPosition;

            for (const auto& edited : editChain)
                if (edited.staff == staff && edited.voice == content.voice && edited.measure == measure && juce::exactlyEqual (notes[i].onset, edited.beat))
                    editedPosition = edited.pitch.step - getBottomLineStep (staff);

            drawNote (g, staff, notes[i], rolled[i], editedPosition, editColour);
        }
    }
    else
    {
        std::optional<int> highlightedPosition;

        // Only a chord's note a click would take out: one with another sharp or flat would be
        // changed to the hovered one's. A click on a note of its own selects it instead, so it's
        // red only under the eraser.
        // Erasing, it's the voice of the note the eraser's over.
        const auto hoverVoice = erasing && hoverErasable.note.has_value() ? hoverErasable.note->voice : hoverNote.has_value() ? hoverNote->voice : 0;

        if (hoverNote.has_value() && ! hoverHintHidden && hoverNote->staff == staff && hoverNote->measure == measure
            && (hoverVoice == content.voice || content.source != StaffContent::Source::notes)
            && (erasing || content.source != StaffContent::Source::notes))
            if (const auto under = findNoteUnder (*hoverNote); ! under.has_value() || under->pitch.alter == hoverNote->pitch.alter)
                highlightedPosition = hoverNote->pitch.step - getBottomLineStep (staff);

        // A tuplet's taken out all together, so all its notes are red when a click would take
        // one out. Placing tuplets, a click doesn't take anything out.
        if (isPlacingTuplets())
            highlightedPosition.reset();

        std::optional<double> hoveredTuplet;

        for (size_t i = 0; i < notes.size() && highlightedPosition.has_value(); ++i)
            if (noteEvents[i]->tupletStart.has_value() && std::abs (notes[i].onset - hoverNote->beat) < 1.0e-9
                && std::find (notes[i].positions.begin(), notes[i].positions.end(), *highlightedPosition) != notes[i].positions.end())
                hoveredTuplet = noteEvents[i]->tupletStart;

        // The notes of the tuplet being placed that haven't been yet are faint.
        const auto inProgress = getTupletInProgress();

        // The note selected is blue.
        const auto selectedPosition = [&] (size_t i) -> std::optional<int>
        {
            if (selectedNote.has_value() && selectedNote->part == part && selectedNote->staff == staff && selectedNote->measure == measure
                && selectedNote->voice == content.voice && content.source == StaffContent::Source::notes && std::abs (notes[i].onset - selectedNote->beat) < 1.0e-9)
                if (const auto position = selectedNote->pitch.step - getBottomLineStep (staff);
                    std::find (notes[i].positions.begin(), notes[i].positions.end(), position) != notes[i].positions.end())
                    return position;

            return {};
        };

        // So are the notes, rests and tuplets selected together, or in the box being dragged.
        const auto selectedHeads = [&] (size_t i)
        {
            std::vector<bool> heads (notes[i].positions.size());

            if (content.source != StaffContent::Source::notes)
                return heads;

            const auto wholeTuplet = noteEvents[i]->tupletStart.has_value()
                                  && isItemSelected ({ WrittenItem::Kind::tuplet, staff, measure, *noteEvents[i]->tupletStart, {}, 0.0, content.voice });

            for (size_t head = 0; head < heads.size(); ++head)
                heads[head] = wholeTuplet
                           || (! noteEvents[i]->tupletStart.has_value()
                               && isItemSelected ({ WrittenItem::Kind::note, staff, measure, notes[i].onset,
                                                    { notes[i].positions[head] + getBottomLineStep (staff), notes[i].alters[head] }, 0.0, content.voice }));

            return heads;
        };

        for (size_t i = 0; i < notes.size(); ++i)
        {
            if (const auto heads = selectedHeads (i); std::find (heads.begin(), heads.end(), true) != heads.end())
            {
                drawNote (g, staff, notes[i], rolled[i], heads, editColour);
                continue;
            }

            if (const auto selected = selectedPosition (i))
            {
                drawNote (g, staff, notes[i], rolled[i], selected, editColour, selectedNote->pitch.alter);
                continue;
            }

            if (const auto start = noteEvents[i]->tupletStart)
            {
                const auto pending = inProgress.has_value() && inProgress->staff == staff && inProgress->voice == content.voice && inProgress->measure == measure
                                  && juce::exactlyEqual (inProgress->beat, *start)
                                  && notes[i].onset > inProgress->getNoteOnset (tupletProgress->placed) - 1.0e-9;

                g.setColour (pending ? hoverColour : inkColour);
                drawNote (g, staff, notes[i], rolled[i], hoveredTuplet == start ? std::optional (notes[i].positions.front()) : std::nullopt,
                          removalColour);
                g.setColour (inkColour);
                continue;
            }

            // A Random chord's notes are taken out one at a time, so only the one under the pointer is red.
            const auto onItsOwn = content.source == StaffContent::Source::notes || hasRandomChord (measure, notes[i].onset);
            const auto isHovered = highlightedPosition.has_value()
                                && (! onItsOwn || juce::exactlyEqual (notes[i].onset, (double) hoverNote->beat));
            drawNote (g, staff, notes[i], rolled[i], isHovered ? highlightedPosition : std::nullopt, removalColour);
        }
    }

    for (const auto& note : notes)
        drawStem (g, staff, note);

    for (auto& beamed : beams)
        drawBeams (g, staff, beamed);

    for (const auto& tuplet : tuplets)
        drawTupletMark (g, staff, tuplet);

    for (size_t i = 0; i < notes.size(); ++i)
        drawArticulations (g, staff, measure, content.voice, notes[i], *noteEvents[i]);
}

void StaffView::drawArticulations (juce::Graphics& g, Staff staff, int measure, int voice, const NoteLayout& note, const StaffEvent& event) const
{
    const ArticulationPoint here { staff, measure, note.onset, voice };
    const auto chosen = getChosenArticulation();
    const auto hovered = chosen.has_value() && ! hoverHintHidden && hoverArticulation == here;
    const auto x = note.getStaccatoX();
    const auto direction = note.stemUp ? -1.0f : 1.0f;
    auto index = 0;

    for (auto articulation : { music::Articulation::staccato, music::Articulation::tenuto, music::Articulation::accent })
    {
        const auto has = articulation == music::Articulation::staccato ? event.staccato
                       : articulation == music::Articulation::tenuto   ? event.tenuto
                                                                       : event.accent;
        const auto hint = hovered && chosen == articulation;

        if (! has && ! hint)
            continue;

        const auto glyph = articulation == music::Articulation::staccato ? Smufl::articStaccatoAbove
                         : articulation == music::Articulation::tenuto   ? Smufl::articTenutoAbove
                                                                         : Smufl::articAccentAbove;
        const auto glyphBounds = glyphs.getPath (glyph).getBounds();

        // An accent's a little taller, so it's half a space further out.
        const auto y = getY (staff, note.getArticulationPosition (index)) + (articulation == music::Articulation::accent ? direction * 0.5f * staffSpace : 0.0f);
        const auto bounds = glyphBounds.withCentre ({ x, y });
        ++index;

        if (has)
            drawnArticulations.push_back ({ here, articulation, bounds });

        // Red under the eraser, or where a click would take it out; faint where a click would mark it.
        const auto underEraser = erasing && hoverErasable.articulation == std::pair { here, articulation };
        const auto colour = has && (hint || underEraser) ? removalColour : has ? inkColour : hoverColour;

        // drawNote draws the staccato dot, so it's only drawn again to show it red or faint.
        if (articulation == music::Articulation::staccato && has && colour == inkColour)
            continue;

        g.setColour (colour);
        glyphs.draw (g, glyph, bounds.getPosition() - glyphBounds.getPosition());
        g.setColour (inkColour);
    }
}

bool StaffView::isRollChosen() const
{
    return marking.has_value() && std::holds_alternative<music::Roll> (*marking);
}

int StaffView::getStepAt (float y) const
{
    const auto staffDivide = getStaffTop (Staff::treble) + (staffHeight + staffGap / 2.0f) * staffSpace;
    const auto staff = y < staffDivide ? Staff::treble : Staff::bass;
    const auto position = topLine - (int) std::lround ((y - getStaffTop (staff)) * 2.0f / staffSpace);
    return position + getBottomLineStep (staff);
}

std::optional<std::pair<int, double>> StaffView::getRollPointAt (juce::Point<float> point) const
{
    const auto measure = findMeasure (point.x);

    if (measure < 0 || measure >= (int) measureLayouts.size() || ! isInClickRange (point))
        return {};

    std::optional<std::pair<int, double>> nearest;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (auto staff : { Staff::treble, Staff::bass })
        for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
            for (const auto& event : content->events)
                if (! event.isRest() && event.onset < score.getBeatsPerMeasure (measure))
                    if (const auto distance = std::abs (getEventX (measure, event) - point.x); distance < nearestDistance)
                    {
                        nearest = std::pair { measure, event.onset };
                        nearestDistance = distance;
                    }

    return nearest;
}

std::optional<StaffView::RollShape> StaffView::getRollShape (int measure, double beat, const RollRange& range) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return {};

    std::optional<RollShape> shape;

    for (auto staff : { Staff::treble, Staff::bass })
    {
        for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
        {
            for (const auto& event : content->events)
            {
                if (event.isRest() || std::abs (event.onset - beat) > 0.5 / Score::slotsPerBeat)
                    continue;

                const auto layout = layOutEvent (event, staff, measure, *content);

                for (size_t i = 0; i < layout.positions.size(); ++i)
                {
                    if (! range.covers (layout.positions[i] + getBottomLineStep (staff)))
                        continue;

                    // Clear of the notes' heads and accidentals, on both staves
                    const auto right = layout.centreX - layout.getLeftReach (false) - 0.25f * staffSpace;
                    const auto y = getY (staff, layout.positions[i]);

                    if (! shape.has_value())
                        shape = RollShape { right, y, y };

                    shape->right = juce::jmin (shape->right, right);
                    shape->top = juce::jmin (shape->top, y);
                    shape->bottom = juce::jmax (shape->bottom, y);
                }
            }
        }
    }

    // Reaching a little past the top and bottom notes
    if (shape.has_value())
    {
        shape->top -= 0.6f * staffSpace;
        shape->bottom += 0.6f * staffSpace;
    }

    return shape;
}

std::optional<std::pair<int, double>> StaffView::findRollAt (juce::Point<float> point) const
{
    const auto near = findMeasure (point.x);

    for (auto measure = juce::jmax (0, near - 1); near >= 0 && measure <= near + 1 && measure < (int) measureLayouts.size(); ++measure)
        for (const auto& [beat, range] : score.getRolls (part, measure))
            if (const auto shape = getRollShape (measure, beat, range))
                if (juce::Rectangle<float>::leftTopRightBottom (shape->right - 1.2f * staffSpace, shape->top, shape->right + 0.3f * staffSpace, shape->bottom).contains (point))
                    return std::pair { measure, beat };

    return {};
}

void StaffView::drawRolls (juce::Graphics& g, int measure) const
{
    const auto chosen = isRollChosen() && ! hoverHintHidden;

    for (const auto& [beat, range] : score.getRolls (part, measure))
    {
        const auto here = std::pair { measure, beat };

        // The one being dragged over is drawn as it'll be instead.
        if (rollDrag.has_value() && rollDrag->measure == measure && juce::exactlyEqual (rollDrag->beat, beat))
            continue;

        if (const auto shape = getRollShape (measure, beat, range))
        {
            // Red where a click or the eraser would take it out
            const auto removes = (chosen && ! rollDrag.has_value() && hoverRoll == here) || (erasing && hoverErasable.roll == here);
            g.setColour (removes ? removalColour : inkColour);
            drawRollSign (g, shape->right, shape->top, shape->bottom);
        }
    }

    // Faintly, where a click would mark one, over all the notes there, or the drag would, over those it covers
    std::optional<std::pair<std::pair<int, double>, RollRange>> hint;

    if (rollDrag.has_value() && isRollChosen())
        hint = { { rollDrag->measure, rollDrag->beat }, rollDrag->fromStep == rollDrag->toStep ? RollRange {}
                                                                                                : RollRange { juce::jmin (rollDrag->fromStep, rollDrag->toStep),
                                                                                                              juce::jmax (rollDrag->fromStep, rollDrag->toStep) } };
    else if (chosen && hoverRoll.has_value() && ! score.getRoll (part, hoverRoll->first, hoverRoll->second).has_value())
        hint = { *hoverRoll, RollRange {} };

    if (hint.has_value() && hint->first.first == measure)
    {
        if (const auto shape = getRollShape (measure, hint->first.second, hint->second))
        {
            g.setColour (hoverColour);
            drawRollSign (g, shape->right, shape->top, shape->bottom);
        }
    }

    g.setColour (inkColour);
}

std::optional<music::Articulation> StaffView::getChosenArticulation() const
{
    if (marking.has_value())
        if (const auto* articulation = std::get_if<music::Articulation> (&*marking))
            return *articulation;

    return {};
}

std::optional<std::pair<StaffView::ArticulationPoint, music::Articulation>> StaffView::findArticulationAt (juce::Point<float> point) const
{
    for (const auto& [at, articulation, bounds] : drawnArticulations)
        if (bounds.expanded (0.25f * staffSpace).contains (point))
            return std::pair { at, articulation };

    return {};
}

std::optional<StaffView::ArticulationPoint> StaffView::getArticulationPointAt (juce::Point<float> point) const
{
    // Over one of the chosen kind, the click takes it out.
    if (const auto marked = findArticulationAt (point); marked.has_value() && marked->second == getChosenArticulation())
        return marked->first;

    const auto measure = findMeasure (point.x);

    if (measure < 0 || measure >= (int) measureLayouts.size() || ! isInClickRange (point))
        return {};

    // The notes nearest across the measure, on the staff nearer the point, and of two voices
    // there, the one nearer up or down
    const auto staff = point.y < getMarkingCentreY() ? Staff::treble : Staff::bass;
    std::optional<ArticulationPoint> nearest;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (const auto* content : measureLayouts[(size_t) measure].content.getVoices (staff))
    {
        for (const auto& event : content->events)
        {
            if (event.isRest() || event.onset >= score.getBeatsPerMeasure (measure))
                continue;

            auto middle = 0.0f;

            for (const auto& tone : event.tones)
                middle += getY (staff, tone.pitch.step - getBottomLineStep (staff)) / (float) event.tones.size();

            if (const auto distance = std::abs (getEventX (measure, event) - point.x) + 0.05f * std::abs (middle - point.y); distance < nearestDistance)
            {
                nearest = ArticulationPoint { staff, measure, event.onset, content->voice };
                nearestDistance = distance;
            }
        }
    }

    return nearest;
}

void StaffView::drawTupletMark (juce::Graphics& g, Staff staff, const std::vector<NoteLayout*>& tuplet) const
{
    if (tuplet.empty())
        return;

    const auto stemUp = tuplet.front()->stemUp;
    const auto direction = stemUp ? -1.0f : 1.0f;

    // How far its stems reach, as drawStem() draws them, or its noteheads, for notes without them
    auto reach = stemUp ? std::numeric_limits<float>::max() : std::numeric_limits<float>::lowest();

    for (const auto* note : tuplet)
    {
        auto end = getY (staff, stemUp ? note->positions.back() : note->positions.front());

        if (note->beamed)
            end = note->stemEnd;
        else if (hasStem (note->duration))
        {
            const auto flags = getFlagCount (note->duration);
            const auto length = (stemLength + getExtraStemLength (flags)) * staffSpace;
            const auto middleY = getY (staff, middleLine);
            end = stemUp ? juce::jmin (end - length, middleY) : juce::jmax (end + length, middleY);
        }

        reach = stemUp ? juce::jmin (reach, end) : juce::jmax (reach, end);
    }

    // Its number, how many notes it has, a little past them, between the first note and the last
    const auto left = tuplet.front()->getHeadsLeft();
    const auto right = tuplet.back()->getHeadsLeft() + tuplet.back()->headWidth;
    const auto centreX = (left + right) / 2.0f;
    juce::Path numeral;
    auto digitX = 0.0f;

    for (const auto digit : juce::String ((int) tuplet.size()))
    {
        auto digitPath = glyphs.getPath ((juce::juce_wchar) (Smufl::tuplet0 + (digit - '0')));
        const auto bounds = digitPath.getBounds();
        numeral.addPath (digitPath, juce::AffineTransform::translation (digitX - bounds.getX(), 0.0f));
        digitX += bounds.getWidth() + 0.05f * staffSpace;
    }

    const auto numeralBounds = numeral.getBounds();
    const auto centreY = reach + direction * (tuplet.front()->beamed ? 1.0f : 1.2f) * staffSpace;

    g.fillPath (numeral, juce::AffineTransform::translation (centreX - numeralBounds.getCentreX(), centreY - numeralBounds.getCentreY()));

    // Notes that aren't beamed have a bracket from the first to the last, with the number in a gap
    // in the middle, and hooks at its ends towards the notes.
    if (tuplet.front()->beamed)
        return;

    const auto thickness = 0.12f * staffSpace;
    const auto gap = numeralBounds.getWidth() / 2.0f + 0.35f * staffSpace;
    const auto hook = 0.7f * staffSpace;
    juce::Path bracket;
    bracket.startNewSubPath (left, centreY - direction * hook);
    bracket.lineTo (left, centreY);
    bracket.lineTo (centreX - gap, centreY);
    bracket.startNewSubPath (centreX + gap, centreY);
    bracket.lineTo (right, centreY);
    bracket.lineTo (right, centreY - direction * hook);
    g.strokePath (bracket, juce::PathStrokeType (thickness));
}

void StaffView::drawNote (juce::Graphics& g, Staff staff, const NoteLayout& note, bool rolled,
                          std::optional<int> highlightedPosition, juce::Colour highlightColour, std::optional<int> highlightedAlter) const
{
    std::vector<bool> heads (note.positions.size());

    for (size_t i = 0; i < note.positions.size(); ++i)
        heads[i] = note.positions[i] == highlightedPosition && (! highlightedAlter.has_value() || note.alters[i] == *highlightedAlter);

    drawNote (g, staff, note, rolled, heads, highlightColour);
}

void StaffView::drawNote (juce::Graphics& g, Staff staff, const NoteLayout& note, bool rolled,
                          const std::vector<bool>& highlightedHeads, juce::Colour highlightColour) const
{
    drawLedgerLines (g, staff, note.positions, note.headLefts, note.headWidth);

    for (size_t i = 0; i < note.positions.size(); ++i)
    {
        const auto highlighted = i < highlightedHeads.size() && highlightedHeads[i];

        if (highlighted)
            g.setColour (highlightColour);

        glyphs.draw (g, getNoteheadGlyph (note.duration), { note.headLefts[i], getY (staff, note.positions[i]) });

        if (highlighted)
            g.setColour (inkColour);
    }

    const auto headsLeft = *std::min_element (note.headLefts.begin(), note.headLefts.end());
    const auto headsRight = *std::max_element (note.headLefts.begin(), note.headLefts.end()) + note.headWidth;

    // A dotted note has its dot in a space: beside a note in a space, or in the space above a
    // note on a line. A flag hanging from a stem going up would run into it, so it's past the flag.
    if (isDotted (note.duration))
    {
        std::set<int> dotPositions;

        for (auto position : note.positions)
            dotPositions.insert (isLine (position) ? position + 1 : position);

        auto dotX = headsRight + 0.35f * staffSpace;

        if (note.stemUp && ! note.beamed && getFlagCount (note.duration) > 0)
            dotX = juce::jmax (dotX, note.getStemLeft() + glyphs.getPath (Smufl::flag8thUp).getBounds().getRight() + 0.25f * staffSpace);

        for (auto position : dotPositions)
            glyphs.draw (g, Smufl::augmentationDot, { dotX, getY (staff, position) });
    }

    auto leftmost = headsLeft;

    for (size_t i = 0; i < note.positions.size(); ++i)
    {
        if (! note.accidentals[i].has_value())
            continue;

        const auto glyph = getAccidentalGlyph (*note.accidentals[i]);
        const auto right = note.getAccidentalRight (note.accidentalColumns[i]);
        const auto bounds = glyphs.getPath (glyph).getBounds();

        glyphs.draw (g, glyph, { right - bounds.getRight(), getY (staff, note.positions[i]) });
        leftmost = juce::jmin (leftmost, right - bounds.getWidth());
    }

    if (rolled && note.positions.size() > 1)
        drawRollSign (g, leftmost - 0.25f * staffSpace,
                      getY (staff, note.positions.back()) - 0.6f * staffSpace,
                      getY (staff, note.positions.front()) + 0.6f * staffSpace);

    // A staccato note's dot is the note's colour when the note's on its own, so it would go
    // with it; with others, it stays for them.
    if (note.staccato)
    {
        const auto highlighted = note.positions.size() == 1 && ! highlightedHeads.empty() && highlightedHeads.front();

        if (highlighted)
            g.setColour (highlightColour);

        drawStaccatoDot (g, staff, note.getStaccatoX(), note.getStaccatoPosition());

        if (highlighted)
            g.setColour (inkColour);
    }
}

void StaffView::drawStem (juce::Graphics& g, Staff staff, const NoteLayout& note) const
{
    if (! hasStem (note.duration))
        return;

    const auto flags = note.beamed ? 0 : getFlagCount (note.duration);
    const auto stemLeft = note.getStemLeft();
    auto end = note.stemEnd;

    if (! note.beamed)
    {
        // The stem reaches an octave past the outermost note, and at least to the middle line.
        const auto length = (stemLength + getExtraStemLength (flags)) * staffSpace;
        const auto middleY = getY (staff, middleLine);

        end = note.stemUp ? getY (staff, note.positions.back()) - length
                          : getY (staff, note.positions.front()) + length;

        if (note.toMiddleLine)
            end = note.stemUp ? juce::jmin (end, middleY) : juce::jmax (end, middleY);
    }

    const auto start = note.stemUp ? getY (staff, note.positions.front()) - stemAttachmentOffset * staffSpace
                                   : getY (staff, note.positions.back()) + stemAttachmentOffset * staffSpace;

    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (stemLeft, juce::jmin (start, end),
                                                            stemLeft + stemThickness * staffSpace, juce::jmax (start, end)));

    if (flags > 0)
    {
        // The flag's anchor, which meets the end of the stem, from Bravura's metadata
        const auto glyph = note.stemUp ? (flags == 1 ? Smufl::flag8thUp : flags == 2 ? Smufl::flag16thUp : flags == 3 ? Smufl::flag32ndUp : Smufl::flag64thUp)
                                       : (flags == 1 ? Smufl::flag8thDown : flags == 2 ? Smufl::flag16thDown : flags == 3 ? Smufl::flag32ndDown : Smufl::flag64thDown);
        const auto anchor = note.stemUp ? (flags == 1 ? -0.04f : flags == 2 ? -0.088f : flags == 3 ? 0.376f : 1.168f)
                                        : (flags == 1 ? 0.132f : flags == 2 ? 0.128f : flags == 3 ? -0.448f : -1.264f);

        glyphs.draw (g, glyph, { stemLeft, end + anchor * staffSpace });
    }
}

void StaffView::drawBeams (juce::Graphics& g, Staff, std::vector<NoteLayout*>& beamed) const
{
    const auto& first = *beamed.front();
    const auto& last = *beamed.back();
    const auto left = first.getStemLeft();
    const auto right = last.getStemLeft() + stemThickness * staffSpace;
    const auto towardsNotes = first.stemUp ? 1.0f : -1.0f;
    const auto thickness = towardsNotes * beamThickness * staffSpace;
    const auto beamY = [&] (float x) { return right > left ? first.stemEnd + (last.stemEnd - first.stemEnd) * (x - left) / (right - left) : first.stemEnd; };

    const auto drawBeam = [&] (int level, float from, float to)
    {
        const auto offset = towardsNotes * (float) level * (beamThickness + beamSpacing) * staffSpace;
        juce::Path path;
        path.startNewSubPath (from, beamY (from) + offset);
        path.lineTo (to, beamY (to) + offset);
        path.lineTo (to, beamY (to) + offset + thickness);
        path.lineTo (from, beamY (from) + offset + thickness);
        path.closeSubPath();
        g.fillPath (path);
    };

    // The main beam joins them all. Each beam after it joins the notes next to one another that
    // are short enough to have it: a second for 16ths and shorter, a third for 32nds and 64ths, and a fourth for 64ths. A note
    // without a neighbour to share it with has a short one, pointing into the group.
    drawBeam (0, left, right);

    for (int level = 1; level < 4; ++level)
    {
        for (size_t i = 0; i < beamed.size();)
        {
            if (getFlagCount (beamed[i]->duration) <= level)
            {
                ++i;
                continue;
            }

            auto end = i + 1;

            while (end < beamed.size() && getFlagCount (beamed[end]->duration) > level)
                ++end;

            const auto from = beamed[i]->getStemLeft();
            const auto to = beamed[end - 1]->getStemLeft() + stemThickness * staffSpace;
            const auto stub = 1.1f * staffSpace;

            if (end - i > 1)
                drawBeam (level, from, to);
            else if (i == 0)
                drawBeam (level, from, from + stub);
            else
                drawBeam (level, to - stub, to);

            i = end;
        }
    }
}

void StaffView::drawLedgerLines (juce::Graphics& g, Staff staff, const std::vector<int>& staffPositions,
                                 const std::vector<float>& noteheadLefts, float noteheadWidth) const
{
    const auto thickness = legerLineThickness * staffSpace;
    const auto extension = legerLineExtension * staffSpace;

    // Each ledger line runs under every notehead that's on it or further from the staff.
    const auto drawLedgerLine = [&] (int linePosition, auto isBeyondLine)
    {
        auto left = std::numeric_limits<float>::max();
        auto right = std::numeric_limits<float>::lowest();

        for (size_t i = 0; i < staffPositions.size(); ++i)
        {
            if (isBeyondLine (staffPositions[i], linePosition))
            {
                left = juce::jmin (left, noteheadLefts[i]);
                right = juce::jmax (right, noteheadLefts[i] + noteheadWidth);
            }
        }

        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (left - extension, getY (staff, linePosition) - thickness / 2.0f,
                                                                right + extension, getY (staff, linePosition) + thickness / 2.0f));
    };

    const auto [lowest, highest] = std::minmax_element (staffPositions.begin(), staffPositions.end());

    for (auto line = topLine + 2; line <= *highest; line += 2)
        drawLedgerLine (line, [] (int position, int linePosition) { return position >= linePosition; });

    for (auto line = -2; line >= *lowest; line -= 2)
        drawLedgerLine (line, [] (int position, int linePosition) { return position <= linePosition; });
}

void StaffView::drawRollSign (juce::Graphics& g, float right, float top, float bottom) const
{
    // A rolled chord's wavy line, built from Bravura's arpeggiato segments turned upright
    const auto& segment = glyphs.getPath (Smufl::wiggleArpeggiatoUp);
    const auto segmentLength = 1.02f * staffSpace;
    const auto count = juce::jmax (1, (int) std::ceil ((bottom - top) / segmentLength));

    for (int i = 0; i < count; ++i)
        g.fillPath (segment, juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi)
                                 .translated (right, bottom - (float) i * segmentLength));
}

void StaffView::drawLabels (juce::Graphics& g, int measure) const
{
    // Each of the measure's chords, the measure's or its two halves', has its own.
    for (const auto& played : measureLayouts[(size_t) measure].content.chords)
        drawChordLabels (g, measure, played);
}

void StaffView::drawChordLabels (juce::Graphics& g, int measure, const MeasureContent::ChordPlayed& played) const
{
    const auto& content = measureLayouts[(size_t) measure].content;
    const auto& chord = played.chord;
    const auto& events = content.staves[(size_t) played.style.staff].events;

    // Both labels are centred on the chord's first note.
    const auto first = std::find_if (events.begin(), events.end(), [&played] (const StaffEvent& event)
                                     { return ! event.isRest() && event.onset >= played.onset - 1.0e-9; });

    if (first == events.end())
        return;

    const auto x = getEventX (measure, *first);

    if (chord.symbol.isNotEmpty())
    {
        g.setColour (inkColour);
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawSingleLineText (chord.symbol, juce::roundToInt (x), juce::roundToInt (getSymbolBaseline()),
                              juce::Justification::horizontallyCentred);
    }

    if (chord.numeral.isEmpty() || ! chordControlsShown)
        return;

    // The numeral, then any + or ° (or the M of a major 7th) at its top right, and its figures
    // stacked beside that. Times has no flat sign, so a ♭ before the numeral comes from the
    // sans-serif font.
    const juce::Font numeralFont (juce::FontOptions ("Times New Roman", 22.0f, juce::Font::plain));
    const juce::Font flatFont (juce::FontOptions (20.0f));
    const juce::Font figureFont (juce::FontOptions ("Times New Roman", 13.0f, juce::Font::plain));
    const auto baseline = getNumeralBaseline();

    const auto flatSign = juce::String::charToString (0x266D);
    const auto flat = chord.numeral.startsWith (flatSign) ? flatSign : juce::String();
    const auto roman = chord.numeral.substring (flat.length());
    const auto flatWidth = juce::GlyphArrangement::getStringWidth (flatFont, flat);
    const auto numeralWidth = flatWidth + juce::GlyphArrangement::getStringWidth (numeralFont, roman);
    const auto numeralLeft = x - numeralWidth / 2.0f;

    g.setColour (numeralColour);
    g.setFont (flatFont);
    g.drawSingleLineText (flat, juce::roundToInt (numeralLeft), juce::roundToInt (baseline));
    g.setFont (numeralFont);
    g.drawSingleLineText (roman, juce::roundToInt (numeralLeft + flatWidth), juce::roundToInt (baseline));

    g.setFont (figureFont);
    auto figureX = x + numeralWidth / 2.0f + 1.0f;

    for (const auto& mark : { chord.sign, chord.seventhMark })
    {
        if (mark.isEmpty())
            continue;

        g.drawSingleLineText (mark, juce::roundToInt (figureX), juce::roundToInt (baseline - 9.0f));
        figureX += juce::GlyphArrangement::getStringWidth (figureFont, mark) + 1.0f;
    }

    auto figuresWidth = 0.0f;

    for (int i = 0; i < chord.figures.size(); ++i)
    {
        g.drawSingleLineText (chord.figures[i], juce::roundToInt (figureX), juce::roundToInt (baseline - 9.0f + 11.0f * (float) i));
        figuresWidth = juce::jmax (figuresWidth, juce::GlyphArrangement::getStringWidth (figureFont, chord.figures[i]));
    }

    // A suspended chord's sus2 or sus4 after them, on the numeral's line
    if (chord.suspension.isNotEmpty())
        g.drawSingleLineText (chord.suspension, juce::roundToInt (figureX + figuresWidth + (figuresWidth > 0.0f ? 1.0f : 0.0f)), juce::roundToInt (baseline));
}

std::optional<music::Tone> StaffView::findNoteUnder (const Note& note) const
{
    if (! juce::isPositiveAndBelow (note.measure, (int) measureLayouts.size()))
        return {};

    // A chord's notes count wherever they are in the chord, the measure or its half; a quarter
    // note only on its own beat, in its own voice.
    const auto& first = measureLayouts[(size_t) note.measure].content.staves[(size_t) note.staff];
    const auto* voiceContent = first.source != StaffContent::Source::notes ? &first : getVoiceContent (note.measure, note.staff, note.voice);

    if (voiceContent == nullptr)
        return {};

    const auto& content = *voiceContent;
    const auto chordIndex = score.getChordIndexAt (part, note.measure, note.beat);

    for (const auto& event : content.events)
    {
        if (content.source == StaffContent::Source::notes && ! juce::exactlyEqual (event.onset, (double) note.beat))
            continue;

        if (content.source != StaffContent::Source::notes && score.getChordIndexAt (part, note.measure, event.onset) != chordIndex)
            continue;

        for (const auto& tone : event.tones)
            if (tone.pitch.step == note.pitch.step)
                return tone;
    }

    return {};
}

void StaffView::drawRepeatSign (juce::Graphics& g, int measure, music::Repeat type) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    const auto top = getStaffTop (Staff::treble);
    const auto bottom = getStaffTop (Staff::bass) + staffHeight * staffSpace;
    const auto thick = thickBarlineThickness * staffSpace, thin = thinBarlineThickness * staffSpace;
    const auto separation = thinThickBarlineSeparation * staffSpace;
    const auto line = [&] (float left, float width) { g.fillRect (juce::Rectangle<float>::leftTopRightBottom (left, top, left + width, bottom)); };

    // The dots, in the two spaces either side of each staff's middle line
    const auto dots = [&] (float centreX)
    {
        for (auto staff : { Staff::treble, Staff::bass })
            for (auto position : { middleLine - 1, middleLine + 1 })
                g.fillEllipse (juce::Rectangle<float> (2.0f * repeatDotRadius * staffSpace, 2.0f * repeatDotRadius * staffSpace)
                                   .withCentre ({ centreX, getY (staff, position) }));
    };

    if (type == music::Repeat::start)
    {
        // Going on from an end repeat, the two share the thick line, drawn with the end, unless
        // there's a change of time signature between them.
        const auto timeSignatureRoom = getTimeSignatureRoom (score, measure);
        const auto left = layout.x + timeSignatureRoom;
        const auto shared = measure > 0 && score.hasRepeatEnd (measure - 1) && timeSignatureRoom <= 0.0f;
        const auto thinLeft = shared ? left + separation : left + thick + separation;

        if (! shared)
            line (left, thick);

        line (thinLeft, thin);
        dots (thinLeft + thin + (repeatDotSeparation + repeatDotRadius) * staffSpace);
    }
    else
    {
        const auto right = layout.x + layout.width;
        const auto thinLeft = right - thick - separation - thin;
        line (right - thick, thick);
        line (thinLeft, thin);
        dots (thinLeft - (repeatDotSeparation + repeatDotRadius) * staffSpace);
    }
}

juce::Range<float> StaffView::getRepeatSignSpan (int measure, music::Repeat type) const
{
    const auto& layout = measureLayouts[(size_t) measure];
    const auto width = (repeatSignWidth - 0.5f) * staffSpace;

    const auto startLeft = layout.x + getTimeSignatureRoom (score, measure);

    return type == music::Repeat::start ? juce::Range<float> (startLeft, startLeft + width)
                                        : juce::Range<float> (layout.x + layout.width - width, layout.x + layout.width);
}

std::optional<int> StaffView::getRepeatMeasureAt (juce::Point<float> point) const
{
    const auto measure = findMeasure (point.x);

    if (measure < 0 || ! isInClickRange (point))
        return {};

    return measure;
}

std::optional<int> StaffView::getChosenTimeSignature() const
{
    if (marking.has_value())
        if (const auto* timeSignature = std::get_if<music::TimeSignature> (&*marking))
            return (int) *timeSignature;

    return {};
}

juce::Rectangle<float> StaffView::getTimeSignatureChangeBounds (int measure) const
{
    const auto left = measureLayouts[(size_t) measure].x + timeSignatureChangeInset * staffSpace;
    const auto top = getStaffTop (Staff::treble), bottom = getStaffTop (Staff::bass) + staffHeight * staffSpace;
    return juce::Rectangle<float>::leftTopRightBottom (left, top, left + (timeSignatureChangeWidth - 2.0f * timeSignatureChangeInset) * staffSpace, bottom);
}

void StaffView::drawTimeSignatureChange (juce::Graphics& g, int measure, int beats) const
{
    const auto left = measureLayouts[(size_t) measure].x + timeSignatureChangeInset * staffSpace;

    for (auto staff : { Staff::treble, Staff::bass })
    {
        glyphs.draw (g, (juce::juce_wchar) (Smufl::timeSig0 + beats), { left, getY (staff, 6) });
        glyphs.draw (g, (juce::juce_wchar) (Smufl::timeSig0 + 4), { left, getY (staff, 2) });
    }
}

void StaffView::drawHoverNote (juce::Graphics& g) const
{
    if (! hoverNote.has_value() || hoverHintHidden
        || hoverNote->measure >= score.getNumMeasures() || hoverNote->beat >= score.getBeatsPerMeasure (hoverNote->measure))
        return;

    // Over a note, the note itself is highlighted instead, unless the click would change its sharp
    // or flat. Placing tuplets, a click doesn't take anything out, so the note always shows.
    if (const auto under = findNoteUnder (*hoverNote);
        ! isPlacingTuplets() && under.has_value() && under->pitch.alter == hoverNote->pitch.alter)
        return;

    drawGhostNote (g, *hoverNote);
}

void StaffView::drawGhostNote (juce::Graphics& g, const Note& note) const
{
    // The notehead of the note's length, once it's fitted into what's left of the measure:
    // filled for a dotted quarter or shorter, open for a half or longer
    // A tuplet's note is as long as its notes are written, which always fit.
    const auto noteSlots = (int) std::lround (note.length * Score::slotsPerBeat);
    const auto offGrid = std::abs (note.beat * Score::slotsPerBeat - std::round (note.beat * Score::slotsPerBeat)) > 1.0e-6;
    const auto room = isPlacingTuplets() || offGrid ? noteSlots : (int) std::lround ((score.getBeatsPerMeasure (note.measure) - note.beat) * Score::slotsPerBeat);
    const auto slots = Score::fitNoteLength (noteSlots, room);
    const auto duration = getDurationForBeats ((double) slots / Score::slotsPerBeat);
    const auto notehead = getNoteheadGlyph (duration);
    const auto width = getNoteheadWidth (duration) * staffSpace;
    const auto position = note.pitch.step - getBottomLineStep (note.staff);
    const auto left = getOnsetX (note.measure, note.beat) - width / 2.0f;

    g.setColour (hoverColour);
    drawLedgerLines (g, note.staff, { position }, { left }, width);
    glyphs.draw (g, notehead, { left, getY (note.staff, position) });

    // Its sharp, flat or natural, if it's not the one in force there
    if (note.pitch.alter != getAlterInForce (note.staff, note.measure, note.beat, note.pitch.step))
    {
        const auto glyph = getAccidentalGlyph (note.pitch.alter);
        const auto bounds = glyphs.getPath (glyph).getBounds();
        glyphs.draw (g, glyph, { left - 0.2f * staffSpace - bounds.getRight(), getY (note.staff, position) });
    }

    // A dotted note has its dot in a space.
    if (isDotted (duration))
        glyphs.draw (g, Smufl::augmentationDot, { left + width + 0.35f * staffSpace, getY (note.staff, isLine (position) ? position + 1 : position) });

    // A staccato note has its dot away from where its stem would be.
    if (note.staccato)
        drawStaccatoDot (g, note.staff, left + width / 2.0f, getStaccatoDotPosition (position, position, note.voice == 0 && position < middleLine));

    g.setColour (inkColour);
}

void StaffView::drawRest (juce::Graphics& g, Staff staff, float centreX, Duration duration, int offset) const
{
    // A whole rest hangs from the line above the middle one; the others sit across the middle.
    const auto glyph = getRestGlyph (duration);
    const auto y = getY (staff, (duration == Duration::whole ? middleLine + 2 : middleLine) + offset);
    drawCentred (g, glyph, centreX, y);

    // A dotted rest has its dot in the space above the middle line, after it.
    if (isDotted (duration))
    {
        const auto bounds = glyphs.getPath (glyph).getBounds();
        glyphs.draw (g, Smufl::augmentationDot, { centreX + bounds.getWidth() / 2.0f + 0.3f * staffSpace, getY (staff, middleLine + 1 + offset) });
    }
}

std::optional<StaffView::RestSpot> StaffView::findWrittenRestAt (Staff staff, int measure, float x, std::optional<float> y) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return {};

    // Near enough across, in either voice: the nearest, counting how far up or down it's drawn,
    // where that's given, or else the first voice's.
    std::optional<RestSpot> nearest;
    auto nearestDistance = std::numeric_limits<float>::max();

    for (const auto* content : getVoicesAt (measure, staff))
        for (const auto& event : content->events)
            if (event.writtenRest)
                if (const auto across = std::abs (x - getEventX (measure, event)); across <= 1.4f * staffSpace)
                {
                    const auto restY = getY (staff, middleLine + getRestOffset (measure, staff, *content, event));
                    const auto distance = across + (y.has_value() ? std::abs (*y - restY) : 0.0f);

                    if (distance >= nearestDistance)
                        continue;

                    nearest = RestSpot { staff, measure, event.onset,
                                         score.getRestLength (part, staff, measure, event.onset, content->voice).value_or (getBeats (event.duration)),
                                         content->voice, std::nullopt };
                    nearestDistance = distance;
                }

    return nearest;
}

std::optional<StaffView::RestSpot> StaffView::getRestAt (juce::Point<float> point) const
{
    const auto spot = getNoteAt (point, noteLength, false);

    if (! spot.has_value())
        return {};

    // Over a rest written in, in either voice, it's that one, if it's as long, which a click
    // takes out.
    if (const auto written = findWrittenRestAt (spot->staff, spot->measure, point.x, point.y);
        written.has_value() && juce::exactlyEqual (written->length, noteLength))
        return written;

    // Or a new one, in the voice it goes in, from what's there and how high it's put
    const auto choice = score.chooseVoice (part, spot->staff, spot->measure, spot->beat, noteLength, Score::Adding::rest, spot->pitch);
    return RestSpot { spot->staff, spot->measure, spot->beat, noteLength, choice.voice, spot->pitch };
}

void StaffView::clickRest (const RestSpot& spot)
{
    if (score.getRestLength (part, spot.staff, spot.measure, spot.beat, spot.voice) == std::optional (spot.length))
    {
        score.removeRest (part, spot.staff, spot.measure, spot.beat, spot.voice);
    }
    else if (score.addRestInItsVoice (part, spot.staff, spot.measure, spot.beat, spot.length, spot.height).has_value() && onPlaced != nullptr)
    {
        const auto slot = (int) std::lround (spot.beat * Score::slotsPerBeat);
        const auto length = Score::fitNoteLength ((int) std::lround (spot.length * Score::slotsPerBeat),
                                                  score.getSlotsPerMeasure (spot.measure) - slot);
        onPlaced (toScoreBeats (spot.measure, (double) (slot + length) / Score::slotsPerBeat));
    }

    // Show what the click did, rather than what another click would do.
    hoverHintHidden = true;
    repaint();
}

void StaffView::setHoverRest (std::optional<RestSpot> spot)
{
    if (spot == hoverRest)
        return;

    hoverRest = spot;
    hoverHintHidden = false;
    repaint();
}

void StaffView::drawHoverRest (juce::Graphics& g) const
{
    if (! placingRests || ! hoverRest.has_value() || hoverHintHidden
        || hoverRest->measure >= score.getNumMeasures() || hoverRest->beat >= score.getBeatsPerMeasure (hoverRest->measure)
        || score.chordUsesStaff (part, hoverRest->measure, hoverRest->staff))
        return;

    // The rest that's there is red instead, when a click would take it out.
    if (score.getRestLength (part, hoverRest->staff, hoverRest->measure, hoverRest->beat, hoverRest->voice) == std::optional (hoverRest->length))
        return;

    // As long as it would be, fitted into what's left of the measure
    const auto slots = Score::fitNoteLength ((int) std::lround (hoverRest->length * Score::slotsPerBeat),
                                             (int) std::lround ((score.getBeatsPerMeasure (hoverRest->measure) - hoverRest->beat) * Score::slotsPerBeat));
    // Up or down, as its voice's rests go where the staff has two
    const auto duration = getDurationForBeats ((double) slots / Score::slotsPerBeat);
    const auto isLong = duration == Duration::whole || duration == Duration::half || duration == Duration::dottedHalf;
    const auto* first = getVoiceContent (hoverRest->measure, hoverRest->staff, 0);
    const auto offset = hoverRest->voice > 0 ? (isLong ? -4 : -2) : first != nullptr && first->hasOtherVoice() ? 2 : 0;

    g.setColour (hoverColour);
    drawRest (g, hoverRest->staff, getOnsetX (hoverRest->measure, hoverRest->beat), duration, offset);
    g.setColour (inkColour);
}

void StaffView::drawStaccatoDot (juce::Graphics& g, Staff staff, float centreX, int staffPosition) const
{
    const auto bounds = glyphs.getPath (Smufl::articStaccatoAbove).getBounds();
    glyphs.draw (g, Smufl::articStaccatoAbove, { centreX - bounds.getCentreX(), getY (staff, staffPosition) - bounds.getCentreY() });
}

void StaffView::drawMoveHint (juce::Graphics& g) const
{
    // A chord's note shows faintly on the chord's note it would go to.
    if (movedChordNote.has_value() && chordNoteTarget.has_value())
    {
        auto target = movedChordNote->note;
        target.pitch = chordNoteTarget->pitch;
        drawGhostNote (g, target);
        return;
    }

    // Faint notes where they'd go, as where a click would add one, with faint ties between them
    if (! editedNote.has_value())
        return;

    for (size_t i = 0; i < movePlan.size(); ++i)
    {
        const auto& note = movePlan[i];

        if (note.measure >= score.getNumMeasures())
            break;

        drawGhostNote (g, note);

        if (i + 1 < movePlan.size())
            drawFaintTie (g, note, movePlan[i + 1]);
    }
}

float StaffView::getPedalLineY() const
{
    return getY (Staff::bass, 0) + (getNumeralOffset() + 1.6f) * staffSpace;
}

float StaffView::getScoreBeatsX (double beats) const
{
    // The end of the score is just before the final barline.
    const auto [measure, beat] = fromScoreBeats (beats);

    if (measure >= score.getNumMeasures())
        return measureLayouts.back().x + measureLayouts.back().width - 1.0f * staffSpace;

    return getOnsetX (measure, beat);
}

int StaffView::getBeatAt (float x) const
{
    const auto beats = score.getTotalBeats();
    auto nearest = 0;

    for (int beat = 1; beat < beats; ++beat)
        if (std::abs (getScoreBeatsX (beat) - x) < std::abs (getScoreBeatsX (nearest) - x))
            nearest = beat;

    return nearest;
}

juce::Range<float> StaffView::getPedalSpan (const std::vector<PedalSpan>& pedals, size_t index) const
{
    const auto& pedal = pedals[index];
    const auto halfGap = 0.35f * staffSpace;
    const auto liftedJustBefore = index > 0 && pedals[index - 1].lifted && juce::exactlyEqual (pedals[index - 1].end, pedal.start);
    const auto downJustAfter = pedal.lifted && index + 1 < pedals.size() && juce::exactlyEqual (pedals[index + 1].start, pedal.end);

    const auto start = getScoreBeatsX (pedal.start) + (liftedJustBefore ? halfGap : 0.0f);
    const auto end = getScoreBeatsX (pedal.end) - (downJustAfter ? halfGap : 0.0f);
    return clipToLine ({ start, juce::jmax (start + 0.5f * staffSpace, end) });
}

void StaffView::drawPedals (juce::Graphics& g) const
{
    // A line under the lower staff, with a tick up where the pedal goes down, and another where
    // it comes up. One that's still down at the next mark, or the end, has no tick at its end.
    const auto y = getPedalLineY();
    const auto tick = 1.0f * staffSpace;
    const auto thickness = 0.16f * staffSpace;

    const auto draw = [&] (juce::Range<float> span, bool lifted, bool downTick)
    {
        juce::Path bracket;
        bracket.startNewSubPath (span.getStart(), downTick ? y - tick : y);
        bracket.lineTo (span.getStart(), y);
        bracket.lineTo (span.getEnd(), y);

        if (lifted)
            bracket.lineTo (span.getEnd(), y - tick);

        g.strokePath (bracket, juce::PathStrokeType (thickness, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
    };

    const auto pedals = score.getPedals (part);

    // On a line of the page, only the ones on it, rather than squeezed to nothing at its edges.
    // One carried on from the line before has no tick where the line starts, as it didn't go
    // down there, and one carried on into the next none where it ends.
    const auto shown = getShownMeasures();
    const auto lineStart = (double) score.getMeasureStart (shown.getStart()), lineEnd = (double) score.getMeasureStart (shown.getEnd());

    for (size_t i = 0; i < pedals.size(); ++i)
    {
        const auto& pedal = pedals[i];
        const auto onLine = pageLine.has_value();

        if (onLine && (pedal.end <= lineStart || pedal.start >= lineEnd))
            continue;

        g.setColour (erasing && hoverErasable.pedal == pedal ? removalColour : inkColour);
        draw (getPedalSpan (pedals, i), pedal.lifted && ! (onLine && pedal.end > lineEnd), ! (onLine && pedal.start < lineStart));
    }

    // Over where one comes up, a click would take that out, so it's red.
    const auto hoveredUp = isPedalChosen() && hoverMarkPoint.has_value() && ! hoverHintHidden ? findPedalUp (pedals, *hoverMarkPoint)
                                                                                              : std::nullopt;

    if (hoveredUp.has_value())
    {
        const auto x = getPedalSpan (pedals, *hoveredUp).getEnd();
        g.setColour (removalColour);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x - thickness, y - tick, x + thickness, y + thickness / 2.0f));
    }

    // Where a click would put the pedal down, or lift the one that's down
    else if (isPedalChosen() && hoverMarkPoint.has_value() && ! hoverHintHidden)
    {
        const auto at = toScoreBeats (hoverMarkPoint->first, hoverMarkPoint->second);
        const auto x = getScoreBeatsX (at);
        g.setColour (hoverColour);

        if (const auto open = std::find_if (pedals.begin(), pedals.end(), [] (const PedalSpan& p) { return ! p.lifted; });
            open != pedals.end() && ! juce::exactlyEqual (open->start, at))
            draw ({ juce::jmin (x, getScoreBeatsX (open->start)), juce::jmax (x, getScoreBeatsX (open->start)) }, true, true);
        else
            draw ({ x, x + 1.5f * staffSpace }, false, true);
    }

    g.setColour (inkColour);
}

std::optional<std::pair<int, double>> StaffView::getPedalPointAt (juce::Point<float> point) const
{
    // On or under the lower staff
    const auto staffDivide = getStaffTop (Staff::treble) + (staffHeight + staffGap / 2.0f) * staffSpace;

    if (point.y < staffDivide)
        return {};

    const auto measure = findMeasure (point.x);

    if (measure < 0)
        return {};

    const auto slot = getSlotAt (measure, point.x, Score::slotsPerBeat, [&] (double beat) { return hasNoteStartingAt (measure, beat); });
    return std::pair { measure, (double) slot / Score::slotsPerBeat };
}

std::optional<size_t> StaffView::findPedalUp (const std::vector<PedalSpan>& pedals, std::pair<int, double> point) const
{
    const auto at = toScoreBeats (point.first, point.second);

    for (size_t i = 0; i < pedals.size(); ++i)
        if (pedals[i].lifted && juce::exactlyEqual (pedals[i].end, at))
            return i;

    return {};
}

void StaffView::clickPedal (std::pair<int, double> point)
{
    const auto at = toScoreBeats (point.first, point.second);
    auto pedals = score.getPedals (part);

    // On where one comes up, the pedal stays down instead: through where the next goes down, to
    // where that comes up, or to the end.
    if (const auto up = findPedalUp (pedals, point))
    {
        auto& held = pedals[*up];

        if (*up + 1 < pedals.size())
        {
            held.end = pedals[*up + 1].end;
            held.lifted = pedals[*up + 1].lifted;
            pedals.erase (pedals.begin() + (std::ptrdiff_t) *up + 1);
        }
        else
        {
            held.end = (double) score.getTotalBeats();
            held.lifted = false;
        }

        score.setPedals (part, pedals);
        hoverHintHidden = true;
        return;
    }

    const auto open = std::find_if (pedals.begin(), pedals.end(), [] (const PedalSpan& p) { return ! p.lifted; });
    const auto within = std::find_if (pedals.begin(), pedals.end(), [at] (const PedalSpan& p) { return p.lifted && p.start < at && at < p.end; });

    if (open != pedals.end())
    {
        // Lifting the one that's down: from where it went down to here, either way round. Any
        // others in between make way.
        if (juce::exactlyEqual (open->start, at))
            return;

        const PedalSpan lifted { juce::jmin (open->start, at), juce::jmax (open->start, at), true };
        pedals.erase (open);
        pedals.erase (std::remove_if (pedals.begin(), pedals.end(), [&] (const PedalSpan& p) { return p.start < lifted.end && p.end > lifted.start; }),
                      pedals.end());
        pedals.push_back (lifted);
    }
    else if (within != pedals.end())
    {
        // Between where one goes down and comes up: lifted and put straight down again here
        const auto end = within->end;
        within->end = at;
        pedals.push_back ({ at, end, true });
    }
    else
    {
        pedals.push_back ({ at, at, false });
    }

    std::sort (pedals.begin(), pedals.end(), [] (const PedalSpan& a, const PedalSpan& b) { return a.start < b.start; });
    score.setPedals (part, pedals);
    hoverHintHidden = true;
}

float StaffView::getMarkingCentreY() const
{
    return (getY (Staff::treble, 0) + getY (Staff::bass, topLine)) / 2.0f;
}

float StaffView::getDynamicBaseline() const
{
    // With the letters' middles on the halfway line between the staves
    return getMarkingCentreY() + 0.45f * staffSpace;
}

juce::Range<float> StaffView::getHairpinSpan (int measure, double beat, double end) const
{
    const auto dynamicHalfWidth = [this] (music::Dynamic dynamic)
    {
        return glyphs.getPath (Smufl::dynamics[(size_t) dynamic]).getBounds().getWidth() / 2.0f;
    };

    auto start = getOnsetX (measure, beat) - 0.4f * staffSpace;

    if (const auto dynamic = score.getDynamic (part, measure, beat))
        start = getOnsetX (measure, beat) + dynamicHalfWidth (*dynamic) + 0.5f * staffSpace;

    // To the note it leads to, or the end of the score
    const auto [endMeasure, endBeat] = fromScoreBeats (end);
    auto finish = 0.0f;

    if (endMeasure >= score.getNumMeasures())
    {
        const auto& last = measureLayouts.back();
        finish = last.x + last.width - 1.2f * staffSpace;
    }
    else if (const auto dynamic = score.getDynamic (part, endMeasure, endBeat))
    {
        finish = getOnsetX (endMeasure, endBeat) - dynamicHalfWidth (*dynamic) - 0.5f * staffSpace;
    }
    else
    {
        finish = getOnsetX (endMeasure, endBeat) - 0.8f * staffSpace;
    }

    return clipToLine ({ start, juce::jmax (finish, start + 1.5f * staffSpace) });
}

juce::Range<float> StaffView::clipToLine (juce::Range<float> span) const
{
    if (! pageLine.has_value() || measureLayouts.empty())
        return span;

    // What goes on from the line before, or into the next, goes off its edges.
    const auto left = measureLayouts[(size_t) getShownMeasures().getStart()].x - 0.5f * staffSpace;
    const auto right = (float) getFinalBarlineX() + 0.5f * staffSpace;
    const auto start = juce::jlimit (left, right, span.getStart());
    return { start, juce::jlimit (start, right, span.getEnd()) };
}

void StaffView::drawHairpin (juce::Graphics& g, music::Hairpin hairpin, juce::Range<float> span) const
{
    // Two lines meeting at one end and opening out to a staff space and a half at the other
    const auto centre = getMarkingCentreY();
    const auto halfOpening = 0.75f * staffSpace;
    const auto crescendo = hairpin == music::Hairpin::crescendo;
    const auto pointX = crescendo ? span.getStart() : span.getEnd();
    const auto openX = crescendo ? span.getEnd() : span.getStart();

    juce::Path wedge;
    wedge.startNewSubPath (openX, centre - halfOpening);
    wedge.lineTo (pointX, centre);
    wedge.lineTo (openX, centre + halfOpening);
    g.strokePath (wedge, juce::PathStrokeType (0.14f * staffSpace, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
}

//==============================================================================
bool StaffView::isSlurChosen() const
{
    return marking.has_value() && std::holds_alternative<music::Slur> (*marking);
}

namespace
{
    // How near a note's start, in beats, counts as at it: within half a 64th, so a slur marked
    // at a tuplet's note, which needn't start on a 64th, still finds it.
    constexpr double slurNoteTolerance = 0.5 / Score::slotsPerBeat;
}

std::optional<SlurMark> StaffView::SlurDrag::getSlur (const Score& slurScore) const
{
    const auto toSlots = [&] (const SlurMark& point) { return slurScore.getMeasureStartSlot (point.measure) + (int) std::lround (point.beat * Score::slotsPerBeat); };
    const auto fromSlot = toSlots (from), toSlot = toSlots (to);

    if (fromSlot == toSlot || from.staff != to.staff || from.voice != to.voice)
        return {};

    const auto& first = fromSlot < toSlot ? from : to;
    const auto [measure, slot] = slurScore.findMeasureSlot (juce::jmin (fromSlot, toSlot));
    return SlurMark { first.staff, first.voice, measure, (double) slot / Score::slotsPerBeat,
                      (double) std::abs (toSlot - fromSlot) / Score::slotsPerBeat };
}

std::vector<std::pair<int, const StaffEvent*>> StaffView::getSlurNotes (const SlurMark& slur) const
{
    std::vector<std::pair<int, const StaffEvent*>> notes;
    const auto start = toScoreBeats (slur.measure, slur.beat), end = start + slur.length;
    for (auto measure = slur.measure; measure < (int) measureLayouts.size() && score.getMeasureStart (measure) <= end + slurNoteTolerance; ++measure)
        if (const auto* content = getVoiceContent (measure, slur.staff, slur.voice))
            for (const auto& event : content->events)
                if (const auto at = toScoreBeats (measure, event.onset);
                    ! event.isRest() && at > start - slurNoteTolerance && at < end + slurNoteTolerance)
                    notes.push_back ({ measure, &event });

    return notes;
}

std::optional<StaffView::SlurShape> StaffView::getSlurShape (const SlurMark& slur) const
{
    if (! juce::isPositiveAndBelow (slur.measure, (int) measureLayouts.size()))
        return {};

    const auto notes = getSlurNotes (slur);
    const auto* content = getVoiceContent (slur.measure, slur.staff, slur.voice);
    const auto shared = content != nullptr && content->hasOtherVoice();

    // Each note's layout, as it's drawn, with its stem's way
    std::vector<NoteLayout> layouts;

    for (const auto& [measure, event] : notes)
        if (const auto* eventContent = getVoiceContent (measure, slur.staff, slur.voice))
            layouts.push_back (layOutEvent (*event, slur.staff, measure, *eventContent));

    // Sharing the staff, the first voice's over and the second's under; otherwise over, unless
    // every stem goes up.
    const auto above = shared ? slur.voice == 0
                              : ! (! layouts.empty() && std::all_of (layouts.begin(), layouts.end(), [] (const NoteLayout& l) { return l.stemUp; }));
    const auto direction = above ? -1.0f : 1.0f;

    // How far a note reaches the slur's way: past its notehead, or its stem's end if its stem
    // goes that way
    const auto reach = [&] (const NoteLayout& layout)
    {
        const auto head = getY (slur.staff, above ? layout.positions.back() : layout.positions.front()) + direction * 0.5f * staffSpace;
        const auto hasStem = layout.duration != Duration::whole;

        if (! hasStem || layout.stemUp != above)
            return head;

        // A beamed or flagged note's stem may reach a little further, to its beam.
        const auto beamed = layout.duration == Duration::eighth || layout.duration == Duration::dottedEighth || layout.duration == Duration::sixteenth
                         || layout.duration == Duration::thirtySecond || layout.duration == Duration::sixtyFourth;
        const auto middle = getY (slur.staff, middleLine);
        const auto tip = head + direction * (stemLength - 0.5f + (beamed ? 0.5f : 0.0f)) * staffSpace;
        return above ? juce::jmin (tip, layout.toMiddleLine ? middle : tip) : juce::jmax (tip, layout.toMiddleLine ? middle : tip);
    };

    const auto endX = toScoreBeats (slur.measure, slur.beat) + slur.length;
    const auto [lastMeasure, lastBeat] = fromScoreBeats (endX);
    const auto endsOnNote = [&] (bool first)
    {
        if (layouts.empty())
            return false;

        const auto& layout = first ? layouts.front() : layouts.back();
        return std::abs (toScoreBeats (notes[first ? 0 : notes.size() - 1].first, layout.onset)
                         - (first ? toScoreBeats (slur.measure, slur.beat) : endX)) < slurNoteTolerance;
    };

    const auto startsOnNote = endsOnNote (true), stopsOnNote = endsOnNote (false);
    const auto lastAt = [&] (bool first)
    {
        // At its note, just past it
        if (first ? startsOnNote : stopsOnNote)
        {
            const auto& layout = first ? layouts.front() : layouts.back();
            return juce::Point<float> (layout.centreX + (first ? 0.15f : -0.15f) * staffSpace, reach (layout) + direction * 0.4f * staffSpace);
        }

        // Or where it would be, if it's not there: past the staff, and past the note nearest
        // that end, so it doesn't cross it
        const auto measure = first ? slur.measure : juce::jmin (lastMeasure, (int) measureLayouts.size() - 1);
        const auto beat = first ? slur.beat : lastBeat;
        auto y = getY (slur.staff, above ? topLine + 1 : -1);

        if (! layouts.empty())
        {
            const auto nearest = reach (first ? layouts.front() : layouts.back()) + direction * 0.4f * staffSpace;
            y = above ? juce::jmin (y, nearest) : juce::jmax (y, nearest);
        }

        return juce::Point<float> (getOnsetX (measure, beat), y);
    };

    SlurShape shape { lastAt (true), lastAt (false), 0.0f, above };
    const auto length = shape.end.x - shape.start.x;

    if (length <= 0.0f)
        return {};

    // Bowed out a little more the longer it is, and enough to clear the notes between, with a
    // little room: the curve's this far out at a fraction t of the way along, three times the
    // bow times t times 1 - t. The notes it starts and ends on are its ends; any others under
    // it, even ones at its ends where it doesn't start or end on a note, are cleared.
    const auto minimumBow = juce::jlimit (0.8f * staffSpace, 2.0f * staffSpace, 0.1f * length) / 0.75f;
    const auto maximumBow = 6.0f * staffSpace;
    std::vector<std::pair<float, float>> clearances;      // for each note under it: t, and how far past the line between the ends it reaches

    for (size_t i = 0; i < layouts.size(); ++i)
    {
        if ((i == 0 && startsOnNote) || (i + 1 == layouts.size() && stopsOnNote))
            continue;

        const auto t = juce::jlimit (0.08f, 0.92f, (layouts[i].centreX - shape.start.x) / length);
        const auto lineY = shape.start.y + (shape.end.y - shape.start.y) * t;
        clearances.push_back ({ t, (reach (layouts[i]) + direction * 0.5f * staffSpace - lineY) * direction });
    }

    auto bow = minimumBow;

    for (const auto& [t, needed] : clearances)
        bow = juce::jmax (bow, needed / (3.0f * t * (1.0f - t)));

    shape.bow = juce::jmin (bow, maximumBow);

    // Where even the most a slur bows out wouldn't clear a note, both ends move out with it, so
    // it never crosses the notes.
    auto shift = 0.0f;

    for (const auto& [t, needed] : clearances)
        shift = juce::jmax (shift, needed - 3.0f * shape.bow * t * (1.0f - t));

    shape.start.y += direction * shift;
    shape.end.y += direction * shift;
    return shape;
}

juce::Path StaffView::getSlurPath (const SlurShape& shape) const
{
    // Two curves with their control points a third and two thirds of the way along, the inner
    // pulled out less, so it's this thick in the middle
    const auto direction = shape.above ? -1.0f : 1.0f;
    const auto thickness = 0.16f * staffSpace / 0.75f;
    const auto along = [&] (float t, float bow)
    {
        return juce::Point<float> (shape.start.x + (shape.end.x - shape.start.x) * t,
                                   shape.start.y + (shape.end.y - shape.start.y) * t + direction * bow);
    };

    juce::Path path;
    path.startNewSubPath (shape.start);
    path.cubicTo (along (1.0f / 3.0f, shape.bow), along (2.0f / 3.0f, shape.bow), shape.end);
    path.cubicTo (along (2.0f / 3.0f, shape.bow - thickness), along (1.0f / 3.0f, shape.bow - thickness), shape.start);
    path.closeSubPath();
    return path;
}

bool StaffView::isOnSlur (const SlurShape& shape, juce::Point<float> point) const
{
    const auto direction = shape.above ? -1.0f : 1.0f;

    for (int i = 0; i <= 24; ++i)
    {
        const auto t = (float) i / 24.0f;
        const juce::Point<float> onCurve (shape.start.x + (shape.end.x - shape.start.x) * t,
                                          shape.start.y + (shape.end.y - shape.start.y) * t + direction * 3.0f * shape.bow * t * (1.0f - t));

        if (onCurve.getDistanceFrom (point) <= 0.6f * staffSpace)
            return true;
    }

    return false;
}

void StaffView::drawSlurs (juce::Graphics& g) const
{
    for (const auto& slur : score.getSlurs (part))
    {
        if (const auto shape = getSlurShape (slur))
        {
            // Under the mouse, a click will take it out, so it's red, as it is under the eraser.
            const auto clickRemoves = isSlurChosen() && ! slurDrag.has_value() && hoverSlur == slur;
            const auto underEraser = erasing && hoverErasable.slur == slur;
            g.setColour (clickRemoves || underEraser ? removalColour : inkColour);
            g.fillPath (getSlurPath (*shape));
        }
    }

    // The one being dragged out
    if (slurDrag.has_value())
    {
        if (const auto slur = slurDrag->getSlur (score))
        {
            if (const auto shape = getSlurShape (*slur))
            {
                g.setColour (hoverColour);
                g.fillPath (getSlurPath (*shape));
            }
        }
    }

    g.setColour (inkColour);
}

std::optional<SlurMark> StaffView::findSlurNoteAt (juce::Point<float> point, std::optional<SlurMark> from) const
{
    if (measureLayouts.empty())
        return {};

    const auto staffDivide = getStaffTop (Staff::treble) + (staffHeight + staffGap / 2.0f) * staffSpace;
    const auto staff = from.has_value() ? from->staff : point.y < staffDivide ? Staff::treble : Staff::bass;

    // Near the measure under the point, or the nearest, for a drag that's gone past either end
    auto near = findMeasure (point.x);

    if (near < 0)
        near = point.x < measureLayouts.front().x ? 0 : (int) measureLayouts.size() - 1;

    std::optional<SlurMark> found;
    auto nearest = std::numeric_limits<float>::max();

    for (auto measure = juce::jmax (0, near - 1); measure <= near + 1 && measure < (int) measureLayouts.size(); ++measure)
    {
        for (int voice = 0; voice < Score::numVoices; ++voice)
        {
            const auto* content = getVoiceContent (measure, staff, voice);

            if (content == nullptr || (from.has_value() && from->voice != voice))
                continue;

            for (const auto& event : content->events)
            {
                if (event.isRest())
                    continue;

                const auto across = std::abs (point.x - getEventX (measure, event));

                if (! from.has_value() && across > 1.5f * staffSpace)
                    continue;

                // Up or down, to the nearest of its noteheads, where there's a choice of voice
                auto upOrDown = 0.0f;

                if (! from.has_value())
                {
                    upOrDown = std::numeric_limits<float>::max();

                    for (const auto& tone : event.tones)
                        upOrDown = juce::jmin (upOrDown, std::abs (point.y - getY (staff, tone.pitch.step - getBottomLineStep (staff))));
                }

                if (const auto distance = across + 0.5f * upOrDown; distance < nearest)
                {
                    nearest = distance;
                    found = SlurMark { staff, voice, measure, event.onset, 0.0 };
                }
            }
        }
    }

    return found;
}

std::optional<SlurMark> StaffView::findSlurAt (juce::Point<float> point) const
{
    for (const auto& slur : score.getSlurs (part))
        if (const auto shape = getSlurShape (slur); shape.has_value() && isOnSlur (*shape, point))
            return slur;

    return {};
}

void StaffView::drawHairpins (juce::Graphics& g) const
{
    // On a line of the page, only the ones on it, rather than squeezed to nothing at its edges
    const auto shown = getShownMeasures();
    const auto lineStart = (double) score.getMeasureStart (shown.getStart()), lineEnd = (double) score.getMeasureStart (shown.getEnd());

    for (const auto& hairpin : score.getHairpins (part))
    {
        // One being stretched is drawn where the drag has got to instead.
        if (hairpinDrag.has_value() && hairpinDrag->stretching == hairpin)
            continue;

        if (const auto start = toScoreBeats (hairpin.measure, hairpin.beat);
            pageLine.has_value() && (start + hairpin.length <= lineStart || start >= lineEnd))
            continue;

        // Under the mouse, a click will take it out, or a drag stretch it, so it's highlighted.
        const auto hovered = getChosenHairpin().has_value() && ! hoverHintHidden && hoverHairpin == hairpin;
        const auto underEraser = erasing && hoverErasable.hairpin == hairpin;
        g.setColour (underEraser ? removalColour : hovered ? hoverColour : inkColour);
        drawHairpin (g, hairpin.type, getHairpinSpan (hairpin.measure, hairpin.beat, toScoreBeats (hairpin.measure, hairpin.beat) + hairpin.length));
    }

    // The one being dragged out, or stretched
    if (hairpinDrag.has_value())
    {
        const auto& start = hairpinDrag->start;
        g.setColour (hoverColour);
        drawHairpin (g, start.type, getHairpinSpan (start.measure, start.beat, hairpinDrag->end));
    }
    // Where a click would put a beat-long one
    else if (const auto chosen = getChosenHairpin(); chosen.has_value() && hoverMarkPoint.has_value() && ! hoverHairpin.has_value() && ! hoverHintHidden)
    {
        const auto [measure, beat] = *hoverMarkPoint;

        if (measure < score.getNumMeasures() && beat < score.getBeatsPerMeasure (measure))
        {
            const auto start = toScoreBeats (measure, beat);
            g.setColour (hoverColour);
            drawHairpin (g, *chosen, getHairpinSpan (measure, beat, juce::jmin (start + 1.0, (double) score.getTotalBeats())));
        }
    }

    g.setColour (inkColour);
}

void StaffView::drawDynamics (juce::Graphics& g, int measure) const
{
    g.setColour (inkColour);

    // Ones on beats a shorter time signature leaves out are kept, but not shown.
    for (int slot = 0; slot < score.getSlotsPerMeasure (measure); ++slot)
    {
        const auto beat = (double) slot / Score::slotsPerBeat;

        if (const auto marked = score.getDynamic (part, measure, beat))
        {
            // Over a dynamic, a click will replace it or take it out, so it's highlighted.
            const auto hovered = getChosenDynamic().has_value() && ! hoverHintHidden && hoverMarkPoint == std::pair { measure, beat };
            const auto underEraser = erasing && hoverErasable.dynamic == std::pair { measure, beat };
            g.setColour (underEraser ? removalColour : hovered ? hoverColour : inkColour);
            drawCentred (g, Smufl::dynamics[(size_t) *marked], getOnsetX (measure, beat), getDynamicBaseline());
        }
    }

    g.setColour (inkColour);
}

void StaffView::drawHoverDynamic (juce::Graphics& g) const
{
    const auto dynamic = getChosenDynamic();

    if (! dynamic.has_value() || ! hoverMarkPoint.has_value() || hoverHintHidden)
        return;

    const auto [measure, beat] = *hoverMarkPoint;

    if (measure >= score.getNumMeasures() || beat >= score.getBeatsPerMeasure (measure) || score.getDynamic (part, measure, beat).has_value())
        return;

    g.setColour (hoverColour);
    drawCentred (g, Smufl::dynamics[(size_t) *dynamic], getOnsetX (measure, beat), getDynamicBaseline());
}

void StaffView::drawCentred (juce::Graphics& g, juce::juce_wchar glyph, float centreX, float y) const
{
    glyphs.draw (g, glyph, { centreX - glyphs.getPath (glyph).getBounds().getCentreX(), y });
}

//==============================================================================
void StaffView::mouseMove (const juce::MouseEvent& e)
{
    if (part < 0)
        return;

    // Pasting, what's pasted shows where a click would put it.
    if (pastePassage.has_value())
    {
        if (const auto point = getPastePointAt (e.position); point != pasteHover)
        {
            pasteHover = point;
            repaint();
        }

        return;
    }

    // Moving what's selected, a drag anywhere moves it, and it shows where a click would put it.
    if (! itemSelection.empty() && movingItems && ! selecting)
    {
        setHoverNote ({});
        setHoverRest ({});
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        itemMoveHover = e.position;
        repaint();
        return;
    }

    // With notes selected, a click off a note lets go of them, so nothing shows what it would add.
    if (! itemSelection.empty() && ! selecting && ! findEditableNoteAt (e.position).has_value() && ! findTupletNoteAt (e.position).has_value())
    {
        setHoverNote ({});
        setHoverRest ({});
        setMouseCursor (juce::MouseCursor::NormalCursor);
        return;
    }

    // Selecting measures, there's nothing to show but that the selection can be dragged, while it can be moved.
    if (selecting)
    {
        const auto measure = findMeasure (e.position.x);
        const auto overSelection = movingMeasures && measureSelection.has_value() && measureSelection->contains (part, measure);
        setMouseCursor (overSelection ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        return;
    }

    if (isPlacingNotes())
    {
        auto start = getNoteAt (e.position);

        // In the first voice, replacing what's there, unless it starts from something only the second has
        if (start.has_value())
            start->voice = getVoiceStartingAt (start->staff, start->measure, start->beat);

        if (start != scaleHover)
        {
            scaleHover = start;
            repaint();
        }

        return;
    }

    if (erasing)
    {
        setHoverErasable (findErasableAt (e.position));
        return;
    }

    // Adding notes, a note of its own under the pointer can be clicked to select it or dragged
    // to move it, as can a tuplet's note be clicked, so nothing faint shows over them. An
    // arpeggio's or Random chord's note can be dragged to another of the chord's notes, and is
    // red, as a click takes it out.
    if (isAddingNotes())
    {
        if (findEditableNoteAt (e.position).has_value() || findTupletNoteAt (e.position).has_value())
        {
            setHoverNote ({});
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
            return;
        }

        setMouseCursor (findMovableChordNoteAt (e.position).has_value() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    if (! marking.has_value() && placingRests)
    {
        setHoverNote ({});
        setHoverRest (getRestAt (e.position));
        return;
    }

    if (! marking.has_value())
    {
        setHoverNote (isPlacingTuplets() ? getTupletNoteAt (e.position) : getNoteToClickAt (e.position));
        return;
    }

    // With a repeat sign or time signature chosen, one shows faintly where a click would mark
    // it, or the one a click would take out is red.
    if (getChosenRepeat().has_value() || getChosenTimeSignature().has_value())
    {
        if (const auto measure = getRepeatMeasureAt (e.position); measure != hoverRepeat)
        {
            hoverRepeat = measure;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With the rolled chord chosen, it shows faintly where a click would mark one, or the one a click would take out is red.
    if (isRollChosen())
    {
        if (const auto point = getRollPointAt (e.position); point != hoverRoll)
        {
            hoverRoll = point;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With an articulation chosen, it shows faintly where a click would mark it, or the one a click would take out is red.
    if (getChosenArticulation().has_value())
    {
        if (const auto point = getArticulationPointAt (e.position); point != hoverArticulation)
        {
            hoverArticulation = point;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With the fermata chosen, it shows faintly where a click would mark one, or the one a click would take out is red.
    if (isFermataChosen())
    {
        if (const auto point = getFermataPointAt (e.position); point != hoverFermata)
        {
            hoverFermata = point;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With a tempo mark chosen, it shows faintly where a click would mark it, or the one a click would take out is red.
    if (getChosenTempo().has_value())
    {
        if (const auto point = getTempoPointAt (e.position); point != hoverMarkPoint)
        {
            hoverMarkPoint = point;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With the pedal chosen, a pedal mark shows where a click would put it.
    if (isPedalChosen())
    {
        const auto point = getPedalPointAt (e.position);

        if (point != hoverMarkPoint)
        {
            hoverMarkPoint = point;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // With the slur chosen, one under the mouse is red, as a click takes it out, and over a note,
    // a slur can be dragged from it.
    if (isSlurChosen())
    {
        if (const auto over = findSlurAt (e.position); over != hoverSlur)
        {
            hoverSlur = over;
            repaint();
        }

        setMouseCursor (hoverSlur.has_value()                           ? juce::MouseCursor::PointingHandCursor
                        : findSlurNoteAt (e.position).has_value()       ? juce::MouseCursor::CrosshairCursor
                                                                        : juce::MouseCursor::NormalCursor);
        return;
    }

    // With a hairpin chosen, one under the mouse is highlighted, and its end can be dragged.
    const auto overHairpin = getChosenHairpin().has_value() ? findHairpinAt (e.position) : std::nullopt;
    const auto newHoverHairpin = overHairpin.has_value() ? std::optional (overHairpin->first) : std::nullopt;

    if (newHoverHairpin != hoverHairpin)
    {
        hoverHairpin = newHoverHairpin;
        hoverHintHidden = false;
        repaint();
    }

    setMouseCursor (overHairpin.has_value() && overHairpin->second ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    setHoverMarkPoint (getDynamicPointAt (e.position));
}

void StaffView::mouseExit (const juce::MouseEvent&)
{
    if (pasteHover.has_value() || itemMoveHover.has_value())
    {
        pasteHover.reset();
        itemMoveHover.reset();
        repaint();
    }

    if (! erasingStroke)
        setHoverErasable ({});

    setHoverNote ({});
    setHoverRest ({});
    setHoverMarkPoint ({});

    if (std::exchange (hoverFermata, std::nullopt).has_value())
        repaint();

    if (std::exchange (hoverArticulation, std::nullopt).has_value())
        repaint();

    if (std::exchange (hoverRoll, std::nullopt).has_value())
        repaint();

    if (hoverRepeat.has_value())
    {
        hoverRepeat.reset();
        repaint();
    }

    if (! editedNote.has_value())
        setEditHover ({});

    if (! movedChordNote.has_value())
        setChordNoteHover ({});

    if (hoverHairpin.has_value() || hoverSlur.has_value())
    {
        hoverHairpin.reset();
        hoverSlur.reset();
        repaint();
    }
}

void StaffView::mouseDown (const juce::MouseEvent& e)
{
    if (part < 0)
        return;

    pressedNote.reset();
    pressedRest.reset();
    pressedDynamic.reset();
    pressedPedal.reset();
    pressedRepeat.reset();
    pressedHairpin.reset();
    hairpinDrag.reset();
    pressedSlur.reset();
    slurDrag.reset();
    tieFrom.reset();
    editedNote.reset();
    editedChain.clear();
    movePlan.clear();
    movedChordNote.reset();
    chordNoteTarget.reset();
    pressedTupletNote.reset();
    pressedPaste.reset();
    pressedToDeselect = false;
    selectionBox.reset();
    boxItems.clear();

    // A right click takes out the note or rest under it, while clicks add notes or rests.
    if (e.mods.isPopupMenu())
    {
        if (! marking.has_value() && ! erasing && ! selecting && ! isPlacingNotes() && ! pastePassage.has_value())
        {
            if (onClicked != nullptr)
                onClicked();

            deleteAt (e.position);
            hoverHintHidden = true;
            repaint();
        }

        return;
    }

    if (onClicked != nullptr)
        onClicked();

    // Pasting, a click pastes, when the mouse is let go.
    if (pastePassage.has_value())
    {
        pressedPaste = getPastePointAt (e.position);
        return;
    }

    // With Cmd held, a drag draws a box around notes to select them, and a click selects one
    // more, or one fewer.
    if (e.mods.isCommandDown() && ! selecting && ! erasing && ! isPlacingNotes())
    {
        boxStart = e.position;
        selectionBox = juce::Rectangle<float> (e.position, e.position);
        return;
    }

    // Moving what's selected, a drag from anywhere moves it all, when the mouse is let go.
    if (! itemSelection.empty() && movingItems && ! selecting)
    {
        itemMovePassage = score.getPassage (part, itemSelection);
        itemMovePress = e.position;
        itemMovePressPoint = getPastePointAt (e.position);
        itemMoveSlots = itemMoveSteps = 0;

        if (itemMovePassage->isEmpty())
            itemMovePassage.reset();

        return;
    }

    // With notes selected, a click on a note selects it alone, and anywhere else lets go of
    // them, and does nothing more.
    if (! itemSelection.empty() && ! selecting && ! findEditableNoteAt (e.position).has_value() && ! findTupletNoteAt (e.position).has_value())
    {
        pressedToDeselect = true;
        return;
    }

    // Selecting measures, a drag from the selection moves it, while it can be moved, and
    // otherwise starts selecting again, from the measure pressed on, if there is one.
    if (selecting)
    {
        const auto measure = findMeasure (e.position.x);

        if (movingMeasures && measureSelection.has_value() && measureSelection->contains (part, measure))
        {
            draggingSelection = true;
            measuresPushed = 0;
            selectionHold = e.position.x - measureLayouts[(size_t) measureSelection->measures.first].x;

            if (onSelectionDragStarted != nullptr)
                onSelectionDragStarted();

            // Drag events keep coming while the mouse is held still, so the view keeps scrolling at its edge.
            beginDragAutoRepeat (40);
            return;
        }

        selectionAnchor = measure >= 0 ? std::optional (std::pair { part, measure }) : std::nullopt;

        if (onMeasuresSelected != nullptr)
            onMeasuresSelected (measure >= 0 ? std::optional (MeasureSelection { { measure, measure }, { part, part } }) : std::nullopt, false);

        return;
    }

    // Adding from the scale, or a rhythm, a click says where, when the mouse is let go.
    if (isPlacingNotes())
    {
        pressedNote = getNoteAt (e.position);
        return;
    }

    // With the eraser, everything the mouse goes over until it's let go is taken out.
    if (erasing)
    {
        erasingStroke = true;
        lastErasePoint = e.position;

        if (onEraseStarted != nullptr)
            onEraseStarted();

        eraseAt (e.position);
        setHoverErasable (findErasableAt (e.position));
        return;
    }

    // Adding notes, a note of its own is moved by dragging it, or tied by dragging it to the
    // next of its pitch, or selected by clicking it, when the mouse is let go; a tuplet's note
    // is selected by clicking it. A chord's note is moved by dragging it, and a click takes it out.
    if (isAddingNotes())
    {
        if (const auto note = findEditableNoteAt (e.position))
        {
            editedNote = note;
            editedChain = getTiedNotes (*note);
            return;
        }

        if (const auto tupletNote = findTupletNoteAt (e.position))
        {
            pressedTupletNote = tupletNote;
            return;
        }

        if (const auto chordNote = findMovableChordNoteAt (e.position))
        {
            movedChordNote = chordNote;
            return;
        }
    }

    // With the pedal chosen, a click marks it, when the mouse is let go.
    if (isPedalChosen())
    {
        pressedPedal = getPedalPointAt (e.position);
        return;
    }

    // With a repeat sign or time signature chosen, a click marks it, or takes it out, when the mouse is let go.
    if (getChosenRepeat().has_value() || getChosenTimeSignature().has_value())
    {
        pressedRepeat = getRepeatMeasureAt (e.position);
        return;
    }

    // With a dynamic chosen, a click marks it, when the mouse is let go, and the same with a tempo mark.
    if (getChosenDynamic().has_value())
    {
        pressedDynamic = getDynamicPointAt (e.position);
        return;
    }

    if (getChosenTempo().has_value())
    {
        pressedDynamic = getTempoPointAt (e.position);
        return;
    }

    // With the rolled chord chosen, a click marks one over all the notes there, or takes it out,
    // and a drag up or down over the notes marks one over those it covers, when the mouse is let go.
    if (isRollChosen())
    {
        if (const auto point = getRollPointAt (e.position))
        {
            const auto step = getStepAt (e.position.y);
            rollDrag = RollDrag { point->first, point->second, step, step };
        }

        return;
    }

    // With an articulation chosen, a click marks it on the notes there, or takes it out, when the mouse is let go.
    if (getChosenArticulation().has_value())
    {
        pressedArticulation = getArticulationPointAt (e.position);
        return;
    }

    // With the fermata chosen, a click marks one over what's there, or takes it out, when the mouse is let go.
    if (isFermataChosen())
    {
        pressedFermata = getFermataPointAt (e.position);
        return;
    }

    // With the slur chosen, a click on a slur takes it out, and dragging from a note marks one,
    // when the mouse is let go.
    if (isSlurChosen())
    {
        pressedSlur = findSlurAt (e.position);

        if (! pressedSlur.has_value())
            if (const auto from = findSlurNoteAt (e.position))
                slurDrag = SlurDrag { *from, *from };

        return;
    }

    // With a hairpin chosen, dragging a hairpin's end stretches it, and anywhere else, dragging
    // marks a new one. A click on a hairpin takes it out.
    if (const auto chosen = getChosenHairpin())
    {
        if (const auto under = findHairpinAt (e.position))
        {
            const auto& [hairpin, onEnd] = *under;

            if (onEnd)
            {
                hairpinDrag = HairpinDrag { hairpin, toScoreBeats (hairpin.measure, hairpin.beat) + hairpin.length, hairpin };
                return;
            }

            pressedHairpin = hairpin;
        }

        if (const auto point = getDynamicPointAt (e.position))
            hairpinDrag = HairpinDrag { { point->first, point->second, *chosen, 1.0 }, toScoreBeats (point->first, point->second) + 1.0, std::nullopt };

        return;
    }

    // Placing rests, a click adds one, or takes it out, when the mouse is let go.
    if (placingRests)
    {
        pressedRest = getRestAt (e.position);
        return;
    }

    // Placing tuplets, a click places the next of a tuplet's notes, when the mouse is let go.
    if (isPlacingTuplets())
    {
        pressedNote = getTupletNoteAt (e.position);
        return;
    }

    // Nothing changes until the mouse is let go: a click adds or takes out a note, and a drag
    // from a note can tie it to the next one of the same pitch.
    pressedNote = getNoteToClickAt (e.position);
    pressedNeighbour = findSemitoneNeighbourAt (e.position);
}

void StaffView::mouseDrag (const juce::MouseEvent& e)
{
    if (part < 0)
        return;

    if (erasingStroke)
    {
        eraseAlong (lastErasePoint, e.position);
        lastErasePoint = e.position;
        setHoverErasable (findErasableAt (e.position));
        return;
    }

    // A rolled chord being marked covers the lines and spaces dragged over.
    if (rollDrag.has_value())
    {
        if (const auto step = getStepAt (e.position.y); step != rollDrag->toStep && e.mouseWasDraggedSinceMouseDown())
        {
            rollDrag->toStep = step;
            hoverHintHidden = false;
            repaint();
        }

        return;
    }

    // What's selected follows the mouse: across, by steps of the note length chosen, from
    // where it was taken hold of, and up or down by lines and spaces. It can't go before the start.
    if (itemMovePassage.has_value())
    {
        if (! e.mouseWasDraggedSinceMouseDown())
            return;

        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            viewport->autoScroll (viewport->getLocalPoint (this, e.position).roundToInt().x, viewport->getHeight() / 2, 40, 24);

        const auto toSlots = [&] (std::pair<int, double> point) { return score.getMeasureStartSlot (point.first) + (int) std::lround (point.second * Score::slotsPerBeat); };

        if (const auto point = getPastePointAt ({ e.position.x, itemMovePress.y }); point.has_value() && itemMovePressPoint.has_value())
            itemMoveSlots = juce::jmax (-itemMovePassage->origin, toSlots (*point) - toSlots (*itemMovePressPoint));

        itemMoveSteps = (int) std::lround ((itemMovePress.y - e.position.y) / (staffSpace / 2.0f));
        hoverHintHidden = true;

        // The buttons are out of the way while it's dragged.
        for (auto* button : { &repeatButton, &copyButton, &cutButton, &moveButton })
            button->setVisible (false);

        repaint();
        return;
    }

    // The box selecting notes stretches to the mouse, and what's in it shows as selected. Near
    // the edge of what's in view, it scrolls, so it can go further.
    if (selectionBox.has_value())
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
            viewport->autoScroll (viewport->getLocalPoint (this, e.position).roundToInt().x, viewport->getLocalPoint (this, e.position).roundToInt().y, 40, 24);

        selectionBox = juce::Rectangle<float> (boxStart, e.position);
        boxItems = getItemsIn (*selectionBox);
        repaint();
        return;
    }

    // The selected measures being moved show where they'd go, at the barline nearest the mouse,
    // unless they've been pushed on past the end, where they've gone already. Near the edge of
    // what's in view, it scrolls, so they can go further.
    if (draggingSelection)
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
        {
            // Across the page, a drag can go up or down to another line, so it scrolls that way.
            const auto point = viewport->getLocalPoint (this, e.position).roundToInt();
            viewport->autoScroll (point.x, pageLine.has_value() ? point.y : viewport->getHeight() / 2, 40, 24);
        }

        auto x = 0.0f;
        auto& mouseView = getViewAt (e, x);
        pushSelection (mouseView, x);

        if (onMoveTargetChanged != nullptr)
            onMoveTargetChanged (measuresPushed > 0 ? std::nullopt : mouseView.getMoveTargetAt (x));

        return;
    }

    // Selecting, every whole measure from the one it started at to the one the mouse is over,
    // or the nearest, past either end
    if (selecting && selectionAnchor.has_value())
    {
        if (auto* viewport = findParentComponentOfClass<juce::Viewport>())
        {
            const auto point = viewport->getLocalPoint (this, e.position).roundToInt();
            viewport->autoScroll (point.x, point.y, 40, 24);
        }

        // In the parts from the one it started in to the one the mouse is over, or on a page, on
        // the lines from the one it started on
        auto x = 0.0f;
        const auto& mouseView = getViewAt (e, x);
        const auto measure = mouseView.measureLayouts.empty() ? selectionAnchor->second : mouseView.findNearestMeasure (x);
        const auto [anchorPart, anchorMeasure] = *selectionAnchor;
        const auto mousePart = mouseView.getPart();

        if (onMeasuresSelected != nullptr)
            onMeasuresSelected (MeasureSelection { { juce::jmin (anchorMeasure, measure), juce::jmax (anchorMeasure, measure) },
                                                   { juce::jmin (anchorPart, mousePart), juce::jmax (anchorPart, mousePart) } },
                                false);

        return;
    }

    // A chord's note being moved shows which of the chord's notes it would go to.
    if (movedChordNote.has_value())
    {
        if (e.mouseWasDraggedSinceMouseDown())
        {
            const auto target = getChordNoteTarget (*movedChordNote, e.position);

            if (target.has_value() != chordNoteTarget.has_value() || (target.has_value() && target->midi != chordNoteTarget->midi))
            {
                chordNoteTarget = target;
                hoverHintHidden = true;
                repaint();
            }
        }

        return;
    }

    // A note being moved shows where it would go, or over the note before or after it of the
    // same pitch, the tie that would join them.
    if (editedNote.has_value())
    {
        if (e.mouseWasDraggedSinceMouseDown())
        {
            if (getTieTarget (*editedNote, e.position).has_value())
            {
                tieFrom = editedNote;
                dragPoint = e.position;
                movePlan.clear();
            }
            else
            {
                tieFrom.reset();
                movePlan = planMove (*editedNote, e.position);
            }

            hoverHintHidden = true;
            repaint();
        }

        return;
    }

    // A slur reaches to the note nearest across, on its staff, in its voice.
    if (slurDrag.has_value())
    {
        if (e.mouseWasDraggedSinceMouseDown())
        {
            if (const auto to = findSlurNoteAt (e.position, slurDrag->from); to.has_value() && to != slurDrag->to)
            {
                slurDrag->to = *to;
                repaint();
            }
        }

        return;
    }

    // A hairpin stretches to the beat nearest the mouse, at least an eighth note long.
    if (hairpinDrag.has_value())
    {
        if (e.mouseWasDraggedSinceMouseDown())
        {
            const auto start = toScoreBeats (hairpinDrag->start.measure, hairpinDrag->start.beat);
            hairpinDrag->end = juce::jmax (start + 0.5, getHairpinEndAt (e.position.x));
            hoverHintHidden = true;
            repaint();
        }

        return;
    }

    if (! tieFrom.has_value() || ! e.mouseWasDraggedSinceMouseDown())
        return;

    // A tie follows the mouse from the note.
    dragPoint = e.position;
    hoverHintHidden = true;
    repaint();
}

void StaffView::mouseUp (const juce::MouseEvent& e)
{
    if (erasingStroke)
    {
        erasingStroke = false;

        if (onEraseFinished != nullptr)
            onEraseFinished();

        return;
    }

    if (part < 0)
        return;

    // The notes in the box are selected along with any already, or a Cmd-click selects the one
    // clicked, or lets go of it if it's selected.
    if (selectionBox.has_value())
    {
        auto items = itemSelection;

        if (e.mouseWasDraggedSinceMouseDown())
        {
            for (const auto& item : boxItems)
                if (std::find (items.begin(), items.end(), item) == items.end())
                    items.push_back (item);
        }
        else
        {
            std::optional<WrittenItem> nearest;
            auto nearestDistance = std::numeric_limits<float>::max();

            for (const auto& [item, point] : getItemPoints())
            {
                const auto across = std::abs (e.position.x - point.x), upOrDown = std::abs (e.position.y - point.y);
                const auto reach = item.kind == WrittenItem::Kind::rest ? 2.0f * staffSpace : noteheadReach * staffSpace / 2.0f;

                if (across <= noteheadReachAcross * staffSpace && upOrDown <= reach && across + upOrDown < nearestDistance)
                {
                    nearest = item;
                    nearestDistance = across + upOrDown;
                }
            }

            if (nearest.has_value())
            {
                if (std::erase (items, *nearest) == 0)
                    items.push_back (*nearest);
            }
        }

        selectionBox.reset();
        boxItems.clear();
        repaint();

        if (onItemsSelected != nullptr)
            onItemsSelected (items);

        return;
    }

    // Dragged, it goes where it was let go, and goes on moving. A click puts it where it was
    // clicked, if it can go there, and that's the end of moving it.
    if (const auto moving = std::exchange (itemMovePassage, std::nullopt))
    {
        const auto slots = std::exchange (itemMoveSlots, 0), steps = std::exchange (itemMoveSteps, 0);
        repaint();

        if (e.mods.isPopupMenu())
            return;

        if (e.mouseWasDraggedSinceMouseDown())
        {
            if ((slots != 0 || steps != 0) && onItemsMoved != nullptr)
                onItemsMoved (slots, steps);

            return;
        }

        if (const auto move = getItemMoveAt (e.position);
            move.has_value() && moving->origin + move->first >= 0 && (move->first != 0 || move->second != 0) && onItemsMoved != nullptr)
            onItemsMoved (move->first, move->second);

        if (onMoveEnded != nullptr)
            onMoveEnded();

        return;
    }

    if (std::exchange (pressedToDeselect, false))
    {
        if (! e.mods.isPopupMenu() && onItemsSelected != nullptr)
            onItemsSelected ({});

        return;
    }

    if (const auto paste = std::exchange (pressedPaste, std::nullopt))
    {
        if (! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && onPasteClicked != nullptr)
            onPasteClicked (paste->first, paste->second);

        return;
    }

    // The selected measures go where they were dragged, if it's somewhere else, unless they've
    // been pushed on past the end, where they are already.
    if (draggingSelection)
    {
        auto x = 0.0f;
        const auto& mouseView = getViewAt (e, x);
        const auto target = measuresPushed > 0 ? std::nullopt : mouseView.getMoveTargetAt (x);

        if (onMoveTargetChanged != nullptr)
            onMoveTargetChanged ({});

        if (target.has_value() && e.mouseWasDraggedSinceMouseDown() && onMeasuresMoved != nullptr)
            onMeasuresMoved (*target);

        finishDraggingSelection();
        return;
    }

    // Selecting, the measures selected are kept.
    if (selecting)
    {
        if (onMeasuresSelected != nullptr)
            onMeasuresSelected (selectionAnchor.has_value() ? measureSelection : std::nullopt, true);

        selectionAnchor.reset();
        return;
    }

    if (isPlacingNotes())
    {
        const auto start = pressedNote;
        pressedNote.reset();

        if (start.has_value() && ! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown())
        {
            if (scalePlacement.has_value())
                placeScale (*start);
            else
                placeRhythm (*start);
        }

        return;
    }

    // A chord's note dragged while editing goes to the chord's note it's let go at, and one
    // clicked is taken out.
    if (const auto moved = std::exchange (movedChordNote, std::nullopt))
    {
        chordNoteTarget.reset();
        repaint();

        if (e.mods.isPopupMenu())
            return;

        if (! e.mouseWasDraggedSinceMouseDown())
            clickNote (moved->note);
        else if (const auto target = getChordNoteTarget (*moved, e.position))
            moveChordNote (*moved, target->midi);

        setChordNoteHover (findMovableChordNoteAt (e.position));
        return;
    }

    // A note dragged moves to where it's let go, or let go over the note before or after it of
    // the same pitch, ties them, or unties them. One clicked is selected, or if it is already,
    // isn't any more.
    if (const auto edited = std::exchange (editedNote, std::nullopt))
    {
        const auto chain = std::exchange (editedChain, {});
        movePlan.clear();
        tieFrom.reset();
        repaint();

        if (e.mods.isPopupMenu())
            return;

        if (! e.mouseWasDraggedSinceMouseDown())
        {
            clickWrittenNote (*edited);
        }
        else if (const auto to = getTieTarget (*edited, e.position))
        {
            score.toggleTie (part, edited->staff, edited->measure, edited->beat, to->measure, to->beat, edited->pitch, edited->voice);
        }
        else
        {
            moveNotes (chain, planMove (*edited, e.position));
        }

        return;
    }

    if (const auto tupletNote = std::exchange (pressedTupletNote, std::nullopt))
    {
        if (! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown() && onNoteSelected != nullptr)
            onNoteSelected (selectedNote == tupletNote ? std::nullopt : tupletNote);

        return;
    }

    const auto pressed = pressedNote;
    const auto restSpot = std::exchange (pressedRest, std::nullopt);
    const auto pressedPoint = pressedDynamic;
    const auto pedalPoint = pressedPedal;
    const auto repeatMeasure = pressedRepeat;
    const auto clickedHairpin = pressedHairpin;
    const auto drag = hairpinDrag;
    const auto clickedSlur = std::exchange (pressedSlur, std::nullopt);
    const auto draggedSlur = std::exchange (slurDrag, std::nullopt);
    pressedNote.reset();
    pressedDynamic.reset();
    pressedPedal.reset();
    pressedRepeat.reset();
    pressedHairpin.reset();
    hairpinDrag.reset();
    tieFrom.reset();
    repaint();

    if (e.mods.isPopupMenu())
        return;

    if (pedalPoint.has_value() && isPedalChosen() && ! e.mouseWasDraggedSinceMouseDown())
    {
        clickPedal (*pedalPoint);
        return;
    }

    // A start repeat goes at the start of the measure clicked, and an end repeat at its end, for
    // every part. Clicking where there's one takes it out. With the endings chosen, a first
    // ending starts at the measure clicked, and a second ending's added after it; clicking an
    // ending takes out both.
    if (const auto type = getChosenRepeat(); type.has_value() && repeatMeasure.has_value() && ! e.mouseWasDraggedSinceMouseDown())
    {
        if (*type == music::Repeat::endings)
        {
            if (score.getEnding (*repeatMeasure) != 0)
                score.removeEndings (*repeatMeasure);
            else
                score.addEndings (*repeatMeasure);
        }
        else if (*type == music::Repeat::start)
            score.setRepeatStart (*repeatMeasure, ! score.hasRepeatStart (*repeatMeasure));
        else
            score.setRepeatEnd (*repeatMeasure, ! score.hasRepeatEnd (*repeatMeasure));

        hoverHintHidden = true;
        return;
    }

    // A time signature changes to it from the start of the measure clicked, for every part.
    // Clicking where it changes to it already takes the change out. The first measure's is the
    // score's opening time signature.
    if (const auto beats = getChosenTimeSignature(); beats.has_value() && repeatMeasure.has_value() && ! e.mouseWasDraggedSinceMouseDown())
    {
        if (*repeatMeasure > 0 && score.getTimeSignatureChange (*repeatMeasure) == beats)
            score.setTimeSignatureChange (*repeatMeasure, std::nullopt);
        else
            score.setTimeSignatureChange (*repeatMeasure, *beats);

        hoverHintHidden = true;
        return;
    }

    // A click on a slur takes it out, and a drag from one note to another marks one.
    if (isSlurChosen())
    {
        if (! e.mouseWasDraggedSinceMouseDown() && clickedSlur.has_value())
            score.removeSlur (part, clickedSlur->staff, clickedSlur->measure, clickedSlur->beat, clickedSlur->voice);
        else if (const auto slur = draggedSlur.has_value() ? draggedSlur->getSlur (score) : std::nullopt)
            score.setSlur (part, *slur);

        hoverSlur = findSlurAt (e.position);
        repaint();
        return;
    }

    if (pressedPoint.has_value() && getChosenDynamic().has_value() && ! e.mouseWasDraggedSinceMouseDown())
    {
        clickDynamic (*pressedPoint);
        return;
    }

    if (pressedPoint.has_value() && getChosenTempo().has_value() && ! e.mouseWasDraggedSinceMouseDown())
    {
        clickTempo (*pressedPoint);
        return;
    }

    if (const auto rolled = std::exchange (rollDrag, std::nullopt); rolled.has_value() && isRollChosen())
    {
        // A click takes out the one there, or marks one over all the notes there; a drag marks
        // one over the notes dragged over, in place of the one there, if it covers any.
        if (rolled->fromStep == rolled->toStep)
        {
            score.setRoll (part, rolled->measure, rolled->beat,
                           score.getRoll (part, rolled->measure, rolled->beat).has_value() ? std::nullopt : std::optional (RollRange {}));
        }
        else
        {
            const RollRange range { juce::jmin (rolled->fromStep, rolled->toStep), juce::jmax (rolled->fromStep, rolled->toStep) };

            if (getRollShape (rolled->measure, rolled->beat, range).has_value())
                score.setRoll (part, rolled->measure, rolled->beat, range);
        }

        // Show what the click did, rather than what another click would do.
        hoverHintHidden = true;
        repaint();
        return;
    }

    if (const auto at = std::exchange (pressedArticulation, std::nullopt); at.has_value() && getChosenArticulation().has_value() && ! e.mouseWasDraggedSinceMouseDown())
    {
        const auto articulation = *getChosenArticulation();
        score.setArticulation (part, at->staff, at->measure, at->beat, at->voice, articulation,
                               ! score.hasArticulation (part, at->staff, at->measure, at->beat, at->voice, articulation));

        // Show what the click did, rather than what another click would do.
        hoverHintHidden = true;
        repaint();
        return;
    }

    if (const auto fermata = std::exchange (pressedFermata, std::nullopt); fermata.has_value() && isFermataChosen() && ! e.mouseWasDraggedSinceMouseDown())
    {
        score.setFermata (part, fermata->staff, fermata->measure, fermata->beat, ! score.hasFermata (part, fermata->staff, fermata->measure, fermata->beat));

        // Show what the click did, rather than what another click would do.
        hoverHintHidden = true;
        repaint();
        return;
    }

    if (drag.has_value())
    {
        hoverHintHidden = true;

        // A click on a hairpin takes it out, a click on its end leaves it as it is, and a click
        // anywhere else marks one a beat long.
        if (! e.mouseWasDraggedSinceMouseDown())
        {
            if (clickedHairpin.has_value())
                score.removeHairpin (part, clickedHairpin->measure, clickedHairpin->beat);
            else if (! drag->stretching.has_value())
                score.setHairpin (part, drag->start);

            hoverHairpin.reset();
            return;
        }

        auto hairpin = drag->start;
        hairpin.length = drag->end - toScoreBeats (hairpin.measure, hairpin.beat);
        score.setHairpin (part, hairpin);
        hoverHairpin.reset();
        return;
    }

    if (restSpot.has_value() && placingRests && ! e.mods.isPopupMenu() && ! e.mouseWasDraggedSinceMouseDown())
    {
        clickRest (*restSpot);
        return;
    }

    if (e.mods.isPopupMenu() || ! pressed.has_value())
        return;

    if (! e.mouseWasDraggedSinceMouseDown())
    {
        if (isPlacingTuplets())
        {
            placeTupletNote (*pressed);

            // The next note shows where it'll go straight away.
            hoverHintHidden = false;
            setHoverNote (getTupletNoteAt (e.position));
            return;
        }

        // Just above or below the note selected, it's changed to the note a semitone above or
        // below, keeping its length and staccato, and stays selected.
        if (const auto neighbour = std::exchange (pressedNeighbour, std::nullopt);
            neighbour.has_value() && selectedNote.has_value() && neighbour->first == *pressed && selectedNote->part == part
            && selectedNote->staff == pressed->staff && selectedNote->measure == pressed->measure
            && juce::exactlyEqual (selectedNote->beat, pressed->beat) && selectedNote->pitch == neighbour->second)
        {
            auto changed = *selectedNote;
            changed.pitch = pressed->pitch;
            changed.length = score.getNoteLength (part, changed.staff, changed.measure, changed.beat, changed.voice);
            changed.staccato = score.isStaccato (part, changed.staff, changed.measure, changed.beat, changed.voice);

            const auto articulations = score.getMovingArticulations (part, changed);
            score.removeNote (part, changed.staff, changed.measure, changed.beat, selectedNote->pitch, changed.voice);
            score.addNote (changed);
            score.addArticulations (part, changed, articulations);

            hoverHintHidden = true;

            if (onNoteSelected != nullptr)
                onNoteSelected (changed);

            return;
        }

        // Adding a note lets go of the one selected; selecting one keeps it.
        const auto selectedBefore = selectedNote;
        const auto& pressedWritten = score.getNotes (part, pressed->staff, pressed->measure, pressed->beat, pressed->voice);
        const auto hadNote = std::find (pressedWritten.begin(), pressedWritten.end(), pressed->pitch) != pressedWritten.end()
                          || score.getTuplet (part, pressed->staff, pressed->measure, pressed->beat, pressed->voice).has_value();
        clickNote (*pressed);

        if (! hadNote && selectedBefore.has_value() && onNoteSelected != nullptr)
            onNoteSelected ({});

        return;
    }
}

bool StaffView::hasRandomChord (int measure, double beat) const
{
    const auto* chord = score.getChord (part, measure, score.getChordIndexAt (part, measure, beat));
    return chord != nullptr && chord->hasNotes() && chord->style.type == music::ChordType::random;
}

std::optional<double> StaffView::findWrittenNoteOnset (const Note& spot, float x) const
{
    std::optional<double> nearest;
    auto nearestDistance = 1.4f * staffSpace;

    const auto& first = measureLayouts[(size_t) spot.measure].content.staves[(size_t) spot.staff];
    const auto* content = first.source != StaffContent::Source::notes ? &first : getVoiceContent (spot.measure, spot.staff, spot.voice);

    if (content == nullptr)
        return {};

    for (const auto& event : content->events)
        for (const auto& tone : event.tones)
            if (const auto distance = std::abs (x - getEventX (spot.measure, event)); tone.pitch.step == spot.pitch.step && distance <= nearestDistance)
            {
                nearest = event.onset;
                nearestDistance = distance;
            }

    return nearest;
}

std::optional<double> StaffView::findTupletNoteOnset (const Note& spot, float x) const
{
    std::optional<double> nearest;
    auto nearestDistance = 1.4f * staffSpace;

    const auto& first = measureLayouts[(size_t) spot.measure].content.staves[(size_t) spot.staff];
    const auto* content = first.source != StaffContent::Source::notes ? &first : getVoiceContent (spot.measure, spot.staff, spot.voice);

    if (content == nullptr)
        return {};

    for (const auto& event : content->events)
        if (event.tupletStart.has_value())
            for (const auto& tone : event.tones)
                if (const auto distance = std::abs (x - getEventX (spot.measure, event)); tone.pitch.step == spot.pitch.step && distance <= nearestDistance)
                {
                    nearest = event.onset;
                    nearestDistance = distance;
                }

    return nearest;
}

bool StaffView::isPlacingTuplets() const noexcept
{
    return tupletNoteLength.has_value() && ! marking.has_value() && ! erasing && ! selecting && ! isPlacingNotes();
}

std::optional<Tuplet> StaffView::getTupletInProgress() const
{
    if (! tupletProgress.has_value() || ! tupletNoteLength.has_value())
        return {};

    const auto& progress = *tupletProgress;
    const auto tuplet = score.getTuplet (part, progress.staff, progress.measure, progress.beat, progress.voice);

    if (! tuplet.has_value() || ! juce::exactlyEqual (tuplet->beat, progress.beat) || ! juce::exactlyEqual (tuplet->noteLength, *tupletNoteLength)
        || tuplet->getNumNotes() != tupletNotes)
        return {};

    return tuplet;
}

bool StaffView::isOverTuplet (const Tuplet& tuplet, float x) const
{
    const auto start = getOnsetX (tuplet.measure, tuplet.beat);
    const auto end = getOnsetX (tuplet.measure, tuplet.beat + tuplet.getLength());
    const auto halfNote = (end - start) / (float) juce::jmax (1, tuplet.getNumNotes()) / 2.0f;
    return x >= start - halfNote && x < end - halfNote;
}

std::optional<Note> StaffView::getTupletNoteAt (juce::Point<float> point) const
{
    if (! tupletNoteLength.has_value())
        return {};

    const auto noteBeats = *tupletNoteLength;
    const auto length = Tuplet::getNormalCount (tupletNotes) * noteBeats;

    // Over the tuplet being placed, on its staff, the next of its notes
    if (const auto tuplet = getTupletInProgress())
    {
        if (const auto spot = getNoteAt (point, noteBeats);
            spot.has_value() && spot->staff == tuplet->staff && spot->measure == tuplet->measure && isOverTuplet (*tuplet, point.x))
            return Note { tuplet->staff, tuplet->measure, tuplet->getNoteOnset (tupletProgress->placed), spot->pitch, part, noteBeats, tuplet->staccato, tuplet->voice };
    }

    // Or the first of a new one, at the nearest beat, or step of its length if that's shorter,
    // as far back as it needs to fit in the measure
    auto spot = getNoteAt (point, juce::jmin (length, 1.0));

    if (! spot.has_value() || score.chordUsesStaff (part, spot->measure, spot->staff) || length > (double) score.getBeatsPerMeasure (spot->measure))
        return {};

    spot->beat = juce::jmin (spot->beat, (double) score.getBeatsPerMeasure (spot->measure) - length);
    spot->length = noteBeats;
    spot->staccato = staccato;
    spot->voice = score.chooseVoice (part, spot->staff, spot->measure, spot->beat, length, Score::Adding::tuplet, spot->pitch).voice;
    return spot;
}

void StaffView::placeTupletNote (const Note& note)
{
    // The next of the tuplet being placed's notes, where it goes
    if (const auto tuplet = getTupletInProgress(); tuplet.has_value() && tuplet->staff == note.staff && tuplet->voice == note.voice && tuplet->measure == note.measure
                                                     && juce::exactlyEqual (tuplet->getNoteOnset (tupletProgress->placed), note.beat))
    {
        auto changed = *tuplet;
        changed.pitches[(size_t) tupletProgress->placed] = note.pitch;
        score.addTuplet (changed);

        if (onPlaced != nullptr)
            onPlaced (toScoreBeats (changed.measure, changed.getNoteOnset (tupletProgress->placed + 1)));

        if (++tupletProgress->placed == changed.getNumNotes())
            tupletProgress.reset();

        repaint();
        return;
    }

    // Or a new one, all its notes the first's pitch until they're placed
    // in the voice it goes in, from what's there
    Tuplet tuplet { note.staff, note.measure, note.beat, part, note.length, std::vector<music::Pitch> ((size_t) tupletNotes, note.pitch), note.staccato };
    tupletProgress.reset();
    auto placedVoice = score.addTupletInItsVoice (tuplet);

    for (int each = 0; each < Score::numVoices && ! placedVoice.has_value(); ++each)
    {
        tuplet.voice = each;

        if (score.getTuplet (part, note.staff, note.measure, note.beat, each) == tuplet)
            placedVoice = each;
    }

    if (placedVoice.has_value())
    {
        tuplet.voice = *placedVoice;
        tupletProgress = TupletProgress { note.staff, note.measure, note.beat, 1, *placedVoice };

        if (onPlaced != nullptr)
            onPlaced (toScoreBeats (tuplet.measure, tuplet.getNoteOnset (1)));
    }

    repaint();
}

float StaffView::getLinesAndSpacesUp (Staff staff, float y) const
{
    return (getY (staff, 0) - y) / (staffSpace / 2.0f);
}

std::optional<Note> StaffView::getSemitoneNeighbourAt (juce::Point<float> point) const
{
    if (const auto found = findSemitoneNeighbourAt (point))
        return found->first;

    return {};
}

std::optional<std::pair<Note, music::Pitch>> StaffView::findSemitoneNeighbourAt (juce::Point<float> point) const
{
    const auto spot = getNoteAt (point);

    if (! spot.has_value() || score.chordUsesStaff (part, spot->measure, spot->staff))
        return {};

    const auto height = getLinesAndSpacesUp (spot->staff, point.y);
    std::optional<std::pair<Note, music::Pitch>> found;
    auto nearest = semitoneReach;

    // Beside a note in either voice, the first's first, the new one in its voice
    for (const auto* content : getVoicesAt (spot->measure, spot->staff))
    for (const auto& event : content->events)
    {
        if (event.tupletStart.has_value() || std::abs (point.x - getEventX (spot->measure, event)) > noteheadReachAcross * staffSpace)
            continue;

        for (const auto& pitch : score.getNotes (part, spot->staff, spot->measure, event.onset, content->voice))
        {
            const auto offset = height - (float) (pitch.step - getBottomLineStep (spot->staff));

            if (std::abs (offset) <= noteheadReach || std::abs (offset) > nearest)
                continue;

            nearest = std::abs (offset);
            found = std::pair { Note { spot->staff, spot->measure, event.onset,
                                       music::spellMidiNote (score.getKey(), pitch.getMidiNoteNumber() + (offset > 0.0f ? 1 : -1)),
                                       part, noteLength, staccato, content->voice },
                                pitch };
        }
    }

    if (found.has_value() && found->first.pitch.step < 0)
        return {};

    return found;
}

std::optional<Note> StaffView::getNoteToClickAt (juce::Point<float> point) const
{
    // Just above or below a note of its own, the note a semitone above or below it, at its time
    if (const auto neighbour = getSemitoneNeighbourAt (point))
        return neighbour;

    auto note = getNoteAt (point);

    // A Random chord's notes are each taken out on their own, so it's the one under the point.
    if (note.has_value() && hasRandomChord (note->measure, note->beat) && score.chordUsesStaff (part, note->measure, note->staff))
        if (const auto onset = findWrittenNoteOnset (*note, point.x))
            note->beat = *onset;

    // Over one of a tuplet's notes, it's that note, which a click takes out with its tuplet.
    if (note.has_value() && ! score.chordUsesStaff (part, note->measure, note->staff))
    {
        if (const auto onset = findTupletNoteOnset (*note, point.x))
        {
            note->beat = *onset;
            return note;
        }
    }

    // A note doesn't go under one still sounding, which it would cut short, but where that one
    // ends, the next point a note can start: in the measure, or at the start of the next. After
    // the last measure, there's nowhere. A tuplet's sounding from where it starts.
    if (note.has_value() && ! score.chordUsesStaff (part, note->measure, note->staff))
    {
        if (const auto end = getHeldNoteEnd (note->staff, note->measure, note->beat, note->voice))
        {
            if (*end < score.getBeatsPerMeasure (note->measure))
                note->beat = *end;
            else if (note->measure + 1 < score.getNumMeasures())
                note = Note { note->staff, note->measure + 1, 0.0, note->pitch, note->part, note->length, note->staccato, note->voice };
            else
                note.reset();

            // in the voice it goes in there
            if (note.has_value())
                note->voice = getVoiceFor (*note);
        }
    }

    return note;
}

std::optional<double> StaffView::getHeldNoteEnd (Staff staff, int measure, double beat, int noteVoice) const
{
    // As long as they're shown, which may be shorter than they were added, in a shorter time signature
    const auto slots = score.getSlotsPerMeasure (measure);
    const auto slot = (int) std::lround (beat * Score::slotsPerBeat);

    if (const auto tuplet = score.getTuplet (part, staff, measure, beat, noteVoice))
        return tuplet->beat + tuplet->getLength();

    for (int earlier = 0; earlier < slot; ++earlier)
    {
        const auto earlierBeat = (double) earlier / Score::slotsPerBeat;

        if (score.getNotes (part, staff, measure, earlierBeat, noteVoice).empty())
            continue;

        const auto added = (int) std::lround (score.getNoteLength (part, staff, measure, earlierBeat, noteVoice) * Score::slotsPerBeat);

        if (const auto end = earlier + Score::fitNoteLength (added, slots - earlier); end > slot)
            return (double) end / Score::slotsPerBeat;
    }

    return {};
}

void StaffView::writeOutRandomChordWithout (int measure, Staff staff, double beat, int midi)
{
    // Everything the measure shows, as it's written, but the one note
    const auto content = getMeasureContent (score, part, measure);
    std::vector<Note> notes;

    for (auto writtenStaff : { Staff::treble, Staff::bass })
        for (const auto& event : content.staves[(size_t) writtenStaff].events)
            for (const auto& tone : event.tones)
                if (! (writtenStaff == staff && juce::exactlyEqual (event.onset, beat) && tone.midi == midi))
                    notes.push_back ({ writtenStaff, measure, event.onset, tone.pitch, part, getBeats (event.duration), event.staccato });

    score.replaceChordWithNotes (part, measure, notes);
}

void StaffView::notifyPlaced (Staff staff, int measure, double beat, int placedVoice)
{
    if (onPlaced == nullptr)
        return;

    // As long as they're shown, to the next point a note can start, or the end of the score
    const auto next = score.getFollowingBeat (part, staff, measure, beat, placedVoice);
    onPlaced (next.has_value() ? toScoreBeats (next->first, next->second) : (double) score.getTotalBeats());
}

void StaffView::clickNote (const Note& note)
{
    // In a measure with a Random chord, clicking one of its notes takes out just that note: the
    // chord goes, and its other notes stay as they are, as notes of their own.
    if (hasRandomChord (note.measure, note.beat) && score.chordUsesStaff (part, note.measure, note.staff))
    {
        for (const auto& event : measureLayouts[(size_t) note.measure].content.staves[(size_t) note.staff].events)
            for (const auto& tone : event.tones)
                if (tone.pitch.step == note.pitch.step && juce::exactlyEqual (event.onset, note.beat))
                {
                    writeOutRandomChordWithout (note.measure, note.staff, event.onset, tone.midi);
                    hoverHintHidden = true;
                    return;
                }
    }

    // On a staff with a chord's notes, clicking one of them takes it out of the chord, and
    // clicking anywhere else adds a note to them.
    if (score.chordUsesStaff (part, note.measure, note.staff))
    {
        // In a measure with two chords, it's the chord in the half clicked.
        const auto existing = findNoteUnder (note);
        const auto chordIndex = score.getChordIndexAt (part, note.measure, note.beat);
        auto style = score.getChord (part, note.measure, chordIndex)->style;

        // A half without notes yet starts on the staff clicked.
        if (! score.getChord (part, note.measure, chordIndex)->hasNotes())
            style.staff = note.staff;

        const music::KeyboardNote clicked { existing ? existing->midi : note.pitch.getMidiNoteNumber(),
                                            existing ? existing->pitch.getSpelling() : note.pitch.getSpelling() };

        if (note.staff == style.staff)
            score.toggleChordNote (part, note.measure, existing ? getChordToneOf (note.measure, note.beat, clicked.midi) : clicked.midi, style, chordIndex);
        else
            score.toggleAlternateNote (part, note.measure, clicked, chordIndex);

        // Clicked with another sharp or flat, the note's changed to it: taken out, and the new one put in.
        if (existing.has_value() && existing->pitch.alter != note.pitch.alter)
        {
            const music::KeyboardNote changed { note.pitch.getMidiNoteNumber(), note.pitch.getSpelling() };

            if (note.staff == style.staff)
                score.toggleChordNote (part, note.measure, changed.midi, style, chordIndex);
            else
                score.toggleAlternateNote (part, note.measure, changed, chordIndex);
        }
    }
    // Clicking one of a tuplet's notes selects it.
    else if (const auto tuplet = score.getTuplet (part, note.staff, note.measure, note.beat, note.voice))
    {
        for (int i = 0; i < tuplet->getNumNotes(); ++i)
            if (std::abs (tuplet->getNoteOnset (i) - note.beat) < 1.0e-9 && tuplet->pitches[(size_t) i].step == note.pitch.step && onNoteSelected != nullptr)
                onNoteSelected (Note { note.staff, note.measure, note.beat, tuplet->pitches[(size_t) i], part, tuplet->noteLength, tuplet->staccato, note.voice });

        hoverHintHidden = true;
        return;
    }
    // Clicking a note that's there, sharp or flat and all, selects it; clicking anywhere else,
    // including a little above or below a note, adds one, there with it if it's on its line or space.
    else if (const auto& written = score.getNotes (part, note.staff, note.measure, note.beat, note.voice);
             std::find (written.begin(), written.end(), note.pitch) != written.end())
    {
        clickWrittenNote (Note { note.staff, note.measure, note.beat, note.pitch, part,
                                 score.getNoteLength (part, note.staff, note.measure, note.beat, note.voice),
                                 score.isStaccato (part, note.staff, note.measure, note.beat, note.voice), note.voice });
        hoverHintHidden = true;
        return;
    }
    else if (const auto placedVoice = score.addNoteInItsVoice (note))
    {
        // While tying, it's tied to the note before it, if it's the same pitch.
        auto placed = note;
        placed.voice = *placedVoice;
        tieFromLast (placed, false);
        notifyPlaced (placed.staff, placed.measure, placed.beat, placed.voice);
    }

    // Show what the click did, rather than what another click would do.
    hoverHintHidden = true;
    repaint (getBeatArea (note.measure, note.beat));
}

StaffView::Erasable StaffView::findErasableAt (juce::Point<float> point) const
{
    Erasable found;

    // A notehead: on the line or space under the mouse, and near enough across, in either voice,
    // the one clicks add notes to first
    if (const auto spot = getNoteAt (point))
    {
        for (const auto* content : getVoicesAt (spot->measure, spot->staff))
            for (const auto& event : content->events)
                for (const auto& tone : event.tones)
                    if (tone.pitch.step == spot->pitch.step && ! found.note.has_value()
                        && std::abs (point.x - getEventX (spot->measure, event)) <= 1.4f * staffSpace)
                    {
                        found.note = Note { spot->staff, spot->measure, event.onset, tone.pitch, part, 1.0, false, content->voice };
                        found.tone = tone;
                    }
    }

    // A rest written in, near its glyph, where it's drawn for its voice
    if (const auto spot = getNoteAt (point))
        if (const auto rest = findWrittenRestAt (spot->staff, spot->measure, point.x, point.y); rest.has_value())
            if (const auto restY = getWrittenRestY (*rest); restY.has_value() && std::abs (point.y - *restY) <= 2.5f * staffSpace)
                found.rest = rest;

    // A tie, near its curve
    const auto measure = findMeasure (point.x);
    const auto nearMeasure = measure >= 0 ? measure : score.getNumMeasures() - 1;

    for (const auto& tie : getTieShapes (nearMeasure - 1, nearMeasure))
    {
        // A chord's ties are its rhythm's, to change in the chord window.
        if (! tie.byHand)
            continue;

        for (int i = 0; i <= 20 && ! found.tie.has_value(); ++i)
            if (point.getDistanceFrom (getPointOnTie (tie, (float) i / 20.0f)) <= 0.5f * staffSpace)
                found.tie = tie.from;
    }

    // A dynamic's letters
    for (int m = juce::jmax (0, nearMeasure - 1); m <= nearMeasure + 1 && m < score.getNumMeasures() && ! found.dynamic.has_value(); ++m)
    {
        for (int slot = 0; slot < score.getSlotsPerMeasure (m); ++slot)
        {
            const auto beat = (double) slot / Score::slotsPerBeat;

            if (const auto dynamic = score.getDynamic (part, m, beat))
            {
                const auto& glyph = glyphs.getPath (Smufl::dynamics[(size_t) *dynamic]);
                const auto bounds = glyph.getBounds().translated (getOnsetX (m, beat) - glyph.getBounds().getCentreX(), getDynamicBaseline());

                if (bounds.expanded (0.3f * staffSpace).contains (point))
                    found.dynamic = std::pair { m, beat };
            }
        }
    }

    // A hairpin, anywhere along it
    if (const auto hairpin = findHairpinAt (point))
        found.hairpin = hairpin->first;

    // A slur, anywhere along its curve
    found.slur = findSlurAt (point);

    // A repeat sign, anywhere on its lines or dots
    if (point.y >= getStaffTop (Staff::treble) - 0.5f * staffSpace && point.y <= getStaffTop (Staff::bass) + (staffHeight + 0.5f) * staffSpace)
        for (int m = juce::jmax (0, nearMeasure - 1); m <= nearMeasure + 1 && m < score.getNumMeasures(); ++m)
            for (auto type : { music::Repeat::start, music::Repeat::end })
                if ((type == music::Repeat::start ? score.hasRepeatStart (m) : score.hasRepeatEnd (m))
                    && getRepeatSignSpan (m, type).expanded (0.3f * staffSpace).contains (point.x))
                    found.repeat = std::pair { m, type };

    // A change of time signature, anywhere over its numbers
    for (int m = juce::jmax (1, nearMeasure - 1); m <= nearMeasure + 1 && m < score.getNumMeasures(); ++m)
        if (score.getTimeSignatureChange (m).has_value() && getShownMeasures().contains (m)
            && getTimeSignatureChangeBounds (m).expanded (0.3f * staffSpace).contains (point))
            found.timeSignature = m;

    // A rit. or a tempo, anywhere over its words
    found.tempo = findTempoMarkAt (point);

    // A rolled chord's wavy line
    if (const auto roll = findRollAt (point))
        found.roll = roll;

    // A tenuto, staccato dot or accent, over it, rather than the notes it's on
    if (const auto articulation = findArticulationAt (point))
    {
        found.articulation = articulation;
        found.note.reset();
        found.tone.reset();
    }

    // A fermata, anywhere over it
    if (const auto fermata = findFermataAt (point))
        found.fermata = std::tuple { fermata->staff, fermata->measure, fermata->beat };

    // An ending's bracket, anywhere along its line or hooks
    if (const auto lineY = getStaffTop (Staff::treble) - getEndingOffset() * staffSpace;
        point.y >= lineY - 0.6f * staffSpace && point.y <= lineY + 1.3f * staffSpace)
        if (nearMeasure >= 0 && nearMeasure < (int) measureLayouts.size())
            if (const auto span = score.getEndingSpan (nearMeasure))
                if (getEndingBracketSpan (span->first, juce::jmin (span->second, (int) measureLayouts.size() - 1)).contains (point.x))
                    found.ending = nearMeasure;

    // A pedal mark, anywhere along its line or ticks
    if (const auto lineY = getPedalLineY(); point.y >= lineY - 1.4f * staffSpace && point.y <= lineY + 0.6f * staffSpace)
        if (const auto pedals = score.getPedals (part); ! pedals.empty())
            for (size_t i = 0; i < pedals.size(); ++i)
                if (const auto span = getPedalSpan (pedals, i); point.x >= span.getStart() - 0.5f * staffSpace && point.x <= span.getEnd() + 0.5f * staffSpace)
                    found.pedal = pedals[i];

    return found;
}

void StaffView::eraseAt (juce::Point<float> point)
{
    const auto found = findErasableAt (point);

    // The tie first, as taking out its note would let go of it anyway.
    if (found.tie.has_value())
        if (const auto next = score.getFollowingBeat (part, found.tie->staff, found.tie->measure, found.tie->beat, found.tie->voice))
            score.toggleTie (part, found.tie->staff, found.tie->measure, found.tie->beat, next->first, next->second, found.tie->pitch, found.tie->voice);

    if (found.hairpin.has_value())
        score.removeHairpin (part, found.hairpin->measure, found.hairpin->beat);

    if (found.slur.has_value())
        score.removeSlur (part, found.slur->staff, found.slur->measure, found.slur->beat, found.slur->voice);

    if (found.rest.has_value())
        score.removeRest (part, found.rest->staff, found.rest->measure, found.rest->beat, found.rest->voice);

    if (found.pedal.has_value())
    {
        auto pedals = score.getPedals (part);
        pedals.erase (std::remove (pedals.begin(), pedals.end(), *found.pedal), pedals.end());
        score.setPedals (part, pedals);
    }

    if (found.dynamic.has_value())
        score.setDynamic (part, found.dynamic->first, found.dynamic->second, std::nullopt);

    if (found.ending.has_value())
        score.removeEndings (*found.ending);

    if (found.tempo.has_value())
        score.setTempoMark (found.tempo->first, found.tempo->second, std::nullopt);

    if (found.fermata.has_value())
        score.setFermata (part, std::get<0> (*found.fermata), std::get<1> (*found.fermata), std::get<2> (*found.fermata), false);

    if (found.roll.has_value())
        score.setRoll (part, found.roll->first, found.roll->second, std::nullopt);

    if (found.articulation.has_value())
    {
        const auto& [at, articulation] = *found.articulation;
        score.setArticulation (part, at.staff, at.measure, at.beat, at.voice, articulation, false);
    }

    if (found.timeSignature.has_value())
        score.setTimeSignatureChange (*found.timeSignature, std::nullopt);

    if (found.repeat.has_value())
    {
        if (found.repeat->second == music::Repeat::start)
            score.setRepeatStart (found.repeat->first, false);
        else
            score.setRepeatEnd (found.repeat->first, false);
    }

    // A note is taken out as a click takes it out: from the chord, if it's a chord's, or for a
    // Random chord, by writing the chord's other notes out on their own.
    if (found.note.has_value() && found.tone.has_value())
    {
        const auto& note = *found.note;

        if (hasRandomChord (note.measure, note.beat) && score.chordUsesStaff (part, note.measure, note.staff))
            writeOutRandomChordWithout (note.measure, note.staff, note.beat, found.tone->midi);
        else if (score.getTuplet (part, note.staff, note.measure, note.beat, note.voice).has_value())
            score.removeTuplet (part, note.staff, note.measure, note.beat, note.voice);       // all together, as it's played
        else if (! score.chordUsesStaff (part, note.measure, note.staff))
            score.removeNote (part, note.staff, note.measure, note.beat, note.pitch, note.voice);
        else if (const auto chordIndex = score.getChordIndexAt (part, note.measure, note.beat);
                 score.getChord (part, note.measure, chordIndex) != nullptr && score.getChord (part, note.measure, chordIndex)->style.staff == note.staff)
            score.toggleChordNote (part, note.measure, getChordToneOf (note.measure, note.beat, found.tone->midi),
                                   score.getChord (part, note.measure, chordIndex)->style, chordIndex);
        else
            score.toggleAlternateNote (part, note.measure, { found.tone->midi, found.tone->pitch.getSpelling() }, chordIndex);
    }
}

void StaffView::eraseAlong (juce::Point<float> from, juce::Point<float> to)
{
    // Every little way along, so a quick stroke doesn't skip over anything
    const auto steps = juce::jmax (1, (int) std::ceil (from.getDistanceFrom (to) / (0.4f * staffSpace)));

    for (int i = 1; i <= steps; ++i)
        eraseAt (from + (to - from) * ((float) i / (float) steps));
}

void StaffView::setHoverErasable (Erasable erasable)
{
    if (erasable == hoverErasable)
        return;

    hoverErasable = std::move (erasable);

    // A note's highlighted as it is when a click would take it out.
    hoverHintHidden = false;
    setHoverNote (hoverErasable.note);
    repaint();
}

void StaffView::clickDynamic (std::pair<int, double> point)
{
    const auto [measure, beat] = point;
    const auto dynamic = getChosenDynamic();
    score.setDynamic (part, measure, beat, score.getDynamic (part, measure, beat) == dynamic ? std::nullopt : dynamic);

    // Show what the click did, rather than what another click would do.
    hoverHintHidden = true;
    repaint (getBeatArea (measure, beat));
}

std::optional<Note> StaffView::getTieableNoteAt (juce::Point<float> point, std::optional<int> preferredVoice) const
{
    // A note clicked into the staff, with its own pitch, sharp or flat, rather than the one a
    // click there would add, in either voice, the one preferred first
    const auto first = preferredVoice.value_or (0);

    for (auto noteVoice : { first, 1 - first })
    {
        auto note = getNoteAt (point, noteLength, true, noteVoice);

        if (! note.has_value() || score.chordUsesStaff (part, note->measure, note->staff))
            return {};

        for (const auto& pitch : score.getNotes (part, note->staff, note->measure, note->beat, noteVoice))
        {
            if (pitch.step == note->pitch.step)
            {
                note->pitch = pitch;
                note->voice = noteVoice;
                return note;
            }
        }
    }

    return {};
}

//==============================================================================
std::vector<const StaffContent*> StaffView::getVoicesAt (int measure, Staff staff) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return {};

    return measureLayouts[(size_t) measure].content.getVoices (staff);
}

StaffView::NoteLayout StaffView::layOutEvent (const StaffEvent& event, Staff staff, int measure, const StaffContent& content) const
{
    std::map<int, int> alterations;
    NoteLayout layout (event, staff, getEventX (measure, event), alterations, music::getKeyAlterations (score.getKey()));

    if (content.stemsUp.has_value())
    {
        layout.stemUp = *content.stemsUp;
        layout.toMiddleLine = false;
        layout.placeNoteheads();
    }

    return layout;
}

const StaffContent* StaffView::getVoiceContent (int measure, Staff staff, int voiceIndex) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return nullptr;

    const auto& content = measureLayouts[(size_t) measure].content;

    if (voiceIndex == 0)
        return &content.staves[(size_t) staff];

    const auto& second = content.secondVoices[(size_t) staff];
    return second.has_value() ? &*second : nullptr;
}

std::optional<StaffView::TiePoint> StaffView::getTiePoint (int measure, Staff staff, double beat, music::Pitch pitch, int voiceIndex) const
{
    const auto* content = getVoiceContent (measure, staff, voiceIndex);

    if (content == nullptr)
        return {};

    for (const auto& event : content->events)
    {
        if (event.isRest() || ! juce::exactlyEqual (event.onset, beat))
            continue;

        const auto layout = layOutEvent (event, staff, measure, *content);

        // The layout's notes are low to high, as the event's are.
        auto tones = event.tones;
        std::sort (tones.begin(), tones.end(), [] (const music::Tone& a, const music::Tone& b)
        {
            return a.pitch.step != b.pitch.step ? a.pitch.step < b.pitch.step : a.pitch.alter < b.pitch.alter;
        });

        for (size_t i = 0; i < tones.size(); ++i)
        {
            if (tones[i].pitch != pitch)
                continue;

            // A single note's tie curves away from its stem; a chord's upper notes' curve up and
            // its lower notes' down.
            // Sharing the staff, a voice's ties go its stems' way, the first's up and the second's down.
            const auto upwards = content->hasOtherVoice() && tones.size() == 1 ? layout.stemUp
                               : tones.size() == 1 ? ! layout.stemUp
                               : (tones.size() % 2 == 1 && i == tones.size() / 2) ? ! layout.stemUp
                                                                                  : i >= tones.size() / 2;

            return TiePoint { { layout.headLefts[i] + layout.headWidth / 2.0f, getY (staff, layout.positions[i]) },
                              layout.headWidth / 2.0f, upwards };
        }
    }

    return {};
}

void StaffView::drawTie (juce::Graphics& g, juce::Point<float> start, juce::Point<float> end, bool upwards) const
{
    // A slur-shaped curve, thickest in the middle and fine at its ends
    const auto direction = upwards ? -1.0f : 1.0f;
    const auto height = getTieHeight (start, end, upwards);
    const auto thickness = 0.16f * staffSpace * direction;
    const auto middle = juce::Point<float> ((start.x + end.x) / 2.0f, (start.y + end.y) / 2.0f);

    juce::Path tie;
    tie.startNewSubPath (start);
    tie.quadraticTo (middle.translated (0.0f, height * 2.0f), end);
    tie.quadraticTo (middle.translated (0.0f, (height - thickness) * 2.0f), start);
    tie.closeSubPath();
    g.fillPath (tie);
}

float StaffView::getTieHeight (juce::Point<float> start, juce::Point<float> end, bool upwards) const
{
    // Higher the longer it is, within limits
    return juce::jlimit (0.5f, 1.6f, 0.12f * (end.x - start.x) / staffSpace + 0.3f) * staffSpace * (upwards ? -1.0f : 1.0f);
}

std::optional<std::pair<int, double>> StaffView::getFollowingWrittenBeat (int measure, Staff staff, double onset) const
{
    if (! juce::isPositiveAndBelow (measure, (int) measureLayouts.size()))
        return {};

    // Where the note ends, in its measure, or the start of the next
    for (const auto& event : measureLayouts[(size_t) measure].content.staves[(size_t) staff].events)
    {
        if (event.isRest() || ! juce::exactlyEqual (event.onset, onset))
            continue;

        if (const auto end = onset + event.getPlayedBeats(); end < (double) score.getBeatsPerMeasure (measure) - 1.0e-9)
            return std::pair { measure, end };

        if (measure + 1 < (int) measureLayouts.size())
            return std::pair { measure + 1, 0.0 };
    }

    return {};
}

std::vector<StaffView::TieShape> StaffView::getTieShapes (int firstMeasure, int lastMeasure) const
{
    std::vector<TieShape> shapes;

    for (auto measure = juce::jmax (0, firstMeasure); measure <= lastMeasure && measure < (int) measureLayouts.size(); ++measure)
    {
        for (auto staff : { Staff::treble, Staff::bass })
        for (const auto* voiceContent : measureLayouts[(size_t) measure].content.getVoices (staff))
        {
            // Notes clicked in are tied as the score has them, and a chord's in its rhythm as they're written.
            const auto& content = *voiceContent;
            const auto tieVoice = content.voice;
            const auto byHand = content.source == StaffContent::Source::notes;

            for (const auto& [onset, pitch] : content.tiedNotes)
            {
                const auto next = byHand ? score.getFollowingBeat (part, staff, measure, onset, tieVoice) : getFollowingWrittenBeat (measure, staff, onset);
                const auto from = getTiePoint (measure, staff, onset, pitch, tieVoice);
                const auto to = next.has_value() ? getTiePoint (next->first, staff, next->second, pitch, tieVoice) : std::nullopt;

                if (! from.has_value() || ! to.has_value())
                    continue;

                // From just after the first notehead to just before the second, a little away from their centres
                const auto offset = 0.45f * staffSpace * (from->upwards ? -1.0f : 1.0f);
                auto start = from->centre.translated (from->halfWidth + 0.15f * staffSpace, offset);
                auto end = to->centre.translated (-to->halfWidth - 0.15f * staffSpace, offset);

                // On a line, one from the line before comes in from its start, and one to the
                // next goes off past its end.
                if (pageLine.has_value())
                {
                    const auto shown = getShownMeasures();
                    const auto lineLeft = measureLayouts[(size_t) shown.getStart()].x;
                    const auto lineRight = (float) getFinalBarlineX();
                    const auto fromShown = shown.contains (measure), toShown = shown.contains (next->first);

                    if (! fromShown && ! toShown)
                        continue;

                    if (! fromShown)
                        start.x = juce::jmax (lineLeft - 0.5f * staffSpace, end.x - 3.0f * staffSpace);

                    if (! toShown)
                        end.x = juce::jmin (lineRight + 1.0f * staffSpace, start.x + 3.0f * staffSpace);
                }

                shapes.push_back ({ Note { staff, measure, onset, pitch, part, 1.0, false, tieVoice }, start, end, from->upwards, byHand });
            }
        }
    }

    return shapes;
}

juce::Point<float> StaffView::getPointOnTie (const TieShape& tie, float proportion) const
{
    // The middle of the curve's thickness, along the quadratic curve drawTie draws
    const auto middle = (tie.start + tie.end) / 2.0f;
    const auto control = middle.translated (0.0f, getTieHeight (tie.start, tie.end, tie.upwards) * 2.0f);
    const auto t = proportion, u = 1.0f - proportion;
    return tie.start * (u * u) + control * (2.0f * u * t) + tie.end * (t * t);
}

void StaffView::drawTies (juce::Graphics& g, int firstMeasure, int lastMeasure) const
{
    for (const auto& tie : getTieShapes (firstMeasure, lastMeasure))
    {
        // Under the eraser, it's red, to show it would go.
        g.setColour (erasing && hoverErasable.tie == tie.from ? removalColour : inkColour);
        drawTie (g, tie.start, tie.end, tie.upwards);
    }

    g.setColour (inkColour);
}

void StaffView::drawTieDrag (juce::Graphics& g) const
{
    if (! tieFrom.has_value() || ! hoverHintHidden)
        return;

    const auto from = getTiePoint (tieFrom->measure, tieFrom->staff, tieFrom->beat, tieFrom->pitch, tieFrom->voice);

    if (! from.has_value())
        return;

    // To the note it would tie to, if the mouse is over one, or else to the mouse.
    auto end = dragPoint;
    auto onTarget = false;

    if (const auto to = getTieableNoteAt (dragPoint, tieFrom->voice); to.has_value() && to->staff == tieFrom->staff && to->voice == tieFrom->voice
                                                      && to->pitch == tieFrom->pitch
                                                      && score.getFollowingBeat (part, to->staff, tieFrom->measure, tieFrom->beat, to->voice)
                                                             == std::optional<std::pair<int, double>> ({ to->measure, to->beat }))
    {
        if (const auto point = getTiePoint (to->measure, to->staff, to->beat, to->pitch, to->voice))
        {
            end = point->centre.translated (-point->halfWidth - 0.15f * staffSpace, 0.0f);
            onTarget = true;
        }
    }

    const auto offset = 0.45f * staffSpace * (from->upwards ? -1.0f : 1.0f);
    const auto start = from->centre.translated ((end.x >= from->centre.x ? 1.0f : -1.0f) * (from->halfWidth + 0.15f * staffSpace), offset);

    g.setColour (selectionColour.withAlpha (onTarget ? 1.0f : 0.5f));
    drawTie (g, end.x >= start.x ? start : end.translated (0.0f, offset), end.x >= start.x ? end.translated (0.0f, onTarget ? offset : 0.0f) : start,
             from->upwards);
}

void StaffView::setHoverMarkPoint (std::optional<std::pair<int, double>> point)
{
    if (point == hoverMarkPoint)
        return;

    hoverHintHidden = false;

    // A hairpin's hint reaches into the next beat.
    const auto area = [this] (std::pair<int, double> p)
    {
        return getBeatArea (p.first, p.second).getUnion (getBeatArea (p.first, juce::jmin (p.second + 1.0, (double) score.getBeatsPerMeasure (p.first) - 0.5)))
                   .expanded (juce::roundToInt (staffSpace), 0);
    };

    if (hoverMarkPoint.has_value())
        repaint (area (*hoverMarkPoint));

    hoverMarkPoint = point;

    if (hoverMarkPoint.has_value())
        repaint (area (*hoverMarkPoint));
}

void StaffView::setHoverNote (std::optional<Note> note)
{
    if (note == hoverNote)
        return;

    hoverHintHidden = false;

    if (hoverNote.has_value())
        repaint (getBeatArea (hoverNote->measure, hoverNote->beat));

    hoverNote = note;

    if (hoverNote.has_value())
        repaint (getBeatArea (hoverNote->measure, hoverNote->beat));
}

//==============================================================================
void StaffView::resized()
{
    updateChordButtons();
}

void StaffView::updateChordButtons()
{
    // As many as the measures laid out, which may be behind the score while it's changing. Its
    // part may have gone, or moved, by then too: being laid out again as another part's view
    // changes size, it can be resized before it's heard, as when New leaves fewer parts.
    followPart();

    if (part < 0)
        return;

    // On a line, there are none after it.
    const auto numMeasures = juce::jmin (score.getNumMeasures(), (int) measureLayouts.size(), getShownMeasures().getEnd());

    // One over each measure, and others over the second half, or the later thirds or quarters,
    // of a measure with several chords
    for (int chordIndex = 0; chordIndex < Score::maxChordsPerMeasure; ++chordIndex)
    {
        auto& buttons = getChordButtons (chordIndex);

        while (buttons.size() > numMeasures)
            buttons.removeLast();

        while (buttons.size() < numMeasures)
        {
            const auto measure = buttons.size();
            auto* button = buttons.add (std::make_unique<juce::TextButton>());
            button->setWantsKeyboardFocus (false);
            button->setColour (juce::TextButton::buttonColourId, paperColour);
            button->setColour (juce::TextButton::buttonOnColourId, selectionColour.withAlpha (0.15f));
            button->setColour (juce::TextButton::textColourOffId, selectionColour);
            button->setColour (juce::TextButton::textColourOnId, selectionColour);
            button->onClick = [this, measure, chordIndex]
            {
                if (onClicked != nullptr)
                    onClicked();

                if (onChordButtonClicked != nullptr)
                    onChordButtonClicked (measure, chordIndex);
            };
            addChildComponent (button);
        }
    }

    // Each button sits just over its measure's chord name, or for several chords, over its part.
    const auto top = getStaffTop (Staff::treble) - getChordButtonOffset() * staffSpace;

    for (int measure = 0; measure < numMeasures; ++measure)
    {
        const auto& layout = measureLayouts[(size_t) measure];
        const auto numChords = score.getNumChords (part, measure);
        const auto several = numChords > 1;
        const auto shown = chordControlsShown && getShownMeasures().contains (measure);

        // Where each part starts, half a beat before its first beat, as the measure's notes are
        // centred in their beats
        const auto partEdge = [&] (int index)
        {
            return numChords == 1 && index == 0 ? layout.x
                 : index >= numChords ? layout.x + layout.width
                                      : getOnsetX (measure, (double) score.getChordStart (measure, index, numChords) / Score::slotsPerBeat) - 0.5f * layout.beatWidth;
        };

        for (int chordIndex = 0; chordIndex < Score::maxChordsPerMeasure; ++chordIndex)
        {
            auto* button = getChordButtons (chordIndex)[measure];
            const auto* chord = score.getChord (part, measure, chordIndex);
            const auto hasChord = chord != nullptr && chord->hasNotes();
            const auto partName = "the " + Score::getChordPartName (chordIndex, numChords) + " of ";

            if (chordIndex >= numChords)
            {
                button->setVisible (false);
                continue;
            }

            // All of a measure's buttons the same width, as the narrowest part has room for
            const auto left = partEdge (chordIndex);
            const auto right = partEdge (chordIndex + 1);
            auto room = std::numeric_limits<float>::max();

            for (int index = 0; index < numChords; ++index)
                room = juce::jmin (room, partEdge (index + 1) - partEdge (index) - (several ? 0.6f : 1.2f) * staffSpace);

            const auto width = juce::jmax (0.0f, juce::jmin (room, 90.0f));

            button->setButtonText (hasChord ? (several && width < 64.0f ? "Edit" : "Edit Chord") : (several && width < 64.0f ? "Add" : "Add Chord"));
            button->setTooltip (several ? (hasChord ? "Edit the chord in " : "Add a chord to ") + partName + "measure " + juce::String (measure + 1)
                                        : (hasChord ? "Edit the chord in measure " : "Add a chord to measure ") + juce::String (measure + 1));
            button->setToggleState (measure == selectedMeasure && chordIndex == (several ? selectedChordIndex : 0), juce::dontSendNotification);
            button->setVisible (shown);
            button->setBounds (juce::Rectangle<float> (left + (right - left - width) / 2.0f, top, width, 2.0f * staffSpace).toNearestInt());
        }
    }

    // The buttons for the notes selected follow them.
    updateSelectionActions();
}
