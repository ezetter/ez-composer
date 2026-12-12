#include "ChordEditor.h"

#include "Controls.h"

namespace
{
    constexpr int rowHeight = 28;
    constexpr int segmentHeight = 26;
    constexpr int gap = 6;
    constexpr int sectionGap = 12;
    constexpr int infoLineHeight = 18;
    constexpr int padding = 16;
    constexpr int buttonHeight = 28;

    // The chord length box's items
    constexpr int halfMeasureId = 1, oneMeasureId = 2, twoMeasuresId = 3, thirdMeasureId = 4, quarterMeasureId = 5;

    const auto& noteLengths = getChordNoteLengths();

    /** Drops a chord's 7th or 9th, and its 3rd inversion, which only 7th chords have. */
    void clearAddedNote (music::ChordSpec& spec)
    {
        spec.addedNote = music::AddedNote::none;

        if (spec.inversion == 3)
            spec.inversion = 0;
    }
}
juce::StringArray getChordTypeNames()
{
    return { "Block chord", "Arpeggio (asc)", "Arpeggio (desc)", "Random", "Rolled chord" };
}

const std::array<std::pair<int, const char*>, 7>& getChordNoteLengths()
{
    constexpr auto beat = Score::slotsPerBeat;
    static const std::array<std::pair<int, const char*>, 7> lengths { { { 4 * beat, "Whole notes" }, { 3 * beat, "Dotted half notes" }, { 2 * beat, "Half notes" }, { beat, "Quarter notes" },
                                                                        { beat / 2, "Eighth notes" }, { beat / 4, "16th notes" }, { beat / 8, "32nd notes" } } };
    return lengths;
}

bool canChooseChordNoteLength (int noteLength, int chordLength)
{
    return noteLength == 3 * Score::slotsPerBeat ? noteLength == chordLength : noteLength <= chordLength;
}

