#include "DynamicPicker.h"

#include "Controls.h"

namespace
{
    constexpr float glyphStaffSpace = 6.5f;     // the dynamics are drawn as if on a staff this size
    constexpr int gap = 3;

    /** What a dynamic asks for, in plain words. */
    juce::String getMeaning (music::Dynamic dynamic)
    {
        switch (dynamic)
        {
            case music::Dynamic::ppp: return "as soft as can be";
            case music::Dynamic::pp:  return "very soft";
            case music::Dynamic::p:   return "soft";
            case music::Dynamic::mp:  return "fairly soft";
            case music::Dynamic::mf:  return "fairly loud";
            case music::Dynamic::f:   return "loud";
            case music::Dynamic::ff:  return "very loud";
            case music::Dynamic::fff: return "as loud as can be";
        }

        return {};
    }

    /** A button's tooltip, in two lines at most: what it marks, and how to mark it. */
    juce::String describe (music::Marking marking)
    {
        if (const auto* dynamic = std::get_if<music::Dynamic> (&marking))
            return music::getDynamicMark (*dynamic) + " (" + music::getDynamicName (*dynamic) + "): " + getMeaning (*dynamic) + ", velocity "
                   + juce::String (music::getDynamicVelocity (*dynamic)) + ". Click the staves to mark it, and click its mark to remove it.";

        if (std::get_if<music::Repeat> (&marking) != nullptr && std::get<music::Repeat> (marking) == music::Repeat::endings)
            return "First and second endings: click where the first starts; a copy goes after it as the second. Click one to remove both.";

        if (const auto* repeat = std::get_if<music::Repeat> (&marking))
            return *repeat == music::Repeat::start
                       ? juce::String ("Start repeat: click a measure to start a passage that plays twice, in every instrument, or click one to remove it.")
                       : juce::String ("End repeat: click a measure to end a passage that plays twice, in every instrument, or click one to remove it.");

        if (const auto* tempo = std::get_if<music::Tempo> (&marking))
            return *tempo == music::Tempo::ritardando
                       ? juce::String ("rit. (ritardando): slowing down steadily, by a quarter each measure, until an a tempo or a repeat sign. Click a beat on the staves to mark it, or click one to remove it.")
                       : juce::String ("a tempo: back to the tempo set, after a rit. Click a beat on the staves to mark it, or click one to remove it.");

        if (std::holds_alternative<music::TimeSignature> (marking))
            return "Change of time signature: choose 2/4, 3/4 or 4/4, then click a measure to change to it there, in every instrument, until the next change. "
                   "Click a change to take it out.";

        if (const auto* articulation = std::get_if<music::Articulation> (&marking))
            return *articulation == music::Articulation::tenuto
                       ? juce::String ("Tenuto: the note is held a little longer than written, and played a little louder. Click a note to mark it, or click one to remove it.")
                 : *articulation == music::Articulation::staccato
                       ? juce::String ("Staccato: the note is played short and detached, as with staccato under Notes. Click a note to mark it, or click one to remove it.")
                       : juce::String ("Accent: the note is played a dynamic louder, mf as f. Click a note to mark it, or click one to remove it.");

        if (std::holds_alternative<music::Roll> (marking))
            return "Rolled chord: the notes are played one after another, from the bottom up. Click a chord to roll all its notes, on both staves, "
                   "or drag up or down over it to roll only the notes you drag over. Click one to remove it.";

        if (std::holds_alternative<music::Fermata> (marking))
            return "Fermata: the note or rest under it is held half as long again, every instrument waiting for it. Click a note or rest to mark it, or click one to remove it.";

        if (std::holds_alternative<music::Slur> (marking))
            return "Slur: its notes are played legato, and the last a little detached. Drag from one note to another on a staff to mark one, or click one to remove it.";

        if (std::holds_alternative<music::Pedal> (marking))
            return "Sustain pedal, which holds notes on: click under an instrument's lower staff to put it down, and again to lift it.";

        return std::get<music::Hairpin> (marking) == music::Hairpin::crescendo
                   ? "Crescendo: getting louder. Drag along the staves to mark one, drag its end to stretch it, or click it to remove it."
                   : "Decrescendo: getting softer. Drag along the staves to mark one, drag its end to stretch it, or click it to remove it.";
    }
}

