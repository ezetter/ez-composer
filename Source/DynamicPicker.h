#pragma once

#include "Music.h"
#include "MusicGlyphs.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>

/** Small buttons, side by side, showing the dynamics from ppp to fff, then a crescendo and a
    decrescendo hairpin, then a slur, then the sustain pedal, then start and end repeat signs and
    first and second endings, then a fermata, rit. and a tempo, then the time signatures 2/4, 3/4
    and 4/4, for choosing one for the score to mark. Clicking the chosen one again goes back to
    none. Only one group shows at a time: the dynamics, hairpins and slur, the repeat signs and
    endings, the fermata and tempo marks, the time signatures, or the pedal.
*/
class DynamicPicker final : public juce::Component
{
public:
    DynamicPicker();

    /** The dynamic, hairpin, slur or other marking chosen, if any. */
    std::optional<music::Marking> getChoice() const noexcept { return choice; }

    /** Chooses a dynamic or hairpin, or none, without calling onChange. */
    void setChoice (std::optional<music::Marking>);

    /** Called when a button's clicked, with what's chosen now, or none. */
    std::function<void (std::optional<music::Marking>)> onChange;

    /** The groups of buttons, one shown at a time */
    enum class Group { dynamics, flow, tempo, timeSignature, pedal };

    /** The group a marking's button is in */
    static Group getGroup (const music::Marking&);

    /** Shows only one group's buttons, from the left, and fits the picker to them. */
    void showGroup (Group);
    Group getShownGroup() const noexcept { return shownGroup; }

    /** The size the buttons shown need, side by side. */
    juce::Rectangle<int> getIdealBounds() const;

    void resized() override;

    static constexpr int buttonWidth = 36, buttonHeight = 28;      // wide enough for ppp and fff
    static constexpr int groupGap = 8;                              // more space between the dynamics, the hairpins and the slur, and between the fermata and the tempo marks

private:
    /** A button showing a dynamic or a hairpin. */
    struct MarkingButton final : public juce::Button
    {
        MarkingButton (const MusicGlyphs&, music::Marking);

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

        const MusicGlyphs& glyphs;
        const music::Marking marking;
    };

    MusicGlyphs glyphs;
    std::array<std::unique_ptr<MarkingButton>, music::allDynamics.size() + 13> buttons;
    std::optional<music::Marking> choice;
    Group shownGroup = Group::dynamics;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DynamicPicker)
};