ChordEditor::ChordEditor (Score& scoreToEdit, int partToEdit, int measureToEdit, int chordIndexToEdit, const ChordStyle& styleForNewChord,
                          std::vector<Rhythm> rhythms)
    : score (scoreToEdit),
      part (partToEdit),
      measure (measureToEdit),
      chordIndex (chordIndexToEdit),
      savedRhythms (std::move (rhythms))
{
    chord.style = styleForNewChord;
    loadChord();

    controls::makeHeading (title, "Chord");

    // Changing anything that defines the chord replaces notes set on the piano.
    flatButton.setButtonText (controls::fromUTF8 ("\xe2\x99\xad"));
    flatButton.setTooltip ("Lowers the chord's root a half step");
    flatButton.onClick = [this] { edit ([this] (MeasureChord& c) { c.spec.flat = flatButton.getToggleState(); c.spec.sharp = false; c.keyboardNotes.reset(); }); };

    sharpButton.setButtonText (controls::fromUTF8 ("\xe2\x99\xaf"));
    sharpButton.setTooltip (controls::fromUTF8 ("Raises the chord's root a half step, e.g. for the leading-tone chord in a minor key, \xe2\x99\xafvii\xc2\xb0"));
    sharpButton.onClick = [this] { edit ([this] (MeasureChord& c) { c.spec.sharp = sharpButton.getToggleState(); c.spec.flat = false; c.keyboardNotes.reset(); }); };

    controls::makeSegmented ({ &majorButton, &minorButton }, 1001);
    majorButton.setTooltip ("A major chord: a major 3rd and a perfect 5th over its root");
    minorButton.setTooltip ("A minor chord: a minor 3rd and a perfect 5th over its root");

    for (auto* button : { &majorButton, &minorButton })
    {
        button->onClick = [this, button]
        {
            edit ([button, this] (MeasureChord& c)
            {
                // Major or minor, it has its 3rd again.
                c.spec.minor = button == &minorButton;
                c.spec.suspension = music::Suspension::none;
                c.spec.altered = false;
                c.keyboardNotes.reset();
                clearAddedNote (c.spec);
            });
        };
    }

    alterButton.setWantsKeyboardFocus (false);
    alterButton.setColour (juce::TextButton::buttonOnColourId, controls::accentLight);
    alterButton.setColour (juce::TextButton::textColourOnId, controls::accent);
    alterButton.onClick = [this]
    {
        edit ([] (MeasureChord& c)
        {
            c.spec.altered = ! c.spec.altered;
            c.keyboardNotes.reset();

            if (c.spec.altered)
                clearAddedNote (c.spec);
        });
    };

    // A suspended chord has its 2nd or 4th in place of its 3rd, so it's neither major nor minor.
    // Each turns on, in place of the other, or off again, back to the 3rd. They show as the chord is.
    const std::array<music::Suspension, 2> suspensions { music::Suspension::sus2, music::Suspension::sus4 };
    const std::array<const char*, 2> susTips { "Suspended 2nd: the chord's 2nd in place of its 3rd, e.g. C D G. Click again for its 3rd.",
                                               "Suspended 4th: the chord's 4th in place of its 3rd, e.g. C F G. Click again for its 3rd." };
    controls::makeSegmented ({ &susButtons[0], &susButtons[1] }, 0);

    for (size_t i = 0; i < susButtons.size(); ++i)
    {
        susButtons[i].setClickingTogglesState (false);
        susButtons[i].setButtonText (music::getSuspensionText (suspensions[i]));
        susButtons[i].setTooltip (susTips[i]);
        susButtons[i].onClick = [this, suspension = suspensions[i]]
        {
            edit ([suspension] (MeasureChord& c)
            {
                c.spec.suspension = c.spec.suspension == suspension ? music::Suspension::none : suspension;
                music::tidySuspension (c.spec);
                c.keyboardNotes.reset();
            });
        };
    }

    numeralBox.setTooltip (controls::fromUTF8 ("The chord, by the note of the scale it's built on: I on the tonic, V on the 5th, and so on, "
                                               "or \xe2\x80\x94 for none"));
    numeralBox.onChange = [this]
    {
        edit ([this] (MeasureChord& c) { c.spec.degree = numeralBox.getSelectedId() - 2; c.keyboardNotes.reset(); });
    };

    addedNoteBox.setTooltip ("A 7th or 9th to add to the chord");
    addedNoteBox.onChange = [this]
    {
        edit ([this] (MeasureChord& c)
        {
            c.keyboardNotes.reset();

            if (addedNoteBox.getSelectedId() > 1)
            {
                c.spec.addedNote = (music::AddedNote) (addedNoteBox.getSelectedId() - 1);
                c.spec.altered = false;
            }
            else
            {
                clearAddedNote (c.spec);
            }
        });
    };

    const std::array<const char*, 4> positionNames { "Root", "1st", "2nd", "3rd" };
    controls::makeSegmented ({ &positionButtons[0], &positionButtons[1], &positionButtons[2], &positionButtons[3] }, 1002);

    for (size_t i = 0; i < positionButtons.size(); ++i)
    {
        positionButtons[i].setButtonText (positionNames[i]);
        positionButtons[i].onClick = [this, i] { edit ([i] (MeasureChord& c) { c.spec.inversion = (int) i; c.keyboardNotes.reset(); }); };
    }

    const std::array<juce::String, 3> octaveNames { controls::fromUTF8 ("\xe2\x86\x93 8ve"), "0", controls::fromUTF8 ("\xe2\x86\x91 8ve") };
    controls::makeSegmented ({ &octaveButtons[0], &octaveButtons[1], &octaveButtons[2] }, 1003);

    for (size_t i = 0; i < octaveButtons.size(); ++i)
    {
        octaveButtons[i].setButtonText (octaveNames[i]);
        octaveButtons[i].onClick = [this, i] { edit ([i] (MeasureChord& c) { c.spec.octave = (int) i - 1; c.keyboardNotes.reset(); }); };
    }

    controls::makeSegmented ({ &trebleButton, &bassButton }, 1004);
    trebleButton.setTooltip ("Write the chord on the treble staff, with the alternate staff's notes on the bass staff");
    bassButton.setTooltip ("Write the chord on the bass staff, with the alternate staff's notes on the treble staff");
    trebleButton.onClick = [this] { edit ([] (MeasureChord& c) { c.style.staff = Staff::treble; }); };
    bassButton.onClick = [this] { edit ([] (MeasureChord& c) { c.style.staff = Staff::bass; }); };

    chordTypeBox.addItemList (getChordTypeNames(), 1);
    chordTypeBox.setTooltip ("How the chord is written and played");
    // Choosing Random picks a new random order, even if the chord's Random already.
    chordTypeBox.onChange = [this] { chooseChordType (chordTypeBox.getSelectedId()); };
    chordTypeBox.onItemChosen = [this] (int itemId) { chooseChordType (itemId); };
    // How long the chord lasts: half a measure, leaving the other half for another chord, or in
    // 3/4 a third, leaving two thirds for two more, one, or two. The items are those the time
    // signature has, each time it's shown.
    chordLengthLabel.setText ("Chord length", juce::dontSendNotification);
    chordLengthLabel.setFont (juce::FontOptions (13.0f));
    chordLengthLabel.setBorderSize ({});
    chordLengthBox.onChange = [this] { chooseChordLength (chordLengthBox.getSelectedId()); };

    // How long the notes are: a block or rolled chord is repeated in notes this long until the
    // chord's full, and the others have a note this long for each note they play.
    noteLengthLabel.setText ("Note length", juce::dontSendNotification);
    noteLengthLabel.setFont (juce::FontOptions (13.0f));
    noteLengthLabel.setBorderSize ({});

    noteLengthBox.onChange = [this]
    {
        if (const auto index = noteLengthBox.getSelectedId() - 1; juce::isPositiveAndBelow (index, (int) noteLengths.size()))
            edit ([index] (MeasureChord& c) { c.style.noteLength = noteLengths[(size_t) index].first; });
    };

    // Or a saved rhythm, in place of the note length
    rhythmLabel.setText ("Rhythm", juce::dontSendNotification);
    rhythmLabel.setFont (juce::FontOptions (13.0f));
    rhythmLabel.setBorderSize ({});
    rhythmBox.setTooltip ("A saved rhythm for the chord's notes to go in, in place of the note length, in as many measures as it takes");
    rhythmBox.onChange = [this]
    {
        const auto index = rhythmBox.getSelectedId() - 2;

        if (rhythmBox.getSelectedId() == 1)
            edit ([] (MeasureChord& c) { c.style.rhythm.reset(); });
        else if (juce::isPositiveAndBelow (index, (int) rhythmChoices.size()))
            edit ([rhythm = rhythmChoices[(size_t) index]] (MeasureChord& c) { c.style.rhythm = rhythm; });
    };


    for (auto* label : { &nameLabel, &notesLabel, &fitLabel, &keyboardNotesLabel })
    {
        label->setBorderSize ({});
        label->setFont (juce::FontOptions (13.0f));
    }

    notesLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    keyboardNotesLabel.setColour (juce::Label::textColourId, controls::accent);
    keyboardNotesLabel.setFont (juce::FontOptions (12.0f));
    keyboardNotesLabel.setJustificationType (juce::Justification::topLeft);

    doneButton.setTooltip ("Close the window (Return or Esc). Every change is in the score already.");
    removeButton.onClick = [this] { score.writeChord (part, measure, std::nullopt, chordIndex); };

    // Return or Escape closes the window, as well as Done.
    doneButton.addShortcut (juce::KeyPress (juce::KeyPress::returnKey));
    doneButton.addShortcut (juce::KeyPress (juce::KeyPress::escapeKey));
    doneButton.onClick = [this] { finish(); };

    for (auto* button : { &removeButton, &doneButton })
        button->setWantsKeyboardFocus (false);

    for (auto* component : std::initializer_list<juce::Component*> {
             &title, &flatButton, &sharpButton, &majorButton, &minorButton, &alterButton, &susButtons[0], &susButtons[1],
             &numeralBox, &addedNoteBox,
             &positionButtons[0], &positionButtons[1], &positionButtons[2], &positionButtons[3],
             &octaveButtons[0], &octaveButtons[1], &octaveButtons[2], &trebleButton, &bassButton,
             &chordTypeBox, &chordLengthLabel, &chordLengthBox, &noteLengthLabel, &noteLengthBox, &rhythmLabel, &rhythmBox,
             &nameLabel, &notesLabel, &fitLabel, &keyboardNotesLabel, &removeButton, &doneButton })
        addAndMakeVisible (component);

    score.addChangeListener (this);
    setSize (getIdealWidth(), getIdealHeight());
    update();
}