DynamicPicker::DynamicPicker()
    : glyphs (glyphStaffSpace)
{
    for (size_t i = 0; i < buttons.size(); ++i)
    {
        const auto numDynamics = music::allDynamics.size();
        const auto shown = i < numDynamics ? music::Marking (music::allDynamics[i])
                         : i == numDynamics ? music::Marking (music::Hairpin::crescendo)
                         : i == numDynamics + 1 ? music::Marking (music::Hairpin::decrescendo)
                         : i == numDynamics + 2 ? music::Marking (music::Slur::slur)
                         : i == numDynamics + 3 ? music::Marking (music::Pedal::sustain)
                         : i == numDynamics + 4 ? music::Marking (music::Repeat::start)
                         : i == numDynamics + 5 ? music::Marking (music::Repeat::end)
                         : i == numDynamics + 6 ? music::Marking (music::Repeat::endings)
                         : i == numDynamics + 7 ? music::Marking (music::Fermata::fermata)
                         : i == numDynamics + 8 ? music::Marking (music::Tempo::ritardando)
                         : i == numDynamics + 9 ? music::Marking (music::Tempo::aTempo)
                         : i == numDynamics + 10 ? music::Marking (music::TimeSignature::fourFour)
                         : i == numDynamics + 11 ? music::Marking (music::Articulation::tenuto)
                         : i == numDynamics + 12 ? music::Marking (music::Articulation::staccato)
                         : i == numDynamics + 13 ? music::Marking (music::Articulation::accent)
                                                 : music::Marking (music::Roll::rolled);
        auto& button = buttons[i];
        button = std::make_unique<MarkingButton> (glyphs, shown);
        button->setTooltip (describe (shown));
        button->setWantsKeyboardFocus (false);
        button->onClick = [this, b = button.get()]
        {
            // The time signature asks which first, unless it's chosen, when a click lets it go.
            if (std::holds_alternative<music::TimeSignature> (b->marking) && choice != b->marking)
            {
                b->setToggleState (false, juce::dontSendNotification);
                chooseTimeSignature (*b);
                return;
            }

            setChoice (choice == b->marking ? std::nullopt : std::optional (b->marking));

            if (onChange != nullptr)
                onChange (choice);
        };
        addAndMakeVisible (*button);
    }

    showGroup (Group::dynamics);
}

void DynamicPicker::setChoice (std::optional<music::Marking> newChoice)
{
    choice = newChoice;

    for (auto& button : buttons)
    {
        // The time signature button shows the one chosen.
        if (newChoice.has_value() && std::holds_alternative<music::TimeSignature> (*newChoice) && std::holds_alternative<music::TimeSignature> (button->marking))
        {
            button->marking = *newChoice;
            button->repaint();
        }

        button->setToggleState (button->marking == choice, juce::dontSendNotification);
    }
}

