#pragma once

#include <set>

#include "ChordEditor.h"
#include "Controls.h"
#include "InstrumentHost.h"
#include "InstrumentPanel.h"
#include "MidiInputs.h"
#include "DynamicPicker.h"
#include "EffectRack.h"
#include "EffectsWindow.h"
#include "EraserButton.h"
#include "NoteLengthPicker.h"
#include "PageTabs.h"
#include "PianoKeyboard.h"
#include "Piece.h"
#include "PositionRuler.h"
#include "ProgressionPanels.h"
#include "Progressions.h"
#include "RhythmPanels.h"
#include "Rhythms.h"
#include "Recorder.h"
#include "Score.h"
#include "ScoreDocument.h"
#include "ScoreHistory.h"
#include "ScorePanel.h"
#include "StaffView.h"

#include <juce_audio_utils/juce_audio_utils.h>

/** The main window's contents: a toolbar, a sidebar with the score's and chords' settings, the
    scrolling grand staff, and a piano keyboard, all playing through an instrument plugin. It
    also puts the File, Edit and MIDI menus in the menu bar, for saving and opening scores,
    undoing and redoing changes to them, and choosing MIDI controllers.
*/
class MainComponent final : public juce::Component,
                            public juce::ApplicationCommandTarget,
                            private juce::MenuBarModel,
                            private juce::Timer,
                            private juce::ChangeListener,
                            private juce::KeyListener
{
public:
    /** The settings are where the app keeps what it needs next time, such as the instrument. */
    explicit MainComponent (juce::PropertiesFile& settings);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;

    /** Offers to save unsaved changes, then does the action, unless the user cancels. */
    void saveChangesThen (std::function<void()> action);

    ApplicationCommandTarget* getNextCommandTarget() override;
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    static constexpr int minimumWidth = 1388;     // room for the note length, staccato, dynamic, pedal and repeat buttons, and Edit, Select and the eraser
    static constexpr int minimumHeight = 640;

private:
    /** The parts' staff systems, one above the other, their measures lined up, with a + below the
        last part for adding another.
    */
    struct StaffSystems final : public juce::Component
    {
        explicit StaffSystems (Score&);
        ~StaffSystems() override;

        /** At least this big, to fill the view it's in, so a click anywhere in it is beside a part's staves. */
        void setMinimumSize (int width, int height);

        /** The part whose staves are level with a point this far down, or the nearest, above
            the first or below the last.
        */
        std::optional<int> getPartAt (int y) const;

        /** Called when it's clicked beside a part's staves, past the end of the score. */
        std::function<void (int part)> onPartClicked;

        /** Each part's view, from the top, in the order of the score's parts. */
        std::vector<std::unique_ptr<StaffView>> views;

        /** Adds a view for a part at a place among the others, or takes one out. */
        StaffView& insertView (int index, int part);
        void removeView (int index);

        /** Called when the systems move or change size. */
        std::function<void()> onLayoutChanged;

        /** Called when the + below the last part is clicked. */
        std::function<void()> onAddPart;

        void layOut();

    private:
        void childBoundsChanged (juce::Component*) override;
        void mouseDown (const juce::MouseEvent&) override;

        Score& score;
        int minimumWidth = 0, minimumHeight = 0;
        bool layingOut = false;

        controls::RoundButtonLookAndFeel roundButtonLookAndFeel;
        juce::TextButton addPartButton { "+" };
    };

    /** One part's music as a page of a score: a line of its measures at a time, one line under
        another, each a view of its own. Each line has as many measures as fit across the page,
        however wide they are, so a measure that no longer fits goes to the next line, and it
        never needs scrolling sideways; a measure too wide for a line on its own has a line to
        itself. Each line but the last is stretched across the page. It has room either side for
        the arrows that go to the part before and after.
    */
    struct ScorePage final : public juce::Component,
                             private juce::ChangeListener,
                             private juce::AsyncUpdater
    {
        explicit ScorePage (Score&);
        ~ScorePage() override;

        /** Shows a part's lines, or with none, nothing, e.g. while the page isn't shown. */
        void showPart (std::optional<int> part);

        /** The part it shows, if any, as it's numbered now */
        std::optional<int> getPart() const;

        /** How wide the page is, and at least how tall, to fill the view it's in. */
        void setMinimumSize (int width, int height);

        /** The part's name, over its first line */
        void setTitle (const juce::String&);

        /** The piece's name, as the page's title, centred over the first line in a large serif
            type, as a printed score has it. Clicking it edits it, calling onPieceRenamed.
        */
        void setPieceName (const juce::String&);
        std::function<void (const juce::String&)> onPieceRenamed;
        juce::Label& getPieceTitle() noexcept { return pieceTitle; }

        /** Its lines, from the top: as many as its measures need, the first starting at measure 0 */
        std::vector<std::unique_ptr<StaffView>> lines;

        /** The line a measure's on, if it's shown */
        StaffView* getLineOf (int measure) const;

        /** Makes a line for each stretch of measures that fits across the page, and lays them out. It's
            done anyway once the score's changed; this is for anything that needs it sooner.
        */
        void update();

        /** Called when a line's view is made, to set it up like the others, and when the lines move. */
        std::function<void (StaffView&)> onLineAdded;
        std::function<void()> onLayoutChanged;

        static constexpr int sideMargin = 44;     // either side of the lines, for the arrows

        /** Puts the lines closer together, e.g. without the chord buttons between them. */
        void setCompact (bool);

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void handleAsyncUpdate() override;
        void childBoundsChanged (juce::Component*) override;
        void layOut();

        Score& score;
        std::optional<int> partId;
        int minimumWidth = 0, minimumHeight = 0;
        juce::String title;
        bool layingOut = false;
        bool compact = false;
        std::vector<int> lineStarts;    // the first measure of each line
        juce::Label pieceTitle;         // the piece's name, over the first line

        /** Where each line starts, fitting as many measures as there's room for across the page */
        std::vector<int> getLineStarts() const;
    };

    /** What each part has besides its staves: its instrument, the volume dial to the left of its
        staves, and a button to the right of them, past the end of the score, for taking the part out.
    */
    struct Track
    {
        int partId;
        std::unique_ptr<InstrumentPanel> panel;
        std::unique_ptr<controls::ClickableDial> dial;
        std::unique_ptr<controls::BinButton> deleteButton;
    };

    /** The column to the left of the staves, holding each part's volume dial and delete button,
        which says when it's clicked beside them.
    */
    struct VolumeColumn final : public juce::Component
    {
        std::function<void (const juce::MouseEvent&)> onClicked;

        void mouseDown (const juce::MouseEvent& e) override
        {
            if (onClicked != nullptr)
                onClicked (e);
        }
    };

    /** A viewport that says when it scrolls. */
    struct ScrollingViewport final : public juce::Viewport
    {
        std::function<void()> onScroll;

        /** Given the keys pressed while something in it has the focus before it scrolls with
            them, returning whether they've been used for something else.
        */
        std::function<bool (const juce::KeyPress&)> onKeyPressed;

        bool keyPressed (const juce::KeyPress& key) override
        {
            return (onKeyPressed != nullptr && onKeyPressed (key)) || juce::Viewport::keyPressed (key);
        }

        void visibleAreaChanged (const juce::Rectangle<int>&) override
        {
            if (onScroll != nullptr)
                onScroll();
        }
    };

    enum Commands
    {
        newScore = 1,
        openScore,
        saveScore,
        saveScoreAs,
        undoChange,
        redoChange,
        showInstrumentsView,
        showScoreView,
        toggleChordControls,
        cutNotes,
        copyNotes,
        pasteNotes,
        repeatNotes
    };

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex (int menuIndex, const juce::String& menuName) override;
    void menuItemSelected (int menuItemID, int topLevelMenuIndex) override;

    /** The File menu's Open Recent menu, listing the recent scores. */
    juce::PopupMenu getRecentScoresMenu() const;

    /** Opens a recent score, after asking to save any changes to this one. */
    void openRecentScore (const juce::File&);

    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    using juce::Component::keyPressed;
    bool keyPressed (const juce::KeyPress&, juce::Component*) override;

    /** Whether the arrow keys move something rather than scrolling: the step-recording marker,
        or the notes selected together.
    */
    bool arrowsMoveSomething() const noexcept { return stepRecording || isEditingItems() || selectedNote.has_value(); }

    /** Whether the notes selected together are being edited, with Edit on: moved, or given
        another length
    */
    bool isEditingItems() const noexcept { return itemSelection.has_value() && movingItems; }

    /** Clicking something that doesn't take the keyboard focus, such as Play or the staves, leaves
        the focus where it was, rather than giving it to the first control that would take it.
    */
    std::unique_ptr<juce::ComponentTraverser> createKeyboardFocusTraverser() override;


    /** Makes a part the active one: the keyboard plays its instrument, and the toolbar and the
        sidebar's alternate staff show and set its. The score page shows it.
    */
    void setActivePart (int part);

    /** Every view of a part's staves: each part's, one under another, and the score page's lines */
    std::vector<StaffView*> getViews() const;

    /** The staves shown at a point on the screen, or the nearest: a part's, or on the score page, a line's */
    StaffView* findViewAt (juce::Point<int> screenPosition) const;

    /** Sets up a view of a part's staves to do what the others do: clicks, the tool chosen, and
        what it calls back.
    */
    void configureView (StaffView&);

    /** Shows the score page, one instrument's measures as many to a line as fit, or the instruments' staves, one under another. */
    void showScorePage (bool);
    void updatePartArrows();

    /** Shows or hides the chord buttons over the measures and the Roman numerals under them, in
        every view, leaving the chords' names. Hidden, the staves take less room. It's remembered.
    */
    void setChordControlsShown (bool);

    /** Gives each of the score's parts a track, and takes away the tracks of parts that have
        gone, e.g. when a part's added or taken out, a score's opened, or a change is undone.
    */
    void updateTracks();
    void insertTrack (int index, bool reloadFromSettings);
    void removeTrack (int index);
    void updatePartBox();

    /** Gives each track's controls its part's number, e.g. in their tooltips. */
    void numberTracks();

    /** What a part's called: its number and its instrument, e.g. "Instrument 1 · Pianoteq". */
    juce::String getPartTitle (int part) const;

    /** Opens the effects page, or brings it to the front. */
    void showEffects();

    /** Keeps the effects, and where everything goes, in the settings, for next time. */
    void saveEffects();

    /** Says which effects couldn't be loaded, if any. */
    static void reportFailedEffects (const juce::StringArray& failed, const juce::String& from);

    /** Adds a part after the last, makes it the active one, and scrolls down to it. */
    void addPart();

    /** Takes a part out, after asking, unless there's nothing in it to lose. */
    void deletePart (int part);

    /** Chooses the length of the notes that clicking the staff adds, in beats: 4, 3, 2, 1.5, 1, 0.75, 0.5, 0.25, 0.125 or 0.0625.
        Clicks add notes again, if they were marking a dynamic.
    */
    void setNoteLength (double beats);

    /** Makes clicks on the staff place tuplets, with their notes this long, in beats, in place of single notes. */
    void setTuplet (double noteBeats, int numNotes);

    /** Shows the lengths a tuplet's notes can be, beside the tuplet button, and places tuplets meanwhile. */
    void chooseTupletLength();

    /** Makes clicks on the staff, and steps recorded, add rests this long, in beats, in place of
        notes. Chosen from the rest buttons, the notes go to the same length, for when the notes
        show again; tuplets, chosen there, give way to it.
    */
    void setRestLength (double beats, bool matchNotes = false);

    /** Goes back to adding what was chosen last: rests, or what the note length buttons have
        chosen, single notes or tuplets.
    */
    void resumeAddingNotes();

    /** Shows which length is chosen, of the notes or the rests, whichever clicks add, or neither. */
    void showLengthChoice (bool shown);

    /** Makes the notes that clicking the staff adds staccato, or not, whatever their length.
        Clicks add notes again, if they were marking something or erasing.
    */
    void setStaccato (bool);

    /** Chooses a dynamic or hairpin for clicking or dragging on the score to mark, instead of
        adding notes, or none to go back to adding notes of the length chosen.
    */
    void setMarking (std::optional<music::Marking>);

    /** Turns the eraser on, for taking out whatever the mouse passes over with its button held
        down, or off, back to adding notes of the length chosen.
    */
    void setErasing (bool);

    /** Selects a note, clicked on the staves, which shows in blue, its key on the piano too, or
        none. While one's selected, a key played moves it to that key's note, a note length
        chosen changes its length, staccato makes it staccato or not, and Delete or Backspace
        takes it out. Choosing rests, tuplets, a mark, the eraser or selecting measures, or
        recording as it plays, lets go of it, as does Esc.
    */
    void selectNote (std::optional<Note>);

    /** Lets go of the note selected if it's not in the score any more, as written. */
    void checkSelectedNote();

    /** Selects notes, rests written in and tuplets of a part together, held Cmd and dragged
        around, or Cmd-clicked, on the staves. They show in blue, with buttons over them to
        repeat, copy or cut them. Selecting them lets go of the note selected on its own, and
        selecting that, or none, lets go of them.
    */
    void selectItems (int part, std::vector<WrittenItem>);
    void clearItemSelection();

    /** Lets go of what's selected together that's not in the score any more. */
    void checkItemSelection();

    /** Writes what's selected together again straight after the last of it ends, and lets go of it. */
    void repeatSelection();

    /** Copies what's selected together, or cuts it, taking it out, and then waits for a click
        on the staves, where it's pasted.
    */
    void copySelection (bool cut);

    /** Waits for a click on the staves to paste what was copied or cut last, if anything was;
        or stops waiting.
    */
    void startPasting();
    void stopPasting();

    /** Pastes what was copied or cut into a part, from a point. Nothing's selected afterwards. */
    void pasteAt (int part, int measure, double beat);

    /** Takes out what's selected together. */
    void deleteSelectedItems();

    /** Turns moving what's selected together by dragging it on or off. It goes off when
        nothing's selected.
    */
    void setMovingItems (bool);

    /** Moves what's selected together on by some 64ths, back if it's negative, and up or down
        by lines and spaces, and selects it where it goes.
    */
    void moveSelection (int slots, int steps, bool semitones = false);

    /** Moves the note selected on its own up or down by semitones, on its staff, spelled in the
        key, keeping its length and staccato; or a tuplet's note, on the tuplet's staff.
    */
    void changeSelectedNotePitch (int semitones);

    /** Moves the note selected on its own back or on by some 64ths, to where it joins whatever
        starts there, as a note added there does, keeping its length, pitch and staccato. A
        tuplet's notes stay where they are.
    */
    void moveSelectedNoteBy (int slots);

    /** How far the left and right arrow keys move what's selected together, in 64ths: a step
        of the note length chosen without its dot, as clicks place notes, or a beat for a
        quarter note or longer.
    */
    int getSelectionStep() const;

    /** Whether the note selected is one of a tuplet's, and if so, which. */
    std::optional<std::pair<Tuplet, int>> getSelectedTupletNote() const;

    /** Moves the note selected to a key's note, on the treble staff from middle C up and the bass
        staff below it, as step recording would write it; a tuplet's note stays on the tuplet's staff.
    */
    void moveSelectedNoteTo (int midiNote);

    /** Turns tying notes on or off, for clicks and steps: clicking two notes of the same pitch,
        one after the other, ties them, and notes added, or recorded a step at a time, are tied to
        the one before them of the same pitch. It goes back to adding notes, as staccato does.
    */
    void setTie (bool);

    /** Changes the note selected to a length, in beats, unless it's a tuplet's. */
    void changeSelectedNoteLength (double beats);

    /** Takes out the note selected, or for a tuplet's note, the tuplet. */
    void deleteSelectedNote();

    /** Notes the keys played while step recording or while a note's selected, and stops otherwise. */
    void updateKeyCapture();

    //==============================================================================
    /** Turns selecting measures on, for dragging across the staves to select whole measures, and
        then deleting or moving them, or off, back to adding notes. It turns editing notes and
        the eraser off, and they turn it off, as choosing a note length, dynamic or the like does.
        Turned off, nothing's selected.
    */
    void setSelecting (bool);
    bool isSelecting() const noexcept { return selectButton.getToggleState(); }

    /** Turns selecting off, leaving whatever else is chosen as it is. */
    void stopSelecting();

    /** Selects measures on the page being edited, from one to another, in some parts, from one
        to another, or none. Once they're selected, with the mouse let go, Delete and Move show
        over them. A new selection being dragged out stops moving the last.
    */
    void selectMeasures (std::optional<StaffView::MeasureSelection>, bool finished);

    /** The parts the selected measures are selected in, by their numbers, or none */
    std::vector<int> getSelectedParts() const;

    /** Whether the selected measures are selected in every part */
    bool isEveryPartSelected() const;

    /** Takes out the selected measures, in the parts they're selected in, with everything in
        them; the measures after them move up. In every part, the score gets shorter; in some,
        those parts get empty measures at the end.
    */
    void deleteSelectedMeasures();

    /** Turns moving the selected measures on or off, as Move does: while it's on, they can be dragged to another place. */
    void setMovingMeasures (bool);

    /** Moves the selected measures to before a barline, as the measures are numbered before they
        move, keeping them selected where they go, to move again.
    */
    void moveSelectedMeasures (int barline);

    /** Puts an empty measure in before the selected measures, pushing them on, or takes out the
        one before them, as they're dragged on past the end, and back. They stay selected.
    */
    void pushSelectedMeasures (int change);

    /** Shows where the selected measures would go, as they're dragged, in the parts they're selected in. */
    void showMoveTarget (std::optional<int> barline);

    /** Puts Delete and Move over the selected measures, halfway down what's in view, once
        they're selected, and says what they can do, or hides them.
    */
    void positionSelectionButtons();

    /** Shows the Scale button's settings, in a box beside it. */
    void showScalePanel (juce::Component& button);

    /** Makes the next click on a staff add notes from the key's scale, as the settings say. */
    void startPlacingScale (const ScaleSettings&);

    /** Goes back to clicks doing what they did before, without adding notes from the scale. */
    void stopPlacingScale();
    bool isPlacingScale() const noexcept { return placingScale; }

    /** Shows how many measures to save the active part's rhythm of, from the measure it plays
        from, and a name for it, in a box beside Save Rhythm.
    */
    void showSaveRhythmPanel (juce::Component& button);

    /** Keeps the rhythm of the active part's measures, from one, under a name, for every score,
        asking first if it would take the place of one saved with that name.
    */
    void saveRhythm (const juce::String& name, int firstMeasure, int numMeasures);

    /** Shows the saved rhythms, and how many times to write one, in a box beside Apply Saved Rhythm. */
    void showApplyRhythmPanel (juce::Component& button);

    /** Makes the next click on a staff write a rhythm there, so many times over. */
    void startPlacingRhythm (const SavedRhythm&, int times);
    void stopPlacingRhythm();
    bool isPlacingRhythm() const noexcept { return placingRhythm; }

    /** Goes back to clicks doing what they did before, without adding notes from the scale or a rhythm. */
    void stopPlacingNotes();

    /** Takes a rhythm out of the ones saved, asking first. */
    void deleteSavedRhythm (const juce::String& name);

    /** Gives another part the active part's chords, asking first if it has notes of its own. */
    void copyProgression (int toPart);

    /** Shows Save Progression's name for the active part's chords, in a box beside its button. */
    void showSaveProgressionPanel (juce::Component& button);

    /** Keeps the active part's chord progression under a name, for every score, asking first
        if it would take the place of one saved with that name.
    */
    void saveProgression (const juce::String& name);

    /** Shows the saved progressions, and how to write them, in a box beside Apply Saved Progression. */
    void showApplyProgressionPanel (juce::Component& button);

    /** Writes a saved progression's chords into the active part, one after another, each in so
        many measures, or as many as its rhythm takes, from the measure it plays from, adding
        measures at the end if they don't all fit, and asking first if they'd take the place of
        notes or chords already there.
    */
    void applyProgression (const SavedProgression&, const ChordStyle&);

    /** Takes a progression out of the ones saved, asking first. */
    void deleteSavedProgression (const juce::String& name);

    /** The measure of the page being edited that it's playing, if it's playing it, or else plays
        from: up to the number of measures, after the last.
    */
    int getPlaybackMeasure() const;

    /** Opens the chord window for a measure of a part, to add a chord or edit the one it has.
        The part becomes the active one.
    */
    /** Opens the chord window for a measure's chord, or one of its two halves', 0 or 1. */
    void editChord (int part, int measure, int chordIndex = 0);

    /** Shows the measure, and the half, whose chord is being edited, as selected. */
    void showChordBeingEdited();

    /** The chord being edited, if the chord window is open. */
    ChordEditor* getChordEditor() const;

    /** Closes the chord window, if it's open, without changing the chord. */
    void closeChordEditor();
    /** Brings a measure into view, if it's out of it, or with always, to the start of what's in view, the top of the score page. */
    void scrollToMeasure (int measure, bool always = false);
    void pianoKeyClicked (int midiNote);
    void togglePlayback();

    /** Plays the piece, or the page, from where the page being edited plays from. */
    void startPlaying();

    /** Chooses the beat the page plays from, counted from its start, jumping there if it's playing. */
    void choosePlaybackStart (int beat);

    /** Stops playing where it's got to, as Pause does, so it carries on from there, the same
        time through, when it plays again: the page it's on is shown, its marker there.
    */
    void pausePlayback();

    /** Back to the beginning, as stopping goes, of the piece with Piece, the first page shown, or
        of the page with Page: every page plays from its start again.
    */
    void returnToBeginning();

    /** Shows Play as Stop while it's playing, and Pause greyed out unless it is, with their tips. */
    void updateTransportButtons();

    //==============================================================================
    /** Turns MP3 on or off: while it's on, what's heard as the score plays is written to a sound
        file, which is saved as an MP3 once it stops. On, it needs LAME, and without it, says how
        to install it, and stays off. Turned off while it's writing one, that one finishes there.
    */
    void setMakingMP3 (bool);
    bool isMakingMP3() const noexcept { return mp3Button.getToggleState(); }

    /** Starts writing what's heard to a sound file, if MP3 is on and it's playing, unless one's being written already. */
    void startSoundFileIfWanted();

    /** Finishes the sound file being written, once what's heard has died away, and then offers to save it. */
    void finishSoundFile();
    void waitForSoundFile (int tries);

    /** Called with each sound file of what was heard, a WAV, once the playback it's of has
        stopped. To start with, it asks where to save it as an MP3.
    */
    std::function<void (const juce::File& wav)> onSoundFileReady;

    /** Asks where to save a sound file as an MP3, one at a time, as they come. Cancelled, it's thrown away. */
    void chooseWhereToSaveMP3 (const juce::File& wav);
    void showNextMP3Dialog();

    /** Makes an MP3 of a sound file with LAME, on a thread of its own, then deletes the sound
        file, and says so if it couldn't. Calls back on the message thread with whether it did.
    */
    void saveMP3 (const juce::File& wav, const juce::File& mp3, std::function<void (bool saved)> onSaved = {});

    /** LAME, as Homebrew installs it or on the path, if it's installed, or else a file that doesn't exist. */
    static juce::File findLame();
    juce::File getLame();

    /** Goes back to the start of the page being edited: playing, it carries on from there, and
        stopped, the page plays from there.
    */
    void goToPageStart();

    /** Goes back a measure, or on one, to the start of the measure before the one it's at, or the
        one after. Playing, it jumps there, through the measures as they're played, on from one
        page to the next with Piece, and round from one end to the other when looping. Stopped,
        the page plays from there; with Piece, from the start of the next page, or the last
        measure of the one before, past either end of the page.
    */
    void stepMeasure (int direction);

    /** While playing, jumps to a beat of what's played, the keys held while recording ending where it jumps from. */
    void jumpPlayback (double playedBeats);

    /** Whether Play plays every page, one after another, or just the page being edited. */
    bool isPlayingWholePiece() const noexcept { return playWholePiece; }
    void setPlayingWholePiece (bool);

    /** The pages played, the whole piece or the page being edited, and each of them written out
        as it's played, with its repeats, for the instruments to play.
    */
    void updatePerformance();
    std::vector<const Score*> getPerformancePages() const;

    /** A measure as it's played, and where it is in the pages as written. */
    struct PlayedMeasure
    {
        int page, measure, beatsPerMeasure;
        int writtenStart;       // the beat of its page it starts on, as written
        double start;           // in beats from the start of what's played
        double pageStart;       // where its page starts, the time it's played
    };

    /** A point in what's played, as a page, a beat of the page as it's written, and a beat of the
        page as it's played, counting from its start.
    */
    struct WrittenPosition
    {
        int page;
        double beat, playedBeat;
    };

    std::optional<WrittenPosition> toWrittenPosition (double playedBeats) const;

    /** Where playback was paused: the page and measure, as written, how many times the measure
        had been played before, and how far into it it had got.
    */
    struct PausedPosition
    {
        int page, measure, timesBefore;
        double beatsIn;
    };

    /** Where it was paused in what's played now, if it's still played that many times. */
    std::optional<double> findPausedBeat (const PausedPosition&) const;

    /** Where a beat of a page as it's written is first played, if the page is being played. */
    std::optional<double> toPlayedBeats (int page, double writtenBeats) const;

    /** After what's played has changed, carries on from the same place in the same page, the
        same time through, or, if that page isn't played any more, from where the page being
        edited plays from.
    */
    void followPerformanceChange (const std::vector<PlayedMeasure>& before);

    /** After the piece, or the page being edited, has changed. */
    void scoreChanged();
    void pagesChanged();

    /** Adds a copy of a page just after it, with all its music and settings, and goes to it. */
    void copyPage (int page);

    /** Takes out a page, after asking, unless it's the only one. */
    void deletePage (int page);

    /** Moves a page to another place, counting places as they are once it's moved, and goes to it. */
    void movePage (int from, int to);

    /** Starts recording what's played into the active part, playing the score if it isn't
        already, or stops recording, playing on.
    */
    void toggleRecording();

    /** Writes the keys played since last time into the score, while recording. */
    void recordPlayedKeys();

    /** What Pause does: playing, it stops where it's got to and stays paused there, and
        recording, it goes on recording a step at a time; paused, it plays on from there,
        recording as it plays if it was; and stopped, it pauses there, so Record then records a
        step at a time without playing.
    */
    void pauseClicked();

    /** Plays on from where it's paused, recording as it plays if it was recording a step at a time. */
    void resumeFromPause();

    /** Starts or stops recording a step at a time, while paused: the keys played together are
        written into the active part where the ruler's marker is, as long as the note length
        chosen, and the marker moves on by that much once they're let go.
    */
    void startStepRecording();
    void stopStepRecording();

    /** Writes the keys played since last time, recording a step at a time. */
    void takeStepKeys();

    /** Where a step's notes go, on the page being edited: its measure and beat, and how long they are, in beats */
    /** How far a step moves the marker on: the rest or note length chosen, or a tuplet's note's share of it. */
    double getStepLength() const;

    /** Moves the marker back or on, while recording a step at a time, by so many steps, as far
        as the start or the end of the score.
    */
    void moveStepMarker (int steps);

    struct StepChord
    {
        int measure;
        double beat, length;
        bool tupletNote = false;        // one of a tuplet's notes, taking the step's first key
    };

    /** The tuplet being written a step at a time, a note a step: as it's written so far, how many
        of its notes have been played, and where the marker goes on to after the last of them.
    */
    struct StepTuplet
    {
        Tuplet tuplet;
        int page = 0, placed = 0;
        double next = 0.0;
    };

    /** Where a step goes when the note length chosen is a tuplet: as the next note of the tuplet
        being written, if the marker's where it left off, or the first of a new one, with the
        others the same pitch until they're played. False if a tuplet can't go there.
    */
    bool startTupletStep (int page, double start, Staff, music::Pitch);

    /** Whether the next step goes on with the tuplet being written: the marker's where it left
        off, a tuplet of as many notes is still chosen, and it's there as it was written.
    */
    bool isTupletStepContinuing (int page) const;

    /** Stops recording, writing the notes of the keys still down as ending at a point, or at the
        end of the score, so it's all undone in one go.
    */
    void finishRecording (std::optional<double> playedBeats);
    void showPlaybackPosition();
    void addMeasure();
    void removeMeasure();

    /** Lets − take the last measure away only when it shows nothing but rests, in every part. */
    void updateRemoveMeasureButton();
    void cloneMeasures();
    void showHeldNotes();
    void tempoEdited (bool finished);

    /** Steps the tempo to the next whole number up or down, within its range. */
    void stepTempo (int direction);

    /** Greys out the arrow that would take the tempo past its range. */
    void updateTempoArrows();
    void scoreReplaced();
    void showDocumentTitle();
    void showPartTitles();

    /** Changes a part's volume, and shows it on its dial. A change made on the dial counts as a
        change to the score.
    */
    void setVolume (int part, float decibels, bool changedOnDial);

    /** Mutes or unmutes a part, and shows it on its dial. A change made on the dial counts as a
        change to the score.
    */
    void setMuted (int part, bool muted, bool changedOnDial);

    /** Keeps each part's volume dial beside the middle of its staves, as they scroll up and down. */
    void positionVolumeDials();

    /** Keeps the measure buttons just after the final barline, halfway down the staves in view,
        and in line with them, each part's button for taking it out, level with the middle of its
        staves. The measure buttons move up or down out of the way of those.
    */
    void positionMeasureButtons();

    /** Keeps each part's volume and muting in the settings, by its number. */
    void saveVolumes();

    juce::PropertiesFile& settings;
    juce::AudioDeviceManager audioDeviceManager;
    InstrumentHost instrumentHost;
    MidiInputs midiInputs { audioDeviceManager, instrumentHost, settings };
    ProgressionLibrary savedProgressions { settings };
    RhythmLibrary savedRhythms { settings };
    EffectRack effectRack { instrumentHost, settings };

    /** The MIDI inputs the MIDI menu showed, the last time it was opened */
    std::vector<MidiInputs::Device> midiMenuDevices;
    Score score;                        // the page being edited
    Piece piece { score };              // every page
    ScoreDocument document;
    ScoreHistory history { piece };
    std::vector<std::unique_ptr<Score>> performances;     // the pages being played, each written out as it's played, which the instruments play
    std::vector<PlayedMeasure> playedMeasures;              // in the order they're played
    int lastPlayingPage = -1;           // the page the music was playing, last time it was shown
    int shownPage = 0;                  // the page being edited, last time the pages changed
    Recorder recorder { piece };
    juce::ApplicationCommandManager commandManager;

    // Sound files of what was heard, waiting to be saved as MP3s, the dialog asking where, and
    // LAME, which makes them, on a thread of its own
    std::vector<juce::File> soundFilesToSave;
    std::unique_ptr<juce::FileChooser> mp3Chooser;
    juce::File lameExecutable;
    juce::ThreadPool mp3Encoder { juce::ThreadPoolOptions{}.withThreadName ("MP3").withNumberOfThreads (1) };

    // Shows the tip for whatever control the pointer rests on, in this window or any other of
    // the app's, such as the chord and effects windows
    controls::TooltipLookAndFeel tooltipLookAndFeel;
    juce::TooltipWindow tooltipWindow;

    controls::TransportButton playButton { controls::TransportButton::Symbol::play };          // a stop button while playing
    controls::TransportButton pauseButton { controls::TransportButton::Symbol::pause };        // beside it, greyed out unless it's playing
    controls::TransportButton recordButton { controls::TransportButton::Symbol::record };
    controls::TransportButton backButton { controls::TransportButton::Symbol::toStart };          // beside it: back to the start of the page,
    controls::TransportButton rewindButton { controls::TransportButton::Symbol::rewind };         // back a measure,
    controls::TransportButton fastForwardButton { controls::TransportButton::Symbol::fastForward };     // and on a measure
    controls::LoopButton loopButton;
    juce::TextButton playModeButton;    // beside Loop: Piece, to play every page, or Page, just the one being edited
    bool playWholePiece = true;
    juce::TextButton mp3Button { "MP3" };           // beside it: writing what's heard as it plays to an MP3
    controls::MetronomeButton metronomeButton;     // beside them
    juce::Label tempoLabel;
    juce::TextEditor tempoEditor;
    controls::StepButton tempoUpButton { true }, tempoDownButton { false };     // beside it, stacked
    juce::ComboBox partBox;             // the active part
    juce::TextButton effectsButton { "Effects" };     // at the right of the toolbar, opening the effects page
    std::vector<Track> tracks;          // for each part, in order; only the active part's instrument panel shows

    ScorePanel scorePanel { score };
    juce::Component sidebarContent;
    juce::Viewport sidebar;

    StaffSystems staffSystems { score };
    ScrollingViewport staffViewport;
    ScorePage scorePage { score };          // in place of them, one instrument at a time
    ScrollingViewport scorePageViewport;
    bool showingScorePage = false;
    bool chordControlsShown = true;
    juce::TextButton viewButton;            // beside the instrument menu: Instruments or Score, which shows
    juce::ArrowButton previousPartButton { "Previous instrument", 0.5f, controls::accent };     // either side of the page
    juce::ArrowButton nextPartButton { "Next instrument", 0.0f, controls::accent };
    PageTabs pageTabs;                  // along the top of the staves, a tab for each page
    PositionRuler positionRuler { score };     // under them, for choosing where the page plays from
    std::vector<double> playbackStarts { 0.0 };     // where Play and Record start on each page, in beats from its start
    std::optional<PausedPosition> pausedAt;          // where it was paused, until it plays again or the marker moves
    bool paused = false;                             // Pause is down: stopped where it was, or before playing
    bool stepRecording = false;                      // recording a step at a time, while paused
    std::set<int> stepKeysHeld;                      // the keys down for the step being recorded
    std::optional<StepChord> stepChord;              // and where its notes are going
    std::optional<StepTuplet> stepTuplet;            // the tuplet whose notes the steps are writing
    std::optional<Note> selectedNote;                // clicked on the staves, for the keys and buttons to change

    struct ItemSelection
    {
        int part = 0;
        std::vector<WrittenItem> items;
    };

    std::optional<ItemSelection> itemSelection;      // selected together, to repeat, copy or cut
    std::optional<Passage> clipboard;                // copied or cut last
    bool pasting = false;                            // a click on the staves pastes it
    bool movingItems = false;                        // Edit on: what's selected together can be moved, or given another length
    std::vector<Note> lastStepNotes, stepNotes;      // the notes the step before wrote, for tying to, and this one's
    juce::TimedCallback stepKeysTimer { [this] { takeStepKeys(); } };

    controls::DialLookAndFeel dialLookAndFeel;
    NoteLengthPicker noteLengthPicker;  // at the top left of the score, over the staves: the length of the notes that clicks add
    RestLengthPicker restLengthPicker;  // in its place: the length of the rests clicks add, instead of notes
    bool addingRests = false;           // clicks and steps add rests, rather than notes
    DynamicPicker dynamicPicker;        // beside it: a dynamic or hairpin to mark instead

    /** Which notation controls show, after the box choosing them: the note lengths, with
        staccato and tuplets; the dynamics and hairpins; the repeat signs and endings; the pedal;
        or the rest lengths. They're listed with the rests after the notes.
    */
    enum class NotationGroup { notes, dynamics, flow, pedal, rests, tempo, timeSignature };     // in the order they were added, as the one shown is saved
    controls::TileComboBoxLookAndFeel tileComboBoxLookAndFeel;
    juce::ComboBox notationGroupBox;     // at the top left of the score, over the staves: which group shows
    NotationGroup notationGroup = NotationGroup::notes;

    /** Shows one group's controls, and hides the others. Something chosen from a group that's
        hidden goes, and clicks add notes again.
    */
    void showNotationGroup (NotationGroup);
    EraserButton eraserButton;          // at the top right of the score, over the staves: the eraser
    controls::TileTextButton selectButton { "Select" };     // between them: selecting measures
    juce::Label pieceNameLabel;         // after the notation controls: the piece's name, renamed by clicking it

    /** Hears every click in the app, so a click anywhere but in the piece's name being edited
        renames it, as Return does, though the click may not take the keyboard focus.
    */
    struct NameEditCommitter final : public juce::MouseListener
    {
        std::function<void (const juce::MouseEvent&)> onMouseDown;
        void mouseDown (const juce::MouseEvent& e) override { if (onMouseDown != nullptr) onMouseDown (e); }
    };

    NameEditCommitter nameEditCommitter;
    juce::TextButton deleteMeasuresButton { "Delete" }, moveMeasuresButton { "Move" };     // over the selected measures
    std::optional<StaffView::MeasureSelection> selectedMeasures;    // on the page being edited, from one measure to another, in some parts
    bool selectionFinished = false;     // the mouse has been let go, so Delete and Move show

    // After the final barline, halfway down what's in view: + and − for adding a measure at the
    // end and taking the last away, and Clone for repeating them all, in every part
    controls::RoundButtonLookAndFeel roundButtonLookAndFeel;
    juce::TextButton addMeasureButton { "+" }, removeMeasureButton { juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) };
    juce::TextButton cloneButton { "Clone" };
    VolumeColumn volumeColumn;          // to the left of the staves, holding each part's volume dial

    PianoKeyboard keyboard { instrumentHost.getKeyboardState() };

    int activePart = 0;
    ScaleSettings lastScale;            // what the Scale button's settings start with: the ones used last
    bool placingScale = false;
    bool placingRhythm = false;
    int lastRhythmTimes = 1;            // how many times over a rhythm's written: as many as last time
    juce::String lastRhythmPlaced;
    juce::Component::SafePointer<ApplyRhythmPanel> applyRhythmPanel;     // while it's showing
    int activePartId = 0;               // so the active part can be found again when parts are added or taken out
    ChordStyle lastChordStyle;          // what a new chord starts with: whichever was chosen last
    ChordStyle progressionStyle;        // what a saved progression was applied with last: its chord type and clef start the next
    juce::String lastProgressionApplied;
    juce::Component::SafePointer<ApplyProgressionPanel> applyProgressionPanel;     // while it's showing
    juce::Component::SafePointer<juce::Component> keyListenerTarget;

    // Last, so it goes before the score it edits
    std::unique_ptr<ChordWindow> chordWindow;

    // And before the effects it shows
    std::unique_ptr<EffectsWindow> effectsWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