ChordEditor::~ChordEditor()
{
    score.removeChangeListener (this);
}

juce::String ChordEditor::getTitle() const
{
    const auto numChords = measure < score.getNumMeasures() ? score.getNumChords (part, measure) : 1;
    const auto partName = Score::getChordPartName (chordIndex, numChords).replaceSection (0, 1, Score::getChordPartName (chordIndex, numChords).substring (0, 1).toUpperCase());

    return "Chord" + controls::fromUTF8 (" \xc2\xb7 Instrument ") + juce::String (part + 1)
         + controls::fromUTF8 (" \xc2\xb7 Measure ") + juce::String (measure + 1)
         + (numChords > 1 ? controls::fromUTF8 (" \xc2\xb7 ") + partName : juce::String());
}

void ChordEditor::loadChord()
{
    // A later half's or third's chord, while the measure has it
    if (chordIndex >= score.getNumChords (part, measure))
        chordIndex = 0;

    // A measure without a chord keeps the style chosen for its new one.
    if (const auto* existing = score.getChord (part, measure, chordIndex))
    {
        chord = *existing;
    }
    else
    {
        chord = MeasureChord { {}, {}, chord.style, {}, {} };

        // Halves chosen last in 4/4, or thirds in 3/4, don't carry over to a time signature
        // they don't fit.
        if (! score.canDivide (chord.style.division, measure))
            chord.style.division = 1;
    }
}