void DynamicPicker::chooseTimeSignature (MarkingButton& button)
{
    /** The box's three buttons, under a heading, the one shown on the button highlighted */
    struct Chooser final : public juce::Component
    {
        Chooser (DynamicPicker& pickerToUse, music::TimeSignature current)
            : picker (pickerToUse)
        {
            heading.setText ("Change the time signature to", juce::dontSendNotification);
            heading.setFont (juce::FontOptions (13.0f));
            heading.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (heading);

            for (auto timeSignature : { music::TimeSignature::twoFour, music::TimeSignature::threeFour, music::TimeSignature::fourFour })
            {
                auto* option = options.add (std::make_unique<MarkingButton> (picker.glyphs, timeSignature));
                option->setTooltip (juce::String ((int) timeSignature) + "/4: " + juce::String ((int) timeSignature) + " quarter-note beats a measure");
                option->setToggleState (timeSignature == current, juce::dontSendNotification);
                option->setWantsKeyboardFocus (false);
                option->onClick = [this, timeSignature]
                {
                    auto& owner = picker;

                    if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                        box->dismiss();

                    owner.setChoice (music::Marking (timeSignature));

                    if (owner.onChange != nullptr)
                        owner.onChange (owner.choice);
                };
                addAndMakeVisible (option);
            }

            setSize (3 * buttonWidth + 2 * gap + 24, 24 + buttonHeight + 14);
        }

        void resized() override
        {
            auto bounds = getLocalBounds().reduced (6);
            heading.setBounds (bounds.removeFromTop (20));
            bounds.removeFromTop (4);
            auto x = (getWidth() - (3 * buttonWidth + 2 * gap)) / 2;

            for (auto* option : options)
            {
                option->setBounds (x, bounds.getY(), buttonWidth, buttonHeight);
                x += buttonWidth + gap;
            }
        }

        DynamicPicker& picker;
        juce::Label heading;
        juce::OwnedArray<MarkingButton> options;
    };

    auto chooser = std::make_unique<Chooser> (*this, std::get<music::TimeSignature> (button.marking));
    auto* parent = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::move (chooser), parent->getLocalArea (&button, button.getLocalBounds()), parent);
}

DynamicPicker::Group DynamicPicker::getGroup (const music::Marking& marking)
{
    return std::holds_alternative<music::Repeat> (marking)                                                   ? Group::flow
         : std::holds_alternative<music::Tempo> (marking) || std::holds_alternative<music::TimeSignature> (marking) ? Group::tempo
         : std::holds_alternative<music::Fermata> (marking) || std::holds_alternative<music::Articulation> (marking)
               || std::holds_alternative<music::Roll> (marking)                                                    ? Group::articulation
         : std::holds_alternative<music::Pedal> (marking)                                                    ? Group::pedal
                                                                                                             : Group::dynamics;
}

void DynamicPicker::showGroup (Group group)
{
    shownGroup = group;

    for (auto& button : buttons)
        button->setVisible (getGroup (button->marking) == group);

    setSize (getIdealBounds().getWidth(), getIdealBounds().getHeight());
    resized();
}

juce::Rectangle<int> DynamicPicker::getIdealBounds() const
{
    // The dynamics have the hairpins a little apart after them, and the slur a little apart after
    // those; the tempo marks have the time signature a little apart after them; and the fermata
    // has the articulations a little apart after it.
    auto width = 0;

    for (const auto& button : buttons)
        if (getGroup (button->marking) == shownGroup)
            width += (width > 0 ? gap + (startsSubgroup (button->marking) ? groupGap : 0) : 0) + buttonWidth;

    return { width, buttonHeight };
}

bool DynamicPicker::startsSubgroup (const music::Marking& marking)
{
    return (std::holds_alternative<music::Hairpin> (marking) && std::get<music::Hairpin> (marking) == music::Hairpin::crescendo)
        || std::holds_alternative<music::Slur> (marking)
        || std::holds_alternative<music::TimeSignature> (marking)
        || (std::holds_alternative<music::Articulation> (marking) && std::get<music::Articulation> (marking) == music::Articulation::tenuto);
}

void DynamicPicker::resized()
{
    auto x = 0;

    for (const auto& button : buttons)
    {
        if (getGroup (button->marking) != shownGroup)
            continue;

        if (x > 0 && startsSubgroup (button->marking))
            x += groupGap;

        button->setBounds (x, 0, buttonWidth, buttonHeight);
        x += buttonWidth + gap;
    }
}

//==============================================================================
DynamicPicker::MarkingButton::MarkingButton (const MusicGlyphs& glyphsToUse, music::Marking markingToShow)
    : juce::Button ({}),
      glyphs (glyphsToUse),
      marking (markingToShow)
{
}

