#include "Recorder.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
    constexpr int middleC = 60;

    /** The written length nearest to a number of slots, no longer than the room there is: a
        whole, dotted half, half, dotted quarter, quarter, dotted eighth, eighth or 16th note. Halfway
        between two, it's the shorter.
    */
    int getNearestLength (int slots, int room)
    {
        auto nearest = 0;

        constexpr auto beat = Score::slotsPerBeat;

        for (auto length : { beat / 4, beat / 2, 3 * beat / 4, beat, 3 * beat / 2, 2 * beat, 3 * beat, 4 * beat })
            if (length <= room && (nearest == 0 || std::abs (length - slots) < std::abs (nearest - slots)))
                nearest = length;

        return nearest > 0 ? nearest : Score::fitNoteLength (slots, room);
    }

    double toBeats (int slots) { return (double) slots / Score::slotsPerBeat; }
}

Recorder::Recorder (Piece& pieceToUse)
    : piece (pieceToUse)
{
}

int Recorder::getScoreSlots (const Score& score)
{
    auto slots = 0;

    for (auto measure : score.getPerformanceOrder())
        slots += score.getSlotsPerMeasure (measure);

    return slots;
}

void Recorder::keyDown (int midiNote, int page, double beat, int partId)
{
    // A key that's somehow still down is let go of first.
    keyUp (midiNote, page, beat);

    if (! juce::isPositiveAndBelow (page, piece.getNumPages()))
        return;

    const auto start = (int) std::lround (beat * Score::slotsPerBeat / grid) * grid;
    const auto staff = midiNote >= middleC ? Staff::treble : Staff::bass;

    if (start >= getScoreSlots (piece.getPage (page)))
        return;

    held.push_back ({ midiNote, partId, staff, page, beat, start, {} });
}

void Recorder::keyUp (int midiNote, int page, double beat)
{
    const auto key = std::find_if (held.begin(), held.end(), [midiNote] (const HeldKey& k) { return k.midiNote == midiNote; });

    if (key == held.end())
        return;

    auto released = *key;
    held.erase (key);

    if (page == released.page)
        cutLegato (released, (int) std::lround (beat * Score::slotsPerBeat / grid) * grid);

    write (released, page == released.page ? beat : -1.0);
}

void Recorder::finish (std::optional<std::pair<int, double>> pageAndBeat)
{
    auto keys = held;

    // Legato into one another, as they would have been let go of then
    for (auto& key : keys)
        if (pageAndBeat.has_value() && pageAndBeat->first == key.page)
            cutLegato (key, (int) std::lround (pageAndBeat->second * Score::slotsPerBeat / grid) * grid);

    held.clear();

    for (const auto& key : keys)
        write (key, pageAndBeat.has_value() && pageAndBeat->first == key.page ? pageAndBeat->second : -1.0);

    // The next recording's keys don't make chords with these.
    written.clear();
}

void Recorder::cutLegato (HeldKey& key, int endSlot) const
{
    for (const auto& next : held)
        if (next.page == key.page && next.partId == key.partId && next.staff == key.staff && next.start > key.start
            && endSlot - next.start <= grid)
            key.cut = juce::jmin (key.cut.value_or (next.start), next.start);
}