void ChordEditor::toggleNote (int midiNote)
{
    edit ([this, midiNote] (MeasureChord& c) { score.toggleChordNote (c, midiNote); });
}

void ChordEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    if (measure >= score.getNumMeasures())
    {
        finish();
        return;
    }

    // Whatever changed the chord, the editor here or a click on the staff, it shows it as it is.
    // The key changes what the numerals and notes are called, too.
    loadChord();
    update();

    if (onChordChanged != nullptr)
        onChordChanged();
}

void ChordEditor::edit (const std::function<void (MeasureChord&)>& change)
{
    // Whatever's chosen puts the chord's notes back where its chord type writes them, if any
    // have been moved by hand, even if it's chosen already.
    auto newChord = chord;
    change (newChord);
    newChord.movedNotes.clear();

    if (newChord == chord)
        return;

    // A different chord, or a chord on the other staff, gives the alternate staff its own notes again.
    if (newChord.spec != chord.spec || newChord.keyboardNotes != chord.keyboardNotes || newChord.style.staff != chord.style.staff)
        newChord.alternateNotes.reset();

    // Every change goes straight into the score, which sends it back here to show, in as many
    // measures as its rhythm takes. Lasting a measure or two, it's the measure's only chord.
    const auto writtenIndex = chordIndex;
    chordIndex = newChord.style.isDivided() ? chordIndex : 0;
    score.writeChord (part, measure, newChord, writtenIndex);
}

void ChordEditor::chooseChordLength (int itemId)
{
    const auto change = [itemId] (MeasureChord& c)
    {
        c.style.division = itemId == halfMeasureId ? 2 : itemId == thirdMeasureId ? 3 : itemId == quarterMeasureId ? 4 : 1;
        c.style.measures = itemId == twoMeasuresId ? 2 : 1;

        // Lasting two measures, it's held over both.
        if (c.style.measures > 1)
            c.style.noteLength.reset();
    };

    auto newChord = chord;
    change (newChord);

    if (newChord.style == chord.style)
        return;

    const auto replaced = score.getChordsReplacedBy (part, measure, chordIndex, newChord);

    if (replaced.empty())
    {
        edit (change);
        return;
    }

    // Other chords would be lost, so it asks first.
    juce::StringArray numbers;

    for (auto m : replaced)
        numbers.add (juce::String (m + 1));

    const auto where = (replaced.size() == 1 ? "measure " : "measures ")
                     + (numbers.size() > 1 ? numbers.joinIntoString (", ", 0, numbers.size() - 1) + " and " + numbers[numbers.size() - 1] : numbers[0]);
    const auto length = itemId == twoMeasuresId ? "two measures" : "one measure";
    const auto sameMeasure = replaced.size() == 1 && replaced.front() == measure;
    const auto others = score.getNumChords (part, measure) > 2 ? "the other chords in " : "the other chord in ";

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Replace the other chords?")
                                      .withMessage (juce::String ("Making this chord last ") + length + " takes the place of "
                                                    + (sameMeasure ? others + where + ", which are different from it."
                                                                   : "the chords in " + where + ", which are different from it.")
                                                    + " Undo brings them back.")
                                      .withButton ("Replace")
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [safeThis = juce::Component::SafePointer (this), change] (int result)
                                  {
                                      if (safeThis == nullptr)
                                          return;

                                      // Replace is 1, and Cancel 0, which leaves the length as it was.
                                      if (result == 1)
                                          safeThis->edit (change);
                                      else
                                          safeThis->update();
                                  });
}