void DynamicPicker::MarkingButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto ink = controls::drawSymbolButtonTile (g, *this, highlighted, down);
    const auto centre = getLocalBounds().toFloat().getCentre();
    g.setColour (ink);

    // A dynamic's letters centred across the button, and their middles halfway down
    if (const auto* dynamic = std::get_if<music::Dynamic> (&marking))
    {
        const auto glyph = Smufl::dynamics[(size_t) *dynamic];
        const auto glyphBounds = glyphs.getPath (glyph).getBounds();
        glyphs.draw (g, glyph, { centre.x - glyphBounds.getCentreX(), centre.y + 0.45f * glyphStaffSpace });
        return;
    }

    // The endings: two brackets side by side, numbered 1 and 2, the first closed and the second open
    if (std::get_if<music::Repeat> (&marking) != nullptr && std::get<music::Repeat> (marking) == music::Repeat::endings)
    {
        const auto area = getLocalBounds().toFloat().reduced (5.0f, 8.0f);
        const auto half = area.getWidth() / 2.0f;
        g.setFont (juce::FontOptions (9.5f, juce::Font::bold));

        for (int ending = 1; ending <= 2; ++ending)
        {
            const auto left = area.getX() + (float) (ending - 1) * half;
            const auto right = left + half - (ending == 1 ? 1.5f : 0.0f);
            g.fillRect (juce::Rectangle<float> (left, area.getY(), right - left, 1.2f));
            g.fillRect (juce::Rectangle<float> (left, area.getY(), 1.2f, area.getHeight() * 0.7f));

            if (ending == 1)
                g.fillRect (juce::Rectangle<float> (right - 1.2f, area.getY(), 1.2f, area.getHeight() * 0.7f));

            g.drawText (juce::String (ending), juce::Rectangle<float> (left + 2.5f, area.getY() + 1.5f, half - 3.0f, area.getHeight() - 1.5f),
                        juce::Justification::centredLeft, false);
        }

        return;
    }

    // A repeat sign: a thick line, a thin one and two dots, the dots inside the repeated passage
    if (const auto* repeat = std::get_if<music::Repeat> (&marking))
    {
        const auto start = *repeat == music::Repeat::start;
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (14.0f, 0.62f * (float) getHeight());
        const auto direction = start ? 1.0f : -1.0f;
        const auto thickX = start ? area.getX() : area.getRight() - 3.0f;
        const auto thinX = start ? area.getX() + 5.0f : area.getRight() - 6.2f;
        const auto dotX = start ? area.getX() + 10.0f : area.getRight() - 10.0f;

        g.fillRect (juce::Rectangle<float> (thickX, area.getY(), 3.0f, area.getHeight()));
        g.fillRect (juce::Rectangle<float> (thinX, area.getY(), 1.2f, area.getHeight()));

        for (auto dy : { -0.17f, 0.17f })
            g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre ({ dotX + direction * 0.5f, area.getCentreY() + dy * area.getHeight() }));

        return;
    }

    // An articulation: a quarter note's head, with the tenuto's line, the staccato's dot or the
    // accent's wedge over it
    if (const auto* articulation = std::get_if<music::Articulation> (&marking))
    {
        const auto head = glyphs.getPath (Smufl::noteheadBlack).getBounds();
        glyphs.draw (g, Smufl::noteheadBlack, { centre.x - head.getCentreX(), centre.y + 0.8f * glyphStaffSpace - head.getCentreY() });

        const auto glyph = *articulation == music::Articulation::tenuto ? Smufl::articTenutoAbove
                         : *articulation == music::Articulation::staccato ? Smufl::articStaccatoAbove
                                                                          : Smufl::articAccentAbove;
        const auto mark = glyphs.getPath (glyph).getBounds();
        glyphs.draw (g, glyph, { centre.x - mark.getCentreX(), centre.y - 0.9f * glyphStaffSpace - mark.getCentreY() });
        return;
    }

    // A rolled chord: the wavy line, upright, beside three noteheads stacked up
    if (std::holds_alternative<music::Roll> (marking))
    {
        const auto& segment = glyphs.getPath (Smufl::wiggleArpeggiatoUp);
        const auto segmentLength = 1.02f * glyphStaffSpace;
        const auto bottom = centre.y + 1.5f * segmentLength;

        for (int i = 0; i < 3; ++i)
            g.fillPath (segment, juce::AffineTransform::rotation (-juce::MathConstants<float>::halfPi)
                                     .translated (centre.x - 0.6f * glyphStaffSpace, bottom - (float) i * segmentLength));

        const auto head = glyphs.getPath (Smufl::noteheadBlack).getBounds();

        for (auto dy : { -1.0f, 0.0f, 1.0f })
            glyphs.draw (g, Smufl::noteheadBlack, { centre.x + 0.4f * glyphStaffSpace - head.getX(), centre.y + dy * glyphStaffSpace - head.getCentreY() });

        return;
    }

    // A fermata: the arc with its dot, centred across the button and halfway down
    if (std::holds_alternative<music::Fermata> (marking))
    {
        const auto glyphBounds = glyphs.getPath (Smufl::fermataAbove).getBounds();
        glyphs.draw (g, Smufl::fermataAbove, centre - glyphBounds.getCentre());
        return;
    }

    // A time signature: its two numbers, one over the other
    if (const auto* timeSignature = std::get_if<music::TimeSignature> (&marking))
    {
        for (auto [digit, dy] : { std::pair { (int) *timeSignature, -1.0f }, { 4, 1.0f } })
        {
            const auto glyph = (juce::juce_wchar) (Smufl::timeSig0 + digit);
            const auto glyphBounds = glyphs.getPath (glyph).getBounds();
            glyphs.draw (g, glyph, { centre.x - glyphBounds.getCentreX(), centre.y + dy * glyphStaffSpace - glyphBounds.getCentreY() });
        }

        return;
    }

    // A tempo mark: its words, in italics
    if (const auto* tempo = std::get_if<music::Tempo> (&marking))
    {
        g.setFont (juce::FontOptions (*tempo == music::Tempo::ritardando ? 13.0f : 10.5f, juce::Font::bold | juce::Font::italic));
        g.drawText (music::getTempoText (*tempo), getLocalBounds().reduced (1, 0), juce::Justification::centred, false);
        return;
    }

    // A slur: an arch, thickest in the middle
    if (std::holds_alternative<music::Slur> (marking))
    {
        const auto halfWidth = 0.32f * (float) getWidth(), rise = 0.24f * (float) getHeight();
        const juce::Point<float> left (centre.x - halfWidth, centre.y + rise / 2.0f), right (centre.x + halfWidth, centre.y + rise / 2.0f);
        juce::Path arch;
        arch.startNewSubPath (left);
        arch.quadraticTo ({ centre.x, centre.y - 1.5f * rise }, right);
        arch.quadraticTo ({ centre.x, centre.y - 1.5f * rise + 3.0f }, left);
        arch.closeSubPath();
        g.fillPath (arch);
        return;
    }

    // The pedal: a line with ticks up at each end, where it goes down and comes up
    if (std::holds_alternative<music::Pedal> (marking))
    {
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre (0.64f * (float) getWidth(), 0.36f * (float) getHeight());
        juce::Path bracket;
        bracket.startNewSubPath (area.getTopLeft());
        bracket.lineTo (area.getBottomLeft());
        bracket.lineTo (area.getBottomRight());
        bracket.lineTo (area.getTopRight());
        g.strokePath (bracket, juce::PathStrokeType (1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
        return;
    }

    // A hairpin: two lines meeting at one end and opening out at the other
    const auto crescendo = std::get<music::Hairpin> (marking) == music::Hairpin::crescendo;
    const auto halfWidth = 0.32f * (float) getWidth(), halfOpening = 0.2f * (float) getHeight();
    const auto point = juce::Point<float> (crescendo ? centre.x - halfWidth : centre.x + halfWidth, centre.y);
    const auto openX = crescendo ? centre.x + halfWidth : centre.x - halfWidth;

    juce::Path wedge;
    wedge.startNewSubPath (openX, centre.y - halfOpening);
    wedge.lineTo (point);
    wedge.lineTo (openX, centre.y + halfOpening);
    g.strokePath (wedge, juce::PathStrokeType (1.4f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
}