void Recorder::write (const HeldKey& key, double endBeat)
{
    if (! juce::isPositiveAndBelow (key.page, piece.getNumPages()))
        return;

    auto& score = piece.getPage (key.page);
    const auto part = score.findPart (key.partId);
    const auto pitch = music::spellMidiNote (score.getKey(), key.midiNote);

    if (part < 0 || pitch.step < 0)
        return;

    const auto scoreSlots = getScoreSlots (score);

    // Which measure as it's written each measure as it's played is, and where each played one
    // starts, in 64ths, each as long as its time signature makes it
    const auto order = score.getPerformanceOrder();
    std::vector<int> playedStarts { 0 };

    for (auto measure : order)
        playedStarts.push_back (playedStarts.back() + score.getSlotsPerMeasure (measure));

    const auto playedIndex = [&] (int at)
    {
        const auto after = std::upper_bound (playedStarts.begin(), playedStarts.end() - 1, at);
        return juce::jlimit (0, (int) order.size() - 1, (int) std::distance (playedStarts.begin(), after) - 1);
    };

    const auto writtenMeasure = [&] (int at) { return order[(size_t) playedIndex (at)]; };
    const auto slotIn = [&] (int at) { return at - playedStarts[(size_t) playedIndex (at)]; };
    const auto barlineAfter = [&] (int at) { return playedStarts[(size_t) playedIndex (at) + 1]; };

    // A note's at least a 16th, and stops where the next note on its staff starts, or the score ends.
    auto end = endBeat < key.beat ? scoreSlots : (int) std::lround (endBeat * Score::slotsPerBeat / grid) * grid;
    end = juce::jmin (juce::jmax (end, key.start + grid), key.cut.value_or (scoreSlots), scoreSlots);

    // It stops where the music goes back for a repeat, too, as there's nowhere to tie it to.
    for (auto barline = barlineAfter (key.start); barline < end; barline = barlineAfter (barline))
    {
        if (writtenMeasure (barline) != writtenMeasure (barline - 1) + 1)
        {
            end = barline;
            break;
        }
    }

    // The notes it's written as, by where they start and how long they are, in 64ths from the start
    // of the score, and the voice each went in
    std::vector<std::tuple<int, int, int>> notes;
    WrittenKey thisKey { key.partId, key.staff, key.page, key.start, {} };

    // A key that went down with it, which it makes a chord with
    const auto partner = std::find_if (written.begin(), written.end(), [&] (const WrittenKey& other)
    {
        return other.partId == key.partId && other.staff == key.staff && other.page == key.page && other.start == key.start;
    });

    for (auto at = key.start; at < end;)
    {
        const auto measure = writtenMeasure (at);
        const auto slot = slotIn (at);
        const auto barline = barlineAfter (at);
        const auto lastMeasure = end <= barline;
        int length = 0;

        if (! lastMeasure)
        {
            // Up to the barline exactly, to tie across it
            length = Score::fitNoteLength (barline - at, barline - at);
        }
        else
        {
            // The last part of the note can be written a little longer than it was held, but not
            // over the next note on the staff.
            auto room = juce::jmin (barline, key.cut.value_or (barline));

            for (auto later = end; later < room; later += grid)
                if (! score.getNotes (part, key.staff, measure, toBeats (slotIn (later))).empty()
                    || ! score.getNotes (part, key.staff, measure, toBeats (slotIn (later)), 1).empty())
                    room = later;

            length = getNearestLength (end - at, room - at);
        }

        // A measure whose chord has the staff is left alone, and nothing's tied across it.
        if (score.chordUsesStaff (part, measure, key.staff))
        {
            at = barline;
            continue;
        }

        // With a key that went down with it, in its voice, as a chord, as long as this; or in the
        // voice it goes in as played
        Note note { key.staff, measure, toBeats (slot), pitch, part, toBeats (length) };
        std::optional<int> voice;

        if (partner != written.end())
            for (const auto& [partnerMeasure, partnerSlot, partnerVoice] : partner->notes)
                if (partnerMeasure == measure && partnerSlot == slot)
                    voice = partnerVoice;

        if (voice.has_value())
        {
            note.voice = *voice;
            score.addNote (note);
        }
        else
        {
            voice = score.addNoteInItsVoice (note, true);
        }

        // Where it went in the end, if it's there
        for (int each = 0; each < Score::numVoices; ++each)
            if (const auto& there = score.getNotes (part, key.staff, measure, toBeats (slot), each);
                std::find (there.begin(), there.end(), pitch) != there.end())
                voice = each;

        notes.push_back ({ at, length, voice.value_or (0) });
        thisKey.notes.push_back ({ measure, slot, voice.value_or (0) });

        // In its last measure, it's the one note, however long it's written.
        if (lastMeasure)
            break;

        at += length;
    }

    // Tied across the barlines, where its notes are in one voice
    for (size_t i = 1; i < notes.size(); ++i)
    {
        const auto [from, fromLength, fromVoice] = notes[i - 1];
        const auto [to, toLength, toVoice] = notes[i];
        const auto fromMeasure = writtenMeasure (from), toMeasure = writtenMeasure (to);
        const auto fromBeat = toBeats (slotIn (from)), toBeat = toBeats (slotIn (to));

        if (from + fromLength == to && fromVoice == toVoice && ! score.isTied (part, key.staff, fromMeasure, fromBeat, pitch, fromVoice))
            score.toggleTie (part, key.staff, fromMeasure, fromBeat, toMeasure, toBeat, pitch, fromVoice);
    }

    written.push_back (std::move (thisKey));
}