void ChordEditor::chooseChordType (int itemId)
{
    const auto type = (music::ChordType) (itemId - 1);

    if (type != chord.style.type || ! chord.movedNotes.empty())
        edit ([type] (MeasureChord& c) { c.style.type = type; });

    if (type == music::ChordType::random && score.getChord (part, measure, chordIndex) != nullptr && chord.hasNotes())
        score.reshuffle (part, measure, chordIndex);
}

void ChordEditor::finish()
{
    score.removeChangeListener (this);

    if (onFinished != nullptr)
        onFinished();
}

void ChordEditor::update()
{
    const auto& spec = chord.spec;
    const auto& style = chord.style;
    const auto key = score.getKey();

    title.setText ("INSTRUMENT " + juce::String (part + 1) + controls::fromUTF8 (" \xc2\xb7 ") + "MEASURE " + juce::String (measure + 1),
                   juce::dontSendNotification);

    flatButton.setToggleState (spec.flat, juce::dontSendNotification);
    sharpButton.setToggleState (spec.sharp, juce::dontSendNotification);
    // A suspended chord is neither major nor minor, and isn't made + or °.
    const auto suspended = spec.suspension != music::Suspension::none;
    majorButton.setToggleState (! spec.minor && ! suspended, juce::dontSendNotification);
    minorButton.setToggleState (spec.minor && ! suspended, juce::dontSendNotification);

    susButtons[0].setToggleState (spec.suspension == music::Suspension::sus2, juce::dontSendNotification);
    susButtons[1].setToggleState (spec.suspension == music::Suspension::sus4, juce::dontSendNotification);

    for (auto& button : susButtons)
        button.setEnabled (! spec.isEmpty());

    // The + / ° button makes a major chord augmented or a minor chord diminished.
    alterButton.setButtonText (spec.minor ? controls::fromUTF8 ("\xc2\xb0") : juce::String ("+"));
    alterButton.setTooltip (suspended ? "A suspended chord has no 3rd to make it augmented or diminished. Turn sus2 or sus4 off first."
                            : spec.minor ? "Diminished: the minor chord with its 5th a half step lower" : "Augmented: the major chord with its 5th a half step higher");
    alterButton.setToggleState (spec.altered && ! suspended, juce::dontSendNotification);
    alterButton.setEnabled (! suspended);

    // Each numeral names its chord in the current key, e.g. "vi (Am)".
    numeralBox.clear (juce::dontSendNotification);
    numeralBox.addItem (controls::fromUTF8 ("\xe2\x80\x94"), 1);

    for (int degree = 0; degree < 7; ++degree)
    {
        auto option = spec;
        option.degree = degree;
        option.inversion = 0;
        option.octave = 0;

        const auto named = music::createChord (key, option);
        numeralBox.addItem (named.label + controls::fromUTF8 ("\xe2\x80\x82(") + named.symbol + ")", degree + 2);
    }

    numeralBox.setSelectedId (spec.degree + 2, juce::dontSendNotification);

    addedNoteBox.clear (juce::dontSendNotification);
    addedNoteBox.addItem ("No added note", 1);

    for (auto choice : music::getAddedNoteChoices (spec.minor))
        addedNoteBox.addItem (juce::String (music::getInfo (choice).name) + " (" + music::getInfo (choice).numeral + ")", (int) choice + 1);

    addedNoteBox.setSelectedId ((int) spec.addedNote + 1, juce::dontSendNotification);

    // Each inversion's tip says which of the chord's notes is lowest, and why it can't be chosen, if it can't.
    const std::array<const char*, 4> bassNotes { "the root", "the 3rd", "the 5th", "the 7th" };
    const auto chooseFirst = juce::String (" (choose a chord first)");

    for (size_t i = 0; i < positionButtons.size(); ++i)
    {
        const auto needsAddedNote = i == 3 && spec.addedNote == music::AddedNote::none;
        positionButtons[i].setToggleState (spec.inversion == (int) i, juce::dontSendNotification);
        positionButtons[i].setEnabled (! spec.isEmpty() && ! needsAddedNote);
        positionButtons[i].setTooltip (music::getPositionName ((int) i) + ": " + bassNotes[i] + " in the bass"
                                       + (i == 3 ? juce::String (", for a chord with a 7th or 9th added") : juce::String())
                                       + (spec.isEmpty() ? chooseFirst : needsAddedNote ? juce::String (" (choose an added note first)") : juce::String()));
    }

    const std::array<const char*, 3> octaveTips { "Down an octave", "In its usual octave", "Up an octave" };

    for (size_t i = 0; i < octaveButtons.size(); ++i)
    {
        octaveButtons[i].setToggleState (spec.octave == (int) i - 1, juce::dontSendNotification);
        octaveButtons[i].setEnabled (! spec.isEmpty());
        octaveButtons[i].setTooltip (octaveTips[i] + (spec.isEmpty() ? chooseFirst : juce::String()));
    }

    trebleButton.setToggleState (style.staff == Staff::treble, juce::dontSendNotification);
    bassButton.setToggleState (style.staff == Staff::bass, juce::dontSendNotification);
    chordTypeBox.setSelectedId ((int) style.type + 1, juce::dontSendNotification);

    // Half a measure in 2/4 or 4/4, or a third in 3/4, one, or two, which only a block or rolled
    // chord can last, held over them. A rhythm says how many measures it lasts.
    const auto melodic = music::isMelodic (style.type);
    const auto division = score.getDivision (chord, measure);
    chordLengthBox.clear (juce::dontSendNotification);

    if (score.canDivide (2, measure))
        chordLengthBox.addItem ("Half measure", halfMeasureId);

    if (score.canDivide (3, measure))
        chordLengthBox.addItem ("Third of a measure", thirdMeasureId);

    if (score.canDivide (4, measure))
        chordLengthBox.addItem ("Quarter measure", quarterMeasureId);

    chordLengthBox.addItem ("One measure", oneMeasureId);
    chordLengthBox.addItem ("Two measures", twoMeasuresId);
    chordLengthBox.setItemEnabled (halfMeasureId, ! style.rhythm.has_value());
    chordLengthBox.setItemEnabled (thirdMeasureId, ! style.rhythm.has_value());
    chordLengthBox.setItemEnabled (quarterMeasureId, ! style.rhythm.has_value());
    chordLengthBox.setItemEnabled (twoMeasuresId, ! melodic && ! style.rhythm.has_value());
    chordLengthBox.setSelectedId (division == 2 ? halfMeasureId : division == 3 ? thirdMeasureId : division == 4 ? quarterMeasureId : style.measures > 1 ? twoMeasuresId : oneMeasureId,
                                  juce::dontSendNotification);
    chordLengthBox.setEnabled (! style.rhythm.has_value());
    const auto parts = juce::String (score.canDivide (3, measure) ? "a third of a measure, leaving the rest for two more chords"
                                     : score.canDivide (4, measure) ? "half or a quarter of a measure, leaving the rest for more chords"
                                                           : "half a measure, leaving the other half for another chord");
    chordLengthBox.setTooltip (style.rhythm.has_value() ? "The rhythm says how many measures the chord lasts. Choose No Rhythm to choose a length."
                               : melodic ? "How long the chord lasts: " + parts + ", or one. Only block and rolled chords last two."
                                         : "How long the chord lasts: " + parts + ", one, or two");

    // The length the notes are, chosen or as the chord type makes them, with only lengths that
    // fit in the chord to choose from: whole notes in a 4/4 measure, half notes in half of it,
    // and dotted halves only in a 3/4 measure, which they fill.
    const auto chordLength = score.getChordSlots (chord, measure);
    const auto length = score.getChordNoteLength (chord, measure);
    auto selected = 0;
    noteLengthBox.clear (juce::dontSendNotification);

    for (size_t i = 0; i < noteLengths.size(); ++i)
    {
        const auto itemLength = noteLengths[i].first;

        // Dotted halves are only listed where they fill the chord.
        if (itemLength == 3 * Score::slotsPerBeat && itemLength != chordLength)
            continue;

        noteLengthBox.addItem (noteLengths[i].second, (int) i + 1);
        noteLengthBox.setItemEnabled ((int) i + 1, canChooseChordNoteLength (itemLength, chordLength));

        if (itemLength == length)
            selected = (int) i + 1;
    }

    noteLengthBox.setSelectedId (selected, juce::dontSendNotification);

    // A rhythm says how long the notes are instead. The chord's own is among those to choose
    // from, even if it isn't saved, or a saved one by its name is different now.
    rhythmChoices = savedRhythms;

    if (style.rhythm.has_value() && std::find (rhythmChoices.begin(), rhythmChoices.end(), *style.rhythm) == rhythmChoices.end())
        rhythmChoices.push_back (*style.rhythm);

    rhythmBox.clear (juce::dontSendNotification);
    rhythmBox.addItem ("No rhythm", 1);

    for (size_t i = 0; i < rhythmChoices.size(); ++i)
    {
        const auto& rhythm = rhythmChoices[i];
        const auto unsaved = i >= savedRhythms.size();
        rhythmBox.addItem ((rhythm.name.isNotEmpty() ? rhythm.name : juce::String ("Rhythm")) + (unsaved ? juce::String (" (this chord's)") : juce::String()), (int) i + 2);
    }

    const auto chosen = style.rhythm.has_value() ? std::find (rhythmChoices.begin(), rhythmChoices.end(), *style.rhythm) : rhythmChoices.end();
    rhythmBox.setSelectedId (chosen != rhythmChoices.end() ? (int) std::distance (rhythmChoices.begin(), chosen) + 2 : 1, juce::dontSendNotification);

    noteLengthBox.setEnabled (! style.rhythm.has_value() && style.measures == 1);
    noteLengthBox.setTooltip (style.rhythm.has_value() ? "The rhythm says how long the chord's notes are. Choose No Rhythm to choose a length."
                              : style.measures > 1 ? "A chord lasting two measures is held over both. Choose One measure to choose a length."
                                                   : "How long the chord's notes are: block and rolled chords play again in them, the others a note at a time");

    // A chord lasting half or a third of a measure isn't written in a rhythm.
    rhythmBox.setEnabled (division == 1);
    rhythmBox.setTooltip (division > 1 ? "A chord lasting part of a measure isn't written in a rhythm. Choose One measure for its length to choose one."
                                            : "A saved rhythm for the chord's notes to go in, in place of the note length, in as many measures as it takes");


    // The chord's tones, as the builder's chord tones table lists them
    const auto notes = score.getChordNotes (chord);

    if (notes.has_value())
    {
        juce::StringArray names, outside;

        for (const auto& tone : notes->tones)
        {
            names.add (tone.getNameWithOctave());

            if (! tone.inKey)
                outside.add (tone.getName());
        }

        nameLabel.setText (notes->name + (notes->inversion.has_value() ? controls::fromUTF8 (" \xc2\xb7 ") + music::getPositionName (*notes->inversion)
                                                                       : juce::String()),
                           juce::dontSendNotification);
        notesLabel.setText (names.joinIntoString ("  "), juce::dontSendNotification);
        fitLabel.setText (outside.isEmpty() ? "In key" : outside.joinIntoString (", ") + " outside key", juce::dontSendNotification);
        fitLabel.setColour (juce::Label::textColourId, outside.isEmpty() ? controls::secondaryText : controls::accent);
    }
    else
    {
        nameLabel.setText ("Choose a chord, or play its notes on the piano", juce::dontSendNotification);
        notesLabel.setText ({}, juce::dontSendNotification);
        fitLabel.setText ({}, juce::dontSendNotification);
    }

    const auto fromKeyboard = chord.keyboardNotes.has_value() && notes.has_value();
    keyboardNotesLabel.setVisible (fromKeyboard);

    if (fromKeyboard)
    {
        juce::StringArray names;

        for (const auto& tone : notes->tones)
            names.add (tone.getNameWithOctave());

        keyboardNotesLabel.setText ("Set on the keyboard: " + names.joinIntoString (" "), juce::dontSendNotification);
    }

    const auto* existing = score.getChord (part, measure, chordIndex);
    removeButton.setEnabled (existing != nullptr && (existing->hasNotes() || score.getDivision (*existing, measure) == 1));
    removeButton.setTooltip (! removeButton.isEnabled() ? "There's no chord here to take out"
                             : division > 1 ? "Take the chord out of its part of the measure, leaving rests, and the window open for a new one"
                                                 : "Take the chord out of the measure, leaving the window open for a new one");
    resized();
}

