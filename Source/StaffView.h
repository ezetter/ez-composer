#pragma once

#include "MeasureContent.h"
#include "MusicGlyphs.h"
#include "Rhythms.h"
#include "ScaleTool.h"
#include "Score.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

/** Draws a score on a single grand staff that extends to the right as measures are added.

    It shows one of the score's parts. Its measures are as wide as any part needs, so the parts'
    staves line up when they're stacked.

    Clicking the staff adds a note of the length chosen, staccato if that's chosen, or on a staff
    with a chord's notes, a note of the chord, whose notes a click takes out again. Clicking a
    note of its own, or a tuplet's, selects it, calling onNoteSelected, and a right click takes it
    out. Dragging a note of its own moves it, with the notes tied to it, or let go on the note
    before or after it of the same pitch, ties them, or unties them. Dragging an arpeggio's or
    Random chord's note moves it to another of the chord's notes. Clicks happen when the mouse is
    let go without moving. Above each measure is a button to add a chord to it, or edit the one it has.

    With rests chosen, clicks add a rest of the length chosen instead, and clicking one takes it out.

    With a dynamic chosen, clicks mark it instead, between the staves, at the beat clicked. With
    a crescendo or decrescendo chosen, dragging along the staves marks one as long as the drag,
    and dragging the end of one stretches it. With the eraser, whatever the mouse passes over
    with its button held down is taken out.
*/
class StaffView final : public juce::Component,
                        private juce::ChangeListener
{
public:
    /** Shows a part, and goes on showing it as other parts are added and taken out around it. */
    StaffView (Score&, int part);

    /** The part's number now, or -1 if it's been taken out of the score. */
    int getPart() const noexcept { return part; }
    int getPartId() const noexcept { return partId; }

    /** Catches up with where the part's moved to, e.g. after one before it has been taken out.
        It happens anyway when the score changes; this is for anything that needs it sooner.
    */
    void followPart();

    /** How long the notes that clicks add are, in beats: 0.0625 for 64th notes, 0.125 for 32nds, 0.25 for 16ths,
        0.5 for eighths, 0.75 for dotted eighths, 1 for quarter notes, 1.5 for dotted quarters,
        2 for half notes, 3 for dotted half notes and 4 for whole notes. Clicks add notes shorter
        than a beat at the nearest step of their length without its dot, e.g. every 16th for 16ths
        and every eighth for dotted eighths; the others go on beats.
    */
    void setNoteLength (double beats);

    /** Whether the notes that clicks add are staccato, whatever their length: played short and
        detached, with a dot on the side of the notehead away from the stem. Notes added from the
        scale are too.
    */
    void setStaccato (bool);

    /** Turns placing tuplets on, with their notes' length in beats (one of
        Score::tupletNoteLengths) and how many notes they have, or off, to go back to single notes.
        While it's on, a click starts a tuplet at the nearest beat, or step of its length if that's
        shorter, as far back as it needs to fit in the measure, with the note clicked first. The
        next clicks over it, while it's on the same staff, are its next notes, at the pitches
        clicked. Until they're placed, they're the first note's pitch, shown faintly, and stay
        that way if the tuplet's left unfinished: a click anywhere else starts another, as does
        choosing anything else. Once all its notes are placed, the next click starts another.
    */
    void setTuplet (std::optional<double> noteBeats, int numNotes = 3);

    /** Turns placing rests on or off. While it's on, clicks add rests of the length set with
        setNoteLength(), on the staff clicked, at the nearest step of their length without its dot,
        in place of whatever's there while they last; clicking a rest of that length already
        written takes it out. Anything chosen to mark goes first.
    */
    void setRests (bool);
    bool isPlacingRests() const noexcept { return placingRests; }

    /** What clicks mark, rather than adding notes, or none to go back to adding notes.

        A dynamic is marked where the staff's clicked; clicking the same dynamic takes it out, and
        a different one is replaced. A hairpin is dragged out from where the mouse goes down to
        where it's let go, or is a beat long if the mouse doesn't move. Dragging a hairpin's end
        stretches it, and clicking a hairpin takes it out.
    */
    void setMarking (std::optional<music::Marking>);

    /** Turns the eraser on or off. While it's on, whatever the mouse passes over with its button
        held down is taken out: notes, a chord's notes, ties, dynamics and hairpins. What's under
        the mouse is red, to show it would go. Nothing's added.
    */
    void setErasing (bool);

    /** Turns tying on or off. While it's on, clicking a note and then the note of the same pitch
        before or after it, on its staff, ties them, or unties them, and a note a click adds is
        tied to the note clicked or added last, if it's the same pitch and the new one starts as
        it ends. The note to tie from to start with can be given, such as the one selected.
    */
    void setTying (bool, std::optional<Note> from = {});
    bool isTying() const noexcept { return tying; }

    /** Shows a note as selected, in blue, if it's in this view's part, or none. */
    void setSelectedNote (std::optional<Note>);

    /** Called when a note's clicked, with the note, to select it, or with none, when the note
        selected is clicked again, or a click adds a note, to select none.
    */
    std::function<void (std::optional<Note>)> onNoteSelected;

    /** Shows notes, rests written in and tuplets of this view's part as selected, in blue, with
        buttons over them to repeat, copy or cut them, or none. Holding Cmd and dragging across
        the staves selects what's in the box it draws, calling onItemsSelected; Cmd-clicking a
        note, rest or tuplet adds it or takes it out. A click anywhere else selects none, and
        does nothing more.
    */
    void setItemSelection (std::vector<WrittenItem>);
    const std::vector<WrittenItem>& getItemSelection() const noexcept { return itemSelection; }
    std::function<void (std::vector<WrittenItem>)> onItemsSelected;

    /** What the buttons over the notes selected do. */
    enum class SelectionAction { repeat, copy, cut, move };
    std::function<void (SelectionAction)> onSelectionAction;

    /** Turns moving what's selected on or off, with the Move button over it. While it's on,
        the buttons are hidden and what's selected stays blue. Dragging anywhere on the staves
        moves it all together: across, by steps of the note length chosen, and up or down, by
        lines and spaces, calling onItemsMoved with how far, in 64ths and lines and spaces up,
        when the mouse is let go; it goes on moving. Over the staves, it shows faintly where a
        click would put it, and a click puts it there, as a paste would go, with its first note
        on the line or space clicked, and calls onMoveEnded; a click anywhere else just calls
        onMoveEnded.
    */
    void setMovingItems (bool);
    bool isMovingItems() const noexcept { return movingItems; }
    std::function<void (int slots, int steps)> onItemsMoved;
    std::function<void()> onMoveEnded;

    /** How far a click at a point would move what's selected, in 64ths and lines and spaces up, if it's somewhere it can go. */
    std::optional<std::pair<int, int>> getItemMoveAt (juce::Point<float>) const;

    /** The notes, rests written in and tuplets with a notehead or rest in an area: a chord's
        notes are left out. Selecting them as well as these would add them, unless they're
        there already; with toggle, those would be taken out.
    */
    std::vector<WrittenItem> getItemsIn (juce::Rectangle<float>) const;

    /** Turns pasting on, with what's to be pasted, or off. While it's on, the passage shows
        faintly where a click would paste it, its first note at the nearest step of the note
        length chosen, or where a note starts, and a click calls onPasteClicked with that
        point. Each note stays on its own staff and pitch.
    */
    void setPasting (std::optional<Passage>);
    bool isPasting() const noexcept { return pastePassage.has_value(); }
    std::function<void (int measure, double beat)> onPasteClicked;

    /** Where a click to paste at a point would paste: the measure and beat. */
    std::optional<std::pair<int, double>> getPastePointAt (juce::Point<float>) const;

    /** Measures selected, from one to another, in some parts, from one to another, by their numbers */
    struct MeasureSelection
    {
        std::pair<int, int> measures, parts;

        bool contains (int partNumber, int measure) const noexcept
        {
            return partNumber >= parts.first && partNumber <= parts.second && measure >= measures.first && measure <= measures.second;
        }

        bool operator== (const MeasureSelection&) const = default;
    };

    /** Turns selecting measures on or off. While it's on, dragging over the staves selects the
        whole measures it goes over, in the parts it goes over, and a click selects the measure
        clicked, in its part, calling onMeasuresSelected as it goes, and once more when the mouse
        is let go; a click past the measures selects none. The drag can go on from this view's
        staves to another's, as findViewAt finds them. Nothing's added or taken out.
    */
    void setSelecting (bool);
    std::function<void (std::optional<MeasureSelection>, bool finished)> onMeasuresSelected;

    /** The view whose staves are at a point on the screen, or the nearest, e.g. another part's,
        or another line of a page, for a drag that starts here to go on to. Without it, a drag stays in this view.
    */
    std::function<StaffView* (juce::Point<int> screenPosition)> findViewAt;

    /** Shows measures as selected, in the parts they're selected in, or none. A view shows them
        if its part's among them.
    */
    void setMeasureSelection (std::optional<MeasureSelection>);

    /** Turns moving the selected measures on or off. While it's on, dragging them calls
        onMoveTargetChanged with the barline nearest the mouse that they'd go to, or none, where
        they'd stay where they are, and onMeasuresMoved with it when the mouse is let go. A drag
        anywhere else selects, as before.
    */
    void setMovingMeasures (bool);
    std::function<void (std::optional<int> barline)> onMoveTargetChanged;
    std::function<void (int barline)> onMeasuresMoved;

    /** Called while selected measures with none after them are dragged on past the end, with 1 to
        put an empty measure in before them, pushing them on, or -1, as they come back, to take out
        the one before them, which the drag put in. They're expected to stay selected where they go.
    */
    std::function<void (int change)> onSelectionPushed;

    /** Called when the selected measures are taken hold of to move them, and when they're let go,
        so everything the drag does can count as one change.
    */
    std::function<void()> onSelectionDragStarted, onSelectionDragFinished;

    /** Shows where the selected measures would go, as a line at a barline, counting from 0 before
        the first measure, or nothing, if this view's part is one of theirs.
    */
    void setMoveTarget (std::optional<int> barline);

    /** The barline nearest a point across the view, of those it shows: 0 before the first
        measure, up to the number of measures, after the last.
    */
    int getBarlineAt (float x) const;

    /** The barline the selected measures would go to if they were let go at a point across the
        view, or nothing if they'd stay where they are.
    */
    std::optional<int> getMoveTargetAt (float x) const;

    /** The measure at a point across the view, or past either end of what it shows, the nearest */
    int findNearestMeasure (float x) const;

    /** Pushes the selected measures on, or back, to follow the mouse past the end of the score,
        the mouse being at a point across a view, this or another that shows the measures.
    */
    void pushSelection (const StaffView& mouseView, float x);

    /** Lets go of the selected measures, if they're being dragged. */
    void finishDraggingSelection();

    /** The note of its own whose head is at a point, as it's written, for editing: its pitch,
        sharp or flat and all, and how long it is. A chord's notes aren't edited this way.
    */
    std::optional<Note> findEditableNoteAt (juce::Point<float>) const;

    /** One of the notes an arpeggio or Random chord writes on its staff, which the Edit tool moves
        to another of the chord's notes, and which of them it is, counting from the first.
    */
    struct ChordNote
    {
        Note note;
        int index = 0;

        bool operator== (const ChordNote&) const = default;
    };

    /** The arpeggio's or Random chord's note whose head is at a point, as it's written, if any. */
    std::optional<ChordNote> findMovableChordNoteAt (juce::Point<float>) const;

    /** The chord's note a chord's note being moved would go to if it were let go at a point: the
        one, in any octave, nearest on its staff to the line or space there, at the same time.
        Nothing if that's the note it already is.
    */
    std::optional<music::Tone> getChordNoteTarget (const ChordNote&, juce::Point<float>) const;

    /** Where a note being moved would go if it were let go at a point: on the line or space
        there, at the nearest step of its length without its dot, or where a note starts, as long
        as the measure's chord doesn't have the staff. It keeps its length, and its sharp or flat
        if it stays on its line or space; on another, it takes the key signature's.
    */
    std::optional<Note> getMoveTarget (const Note&, juce::Point<float>) const;

    /** A note of its own and the notes tied to it, either way, in order: the notes that move
        together when it's dragged. Each is as long as it's shown.
    */
    std::vector<Note> getTiedNotes (const Note&) const;

    /** What dragging a note to a point would make of it and the notes tied to it: each moved as
        far, the same if they still fit in their measures, or else written again from where the
        first lands as one note as long as all of them, tied over the barlines, as far as the
        score goes. They all take the pitch the dragged note lands on. Empty if they can't go
        there: before the start, or into a measure whose chord has the staff.
    */
    std::vector<Note> planMove (const Note& dragged, juce::Point<float>) const;

    /** The tuplet's note whose head is at a point, as it's written, if any: its onset, pitch,
        and the tuplet's note length and staccato.
    */
    std::optional<Note> findTupletNoteAt (juce::Point<float>) const;

    /** The note a note dragged to a point would be tied to, or untied from: the one of the same
        pitch on its staff there, if it starts just as the dragged one ends, or ends as it starts.
    */
    std::optional<Note> getTieTarget (const Note& from, juce::Point<float>) const;

    /** What a right click does: takes out the note under a point, a tuplet with its notes, a
        rest written in, or one of a chord's notes.
    */
    void deleteAt (juce::Point<float>);

    /** What clicking a note already written does: selects it, or while tying, ties it to the
        note clicked or added before it, and selects it.
    */
    void clickWrittenNote (const Note&);

    /** While tying, ties the note clicked or added last to this one, if they're the same pitch
        and one follows the other, or with toggle, unties them if they're tied, and goes on from
        this one.
    */
    void tieFromLast (const Note&, bool toggle);

    /** Whether clicks add notes of the length chosen, rather than rests, tuplets, marks or anything else */
    bool isAddingNotes() const noexcept;

    /** Called when an eraser stroke starts and finishes, so everything it takes out can be undone together. */
    std::function<void()> onEraseStarted, onEraseFinished;

    /** Turns on adding notes from the key's scale, or with none, turns it off. While it's on, a
        faint note shows where each would go, and the next click on a staff adds them there, as
        the settings say, and then calls onScalePlaced.
    */
    void setScalePlacement (std::optional<ScaleSettings>);
    std::function<void()> onScalePlaced;

    /** A saved rhythm, to be written so many times over */
    struct RhythmPlacement
    {
        SavedRhythm rhythm;
        int times = 1;
    };

    /** Turns on writing a saved rhythm, or with none, turns it off. While it's on, faint notes
        show where it would go, and the next click on a staff writes it there, from the beat
        clicked, at the line or space clicked, and then calls onRhythmPlaced.
    */
    void setRhythmPlacement (std::optional<RhythmPlacement>);
    std::function<void()> onRhythmPlaced;

    /** Where a rest goes, or is: its staff, measure and beat, and how long it is, in beats. */
    struct RestSpot
    {
        Staff staff;
        int measure;
        double beat;
        double length = 1.0;
        int voice = 0;
        std::optional<music::Pitch> height;     // how high it was put, for which voice it goes in

        bool operator== (const RestSpot& other) const
        {
            return staff == other.staff && measure == other.measure && juce::exactlyEqual (beat, other.beat) && juce::exactlyEqual (length, other.length)
                && voice == other.voice;
        }
    };

    /** Where a click at this point would add a rest of the length chosen, or take out the one
        written there: on the staff there, at the nearest step of its length, or where a rest's
        written near enough.
    */
    std::optional<RestSpot> getRestAt (juce::Point<float>) const;

    /** What the eraser would take out at a point. */
    /** Where an articulation goes: on the notes starting at a beat of a measure, on a staff, in a voice */
    struct ArticulationPoint
    {
        Staff staff;
        int measure;
        double beat;
        int voice;

        bool operator== (const ArticulationPoint&) const = default;
    };

    struct Erasable
    {
        std::optional<Note> note;                       // a note whose head is there
        std::optional<music::Tone> tone;                // and the note as written, for a chord's
        std::optional<Note> tie;                        // the note a tie there is from
        std::optional<std::pair<int, double>> dynamic;  // the measure and beat of a dynamic there
        std::optional<HairpinMark> hairpin;
        std::optional<SlurMark> slur;
        std::optional<PedalSpan> pedal;
        std::optional<std::pair<int, music::Repeat>> repeat;    // the measure of a repeat sign there, and which it is
        std::optional<int> ending;                              // a measure of an ending whose bracket's there
        std::optional<RestSpot> rest;                           // a rest written in, there
        std::optional<std::pair<int, music::Tempo>> tempo;      // the measure of a rit. or a tempo there, and which it is
        std::optional<std::tuple<Staff, int, double>> fermata;  // the staff, measure and beat of a fermata there
        std::optional<int> timeSignature;                       // a measure whose change of time signature is there
        std::optional<std::pair<ArticulationPoint, music::Articulation>> articulation;  // a tenuto, staccato dot or accent there, and whose it is
        std::optional<std::pair<int, double>> roll;             // the measure and beat of a rolled chord's line there

        bool isEmpty() const { return ! note.has_value() && ! tie.has_value() && ! dynamic.has_value() && ! hairpin.has_value() && ! slur.has_value() && ! pedal.has_value()
                                      && ! repeat.has_value() && ! ending.has_value() && ! rest.has_value() && ! tempo.has_value() && ! fermata.has_value()
                                      && ! timeSignature.has_value() && ! articulation.has_value() && ! roll.has_value(); }
        bool operator== (const Erasable& other) const
        {
            return note == other.note && tie == other.tie && dynamic == other.dynamic && hairpin == other.hairpin && slur == other.slur && pedal == other.pedal
                && repeat == other.repeat && ending == other.ending && rest == other.rest && tempo == other.tempo && fermata == other.fermata
                && timeSignature == other.timeSignature && articulation == other.articulation && roll == other.roll;
        }
    };

    Erasable findErasableAt (juce::Point<float>) const;

    /** Some of the score's measures, shown as one line of a page of it: a run of them, from the
        first, stretched to fill a width as far as their room allows if they're a full line, and
        with the time signature only on the first line.
    */
    struct Line
    {
        int firstMeasure = 0;
        int numMeasures = 4;
        bool full = true;               // as many measures as a line has, rather than the last few
        int width = 0;                  // the width to fill, if it's more than they need
        bool timeSignature = true;

        bool operator== (const Line&) const = default;
    };

    /** Shows just one line of measures, or with none, the whole score, as it does to start with.
        The measures before and after the line are laid out out of view, either side of it, so
        ties from the line before and to the next go off its edges.
    */
    void setLine (std::optional<Line>);
    const std::optional<Line>& getLine() const noexcept { return pageLine; }

    /** The measures it shows: all of them, or its line's */
    juce::Range<int> getShownMeasures() const;

    /** Shows or hides each measure's Add Chord or Edit Chord button, and the chords' Roman
        numerals under the staves. Hidden, the chords' names still show over the measures, and
        the music takes less room above and below the staves.
    */
    void setChordControlsShown (bool);

    /** Marks the view as showing the active part, whose instrument the keyboard plays. */
    void setActive (bool);

    /** The name written at the top left, such as the part's number and instrument. */
    void setTitle (const juce::String&);

    /** Called when a click adds a note, a rest or one of a tuplet's notes, with where what it
        added ends, in beats from the start of the score: where the next would start.
    */
    std::function<void (double scoreBeats)> onPlaced;

    /** Called when the view is clicked, to make its part the active one. */
    std::function<void()> onClicked;
    ~StaffView() override;

    /** The size needed to show the whole score. If the view is taller, the staff is centred. */
    int getContentWidth() const;
    int getContentHeight() const;

    /** Outlines a measure as selected, e.g. while its chord is being edited, or none, and shows
        the button for the chord being edited, of a measure's two halves, as on.
    */
    void setSelectedMeasure (std::optional<int>, int chordIndex = 0);

    /** Called when a measure's Add Chord or Edit Chord button is clicked: its only one, 0, or
        for a measure with two chords, the first half's, 0, or the second's, 1.
    */
    std::function<void (int measure, int chordIndex)> onChordButtonClicked;

    /** The note that clicking at this point would add, if any. */
    std::optional<Note> getNoteAt (juce::Point<float>) const;

    /** Where clicking at this point would mark a dynamic, as a measure and beat, if anywhere:
        the nearest beat, or the nearest half beat if a note starts there.
    */
    std::optional<std::pair<int, double>> getDynamicPointAt (juce::Point<float>) const;

    /** Where a hairpin dragged to this x would end, in beats from the start of the score: the
        nearest beat or barline, or the nearest half beat if a note starts there.
    */
    double getHairpinEndAt (float x) const;

    /** The hairpin drawn at this point, if any, and whether the point's on its end, for stretching it. */
    std::optional<std::pair<HairpinMark, bool>> findHairpinAt (juce::Point<float>) const;

    /** The measure at this point, if any. */
    std::optional<int> getMeasureAt (juce::Point<float>) const;

    /** The span of the view from the top of the treble staff to the bottom of the bass staff. */
    juce::Range<int> getStavesRange() const;

    /** The area a measure takes up, the full height of the view. */
    juce::Rectangle<int> getMeasureArea (int measure) const;

    /** Where the final barline is, across the view. */
    int getFinalBarlineX() const;

    /** Where a point in the score, in beats from its start, is across the view: where notes on
        its beat go, or part of the way on to the next beat.
    */
    float getBeatX (double scoreBeats) const { return getScoreBeatsX (scoreBeats); }

    /** The beat nearest to a point across the view, counted from the start of the score. */
    int getBeatAt (float x) const;

    /** Highlights the beat that's playing, given in beats from the start of the score. */
    void setPlaybackPosition (std::optional<double> beats);

    /** Shows where the next step recorded goes, in beats from the start of the score, as a thin
        red line down through the highlighted beat, at the point the step's notes or rests start;
        or with none, hides it.
    */
    void setStepMarker (std::optional<double> beats);
    const std::optional<double>& getStepMarker() const noexcept { return stepMarker; }

    /** The area of the beat that's highlighted as playing, or an empty rectangle if none is. */
    juce::Rectangle<int> getPlaybackArea() const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    inline static const juce::Colour paperColour { 0xffffffff };

    /** How a measure's spaced, the same in every part, so their beats line up: room from its
        barline to its first beat, how wide each beat is, and how wide it is, in pixels, before a
        line stretches it.
    */
    struct MeasureSpacing
    {
        float padding = 0.0f, beatWidth = 0.0f, width = 0.0f;
    };

    static MeasureSpacing getMeasureSpacing (const Score&, int measure);

    /** How much of a line's width isn't its measures': the clefs and key signature, the time
        signature on the first line, and room after the last barline, in pixels.
    */
    static float getLineMargins (const Score&, bool timeSignature);

    /** The room a change of time signature takes at the start of a measure, or 0 */
    static float getTimeSignatureRoom (const Score&, int measure);

private:
    struct MeasureLayout
    {
        float x = 0.0f;
        float width = 0.0f;
        float padding = 0.0f;           // from the barline to the centre of the first beat
        float beatWidth = 0.0f;
        MeasureContent content;
    };

    struct NoteLayout;

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateLayout();
    void layOutLine();

    /** On a line, a span across the view cut short at its edges, for what goes on from the line
        before or into the next.
    */
    juce::Range<float> clipToLine (juce::Range<float>) const;
    void updateChordButtons();

    float getStaffTop (Staff) const;
    float getY (Staff, int staffPosition) const;
    float getOnsetX (int measure, double onset) const;
    float getEventX (int measure, const StaffEvent&) const;
    int findMeasure (float x) const;

    /** The 64th note of a measure nearest to x, if notes start there, or else the nearest step of
        a grid, in 64ths: 16 for beats, 8 for eighths and so on.
    */
    int getSlotAt (int measure, float x, int grid, const std::function<bool (double beat)>& hasNotesAt) const;

    /** Whether the point's in reach of the staves, where clicks add notes or mark dynamics. */
    bool isInClickRange (juce::Point<float>) const;
    juce::Rectangle<int> getBeatArea (int measure, double beat) const;
    juce::Rectangle<float> getMeasureBox (int measure) const;
    float getSymbolBaseline() const;
    float getSymbolOffset() const;          // these offsets are in staff spaces, from the outer staff lines
    float getChordButtonOffset() const;
    float getNumeralOffset() const;
    float getMarginAbove() const;
    float getMarginBelow() const;
    float getNumeralBaseline() const;

    void drawHeader (juce::Graphics&) const;
    void drawMeasure (juce::Graphics&, int measure) const;
    void drawStaff (juce::Graphics&, int measure, Staff) const;

    /** One of a staff's voices in a measure: the first, or the second, where it has one. */
    void drawVoice (juce::Graphics&, int measure, Staff, const StaffContent&) const;

    /** How many lines and spaces up a voice's rest goes, sharing the staff, or down, for the
        second: past the other voice's notes while it lasts.
    */
    int getRestOffset (int measure, Staff, const StaffContent&, const StaffEvent& rest) const;
    int getRestOffset (const MeasureContent&, Staff, const StaffContent&, const StaffEvent& rest) const;

    /** Where a rest written in is drawn, up and down, if it's shown */
    std::optional<float> getWrittenRestY (const RestSpot&) const;

    /** Which of a staff's notes, given in order, share a beam. In a run of eighths and shorter
        notes, each starting as the one before ends, every four eighths in a row share a beam; the
        rest of the run is beamed a beat at a time, 16ths, 32nds and 64ths with the eighths in their beat.
        A note on its own in a group keeps its flag.
    */
    static std::vector<std::vector<size_t>> groupBeams (const std::vector<const StaffEvent*>& notes);
    void drawNote (juce::Graphics&, Staff, const NoteLayout&, bool rolled, std::optional<int> highlightedPosition,
                   juce::Colour highlightColour, std::optional<int> highlightedAlter = {}) const;
    void drawNote (juce::Graphics&, Staff, const NoteLayout&, bool rolled, const std::vector<bool>& highlightedHeads, juce::Colour highlightColour) const;
    void drawStem (juce::Graphics&, Staff, const NoteLayout&) const;
    void drawBeams (juce::Graphics&, Staff, std::vector<NoteLayout*>&) const;
    void drawLedgerLines (juce::Graphics&, Staff, const std::vector<int>& staffPositions,
                          const std::vector<float>& noteheadLefts, float noteheadWidth) const;
    void drawRollSign (juce::Graphics&, float right, float top, float bottom) const;
    void drawLabels (juce::Graphics&, int measure) const;
    void drawChordLabels (juce::Graphics&, int measure, const MeasureContent::ChordPlayed&) const;
    void drawHoverNote (juce::Graphics&) const;

    /** A faint notehead, for a note that a click or a drag would put there. */
    void drawGhostNote (juce::Graphics&, const Note&) const;

    /** A rest, in the current colour, centred across on a point, with its dot if it's dotted. */
    void drawRest (juce::Graphics&, Staff, float centreX, Duration, int offset = 0) const;

    /** Where a click would put a rest, faintly, unless the click would take out one there. */
    void drawHoverRest (juce::Graphics&) const;
    void setHoverRest (std::optional<RestSpot>);

    /** The rest written on a staff near a point across a measure, if there is one: where it starts, as it's shown. */
    std::optional<RestSpot> findWrittenRestAt (Staff, int measure, float x, std::optional<float> y = {}) const;

    /** What a click with rests chosen does: adds one, or takes out the same one if it's there. */
    void clickRest (const RestSpot&);

    /** A staccato dot, in the current colour, centred across on a point, on a line or space. */
    void drawStaccatoDot (juce::Graphics&, Staff, float centreX, int staffPosition) const;

    /** A note being moved, where it would go. */
    void drawMoveHint (juce::Graphics&) const;
    void setEditHover (std::optional<Note>);
    void setChordNoteHover (std::optional<ChordNote>);

    /** The note of a measure's chord that a note it writes is: the same note, or for one in another
        octave, such as one moved there or an arpeggio's octave at the top, the chord's note of the
        same name.
    */
    int getChordToneOf (int measure, double beat, int midiNote) const;

    /** Moves one of a chord's notes to another of its notes, leaving the others where they are. */
    void moveChordNote (const ChordNote&, int midiNote);

    /** Moves notes tied together, taking them out where they were, and adding them, tied, where they're going. */
    void moveNotes (const std::vector<Note>& from, const std::vector<Note>& to);
    void drawDynamics (juce::Graphics&, int measure) const;
    void drawHoverDynamic (juce::Graphics&) const;
    float getDynamicBaseline() const;
    float getMarkingCentreY() const;        // halfway between the staves, where dynamics and hairpins go

    /** Whether a note starts at this point of a measure, on either staff, as written. */
    bool hasNoteStartingAt (int measure, double beat) const;

    /** Where a hairpin from a point to an end, in beats from the start of the score, is drawn
        from and to: from its first note, or just after a dynamic there, to just before the note
        it leads to, or a dynamic there.
    */
    juce::Range<float> getHairpinSpan (int measure, double beat, double end) const;
    void drawHairpins (juce::Graphics&) const;

    //==============================================================================
    /** Whether the slur's chosen, for dragging out slurs */
    bool isSlurChosen() const;

    /** Where a slur's drawn: its ends, how far the curve's pulled out from the line between them, and which way */
    struct SlurShape
    {
        juce::Point<float> start, end;
        float bow = 0.0f;
        bool above = true;
    };

    /** A slur's notes, as laid out: each measure and event, on its staff and in its voice, from its first note to its last */
    std::vector<std::pair<int, const StaffEvent*>> getSlurNotes (const SlurMark&) const;

    /** Where a slur's drawn: over its notes, or under them where all their stems go up, or for one
        of two voices, the first's over and the second's under, from just past its first note to
        its last, bowed out enough to clear the notes, and their stems, between.
    */
    std::optional<SlurShape> getSlurShape (const SlurMark&) const;

    /** A slur's curve, thickest in the middle and fine at its ends, to fill */
    juce::Path getSlurPath (const SlurShape&) const;

    /** Whether a point's on a slur's curve */
    bool isOnSlur (const SlurShape&, juce::Point<float>) const;

    void drawSlurs (juce::Graphics&) const;

    /** The note a slur dragged from a point starts on, as a slur with no length: the note nearest
        across, on the staff under it, in either voice, the nearer up or down where both have one
        there, if it's within reach across. Or, given where a slur's dragged from, the note it ends
        on: the nearest across on its staff, in its voice.
    */
    std::optional<SlurMark> findSlurNoteAt (juce::Point<float>, std::optional<SlurMark> from = {}) const;

    /** The slur drawn at a point, if any */
    std::optional<SlurMark> findSlurAt (juce::Point<float>) const;

    /** A slur being dragged out: from the note it starts on to the one it's got to */
    struct SlurDrag
    {
        SlurMark from, to;

        /** The slur it marks, either way round, or nothing while it's on one note */
        std::optional<SlurMark> getSlur (const Score&) const;
    };
    void drawHairpin (juce::Graphics&, music::Hairpin, juce::Range<float> span) const;

    double toScoreBeats (int measure, double beat) const;               // in beats from the start of the score
    std::pair<int, double> fromScoreBeats (double beats) const;
    void drawTies (juce::Graphics&, int firstMeasure, int lastMeasure) const;
    void drawTieDrag (juce::Graphics&) const;
    void drawTie (juce::Graphics&, juce::Point<float> start, juce::Point<float> end, bool upwards) const;

    /** A tie as it's drawn: the note it's from, and where its curve starts and ends. */
    struct TieShape
    {
        Note from;
        juce::Point<float> start, end;
        bool upwards;
        bool byHand = true;     // a tie between notes clicked in, rather than a chord's in its rhythm
    };

    /** The point the next note written on a staff after one starts, as the measure shows it, if there is one */
    std::optional<std::pair<int, double>> getFollowingWrittenBeat (int measure, Staff, double onset) const;

    std::vector<TieShape> getTieShapes (int firstMeasure, int lastMeasure) const;

    /** The point on a tie's curve a fraction of the way along it. */
    juce::Point<float> getPointOnTie (const TieShape&, float proportion) const;
    float getTieHeight (juce::Point<float> start, juce::Point<float> end, bool upwards) const;

    /** Takes out whatever the eraser's over at a point, or along the way from one point to another. */
    void eraseAt (juce::Point<float>);
    void eraseAlong (juce::Point<float> from, juce::Point<float> to);
    void setHoverErasable (Erasable);

    /** Where a note's head is, and which way a tie from it curves: away from its stem, or for a
        chord, up from its upper notes and down from its lower ones.
    */
    struct TiePoint { juce::Point<float> centre; float halfWidth; bool upwards; };
    std::optional<TiePoint> getTiePoint (int measure, Staff, double beat, music::Pitch, int voice = 0) const;

    /** What one of a staff's voices has in a measure, if it has anything there */
    const StaffContent* getVoiceContent (int measure, Staff, int voice) const;

    /** A staff's voices in a measure, the first first */
    std::vector<const StaffContent*> getVoicesAt (int measure, Staff) const;

    /** Which voice a note goes in: the one it's written in, if it's there, on its line or space,
        or else where a new note goes, from what's there already
    */
    int getVoiceFor (const Note&) const;

    /** The voice a saved rhythm or scale starting at a point goes in: the first, replacing
        what's there, unless only the second has something starting there
    */
    int getVoiceStartingAt (Staff, int measure, double beat) const;

    /** A note or chord laid out where it's drawn, its stems the way its voice has them */
    NoteLayout layOutEvent (const StaffEvent&, Staff, int measure, const StaffContent&) const;

    /** Tells onPlaced where the notes starting at a point of a staff end, as they're shown. */
    void notifyPlaced (Staff, int measure, double beat, int voice = 0);

    /** What a click without dragging does: adds or takes out a note. */
    void clickNote (const Note&);

    /** Whether clicks place tuplets, rather than doing what they'd do otherwise */
    bool isPlacingTuplets() const noexcept;

    /** The tuplet being placed, with the next of its notes to place, while it's still in the score as it was left */
    struct TupletProgress
    {
        Staff staff;
        int measure;
        double beat;
        int placed = 1;     // how many of its notes have been clicked
        int voice = 0;
    };

    std::optional<Tuplet> getTupletInProgress() const;

    /** Whether a point across the view is over the tuplet being placed: from halfway back to
        where a note before its first would be, to halfway on from its last.
    */
    bool isOverTuplet (const Tuplet&, float x) const;

    /** The tuplet's note a click at this point would place: the next of the one being placed,
        over it, or else the first of a new one.
    */
    std::optional<Note> getTupletNoteAt (juce::Point<float>) const;

    /** Places a tuplet's note, as getTupletNoteAt() gave it. */
    void placeTupletNote (const Note&);

    /** Stops placing the tuplet being placed, leaving its notes as they are. */
    void endTuplet();

    /** When the tuplet note written on a line or space nearest to x starts, if there's one near enough. */
    std::optional<double> findTupletNoteOnset (const Note& spot, float x) const;

    /** A tuplet's number, beside its beam, or with a bracket over or under its notes, on their stems' side */
    void drawTupletMark (juce::Graphics&, Staff, const std::vector<NoteLayout*>&) const;

    /** The notes adding from the scale at a note would add: one after another from it, each as
        long as asked, or as fits in its measure, and on into the measures after. In order, they go
        up or down the scale from the note; at random, they're picked from the scale, on and around
        the staff, repeats and all, with the generator given, or put on the middle line without one, to show where
        they'd go.
    */
    std::vector<Note> planScale (const Note& start, juce::Random*) const;

    /** The saved rhythm being placed, planned from a note, in its voice */
    RhythmPlan planRhythmInVoice (const Note& start) const;

    /** Adds notes from the scale from a note, in place of any starting where they go, adding
        measures if they run past the end. Measures where a chord has the staff are left alone.
    */
    void placeScale (const Note& start);
    void drawScaleHint (juce::Graphics&) const;

    /** Whether the next click adds notes from the scale or a rhythm, instead of what it does otherwise */
    bool isPlacingNotes() const noexcept { return scalePlacement.has_value() || rhythmPlacement.has_value(); }

    /** Writes the rhythm being placed from a note, in place of what's on its staves there, as
        planRhythm() plans it, adding measures if it runs past the end.
    */
    void placeRhythm (const Note& start);
    void drawRhythmHint (juce::Graphics&) const;

    /** A faint tie, from one note to another of its pitch, as where a drag would tie them */
    void drawFaintTie (juce::Graphics&, const Note& from, const Note& to) const;

    /** The note a click at this point would add or take out. In a measure with a Random chord,
        each of whose notes goes on its own, it's the very note under the point, if there is one.
        One that would start while a note before it on its staff is still sounding goes where that
        note ends instead, or at the start of the next measure, or nowhere, after the last.
    */
    std::optional<Note> getNoteToClickAt (juce::Point<float>) const;

    /** Where a note before a point in a measure, on a staff, ends, in beats, if it's still
        sounding at that point: the measure's end, if it lasts till then.
    */
    std::optional<double> getHeldNoteEnd (Staff, int measure, double beat, int voice = 0) const;

    /** Whether a measure has a Random chord with notes. */
    bool hasRandomChord (int measure, double beat) const;

    /** How far up a staff a point is, in lines and spaces from its bottom line. */
    float getLinesAndSpacesUp (Staff, float y) const;

    /** The note a semitone above or below a note of its own, at its time, when a point's a little
        above or below its notehead, but not on it: as long as the length chosen.
    */
    std::optional<Note> getSemitoneNeighbourAt (juce::Point<float>) const;

    /** The same, with the pitch of the note it's a semitone from. */
    std::optional<std::pair<Note, music::Pitch>> findSemitoneNeighbourAt (juce::Point<float>) const;

    /** When the note written on a line or space nearest to x starts, if there's one near enough. */
    std::optional<double> findWrittenNoteOnset (const Note& spot, float x) const;

    /** Takes one note out of a measure's Random chord, by writing out the rest of what the
        measure shows as notes of their own, on both staves, in place of the chord.
    */
    void writeOutRandomChordWithout (int measure, Staff, double beat, int midi);

    /** What a click does with a dynamic chosen: marks it, or takes it out if it's there already. */
    void clickDynamic (std::pair<int, double> point);
    void setHoverMarkPoint (std::optional<std::pair<int, double>>);

    std::optional<music::Dynamic> getChosenDynamic() const;
    std::optional<music::Hairpin> getChosenHairpin() const;
    bool isPedalChosen() const;
    std::optional<music::Repeat> getChosenRepeat() const;

    /** The measure a click at this point would mark a repeat sign at the start or end of, if any. */
    std::optional<int> getRepeatMeasureAt (juce::Point<float>) const;

    /** The time signature chosen to mark, as its number of beats, if one is */
    std::optional<int> getChosenTimeSignature() const;

    /** Draws a measure's change of time signature, or the one chosen, after its barline */
    void drawTimeSignatureChange (juce::Graphics&, int measure, int beats) const;

    /** Where a measure's change of time signature is drawn, across the staves */
    juce::Rectangle<float> getTimeSignatureChangeBounds (int measure) const;

    /** Draws a repeat sign, in the current colour: at the start of a measure, a thick line, a thin
        one and two dots on each staff, or at its end, the dots, a thin line and a thick one.
    */
    void drawRepeatSign (juce::Graphics&, int measure, music::Repeat) const;

    /** Where a measure's repeat sign is across the view, for finding it under the eraser. */
    juce::Range<float> getRepeatSignSpan (int measure, music::Repeat) const;

    /** The endings' brackets, over the treble staff: a line with a hook down at the start, and
        at the end of a first ending, numbered 1. and 2.
    */
    void drawEndings (juce::Graphics&) const;
    void drawEndingBracket (juce::Graphics&, int firstMeasure, int lastMeasure, int ending) const;

    /** Where the endings' brackets' lines are, in staff spaces above the treble staff. */
    float getEndingOffset() const;

    std::optional<music::Tempo> getChosenTempo() const;

    /** The rit. and a tempo marks, between the staves as the dynamics are, starting at their
        beats, and the one a click would mark, faintly.
    */
    void drawTempoMarks (juce::Graphics&) const;

    /** A fermata's place: over what starts at a beat of a measure on a staff */
    struct FermataPoint
    {
        Staff staff;
        int measure;
        double beat;

        bool operator== (const FermataPoint&) const = default;
    };

    bool isFermataChosen() const;

    /** The fermatas, over the treble staff's notes and under the bass staff's, clear of them. */
    void drawFermatas (juce::Graphics&) const;

    /** Where a fermata's drawn, or would be, over or under what starts at a beat. */
    juce::Rectangle<float> getFermataBounds (const FermataPoint&) const;

    /** How far, in staff spaces, what starts at a fermata's beat reaches past its staff's outer
        line, the fermata's way: its notes, the stems going that way, and the marks on them.
    */
    float getFermataReach (const FermataPoint&) const;

    /** The fermata drawn at a point, if there is one. */
    std::optional<FermataPoint> findFermataAt (juce::Point<float>) const;

    /** Where a click with the fermata chosen would mark it, or take it out: over the one there,
        or the note, chord or rest nearest the point across the measure, on the staff nearer it.
    */
    std::optional<FermataPoint> getFermataPointAt (juce::Point<float>) const;
    std::optional<FermataPoint> hoverFermata, pressedFermata;

    std::optional<music::Articulation> getChosenArticulation() const;

    /** Where a click with an articulation chosen would mark it, or take it out: on the notes whose
        mark of it is at the point, or the notes nearest the point across the measure, on the staff
        nearer it, written, a chord's or a tuplet's.
    */
    std::optional<ArticulationPoint> getArticulationPointAt (juce::Point<float>) const;

    /** The articulation drawn at a point, if there is one, and whose it is. */
    std::optional<std::pair<ArticulationPoint, music::Articulation>> findArticulationAt (juce::Point<float>) const;

    /** A note's tenuto and accent, past its staccato dot, and the articulation a click would add,
        faintly, or take out, in red.
    */
    void drawArticulations (juce::Graphics&, Staff, int measure, int voice, const NoteLayout&, const StaffEvent&) const;

    std::optional<ArticulationPoint> hoverArticulation, pressedArticulation;

    bool isRollChosen() const;

    /** The line or space under a point, on the staff nearer it, as music::Pitch::step has it */
    int getStepAt (float y) const;

    /** The beat a click with the rolled chord chosen would mark one at: where the notes start
        nearest the point across the measure under it, on either staff.
    */
    std::optional<std::pair<int, double>> getRollPointAt (juce::Point<float>) const;

    /** Where a rolled chord's wavy line goes, before the notes it covers at a beat, on both staves:
        its right edge, top and bottom, or nothing if it covers no notes.
    */
    struct RollShape { float right, top, bottom; };
    std::optional<RollShape> getRollShape (int measure, double beat, const RollRange&) const;

    /** The rolled chord whose line is at a point, if there is one */
    std::optional<std::pair<int, double>> findRollAt (juce::Point<float>) const;

    /** A measure's rolled chords, and the one a click or drag would mark there, faintly. */
    void drawRolls (juce::Graphics&, int measure) const;

    /** A rolled chord being marked: where, and the lines and spaces dragged from and to */
    struct RollDrag
    {
        int measure;
        double beat;
        int fromStep, toStep;
    };

    std::optional<std::pair<int, double>> hoverRoll;
    std::optional<RollDrag> rollDrag;

    /** Where each articulation was drawn last, to find under the pointer */
    mutable std::vector<std::tuple<ArticulationPoint, music::Articulation, juce::Rectangle<float>>> drawnArticulations;

    /** Where a tempo mark's words are, or would be, at a beat of a measure. */
    juce::Rectangle<float> getTempoMarkBounds (int measure, double beat, music::Tempo) const;

    /** The tempo mark whose words are at a point, if there is one, of one kind or either. */
    std::optional<std::pair<int, music::Tempo>> findTempoMarkAt (juce::Point<float>, std::optional<music::Tempo> = {}) const;

    /** Where a click with a tempo mark chosen would mark it, as a measure and beat: at the beat,
        or 64th where a note starts, nearest the click, over the staves or on them, or where the
        one marked is, over its words, so the click takes it out.
    */
    std::optional<std::pair<int, double>> getTempoPointAt (juce::Point<float>) const;

    /** What a click does with a tempo mark chosen: marks it, moving the measure's one there, or
        takes it out if it's there already.
    */
    void clickTempo (std::pair<int, double> point);

    /** Where an ending's bracket is drawn across the view. */
    juce::Range<float> getEndingBracketSpan (int firstMeasure, int lastMeasure) const;

    /** Where clicking at this point would put a pedal mark, as a measure and beat: on or under
        the lower staff, at the nearest beat, or 64th note where a note starts.
    */
    std::optional<std::pair<int, double>> getPedalPointAt (juce::Point<float>) const;

    /** What a click with the pedal chosen does: on where one comes up, takes that out, so the
        pedal stays down to where the next one comes up, or to the end; otherwise puts it down,
        or lifts the one that's down, or between where one goes down and comes up, lifts it and
        puts it straight down again.
    */
    void clickPedal (std::pair<int, double> point);

    /** The pedal mark that comes up at a point, if one does. */
    std::optional<size_t> findPedalUp (const std::vector<PedalSpan>&, std::pair<int, double> point) const;

    float getPedalLineY() const;                // the line under the lower staff, below the numerals
    float getScoreBeatsX (double beats) const;  // across the view, for a point in beats from the start of the score
    /** Where one of a part's pedal marks is drawn, across the view. Where it's lifted and put
        straight down again, the two ticks are a little apart, either side of the point.
    */
    juce::Range<float> getPedalSpan (const std::vector<PedalSpan>&, size_t index) const;
    void drawPedals (juce::Graphics&) const;

    /** A hairpin being dragged out, or stretched: where it starts and which it is, where the
        drag's got to, and the hairpin it's stretching, if it is.
    */
    struct HairpinDrag
    {
        HairpinMark start;
        double end;                         // in beats from the start of the score
        std::optional<HairpinMark> stretching;
    };

    /** The note dragged from, and so a tie can be drawn to wherever the mouse is, if it's one
        clicked into the staff, rather than a chord's.
    */
    std::optional<Note> getTieableNoteAt (juce::Point<float>, std::optional<int> preferredVoice = {}) const;

    /** The note clicking at this point would add, on a grid of the nearest step of a length
        without its dot, though notes already there can be clicked wherever they start.

        Its pitch is the line or space's, with the key's sharp or flat, or a note's written there
        already. Between two lines or spaces a whole tone apart, it's the semitone between them,
        for the middle half of the way from one to the other: a natural, if one of them has a
        sharp or flat, or else a sharp in a sharp key, a flat in a flat key, and in a key with
        neither, C♯, E♭, F♯, G♯ or B♭. Unless chromatic, e.g. dragging a note or starting the
        scale or a rhythm, it's only ever the nearer line or space's note.
    */
    std::optional<Note> getNoteAt (juce::Point<float>, double gridLength, bool chromatic = true, std::optional<int> voice = {}) const;

    /** The sharp or flat a line or space's note has at a point, as getNoteAt() gives it: a
        note's written there already, or else the key's.
    */
    int getAlterAt (Staff, int measure, double beat, int step) const;

    /** The sharp or flat in force at a point on a line or space, which a note there needn't
        show: the last one before it in the measure, or else the key's.
    */
    int getAlterInForce (Staff, int measure, double beat, int step) const;
    void drawCentred (juce::Graphics&, juce::juce_wchar glyph, float centreX, float y) const;

    /** The note already written where this note would go, if any. */
    std::optional<music::Tone> findNoteUnder (const Note&) const;

    void setHoverNote (std::optional<Note>);

    /** Each note, rest written in and tuplet in the measures shown, with where its notehead's
        middle is, or the rest's; a tuplet with each of its noteheads'.
    */
    std::vector<std::pair<WrittenItem, juce::Point<float>>> getItemPoints() const;

    /** Puts the buttons for what's selected over it, if its first is shown here, or hides them. */
    void updateSelectionActions();

    /** The view a drag from this one is over, as findViewAt finds it, or this one, and how far
        across it the mouse is.
    */
    StaffView& getViewAt (const juce::MouseEvent&, float& x);

    /** Whether something's selected, or would be by the box being dragged. */
    bool isItemSelected (const WrittenItem&) const;

    /** Whether a rest shown at a point is, or is part of one that is. */
    bool isRestSelected (Staff, int measure, double onset, int voice = 0) const;

    void drawPasteHint (juce::Graphics&) const;
    void drawItemMoveHint (juce::Graphics&) const;

    /** Draws a passage faintly, from a point in 64ths from the start of the score, with a line where it starts. */
    void drawPassageHint (juce::Graphics&, const Passage&, int start) const;

    Score& score;
    const int partId;
    int part;
    MusicGlyphs glyphs;
    bool active = false;
    double noteLength = 1.0;
    bool staccato = false;                          // whether the notes clicks add are staccato
    std::optional<double> tupletNoteLength;        // placing tuplets of notes this long, in beats, rather than single notes
    int tupletNotes = 3;                            // with this many notes
    std::optional<TupletProgress> tupletProgress;
    bool placingRests = false;                      // clicks add rests of the note length, rather than notes
    std::optional<RestSpot> hoverRest, pressedRest; // where a click would put one, and where the mouse went down
    std::optional<ScaleSettings> scalePlacement;    // adding notes from the scale, at the next click
    std::optional<RhythmPlacement> rhythmPlacement; // writing a rhythm, at the next click
    std::optional<Note> scaleHover;                 // where either would go
    juce::Random random;
    std::optional<music::Marking> marking;          // marked by clicks and drags, instead of adding notes
    std::optional<std::pair<int, double>> hoverMarkPoint, pressedDynamic, pressedPedal;
    std::optional<int> hoverRepeat, pressedRepeat;  // where a click would mark the repeat sign or time signature chosen, or take it out
    std::optional<HairpinMark> hoverHairpin, pressedHairpin;     // the hairpin under the mouse, and one a click would take out
    std::optional<HairpinDrag> hairpinDrag;
    std::optional<SlurMark> hoverSlur, pressedSlur;     // the slur under the mouse, and one a click would take out
    std::optional<SlurDrag> slurDrag;
    bool erasing = false, erasingStroke = false;    // the eraser's chosen, and its button's down
    bool selecting = false, movingMeasures = false;
    std::optional<MeasureSelection> measureSelection;    // shown as selected, if this view's part is one of theirs
    std::optional<std::pair<int, int>> selectionAnchor;  // the part and measure a drag selecting measures started at
    bool draggingSelection = false;                 // the selected measures being dragged, to move them
    float selectionHold = 0.0f;                     // how far into them the mouse took hold of them
    int measuresPushed = 0;                         // how many empty measures the drag has put in before them
    std::optional<int> moveTarget;                  // the barline they'd go to, shown as a line
    std::optional<Note> editHover;                  // while editing, the note of its own under the mouse
    std::optional<Note> editedNote;                 // the note the mouse went down on while editing
    std::vector<Note> editHoverChain, editedChain;  // and the notes tied to them, which move with them
    std::vector<Note> movePlan;                     // where a drag would move them
    std::optional<ChordNote> chordNoteHover;        // while editing, the chord's note under the mouse
    std::optional<ChordNote> movedChordNote;        // the chord's note the mouse went down on
    std::optional<music::Tone> chordNoteTarget;     // the chord's note a drag would move it to
    std::optional<Note> selectedNote;               // shown in blue
    bool tying = false;                             // clicks tie notes
    std::optional<Note> tieAnchor;                  // the note clicked or added last while tying
    std::optional<Note> pressedTupletNote;          // the tuplet's note the mouse went down on
    std::optional<std::pair<Note, music::Pitch>> pressedNeighbour;  // a semitone from a note, where the mouse went down
    juce::Point<float> lastErasePoint;
    std::vector<WrittenItem> itemSelection;          // shown in blue, with the buttons over them
    std::optional<juce::Rectangle<float>> selectionBox;     // being dragged out with Cmd held
    std::vector<WrittenItem> boxItems;               // what's in it
    juce::Point<float> boxStart;
    bool pressedToDeselect = false;                  // the mouse went down to let go of what's selected
    juce::TextButton repeatButton { "Repeat" }, copyButton { "Copy" }, cutButton { "Cut" }, moveButton { "Edit" };
    bool movingItems = false;                        // dragging moves what's selected
    std::optional<Passage> itemMovePassage;          // what's selected, being dragged
    juce::Point<float> itemMovePress;                // where the mouse went down
    std::optional<std::pair<int, double>> itemMovePressPoint;  // and the measure and beat there
    int itemMoveSlots = 0, itemMoveSteps = 0;        // how far it's been dragged
    std::optional<juce::Point<float>> itemMoveHover; // where a click would move it to
    std::optional<Passage> pastePassage;             // pasted by a click
    std::optional<std::pair<int, double>> pasteHover, pressedPaste;
    Erasable hoverErasable;
    juce::String title;
    std::optional<Note> hoverNote;
    std::optional<Note> pressedNote;                // where the mouse went down, and the note there, if any
    std::optional<Note> tieFrom;                    // the note a tie's being dragged from
    juce::Point<float> dragPoint;
    bool hoverHintHidden = false;       // after a click, until the pointer moves to another spot
    std::optional<int> selectedMeasure;
    juce::OwnedArray<juce::TextButton> chordButtons;    // one above each measure
    juce::OwnedArray<juce::TextButton> secondChordButtons;     // and above the second half or third of each with several chords
    juce::OwnedArray<juce::TextButton> thirdChordButtons;      // and above the last third, or third quarter, of each with three or four
    juce::OwnedArray<juce::TextButton> fourthChordButtons;     // and above the last quarter of each with four

    juce::OwnedArray<juce::TextButton>& getChordButtons (int chordIndex) noexcept
    {
        return chordIndex == 3 ? fourthChordButtons : chordIndex == 2 ? thirdChordButtons : chordIndex == 1 ? secondChordButtons : chordButtons;
    }
    int selectedChordIndex = 0;                         // of the selected measure's chords, the one being edited
    std::optional<int> playingBeat;     // counted from the start of the score
    std::optional<double> stepMarker;   // where the next step recorded goes, in beats from the start of the score

    // Worked out whenever the score changes
    float timeSignatureLeft = 0.0f;
    float firstMeasureLeft = 0.0f;
    std::vector<MeasureLayout> measureLayouts;
    float reachAbove = 0.0f;            // how far the music goes above the treble staff, in staff spaces
    float reachBelow = 0.0f;            // and below the bass staff
    bool fermatasAbove = false, fermatasBelow = false;     // whether there are fermatas over the treble staff, and under the bass, to make room for
    std::optional<Line> pageLine;       // showing just one line of measures
    bool chordControlsShown = true;     // the chord buttons, and the numerals

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StaffView)
};