int ChordEditor::getIdealWidth() const
{
    return 340;
}

int ChordEditor::getIdealHeight() const
{
    // Enough for the keyboard notes too, which only show some of the time.
    return padding + rowHeight + gap
         + 3 * (rowHeight + gap) + 4 * (segmentHeight + gap)
         + sectionGap - gap + rowHeight + gap + rowHeight + gap + rowHeight
         + sectionGap + 3 * infoLineHeight + 34
         + sectionGap + buttonHeight + padding;
}

void ChordEditor::resized()
{
    auto bounds = getLocalBounds().reduced (padding);

    // Remove Chord on the left, and Done on the right, along the bottom
    auto bottomRow = bounds.removeFromBottom (buttonHeight);
    doneButton.setBounds (bottomRow.removeFromRight (90));
    removeButton.setBounds (bottomRow.removeFromLeft (116));

    // The title, with the chord type to its right
    auto titleRow = bounds.removeFromTop (rowHeight);
    chordTypeBox.setBounds (titleRow.removeFromRight (148));
    titleRow.removeFromRight (gap);
    title.setBounds (titleRow);

    bounds.removeFromTop (gap);

    auto qualityRow = bounds.removeFromTop (rowHeight);
    alterButton.setBounds (qualityRow.removeFromRight (40));
    qualityRow.removeFromRight (gap);
    majorButton.setBounds (qualityRow.removeFromLeft (qualityRow.getWidth() / 2));
    minorButton.setBounds (qualityRow);
    bounds.removeFromTop (gap);

    numeralBox.setBounds (bounds.removeFromTop (rowHeight));
    bounds.removeFromTop (gap);
    // The added note, with the flat beside it
    auto addedNoteRow = bounds.removeFromTop (rowHeight);
    sharpButton.setBounds (addedNoteRow.removeFromRight (44));
    flatButton.setBounds (addedNoteRow.removeFromRight (44));
    addedNoteRow.removeFromRight (gap);
    addedNoteBox.setBounds (addedNoteRow);
    bounds.removeFromTop (gap);

    // sus2 and sus4, under it
    auto susRow = bounds.removeFromTop (segmentHeight);
    susButtons[0].setBounds (susRow.removeFromLeft (susRow.getWidth() / 2));
    susButtons[1].setBounds (susRow);
    bounds.removeFromTop (gap);

    const auto layOutSegments = [&] (auto& buttons)
    {
        auto row = bounds.removeFromTop (segmentHeight);
        const auto width = row.getWidth() / (int) buttons.size();

        for (size_t i = 0; i < buttons.size(); ++i)
            (*buttons[i]).setBounds (i + 1 < buttons.size() ? row.removeFromLeft (width) : row);

        bounds.removeFromTop (gap);
    };

    std::array<juce::TextButton*, 4> positions { &positionButtons[0], &positionButtons[1], &positionButtons[2], &positionButtons[3] };
    std::array<juce::TextButton*, 3> octaves { &octaveButtons[0], &octaveButtons[1], &octaveButtons[2] };
    std::array<juce::TextButton*, 2> clefs { &trebleButton, &bassButton };
    layOutSegments (positions);
    layOutSegments (octaves);
    layOutSegments (clefs);

    bounds.removeFromTop (sectionGap - gap);
    auto chordLengthRow = bounds.removeFromTop (rowHeight);
    chordLengthLabel.setBounds (chordLengthRow.removeFromLeft (86));
    chordLengthBox.setBounds (chordLengthRow);
    bounds.removeFromTop (gap);
    auto lengthRow = bounds.removeFromTop (rowHeight);
    noteLengthLabel.setBounds (lengthRow.removeFromLeft (86));
    noteLengthBox.setBounds (lengthRow);
    bounds.removeFromTop (gap);
    auto rhythmRow = bounds.removeFromTop (rowHeight);
    rhythmLabel.setBounds (rhythmRow.removeFromLeft (86));
    rhythmBox.setBounds (rhythmRow);
    bounds.removeFromTop (sectionGap);

    nameLabel.setBounds (bounds.removeFromTop (infoLineHeight));
    notesLabel.setBounds (bounds.removeFromTop (infoLineHeight));
    fitLabel.setBounds (bounds.removeFromTop (infoLineHeight));

    if (keyboardNotesLabel.isVisible())
        keyboardNotesLabel.setBounds (bounds.removeFromTop (34));
}

//==============================================================================
ChordWindow::ChordWindow (std::unique_ptr<ChordEditor> editorToShow, std::function<void()> onClose)
    : DocumentWindow (editorToShow->getTitle(),
                      juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                      DocumentWindow::closeButton),
      editor (*editorToShow),
      onCloseButtonPressed (std::move (onClose))
{
    setUsingNativeTitleBar (true);
    setContentOwned (editorToShow.release(), true);
    setResizable (false, false);

    // It stays in front of the main window, whose staff and piano can still be used with it open.
    setAlwaysOnTop (true);
}

void ChordWindow::closeButtonPressed()
{
    // Call a copy, as the callback is likely to delete this window, and the original with it.
    const auto callback = onCloseButtonPressed;
    callback();
}
