#include "Score.h"

#include "MeasureContent.h"

#include <algorithm>
#include <limits>

namespace
{
    std::vector<int> getMidiNotes (const music::Chord& chord)
    {
        std::vector<int> midiNotes;

        for (const auto& tone : chord.tones)
            if (std::find (midiNotes.begin(), midiNotes.end(), tone.midi) == midiNotes.end())
                midiNotes.push_back (tone.midi);

        return midiNotes;
    }

    bool comesBefore (const music::Pitch& a, const music::Pitch& b)
    {
        return a.step != b.step ? a.step < b.step : a.alter < b.alter;
    }
}

Score::Score()
{
    for (int part = 0; part < initialParts; ++part)
        parts.push_back ({ nextPartId++ });
}

//==============================================================================
int Score::addPart()
{
    Part part { nextPartId++ };
    part.measures.resize ((size_t) getNumMeasures());
    parts.push_back (std::move (part));
    sendSynchronousChangeMessage();
    return getNumParts() - 1;
}

void Score::removePart (int part)
{
    if (getNumParts() <= 1 || ! juce::isPositiveAndBelow (part, getNumParts()))
        return;

    parts.erase (parts.begin() + part);
    sendSynchronousChangeMessage();
}

int Score::findPart (int id) const noexcept
{
    for (size_t part = 0; part < parts.size(); ++part)
        if (parts[part].id == id)
            return (int) part;

    return -1;
}

std::vector<int> Score::getPartIds() const
{
    std::vector<int> ids;

    for (const auto& part : parts)
        ids.push_back (part.id);

    return ids;
}

void Score::matchParts (const Score& other)
{
    if (getPartIds() == other.getPartIds())
        return;

    // Counted before any parts are moved out of the way
    const auto numMeasures = (size_t) getNumMeasures();
    std::vector<Part> matched;

    for (const auto& otherPart : other.parts)
    {
        if (const auto existing = findPart (otherPart.id); existing >= 0)
        {
            matched.push_back (std::move (parts[(size_t) existing]));
        }
        else
        {
            Part part { otherPart.id };
            part.measures.resize (numMeasures);
            part.alternateStaff = otherPart.alternateStaff;
            matched.push_back (std::move (part));
        }
    }

    parts = std::move (matched);
    nextPartId = juce::jmax (nextPartId, other.nextPartId);
    sendSynchronousChangeMessage();
}

void Score::takePartIdsFrom (const Score& other)
{
    for (size_t part = 0; part < parts.size() && part < other.parts.size(); ++part)
        parts[part].id = other.parts[part].id;

    nextPartId = juce::jmax (nextPartId, other.nextPartId);
}

void Score::copyFrom (const Score& other)
{
    parts = other.parts;
    repeats = other.repeats;
    nextPartId = other.nextPartId;
    keyIndex = other.keyIndex;
    minor = other.minor;
    openingBeatsPerMeasure = other.openingBeatsPerMeasure;
    beatsPerMinute = other.beatsPerMinute;
    name = other.name;
    sendSynchronousChangeMessage();
}

void Score::makeBlankPageLike (const Score& other)
{
    parts.clear();

    for (const auto& otherPart : other.parts)
    {
        Part part { otherPart.id };
        part.alternateStaff = otherPart.alternateStaff;
        parts.push_back (std::move (part));
    }

    repeats.assign (initialMeasures, {});
    nextPartId = other.nextPartId;
    keyIndex = other.keyIndex;
    minor = other.minor;
    openingBeatsPerMeasure = other.openingBeatsPerMeasure;
    beatsPerMinute = other.beatsPerMinute;
    name = {};
    sendSynchronousChangeMessage();
}

juce::String Score::tidyName (const juce::String& newName)
{
    return newName.replaceCharacters ("\r\n\t", "   ").trim().substring (0, maxNameLength).trimEnd();
}

void Score::setName (const juce::String& newName)
{
    if (const auto tidied = tidyName (newName); tidied != name)
    {
        name = tidied;
        sendSynchronousChangeMessage();
    }
}

Score::Measure& Score::getMeasure (int part, int measure)
{
    return parts[(size_t) part].measures[(size_t) measure];
}

const Score::Measure& Score::getMeasure (int part, int measure) const
{
    return parts[(size_t) part].measures[(size_t) measure];
}

music::Key Score::getKey() const
{
    const auto signature = music::getMajorKeys()[(size_t) keyIndex];
    return { minor ? music::getRelativeMinor (signature) : signature, minor };
}

music::Spelling Score::getTonic() const
{
    return getKey().tonic;
}

void Score::setMinor (bool shouldBeMinor)
{
    if (shouldBeMinor == minor)
        return;

    // The key in the other mode with the same tonic, or else the same pitch
    const auto tonic = getTonic();
    const auto& keys = music::getMajorKeys();
    const auto tonicIn = [shouldBeMinor] (music::Spelling key) { return shouldBeMinor ? music::getRelativeMinor (key) : key; };
    auto newIndex = -1;

    for (size_t i = 0; i < keys.size() && newIndex < 0; ++i)
        if (tonicIn (keys[i]) == tonic)
            newIndex = (int) i;

    for (size_t i = 0; i < keys.size() && newIndex < 0; ++i)
        if (tonicIn (keys[i]).getPitchClass() == tonic.getPitchClass())
            newIndex = (int) i;

    // The same tonic in the other mode: the chords keep their notes.
    const auto oldKey = getKey();
    minor = shouldBeMinor;
    keyIndex = juce::jmax (0, newIndex);
    followKeyChange (oldKey);
}

void Score::setKeyIndex (int newKeyIndex)
{
    jassert (juce::isPositiveAndBelow (newKeyIndex, (int) music::getMajorKeys().size()));

    if (newKeyIndex == keyIndex)
        return;

    keyIndex = newKeyIndex;
    followKeyChange();
}

void Score::followKeyChange (std::optional<music::Key> keepNotesFrom)
{
    // Notes set on the piano keep their pitches, so describe them again in the new key.
    for (auto& part : parts)
    {
        for (int measureIndex = 0; measureIndex < (int) part.measures.size(); ++measureIndex)
        {
            auto& measure = part.measures[(size_t) measureIndex];

            for (auto* chord : measure.getChords())
            {
                if (chord->has_value() && (*chord)->keyboardNotes.has_value())
                {
                    std::vector<int> midiNotes;

                    for (const auto& note : *(*chord)->keyboardNotes)
                        midiNotes.push_back (note.midi);

                    const auto description = music::describeNotes (getKey(), (*chord)->style.staff, midiNotes);
                    (*chord)->spec = description.spec;
                    (*chord)->keyboardNotes = description.keyboardNotes;
                }
                else if (chord->has_value())
                {
                    // With the same tonic, it keeps its notes, and any moved by hand.
                    if (keepNotesFrom.has_value() && ! (*chord)->spec.isEmpty())
                        if (const auto respelled = music::respellChord (*keepNotesFrom, getKey(), (*chord)->spec, (*chord)->style.staff))
                        {
                            (*chord)->spec = *respelled;
                            continue;
                        }

                    // In the new key, the chord has other notes, written as its chord type has them.
                    (*chord)->movedNotes.clear();
                }
            }

            tidyMeasureChords (measure, measureIndex);
        }
    }

    sendSynchronousChangeMessage();
}

void Score::setBeatsPerMeasure (int newBeatsPerMeasure)
{
    jassert (newBeatsPerMeasure >= 2 && newBeatsPerMeasure <= maxBeatsPerMeasure);

    if (newBeatsPerMeasure == openingBeatsPerMeasure)
        return;

    openingBeatsPerMeasure = newBeatsPerMeasure;
    tidyTimeSignatures();
    sendSynchronousChangeMessage();
}

int Score::getBeatsPerMeasure (int measure) const noexcept
{
    for (auto m = juce::jmin (measure, (int) repeats.size() - 1); m > 0; --m)
        if (repeats[(size_t) m].beatsPerMeasure > 0)
            return repeats[(size_t) m].beatsPerMeasure;

    return openingBeatsPerMeasure;
}

std::optional<int> Score::getTimeSignatureChange (int measure) const noexcept
{
    if (measure <= 0 || measure >= (int) repeats.size() || repeats[(size_t) measure].beatsPerMeasure == 0)
        return {};

    return repeats[(size_t) measure].beatsPerMeasure;
}

void Score::setTimeSignatureChange (int measure, std::optional<int> beats)
{
    if (measure == 0)
    {
        if (beats.has_value())
            setBeatsPerMeasure (*beats);

        return;
    }

    if (! juce::isPositiveAndBelow (measure, (int) repeats.size()))
        return;

    jassert (! beats.has_value() || (*beats >= 2 && *beats <= maxBeatsPerMeasure));
    const auto old = repeats;
    repeats[(size_t) measure].beatsPerMeasure = beats.value_or (0);
    tidyTimeSignatures();

    if (std::equal (old.begin(), old.end(), repeats.begin(), [] (const RepeatSigns& a, const RepeatSigns& b) { return a.beatsPerMeasure == b.beatsPerMeasure; }))
        return;

    sendSynchronousChangeMessage();
}

bool Score::hasTimeSignatureChanges() const noexcept
{
    return std::any_of (std::next (repeats.begin()), repeats.end(), [] (const RepeatSigns& signs) { return signs.beatsPerMeasure > 0; });
}

void Score::tidyTimeSignatures()
{
    // A change to the time signature already in force changes nothing, so it goes.
    if (! repeats.empty() && repeats.front().beatsPerMeasure > 0)
        openingBeatsPerMeasure = repeats.front().beatsPerMeasure;

    auto inForce = openingBeatsPerMeasure;

    for (size_t measure = 0; measure < repeats.size(); ++measure)
    {
        auto& beats = repeats[measure].beatsPerMeasure;

        if (measure == 0 || beats == inForce)
            beats = 0;
        else if (beats > 0)
            inForce = beats;
    }

    for (auto& part : parts)
        for (int measure = 0; measure < (int) part.measures.size(); ++measure)
            tidyMeasureChords (part.measures[(size_t) measure], measure);
}

void Score::spellOutTimeSignatures()
{
    for (int measure = (int) repeats.size(); --measure >= 0;)
        repeats[(size_t) measure].beatsPerMeasure = getBeatsPerMeasure (measure);
}

int Score::getMeasureStart (int measure) const noexcept
{
    auto start = 0, beats = openingBeatsPerMeasure;
    const auto written = juce::jmin (measure, (int) repeats.size());

    for (int m = 0; m < written; ++m)
    {
        if (m > 0 && repeats[(size_t) m].beatsPerMeasure > 0)
            beats = repeats[(size_t) m].beatsPerMeasure;

        start += beats;
    }

    return start + juce::jmax (0, measure - written) * beats;
}

std::pair<int, double> Score::findMeasure (double scoreBeat) const noexcept
{
    if (scoreBeat <= 0.0)
        return { 0, scoreBeat };

    auto start = 0, beats = openingBeatsPerMeasure;

    for (int m = 0;; ++m)
    {
        if (m > 0 && m < (int) repeats.size() && repeats[(size_t) m].beatsPerMeasure > 0)
            beats = repeats[(size_t) m].beatsPerMeasure;

        // Past the written measures, the rest are all the same length.
        if (m >= (int) repeats.size())
        {
            const auto more = (int) std::floor ((scoreBeat - start) / beats + 1.0e-9);
            return { m + more, scoreBeat - start - more * beats };
        }

        if (scoreBeat < start + beats - 1.0e-9)
            return { m, scoreBeat - start };

        start += beats;
    }
}

std::pair<int, int> Score::findMeasureSlot (int scoreSlot) const noexcept
{
    const auto [measure, beat] = findMeasure (toBeats (scoreSlot));
    return { measure, scoreSlot - getMeasureStartSlot (measure) };
}

void Score::setAlternateStaff (int part, music::AlternateStaff newAlternateStaff)
{
    auto& target = parts[(size_t) part];

    if (newAlternateStaff == target.alternateStaff)
        return;

    target.alternateStaff = newAlternateStaff;

    // Notes set by hand were for the old alternate staff.
    for (auto& measure : target.measures)
        for (auto* chord : measure.getChords())
            if (chord->has_value())
                (*chord)->alternateNotes.reset();

    sendSynchronousChangeMessage();
}

void Score::setBeatsPerMinute (double newBeatsPerMinute)
{
    jassert (newBeatsPerMinute >= minBeatsPerMinute && newBeatsPerMinute <= maxBeatsPerMinute);

    if (juce::exactlyEqual (newBeatsPerMinute, beatsPerMinute))
        return;

    beatsPerMinute = newBeatsPerMinute;
    sendSynchronousChangeMessage();
}

//==============================================================================
void Score::addMeasure()
{
    for (auto& part : parts)
        part.measures.emplace_back();

    repeats.emplace_back();

    sendSynchronousChangeMessage();
}

void Score::cloneMeasures()
{
    for (auto& part : parts)
    {
        const auto copy = part.measures;
        part.measures.insert (part.measures.end(), copy.begin(), copy.end());
    }

    spellOutTimeSignatures();
    const auto copiedRepeats = repeats;
    repeats.insert (repeats.end(), copiedRepeats.begin(), copiedRepeats.end());
    tidyTimeSignatures();

    sendSynchronousChangeMessage();
}

bool Score::removeMeasures (int first, int count)
{
    const auto numMeasures = getNumMeasures();

    if (count <= 0 || first < 0 || first + count > numMeasures || count >= numMeasures)
        return false;

    for (auto& part : parts)
        part.measures.erase (part.measures.begin() + first, part.measures.begin() + first + count);

    // The measures left keep their time signatures.
    spellOutTimeSignatures();
    repeats.erase (repeats.begin() + first, repeats.begin() + first + count);
    tidyTimeSignatures();
    tidyEndings();
    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::insertMeasures (int toBarline, int count)
{
    if (count <= 0 || toBarline < 0 || toBarline > getNumMeasures())
        return false;

    for (auto& part : parts)
        part.measures.insert (part.measures.begin() + toBarline, (size_t) count, Measure {});

    // The measures put in are in the time signature of the one before them, and the others keep theirs.
    spellOutTimeSignatures();
    repeats.insert (repeats.begin() + toBarline, (size_t) count, RepeatSigns { .beatsPerMeasure = getBeatsPerMeasure (toBarline - 1) });
    tidyTimeSignatures();
    tidyEndings();
    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::moveMeasures (int first, int count, int toBarline)
{
    const auto numMeasures = getNumMeasures();

    if (count <= 0 || first < 0 || first + count > numMeasures || toBarline < 0 || toBarline > numMeasures
        || (toBarline >= first && toBarline <= first + count))
        return false;

    // The measures between where they are and where they're going move the other way, to make room.
    const auto move = [first, count, toBarline] (auto& items)
    {
        if (toBarline < first)
            std::rotate (items.begin() + toBarline, items.begin() + first, items.begin() + first + count);
        else
            std::rotate (items.begin() + first, items.begin() + first + count, items.begin() + toBarline);
    };

    for (auto& part : parts)
        move (part.measures);

    // Each measure keeps its time signature, wherever it goes.
    spellOutTimeSignatures();
    move (repeats);
    tidyTimeSignatures();
    tidyEndings();
    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

namespace
{
    /** Whether some parts' numbers are all of a score's parts, each once */
    bool isEveryPart (std::vector<int> parts, int numParts)
    {
        std::sort (parts.begin(), parts.end());
        parts.erase (std::unique (parts.begin(), parts.end()), parts.end());
        return (int) parts.size() == numParts;
    }

    /** Some parts' numbers that a score has, each once */
    std::vector<int> getPartsIn (std::vector<int> parts, int numParts)
    {
        parts.erase (std::remove_if (parts.begin(), parts.end(), [numParts] (int part) { return ! juce::isPositiveAndBelow (part, numParts); }), parts.end());
        std::sort (parts.begin(), parts.end());
        parts.erase (std::unique (parts.begin(), parts.end()), parts.end());
        return parts;
    }
}

bool Score::removeMeasures (int first, int count, const std::vector<int>& someParts)
{
    if (isEveryPart (getPartsIn (someParts, getNumParts()), getNumParts()))
        return removeMeasures (first, count);

    const auto numMeasures = getNumMeasures();
    const auto chosen = getPartsIn (someParts, getNumParts());

    if (chosen.empty() || count <= 0 || first < 0 || first + count > numMeasures)
        return false;

    for (const auto index : chosen)
    {
        auto& measures = parts[(size_t) index].measures;
        measures.erase (measures.begin() + first, measures.begin() + first + count);
        measures.insert (measures.end(), (size_t) count, Measure {});
    }

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::insertMeasures (int toBarline, int count, const std::vector<int>& someParts)
{
    if (isEveryPart (getPartsIn (someParts, getNumParts()), getNumParts()))
        return insertMeasures (toBarline, count);

    const auto chosen = getPartsIn (someParts, getNumParts());

    if (chosen.empty() || count <= 0 || toBarline < 0 || toBarline > getNumMeasures())
        return false;

    for (int index = 0; index < getNumParts(); ++index)
    {
        auto& measures = parts[(size_t) index].measures;
        const auto in = std::binary_search (chosen.begin(), chosen.end(), index);
        measures.insert (in ? measures.begin() + toBarline : measures.end(), (size_t) count, Measure {});
    }

    repeats.insert (repeats.end(), (size_t) count, RepeatSigns {});
    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::moveMeasures (int first, int count, int toBarline, const std::vector<int>& someParts)
{
    if (isEveryPart (getPartsIn (someParts, getNumParts()), getNumParts()))
        return moveMeasures (first, count, toBarline);

    const auto numMeasures = getNumMeasures();
    const auto chosen = getPartsIn (someParts, getNumParts());

    if (chosen.empty() || count <= 0 || first < 0 || first + count > numMeasures || toBarline < 0 || toBarline > numMeasures
        || (toBarline >= first && toBarline <= first + count))
        return false;

    for (const auto index : chosen)
    {
        auto& measures = parts[(size_t) index].measures;

        if (toBarline < first)
            std::rotate (measures.begin() + toBarline, measures.begin() + first, measures.begin() + first + count);
        else
            std::rotate (measures.begin() + first, measures.begin() + first + count, measures.begin() + toBarline);
    }

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

void Score::tidyEndings()
{
    for (auto measure = 0; measure < getNumMeasures();)
    {
        const auto ending = getEnding (measure);

        if (ending == 0)
        {
            ++measure;
            continue;
        }

        const auto [first, last] = *getEndingSpan (measure);
        const auto paired = ending == 1 ? hasRepeatEnd (last) && getEnding (last + 1) == 2
                                        : getEnding (first - 1) == 1;

        if (! paired)
            for (auto m = first; m <= last; ++m)
                repeats[(size_t) m].ending = 0;

        measure = last + 1;
    }
}

void Score::removeLastMeasure()
{
    if (getNumMeasures() <= 1)
        return;

    for (auto& part : parts)
        part.measures.pop_back();

    repeats.pop_back();
    pruneTies();
    sendSynchronousChangeMessage();
}

//==============================================================================
bool Score::hasRepeatStart (int measure) const
{
    return juce::isPositiveAndBelow (measure, (int) repeats.size()) && repeats[(size_t) measure].start;
}

bool Score::hasRepeatEnd (int measure) const
{
    return juce::isPositiveAndBelow (measure, (int) repeats.size()) && repeats[(size_t) measure].end;
}

void Score::setRepeatStart (int measure, bool shouldStart)
{
    if (! juce::isPositiveAndBelow (measure, (int) repeats.size()) || repeats[(size_t) measure].start == shouldStart)
        return;

    repeats[(size_t) measure].start = shouldStart;
    sendSynchronousChangeMessage();
}

void Score::setRepeatEnd (int measure, bool shouldEnd)
{
    if (! juce::isPositiveAndBelow (measure, (int) repeats.size()) || repeats[(size_t) measure].end == shouldEnd)
        return;

    repeats[(size_t) measure].end = shouldEnd;
    sendSynchronousChangeMessage();
}

bool Score::hasRepeats() const
{
    return std::any_of (repeats.begin(), repeats.end(), [] (const RepeatSigns& signs) { return signs.start || signs.end; });
}

int Score::getEnding (int measure) const
{
    return juce::isPositiveAndBelow (measure, (int) repeats.size()) ? repeats[(size_t) measure].ending : 0;
}

bool Score::hasEndings() const
{
    return std::any_of (repeats.begin(), repeats.end(), [] (const RepeatSigns& signs) { return signs.ending != 0; });
}

std::optional<std::pair<int, int>> Score::getEndingSpan (int measure) const
{
    const auto ending = getEnding (measure);

    if (ending == 0)
        return {};

    auto first = measure, last = measure;

    while (getEnding (first - 1) == ending)
        --first;

    // A first ending ends at its end repeat.
    while (getEnding (last + 1) == ending && ! (ending == 1 && hasRepeatEnd (last)))
        ++last;

    return std::pair { first, last };
}

std::optional<std::pair<int, int>> Score::getFirstEndingFrom (int measure) const
{
    if (! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return {};

    auto last = measure;

    while (last < getNumMeasures() - 1 && ! hasRepeatEnd (last))
        ++last;

    for (auto m = measure; m <= last; ++m)
        if (getEnding (m) != 0)
            return {};

    return std::pair { measure, last };
}

bool Score::addEndings (int firstMeasure)
{
    const auto span = getFirstEndingFrom (firstMeasure);

    if (! span.has_value())
        return false;

    const auto [first, last] = *span;
    const auto length = last - first + 1;

    // The second ending, just after the first, starts as a copy of it, in every part.
    for (auto& part : parts)
    {
        const std::vector<Measure> copy (part.measures.begin() + first, part.measures.begin() + last + 1);
        part.measures.insert (part.measures.begin() + last + 1, copy.begin(), copy.end());
    }

    repeats[(size_t) last].end = true;

    for (auto m = first; m <= last; ++m)
        repeats[(size_t) m].ending = 1;

    // Its measures are in the same time signatures as the first's.
    spellOutTimeSignatures();
    repeats.insert (repeats.begin() + last + 1, (size_t) length, RepeatSigns { .ending = 2 });

    for (auto m = 0; m < length; ++m)
        repeats[(size_t) (last + 1 + m)].beatsPerMeasure = repeats[(size_t) (first + m)].beatsPerMeasure;

    tidyTimeSignatures();

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

void Score::removeEndings (int measure)
{
    const auto span = getEndingSpan (measure);

    if (! span.has_value())
        return;

    // The pair: the first ending and the second just after it, or the second and the first just before it
    auto first = span->first, last = span->second;

    if (getEnding (measure) == 1)
    {
        if (const auto second = getEndingSpan (last + 1); second.has_value() && getEnding (last + 1) == 2)
            last = second->second;
    }
    else if (const auto previous = getEndingSpan (first - 1); previous.has_value() && getEnding (first - 1) == 1)
    {
        first = previous->first;
    }

    for (auto m = first; m <= last; ++m)
        repeats[(size_t) m].ending = 0;

    sendSynchronousChangeMessage();
}

std::vector<int> Score::getPerformanceOrder() const
{
    std::vector<int> order;
    std::vector<bool> repeated (repeats.size(), false);
    auto back = 0;              // where the next end repeat goes back to
    auto secondTime = false;    // whether it's going through a repeated passage again

    for (auto measure = 0; measure < getNumMeasures();)
    {
        const auto& signs = repeats[(size_t) measure];

        // The second time through, a first ending is skipped, on to the second ending after it.
        if (signs.ending == 1 && secondTime)
        {
            measure = getEndingSpan (measure)->second + 1;
            back = measure;
            secondTime = false;
            continue;
        }

        if (signs.start)
            back = measure;

        order.push_back (measure);

        if (signs.end && ! repeated[(size_t) measure])
        {
            repeated[(size_t) measure] = true;
            measure = back;
            secondTime = true;
            continue;
        }

        // Played through the second time, the next end repeat without a start goes back to here.
        if (signs.end)
        {
            back = measure + 1;
            secondTime = false;
        }

        ++measure;
    }

    return order;
}

void Score::writePerformance (Score& performance) const
{
    const auto order = getPerformanceOrder();
    performance.parts.clear();

    for (const auto& part : parts)
    {
        Part played { part.id, {}, part.alternateStaff };

        for (auto measure : order)
            played.measures.push_back (part.measures[(size_t) measure]);

        performance.parts.push_back (std::move (played));
    }

    // The tempo marks go along with their measures, and the tempo goes back to the score's where
    // the music went past a repeat sign, or jumped back or on.
    performance.repeats.assign (order.size(), {});

    for (size_t i = 0; i < order.size(); ++i)
    {
        const auto& signs = repeats[(size_t) order[i]];
        auto& played = performance.repeats[i];
        played.ritardando = signs.ritardando;
        played.aTempo = signs.aTempo;
        played.tempoResets = i > 0 && (signs.start || repeats[(size_t) order[i - 1]].end || order[i] != order[i - 1] + 1);

        // Each measure keeps its time signature, wherever it's played.
        played.beatsPerMeasure = getBeatsPerMeasure (order[i]);
    }

    performance.nextPartId = nextPartId;
    performance.keyIndex = keyIndex;
    performance.minor = minor;
    performance.openingBeatsPerMeasure = order.empty() ? openingBeatsPerMeasure : getBeatsPerMeasure (order.front());
    performance.beatsPerMinute = beatsPerMinute;
}

//==============================================================================
std::optional<double> Score::getTempoMark (int measure, music::Tempo kind) const
{
    if (! juce::isPositiveAndBelow (measure, (int) repeats.size()))
        return {};

    // One on a beat a shorter time signature leaves out is kept, but doesn't count.
    const auto slot = kind == music::Tempo::ritardando ? repeats[(size_t) measure].ritardando : repeats[(size_t) measure].aTempo;

    if (slot < 0 || slot >= getSlotsPerMeasure (measure))
        return {};

    return toBeats (slot);
}

void Score::setTempoMark (int measure, music::Tempo kind, std::optional<double> beat)
{
    if (! juce::isPositiveAndBelow (measure, (int) repeats.size()))
        return;

    auto& slot = kind == music::Tempo::ritardando ? repeats[(size_t) measure].ritardando : repeats[(size_t) measure].aTempo;
    const auto newSlot = beat.has_value() ? juce::jlimit (0, getSlotsPerMeasure (measure) - 1, toSlot (*beat)) : -1;

    if (slot == newSlot)
        return;

    slot = newSlot;
    sendSynchronousChangeMessage();
}

bool Score::hasTempoMarks() const
{
    for (int measure = 0; measure < (int) repeats.size(); ++measure)
        if (getTempoMark (measure, music::Tempo::ritardando).has_value() || getTempoMark (measure, music::Tempo::aTempo).has_value())
            return true;

    return false;
}

TempoMap Score::getTempoMap() const
{
    TempoMap map (beatsPerMinute);
    auto slowing = false;

    for (int measure = 0, measureStart = 0; measure < getNumMeasures(); measureStart += getBeatsPerMeasure (measure), ++measure)
    {
        const auto start = (double) measureStart;
        const auto& signs = repeats[(size_t) measure];

        // Back to the score's tempo past a repeat sign
        if (slowing && (signs.tempoResets || signs.start || (measure > 0 && repeats[(size_t) measure - 1].end)))
        {
            map.steadyFrom (start, beatsPerMinute);
            slowing = false;
        }

        // An a tempo first, where there's a rit. on the same beat, so the rit. starts from there.
        const auto aTempo = getTempoMark (measure, music::Tempo::aTempo);
        const auto ritardando = getTempoMark (measure, music::Tempo::ritardando);
        const auto aTempoFirst = aTempo.has_value() && (! ritardando.has_value() || *aTempo <= *ritardando);

        for (auto pass = 0; pass < 2; ++pass)
        {
            if ((pass == 0) == aTempoFirst)
            {
                if (aTempo.has_value() && slowing)
                {
                    map.steadyFrom (start + *aTempo, beatsPerMinute);
                    slowing = false;
                }
            }
            else if (ritardando.has_value() && ! slowing)
            {
                map.slowFrom (start + *ritardando, getBeatsPerMeasure (measure));
                slowing = true;
            }
        }
    }

    // Every part waits while what has a fermata lasts. Fermatas that overlap, in one part or
    // several, hold the music once, for as long as they last between them.
    std::vector<std::pair<double, double>> held;

    for (int part = 0; part < getNumParts(); ++part)
        for (int measure = 0, measureStart = 0; measure < getNumMeasures(); measureStart += getBeatsPerMeasure (measure), ++measure)
            for (auto staff : { Staff::treble, Staff::bass })
                for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
                    if (parts[(size_t) part].measures[(size_t) measure].fermatas[(size_t) staff][(size_t) slot])
                        if (const auto length = getLengthStartingAt (part, staff, measure, toBeats (slot)); length > 0.0)
                            held.emplace_back ((double) measureStart + toBeats (slot), (double) measureStart + toBeats (slot) + length);

    std::sort (held.begin(), held.end());
    std::vector<std::pair<double, double>> merged;

    for (const auto& span : held)
    {
        if (! merged.empty() && span.first <= merged.back().second)
            merged.back().second = juce::jmax (merged.back().second, span.second);
        else
            merged.push_back (span);
    }

    for (const auto& [from, to] : merged)
        map.hold (from, to, music::fermataHold);

    return map;
}

//==============================================================================
bool Score::hasFermata (int part, Staff staff, int measure, double beat) const
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)))
        return false;

    return getMeasure (part, measure).fermatas[(size_t) staff][(size_t) slot] && getLengthStartingAt (part, staff, measure, beat) > 0.0;
}

void Score::setFermata (int part, Staff staff, int measure, double beat, bool shouldHave)
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)))
        return;

    if (shouldHave && getLengthStartingAt (part, staff, measure, beat) <= 0.0)
        return;

    auto& flag = getMeasure (part, measure).fermatas[(size_t) staff][(size_t) slot];

    if (flag == shouldHave)
        return;

    flag = shouldHave;
    sendSynchronousChangeMessage();
}

double Score::getLengthStartingAt (int part, Staff staff, int measure, double beat) const
{
    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return 0.0;

    const auto content = getMeasureContent (*this, part, measure);
    auto length = 0.0;

    for (const auto* voice : content.getVoices (staff))
        for (const auto& event : voice->events)
            if (std::abs (event.onset - beat) < 1.0e-6)
                length = juce::jmax (length, event.getPlayedBeats());

    return length;
}

std::optional<RollRange> Score::getRoll (int part, int measure, double beat) const
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)))
        return {};

    return getMeasure (part, measure).rolls[(size_t) slot];
}

std::vector<std::pair<double, RollRange>> Score::getRolls (int part, int measure) const
{
    std::vector<std::pair<double, RollRange>> found;

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return found;

    const auto& target = getMeasure (part, measure);

    for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
        if (const auto& roll = target.rolls[(size_t) slot])
            found.push_back ({ toBeats (slot), *roll });

    return found;
}

void Score::setRoll (int part, int measure, double beat, std::optional<RollRange> roll)
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)))
        return;

    auto& target = getMeasure (part, measure).rolls[(size_t) slot];

    if (target == roll)
        return;

    target = roll;
    sendSynchronousChangeMessage();
}

bool Score::hasFermatas (int part, Staff staff, juce::Range<int> measures) const
{
    if (! juce::isPositiveAndBelow (part, getNumParts()))
        return false;

    for (auto measure = juce::jmax (0, measures.getStart()); measure < juce::jmin (measures.getEnd(), getNumMeasures()); ++measure)
    {
        const auto& flags = getMeasure (part, measure).fermatas[(size_t) staff];

        for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
            if (flags[(size_t) slot] && getLengthStartingAt (part, staff, measure, toBeats (slot)) > 0.0)
                return true;
    }

    return false;
}

//==============================================================================
TempoMap::TempoMap (double beatsPerMinute)
{
    segments.push_back ({ 0.0, 0.0, beatsPerMinute });
}

const TempoMap::Segment& TempoMap::getSegmentAt (double beat) const
{
    // The last starting at or before it, or the first
    const auto after = std::upper_bound (segments.begin(), segments.end(), beat, [] (double b, const Segment& s) { return b < s.beat; });
    return after == segments.begin() ? segments.front() : *std::prev (after);
}

double TempoMap::getSecondsInto (const Segment& segment, double beats)
{
    // Slowing down, the tempo's beatsPerMinute * e^(-slowing * beats), so each beat takes longer.
    if (segment.slowing <= 0.0 || beats <= 0.0)
        return beats * 60.0 / segment.beatsPerMinute;

    return 60.0 / segment.beatsPerMinute * std::expm1 (segment.slowing * beats) / segment.slowing;
}

double TempoMap::getSeconds (double beat) const
{
    const auto& segment = getSegmentAt (beat);
    return segment.seconds + getSecondsInto (segment, beat - segment.beat);
}

double TempoMap::getBeat (double seconds) const
{
    const auto after = std::upper_bound (segments.begin(), segments.end(), seconds, [] (double s, const Segment& seg) { return s < seg.seconds; });
    const auto& segment = after == segments.begin() ? segments.front() : *std::prev (after);
    const auto into = seconds - segment.seconds;

    if (segment.slowing <= 0.0 || into <= 0.0)
        return segment.beat + into * segment.beatsPerMinute / 60.0;

    return segment.beat + std::log1p (into * segment.beatsPerMinute / 60.0 * segment.slowing) / segment.slowing;
}

double TempoMap::getBeatsPerMinute (double beat) const
{
    const auto& segment = getSegmentAt (beat);
    return segment.slowing <= 0.0 ? segment.beatsPerMinute
                                  : segment.beatsPerMinute * std::exp (-segment.slowing * juce::jmax (0.0, beat - segment.beat));
}

void TempoMap::steadyFrom (double beat, double beatsPerMinute)
{
    const auto seconds = getSeconds (beat);
    segments.erase (std::upper_bound (segments.begin(), segments.end(), beat, [] (double b, const Segment& s) { return b <= s.beat; }), segments.end());
    segments.push_back ({ beat, seconds, beatsPerMinute });
}

void TempoMap::slowFrom (double beat, double beatsPerMeasure)
{
    const auto seconds = getSeconds (beat);
    const auto from = getBeatsPerMinute (beat);
    segments.erase (std::upper_bound (segments.begin(), segments.end(), beat, [] (double b, const Segment& s) { return b <= s.beat; }), segments.end());

    if (from <= slowestBeatsPerMinute)
    {
        segments.push_back ({ beat, seconds, from });
        return;
    }

    // Slowing by a proportion each measure, until it's as slow as it goes, and steady from there
    const auto slowing = -std::log (1.0 - slowingPerMeasure) / beatsPerMeasure;
    segments.push_back ({ beat, seconds, from, slowing });

    const auto slowest = beat + std::log (from / slowestBeatsPerMinute) / slowing;
    segments.push_back ({ slowest, getSeconds (slowest), slowestBeatsPerMinute });
}

void TempoMap::splitAt (double beat)
{
    const auto at = std::lower_bound (segments.begin(), segments.end(), beat, [] (const Segment& s, double b) { return s.beat < b; });

    if (at != segments.end() && juce::exactlyEqual (at->beat, beat))
        return;

    const auto& segment = getSegmentAt (beat);
    const Segment split { beat, getSeconds (beat), getBeatsPerMinute (beat), segment.slowing };
    segments.insert (std::lower_bound (segments.begin(), segments.end(), beat, [] (const Segment& s, double b) { return s.beat < b; }), split);
}

void TempoMap::hold (double from, double to, double factor)
{
    if (to <= from || factor <= 0.0 || from < 0.0)
        return;

    splitAt (from);
    splitAt (to);

    // Slower by the factor while it lasts, so each beat takes that much longer, and the seconds
    // each segment starts at worked out again from there.
    for (auto& segment : segments)
        if (segment.beat >= from && segment.beat < to)
            segment.beatsPerMinute /= factor;

    for (size_t i = 1; i < segments.size(); ++i)
        segments[i].seconds = segments[i - 1].seconds + getSecondsInto (segments[i - 1], segments[i].beat - segments[i - 1].beat);
}

void TempoMap::append (const TempoMap& other, double beat, double seconds)
{
    // Replacing whatever came after the beat
    segments.erase (std::upper_bound (segments.begin(), segments.end(), beat, [] (double b, const Segment& s) { return b <= s.beat; }), segments.end());

    for (auto segment : other.segments)
    {
        segment.beat += beat;
        segment.seconds += seconds;
        segments.push_back (segment);
    }

    if (segments.empty())
        segments.push_back ({ 0.0, 0.0, 120.0 });
}

//==============================================================================
bool Score::addNote (const Note& note)
{
    if (! putNote (note))
        return false;

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::putNote (const Note& note)
{
    const auto slot = toSlot (note.beat);
    const auto slots = getSlotsPerMeasure (note.measure);

    jassert (juce::isPositiveAndBelow (note.measure, getNumMeasures()));
    jassert (juce::isPositiveAndBelow (slot, slots));
    jassert (juce::isPositiveAndBelow (note.part, getNumParts()));

    if (chordUsesStaff (note.part, note.measure, note.staff))
        return false;

    auto& measure = getMeasure (note.part, note.measure);
    const auto lane = getLane (note.staff, note.voice);
    auto& staffNotes = measure.notes[lane];
    auto& lengths = measure.lengths[lane];
    auto& staccato = measure.staccato[lane];
    auto& notes = staffNotes[(size_t) slot];
    const auto length = fitNoteLength (toSlot (note.length), slots - slot);
    const auto insertionPoint = std::lower_bound (notes.begin(), notes.end(), note.pitch, comesBefore);
    const auto alreadyThere = insertionPoint != notes.end() && *insertionPoint == note.pitch;

    if (alreadyThere && lengths[(size_t) slot] == length && staccato[(size_t) slot] == note.staccato)
        return false;

    // It takes the place of tuplets it plays during, and rests.
    measure.removeTuplets (note.staff, slot, slot + length, note.voice);
    measure.clearRests (note.staff, slot, slot + length, note.voice);

    // A longer note held over this point is cut short to end here, as long as a note can be.
    for (int earlier = 0; earlier < slot; ++earlier)
        if (! staffNotes[(size_t) earlier].empty() && earlier + lengths[(size_t) earlier] > slot)
            lengths[(size_t) earlier] = fitNoteLength (slot - earlier, slot - earlier);

    // The new note takes the place of the notes it covers.
    for (auto covered = slot + 1; covered < slot + length; ++covered)
    {
        staffNotes[(size_t) covered].clear();
        lengths[(size_t) covered] = slotsPerBeat;
        staccato[(size_t) covered] = false;
        measure.articulations[lane][(size_t) covered] = 0;
    }

    // Notes already there take the new length, and are staccato or not as it is, as notes
    // starting together share one length, and one stem to mark.
    lengths[(size_t) slot] = length;
    staccato[(size_t) slot] = note.staccato;

    if (! alreadyThere)
        notes.insert (insertionPoint, note.pitch);

    return true;
}

void Score::placeNotes (int part, const std::array<std::optional<juce::Range<int>>, 2>& clearedByStaff, const std::vector<PlacedNote>& notes, int voice)
{
    const auto toAbsolute = [&] (int measure, double beat) { return getMeasureStartSlot (measure) + toSlot (beat); };

    // Measures for all of it
    auto end = 0;

    for (const auto& span : clearedByStaff)
        if (span.has_value())
            end = juce::jmax (end, span->getEnd());

    for (const auto& placed : notes)
        end = juce::jmax (end, toAbsolute (placed.note.measure, placed.note.beat) + toSlot (placed.note.length));

    while (getMeasureStartSlot (getNumMeasures()) < end)
    {
        for (auto& eachPart : parts)
            eachPart.measures.emplace_back();

        repeats.emplace_back();
    }

    // Nothing left in the way on their staves
    for (auto staff : { Staff::treble, Staff::bass })
        if (const auto& span = clearedByStaff[(size_t) staff]; span.has_value() && ! span->isEmpty())
            clearStretch (part, staff, *span, voice);

    for (const auto& placed : notes)
    {
        const auto& note = placed.note;

        if (! putNote (note) && ! hasNoteAt (part, note.staff, note.measure, note.beat, note.pitch.step, note.voice))
            continue;

        if (placed.tiedToNext)
        {
            auto& ties = getMeasure (part, note.measure).ties[getLane (note.staff, note.voice)][(size_t) toSlot (note.beat)];

            if (std::find (ties.begin(), ties.end(), note.pitch) == ties.end())
                ties.push_back (note.pitch);
        }
    }

    pruneTies();
    sendSynchronousChangeMessage();
}

void Score::clearStretch (int part, Staff staff, juce::Range<int> span, int voice)
{
    const auto lane = getLane (staff, voice);

    for (auto at = span.getStart(); at < span.getEnd(); ++at)
    {
        const auto [measure, slot] = findMeasureSlot (at);

        if (! juce::isPositiveAndBelow (measure, getNumMeasures()) || chordUsesStaff (part, measure, staff))
            continue;

        auto& m = getMeasure (part, measure);
        m.notes[lane][(size_t) slot].clear();
        m.ties[lane][(size_t) slot].clear();
        m.lengths[lane][(size_t) slot] = slotsPerBeat;
        m.staccato[lane][(size_t) slot] = false;
        m.articulations[lane][(size_t) slot] = 0;
        m.tuplets[lane][(size_t) slot].reset();
        m.rests[lane][(size_t) slot] = 0;
    }

    // A note held over into it ends where it starts, as long as a note can be, and a tuplet
    // playing as it starts is taken out.
    if (const auto [measure, start] = findMeasureSlot (span.getStart());
        juce::isPositiveAndBelow (measure, getNumMeasures()) && ! chordUsesStaff (part, measure, staff))
    {
        auto& m = getMeasure (part, measure);
        m.removeTuplets (staff, start, start + 1, voice);
        m.clearRests (staff, start, start + 1, voice);

        for (int earlier = 0; earlier < start; ++earlier)
            if (! m.notes[lane][(size_t) earlier].empty() && earlier + m.lengths[lane][(size_t) earlier] > start)
                m.lengths[lane][(size_t) earlier] = fitNoteLength (start - earlier, start - earlier);
    }
}

//==============================================================================
bool Score::hasItem (int part, const WrittenItem& item) const
{
    const auto slot = toSlot (item.beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (item.measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (item.measure)) || chordUsesStaff (part, item.measure, item.staff))
        return false;

    const auto& measure = getMeasure (part, item.measure);
    const auto s = getLane (item.staff, item.voice);

    switch (item.kind)
    {
        case WrittenItem::Kind::note:
        {
            const auto& notes = measure.notes[s][(size_t) slot];
            return std::find (notes.begin(), notes.end(), item.pitch) != notes.end();
        }

        case WrittenItem::Kind::rest:
        {
            if (measure.rests[s][(size_t) slot] > 0)
                return true;

            // A gap between notes: nothing written on the staff while it lasts
            const auto end = slot + toSlot (item.length);

            if (end <= slot || end > getSlotsPerMeasure (item.measure))
                return false;

            for (int other = 0; other < end; ++other)
            {
                const auto& tuplet = measure.tuplets[s][(size_t) other];
                const auto otherEnd = juce::jmax (measure.notes[s][(size_t) other].empty() ? 0 : other + measure.lengths[s][(size_t) other],
                                                  tuplet.has_value() ? other + tuplet->getLength() : 0,
                                                  measure.rests[s][(size_t) other] > 0 ? other + measure.rests[s][(size_t) other] : 0);

                if (otherEnd > slot)
                    return false;
            }

            return true;
        }

        case WrittenItem::Kind::tuplet:
            return measure.tuplets[s][(size_t) slot].has_value() && slot + measure.tuplets[s][(size_t) slot]->getLength() <= getSlotsPerMeasure (item.measure);
    }

    return false;
}

Passage Score::getPassage (int part, const std::vector<WrittenItem>& items) const
{
    Passage passage;
    auto first = std::numeric_limits<int>::max(), last = 0;

    for (auto item = items.begin(); item != items.end(); ++item)
    {
        if (! hasItem (part, *item) || std::find (items.begin(), item, *item) != item)
            continue;

        const auto& measure = getMeasure (part, item->measure);
        const auto slot = toSlot (item->beat);
        const auto s = getLane (item->staff, item->voice);
        const auto at = getMeasureStartSlot (item->measure) + slot;
        const auto slotsPerMeasure = getSlotsPerMeasure (item->measure);
        auto length = 0;

        switch (item->kind)
        {
            case WrittenItem::Kind::note:
            {
                // As long as it's shown, and tied to the next note of its pitch if that's selected too
                length = fitNoteLength (measure.lengths[s][(size_t) slot], slotsPerMeasure - slot);
                auto tied = false;

                if (isTied (part, item->staff, item->measure, item->beat, item->pitch, item->voice))
                    if (const auto next = getFollowingSlot (part, item->staff, item->measure, slot, item->voice))
                        tied = std::find (items.begin(), items.end(),
                                          WrittenItem { WrittenItem::Kind::note, item->staff, next->first, toBeats (next->second), item->pitch,
                                                        0.0, item->voice }) != items.end();

                passage.notes.push_back ({ item->staff, at, length, item->pitch, measure.staccato[s][(size_t) slot], tied, item->voice,
                                           measure.articulations[s][(size_t) slot] });
                break;
            }

            case WrittenItem::Kind::rest:
                // One written in is written again; a gap between notes is left empty again.
                if (measure.rests[s][(size_t) slot] > 0)
                {
                    length = fitNoteLength (measure.rests[s][(size_t) slot], slotsPerMeasure - slot);
                    passage.rests.push_back ({ item->staff, at, length, true, item->voice });
                }
                else
                {
                    length = toSlot (item->length);
                    passage.rests.push_back ({ item->staff, at, length, false, item->voice });
                }

                break;

            case WrittenItem::Kind::tuplet:
            {
                const auto& tuplet = *measure.tuplets[s][(size_t) slot];
                length = tuplet.getLength();
                passage.tuplets.push_back ({ item->staff, at, tuplet.noteLength, tuplet.pitches, tuplet.staccato, item->voice, tuplet.articulations });
                break;
            }
        }

        first = juce::jmin (first, at);
        last = juce::jmax (last, at + length);
    }

    if (passage.isEmpty())
        return passage;

    // The slurs whose first and last notes are among them
    for (const auto& slur : getSlurs (part))
        if (hasSlurEnds (part, items, slur))
            passage.slurs.push_back ({ slur.staff, getMeasureStartSlot (slur.measure) + toSlot (slur.beat) - first, toSlot (slur.length), slur.voice });

    for (auto& note : passage.notes)
        note.start -= first;

    for (auto& rest : passage.rests)
        rest.start -= first;

    for (auto& tuplet : passage.tuplets)
        tuplet.start -= first;

    std::stable_sort (passage.notes.begin(), passage.notes.end(), [] (const auto& a, const auto& b) { return a.start < b.start; });
    passage.origin = first;
    passage.length = last - first;
    return passage;
}

std::optional<Passage> Score::transpose (Passage passage, int steps, music::Key key)
{
    if (steps == 0)
        return passage;

    const auto alterations = music::getKeyAlterations (key);
    auto fits = true;
    const auto shift = [&] (music::Pitch& pitch)
    {
        pitch.step += steps;
        pitch.alter = alterations[(size_t) pitch.getLetter()];
        fits = fits && pitch.step >= 0 && juce::isPositiveAndBelow (pitch.getMidiNoteNumber(), 128);
    };

    for (auto& note : passage.notes)
        shift (note.pitch);

    for (auto& tuplet : passage.tuplets)
        for (auto& pitch : tuplet.pitches)
            shift (pitch);

    if (! fits)
        return {};

    return passage;
}

std::optional<Passage> Score::transposeSemitones (Passage passage, int semitones, music::Key key)
{
    if (semitones == 0)
        return passage;

    auto fits = true;
    const auto shift = [&] (music::Pitch& pitch)
    {
        const auto midi = pitch.getMidiNoteNumber() + semitones;
        fits = fits && juce::isPositiveAndBelow (midi, 128);

        if (fits)
            pitch = music::spellMidiNote (key, midi);
    };

    for (auto& note : passage.notes)
        shift (note.pitch);

    for (auto& tuplet : passage.tuplets)
        for (auto& pitch : tuplet.pitches)
            shift (pitch);

    if (! fits)
        return {};

    return passage;
}

bool Score::hasSlurEnds (int part, const std::vector<WrittenItem>& items, const SlurMark& slur) const
{
    const auto start = getMeasureStartSlot (slur.measure) + toSlot (slur.beat);

    // A note starting there, or a tuplet with a note starting there, on its staff, in its voice
    const auto hasNoteAt = [&] (int at)
    {
        return std::any_of (items.begin(), items.end(), [&] (const WrittenItem& item)
        {
            if (item.staff != slur.staff || item.voice != slur.voice || ! juce::isPositiveAndBelow (item.measure, getNumMeasures()))
                return false;

            const auto itemAt = getMeasureStartSlot (item.measure) + toSlot (item.beat);

            if (item.kind == WrittenItem::Kind::note)
                return itemAt == at;

            if (item.kind == WrittenItem::Kind::tuplet)
                if (const auto& tuplet = getMeasure (part, item.measure).tuplets[getLane (item.staff, item.voice)][(size_t) toSlot (item.beat)])
                    return at >= itemAt && at < itemAt + tuplet->getLength();

            return false;
        });
    };

    return hasNoteAt (start) && hasNoteAt (start + toSlot (slur.length));
}

void Score::removeItems (int part, const std::vector<WrittenItem>& items)
{
    auto changed = false;

    // Slurs go with their notes, when they're all taken out.
    for (const auto& slur : getSlurs (part))
    {
        if (hasSlurEnds (part, items, slur))
        {
            getMeasure (part, slur.measure).slurs[(size_t) slur.staff][(size_t) toSlot (slur.beat)].reset();
            changed = true;
        }
    }

    for (const auto& item : items)
    {
        if (! hasItem (part, item))
            continue;

        auto& measure = getMeasure (part, item.measure);
        const auto slot = (size_t) toSlot (item.beat);
        const auto s = getLane (item.staff, item.voice);

        switch (item.kind)
        {
            case WrittenItem::Kind::note:
                std::erase (measure.notes[s][slot], item.pitch);

                if (measure.notes[s][slot].empty())
                {
                    measure.lengths[s][slot] = slotsPerBeat;
                    measure.staccato[s][slot] = false;
                    measure.articulations[s][slot] = 0;
                }

                break;

            case WrittenItem::Kind::rest:   measure.rests[s][slot] = 0; break;
            case WrittenItem::Kind::tuplet: measure.tuplets[s][slot].reset(); break;
        }

        changed = true;
    }

    if (! changed)
        return;

    pruneTies();
    sendSynchronousChangeMessage();
}

std::vector<WrittenItem> Score::writePassage (int part, const Passage& passage, int measure, double beat)
{
    std::vector<WrittenItem> written;
    const auto start = getMeasureStartSlot (measure) + toSlot (beat);

    if (passage.isEmpty() || ! juce::isPositiveAndBelow (part, getNumParts()) || start < 0)
        return written;

    // Measures for all of it
    while (getMeasureStartSlot (getNumMeasures()) < start + passage.length)
    {
        for (auto& eachPart : parts)
            eachPart.measures.emplace_back();

        repeats.emplace_back();
    }

    // Nothing left in the way in the staves' voices it has anything in
    std::array<bool, numLanes> used {};

    for (const auto& note : passage.notes)   used[getLane (note.staff, note.voice)] = true;
    for (const auto& rest : passage.rests)   used[getLane (rest.staff, rest.voice)] = true;
    for (const auto& tuplet : passage.tuplets) used[getLane (tuplet.staff, tuplet.voice)] = true;

    for (int voice = 0; voice < numVoices; ++voice)
        for (auto staff : { Staff::treble, Staff::bass })
            if (used[getLane (staff, voice)])
                clearStretch (part, staff, { start, start + passage.length }, voice);

    // Slurs starting there in those voices go too, where it has slurs of its own to write.
    if (! passage.slurs.empty())
        for (const auto& slur : getSlurs (part))
            if (const auto at = getMeasureStartSlot (slur.measure) + toSlot (slur.beat);
                used[getLane (slur.staff, slur.voice)] && at >= start && at < start + passage.length)
                getMeasure (part, slur.measure).slurs[(size_t) slur.staff][(size_t) toSlot (slur.beat)].reset();

    const auto locate = [&] (int at) { return findMeasureSlot (at); };

    // A tuplet has to fit in its measure.
    for (const auto& tuplet : passage.tuplets)
    {
        const auto [m, slot] = locate (start + tuplet.start);
        const Measure::TupletNotes notes { tuplet.noteLength, tuplet.pitches, tuplet.staccato, tuplet.articulations };

        if (slot + notes.getLength() > getSlotsPerMeasure (m) || chordUsesStaff (part, m, tuplet.staff))
            continue;

        getMeasure (part, m).tuplets[getLane (tuplet.staff, tuplet.voice)][(size_t) slot] = notes;
        written.push_back ({ WrittenItem::Kind::tuplet, tuplet.staff, m, toBeats (slot), {}, 0.0, tuplet.voice });
    }

    // Rests and notes going over a barline go on in the next measure, the notes tied.
    for (const auto& rest : passage.rests)
    {
        for (auto at = start + rest.start, remaining = rest.length; remaining > 0;)
        {
            const auto [m, slot] = locate (at);
            const auto piece = fitNoteLength (remaining, getSlotsPerMeasure (m) - slot);

            if (! chordUsesStaff (part, m, rest.staff))
            {
                if (rest.written)
                    getMeasure (part, m).rests[getLane (rest.staff, rest.voice)][(size_t) slot] = piece;

                written.push_back ({ WrittenItem::Kind::rest, rest.staff, m, toBeats (slot), {}, rest.written ? 0.0 : toBeats (piece), rest.voice });
            }

            at += piece;
            remaining -= piece;
        }
    }

    for (const auto& note : passage.notes)
    {
        for (auto at = start + note.start, remaining = note.length; remaining > 0;)
        {
            const auto [m, slot] = locate (at);
            const auto piece = fitNoteLength (remaining, getSlotsPerMeasure (m) - slot);

            if (putNote ({ note.staff, m, toBeats (slot), note.pitch, part, toBeats (piece), note.staccato, note.voice })
                || hasNoteAt (part, note.staff, m, toBeats (slot), note.pitch.step, note.voice))
            {
                if (remaining > piece || note.tiedToNext)
                {
                    auto& ties = getMeasure (part, m).ties[getLane (note.staff, note.voice)][(size_t) slot];

                    if (std::find (ties.begin(), ties.end(), note.pitch) == ties.end())
                        ties.push_back (note.pitch);
                }

                // Its tenuto and accent on the first of its pieces
                if (at == start + note.start)
                    getMeasure (part, m).articulations[getLane (note.staff, note.voice)][(size_t) slot] |= note.articulations;

                written.push_back ({ WrittenItem::Kind::note, note.staff, m, toBeats (slot), note.pitch, 0.0, note.voice });
            }

            at += piece;
            remaining -= piece;
        }
    }

    // Its slurs, over the notes where they've gone
    for (const auto& slur : passage.slurs)
    {
        const auto [m, slot] = locate (start + slur.start);

        if (slur.length > 0 && start + slur.start + slur.length < getMeasureStartSlot (getNumMeasures()))
            getMeasure (part, m).slurs[(size_t) slur.staff][(size_t) slot] = SlurStart { slur.voice, slur.length };
    }

    pruneTies();
    sendSynchronousChangeMessage();
    return written;
}

int Score::fitNoteLength (int slots, int room)
{
    // Whole, dotted half, half, dotted quarter, quarter, dotted eighth, eighth, 16th, 32nd and 64th notes, in slots
    constexpr auto beat = slotsPerBeat;

    for (auto length : { 4 * beat, 3 * beat, 2 * beat, 3 * beat / 2, beat, 3 * beat / 4, beat / 2, beat / 4, beat / 8, beat / 16 })
        if (length <= slots && length <= room)
            return length;

    return 1;
}

const std::vector<music::Pitch>& Score::getNotes (int part, Staff staff, int measure, double beat, int voice) const
{
    return getMeasure (part, measure).notes[getLane (staff, voice)][(size_t) toSlot (beat)];
}

double Score::getNoteLength (int part, Staff staff, int measure, double beat, int voice) const
{
    return toBeats (getMeasure (part, measure).lengths[getLane (staff, voice)][(size_t) toSlot (beat)]);
}

bool Score::isStaccato (int part, Staff staff, int measure, double beat, int voice) const
{
    const auto slot = toSlot (beat);
    return juce::isPositiveAndBelow (slot, maxSlotsPerMeasure) && getMeasure (part, measure).staccato[getLane (staff, voice)][(size_t) slot];
}

std::optional<Score::ArticulationBits> Score::findArticulationBits (int part, Staff staff, int measure, double beat, int voice)
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)) || ! juce::isPositiveAndBelow (voice, numVoices))
        return {};

    auto& target = getMeasure (part, measure);

    // A chord's notes, by when they start
    if (chordUsesStaff (part, measure, staff))
    {
        ArticulationBits found;
        found.bits = &target.chordArticulations[(size_t) staff][(size_t) slot];
        found.isChord = true;
        return found;
    }

    // A tuplet's note, wherever across the tuplet it starts
    const auto lane = getLane (staff, voice);

    for (int start = 0; start <= slot && start < maxSlotsPerMeasure; ++start)
    {
        if (auto& tuplet = target.tuplets[lane][(size_t) start])
        {
            const auto numNotes = (int) tuplet->pitches.size();

            for (int i = 0; i < numNotes; ++i)
            {
                if (std::abs ((double) start + (double) i * tuplet->getLength() / numNotes - beat * slotsPerBeat) < 0.01)
                {
                    ArticulationBits found;
                    found.tupletBits = &tuplet->articulations;
                    found.tupletIndex = i;
                    found.tupletNotes = numNotes;
                    found.tupletStaccato = &tuplet->staccato;
                    return found;
                }
            }
        }
    }

    if (target.notes[lane][(size_t) slot].empty())
        return {};

    ArticulationBits found;
    found.bits = &target.articulations[lane][(size_t) slot];
    return found;
}

bool Score::hasArticulation (int part, Staff staff, int measure, double beat, int voice, music::Articulation articulation) const
{
    // Found as setting it would find it, changing nothing
    const auto found = const_cast<Score&> (*this).findArticulationBits (part, staff, measure, beat, voice);

    if (! found.has_value())
        return false;

    if (articulation == music::Articulation::staccato)
        return found->keepsStaccato() ? ((found->get() & staccatoBit) != 0 || (found->tupletStaccato != nullptr && *found->tupletStaccato))
                                      : isStaccato (part, staff, measure, beat, voice);

    return (found->get() & (articulation == music::Articulation::tenuto ? tenutoBit : accentBit)) != 0;
}

bool Score::setArticulation (int part, Staff staff, int measure, double beat, int voice, music::Articulation articulation, bool shouldHave)
{
    if (hasArticulation (part, staff, measure, beat, voice, articulation) == shouldHave)
        return false;

    const auto found = findArticulationBits (part, staff, measure, beat, voice);

    if (! found.has_value())
        return false;

    if (articulation == music::Articulation::staccato && ! found->keepsStaccato())
        return setStaccato (part, staff, measure, beat, shouldHave, voice);

    // A tuplet staccato all through that loses it on one note keeps it on the others, each on its own.
    if (articulation == music::Articulation::staccato && ! shouldHave && found->tupletStaccato != nullptr && *found->tupletStaccato)
    {
        *found->tupletStaccato = false;
        found->tupletBits->resize ((size_t) found->tupletNotes);

        for (auto& bits : *found->tupletBits)
            bits |= staccatoBit;
    }

    const auto bit = articulation == music::Articulation::tenuto ? tenutoBit : articulation == music::Articulation::accent ? accentBit : staccatoBit;
    found->set ((juce::uint8) (shouldHave ? found->get() | bit : found->get() & ~bit));
    sendSynchronousChangeMessage();
    return true;
}

juce::uint8 Score::getChordArticulations (int part, Staff staff, int measure, double beat) const
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, maxSlotsPerMeasure))
        return 0;

    return getMeasure (part, measure).chordArticulations[(size_t) staff][(size_t) slot];
}

std::vector<music::Articulation> Score::getMovingArticulations (int part, const Note& note) const
{
    std::vector<music::Articulation> found;

    for (auto articulation : { music::Articulation::tenuto, music::Articulation::accent })
        if (hasArticulation (part, note.staff, note.measure, note.beat, note.voice, articulation))
            found.push_back (articulation);

    return found;
}

void Score::addArticulations (int part, const Note& note, const std::vector<music::Articulation>& articulations)
{
    for (auto articulation : articulations)
        setArticulation (part, note.staff, note.measure, note.beat, note.voice, articulation, true);
}

bool Score::setStaccato (int part, Staff staff, int measure, double beat, bool shouldBeStaccato, int voice)
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (slot, maxSlotsPerMeasure))
        return false;

    auto& target = getMeasure (part, measure);
    auto& staccato = target.staccato[getLane (staff, voice)][(size_t) slot];

    if (target.notes[getLane (staff, voice)][(size_t) slot].empty() || staccato == shouldBeStaccato)
        return false;

    staccato = shouldBeStaccato;
    sendSynchronousChangeMessage();
    return true;
}

//==============================================================================
std::optional<std::pair<int, int>> Score::getFollowingSlot (int part, Staff staff, int measure, int slot, int voice) const
{
    // As long as the notes are shown: as added, or as fits in the measure.
    const auto slots = getSlotsPerMeasure (measure);
    const auto length = fitNoteLength (getMeasure (part, measure).lengths[getLane (staff, voice)][(size_t) slot], slots - slot);

    if (slot + length < slots)
        return std::pair { measure, slot + length };

    if (measure + 1 < getNumMeasures())
        return std::pair { measure + 1, 0 };

    return {};
}

std::optional<std::pair<int, double>> Score::getFollowingBeat (int part, Staff staff, int measure, double beat, int voice) const
{
    if (const auto next = getFollowingSlot (part, staff, measure, toSlot (beat), voice))
        return std::pair { next->first, toBeats (next->second) };

    return {};
}

bool Score::isTied (int part, Staff staff, int measure, double beat, music::Pitch pitch, int voice) const
{
    const auto slot = toSlot (beat);

    if (slot >= getSlotsPerMeasure (measure))
        return false;

    const auto& ties = getMeasure (part, measure).ties[getLane (staff, voice)][(size_t) slot];

    if (std::find (ties.begin(), ties.end(), pitch) == ties.end())
        return false;

    const auto& notes = getNotes (part, staff, measure, beat, voice);
    const auto next = getFollowingSlot (part, staff, measure, slot, voice);

    if (std::find (notes.begin(), notes.end(), pitch) == notes.end() || ! next.has_value())
        return false;

    const auto& nextNotes = getMeasure (part, next->first).notes[getLane (staff, voice)][(size_t) next->second];
    return std::find (nextNotes.begin(), nextNotes.end(), pitch) != nextNotes.end();
}

bool Score::toggleTie (int part, Staff staff, int measure, double beat, int otherMeasure, double otherBeat, music::Pitch pitch, int voice)
{
    auto slot = toSlot (beat), otherSlot = toSlot (otherBeat);

    // The tie goes from the earlier note to the later.
    if (std::pair { otherMeasure, otherSlot } < std::pair { measure, slot })
    {
        std::swap (measure, otherMeasure);
        std::swap (slot, otherSlot);
    }

    const auto& notes = getMeasure (part, measure).notes[getLane (staff, voice)][(size_t) slot];
    const auto& otherNotes = getMeasure (part, otherMeasure).notes[getLane (staff, voice)][(size_t) otherSlot];

    if (std::find (notes.begin(), notes.end(), pitch) == notes.end()
        || std::find (otherNotes.begin(), otherNotes.end(), pitch) == otherNotes.end()
        || getFollowingSlot (part, staff, measure, slot, voice) != std::optional<std::pair<int, int>> ({ otherMeasure, otherSlot }))
        return false;

    auto& ties = getMeasure (part, measure).ties[getLane (staff, voice)][(size_t) slot];

    if (std::erase (ties, pitch) == 0)
        ties.push_back (pitch);

    sendSynchronousChangeMessage();
    return true;
}

void Score::pruneTies()
{
    tidyVoices();

    // Notes a shorter time signature hides keep their ties, for when they're back.
    for (int part = 0; part < getNumParts(); ++part)
        for (int measure = 0; measure < getNumMeasures(); ++measure)
            for (int voice = 0; voice < numVoices; ++voice)
                for (auto staff : { Staff::treble, Staff::bass })
                    for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
                    {
                        auto& ties = getMeasure (part, measure).ties[getLane (staff, voice)][(size_t) slot];
                        std::erase_if (ties, [&] (const music::Pitch& pitch) { return ! isTied (part, staff, measure, toBeats (slot), pitch, voice); });
                    }
}

bool Score::addTuplet (const Tuplet& tuplet)
{
    const auto slot = toSlot (tuplet.beat);
    const auto noteLength = toSlot (tuplet.noteLength);
    const auto length = Tuplet::getNormalCount (tuplet.getNumNotes()) * noteLength;
    const auto lengthAllowed = std::any_of (tupletNoteLengths.begin(), tupletNoteLengths.end(),
                                            [&] (double allowed) { return juce::exactlyEqual (allowed, tuplet.noteLength); });

    if (! juce::isPositiveAndBelow (tuplet.part, getNumParts()) || ! juce::isPositiveAndBelow (tuplet.measure, getNumMeasures())
        || ! lengthAllowed || length == 0 || ! juce::exactlyEqual (toBeats (slot), tuplet.beat) || slot < 0 || slot + length > getSlotsPerMeasure (tuplet.measure)
        || chordUsesStaff (tuplet.part, tuplet.measure, tuplet.staff))
        return false;

    auto& measure = getMeasure (tuplet.part, tuplet.measure);
    const auto staff = getLane (tuplet.staff, tuplet.voice);
    auto articulations = tuplet.articulations;

    if (std::all_of (articulations.begin(), articulations.end(), [] (auto bits) { return bits == 0; }))
        articulations.clear();
    else
        articulations.resize (tuplet.pitches.size());

    const Measure::TupletNotes written { noteLength, tuplet.pitches, tuplet.staccato, articulations };

    if (measure.tuplets[staff][(size_t) slot] == written)
        return false;

    // The notes starting while it plays go, and one held over into it ends where it starts.
    for (auto covered = slot; covered < slot + length; ++covered)
    {
        measure.notes[staff][(size_t) covered].clear();
        measure.ties[staff][(size_t) covered].clear();
        measure.lengths[staff][(size_t) covered] = slotsPerBeat;
        measure.staccato[staff][(size_t) covered] = false;
        measure.articulations[staff][(size_t) covered] = 0;
    }

    for (int earlier = 0; earlier < slot; ++earlier)
        if (! measure.notes[staff][(size_t) earlier].empty() && earlier + measure.lengths[staff][(size_t) earlier] > slot)
            measure.lengths[staff][(size_t) earlier] = fitNoteLength (slot - earlier, slot - earlier);

    measure.removeTuplets (tuplet.staff, slot, slot + length, tuplet.voice);
    measure.clearRests (tuplet.staff, slot, slot + length, tuplet.voice);
    measure.tuplets[staff][(size_t) slot] = written;

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

std::vector<Tuplet> Score::getTuplets (int part, Staff staff, int measure, int voice) const
{
    std::vector<Tuplet> found;
    const auto& target = getMeasure (part, measure);

    for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
        if (const auto& written = target.tuplets[getLane (staff, voice)][(size_t) slot];
            written.has_value() && slot + written->getLength() <= getSlotsPerMeasure (measure))
            found.push_back ({ staff, measure, toBeats (slot), part, toBeats (written->noteLength), written->pitches, written->staccato, voice, written->articulations });

    return found;
}

std::optional<Tuplet> Score::getTuplet (int part, Staff staff, int measure, double beat, int voice) const
{
    if (! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return {};

    for (const auto& tuplet : getTuplets (part, staff, measure, voice))
        if (beat >= tuplet.beat - 1.0e-9 && beat < tuplet.beat + tuplet.getLength() - 1.0e-9)
            return tuplet;

    return {};
}

bool Score::removeTuplet (int part, Staff staff, int measure, double beat, int voice)
{
    const auto tuplet = getTuplet (part, staff, measure, beat, voice);

    if (! tuplet.has_value())
        return false;

    getMeasure (part, measure).tuplets[getLane (staff, voice)][(size_t) toSlot (tuplet->beat)].reset();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::addRest (int part, Staff staff, int measure, double beat, double restLength, int voice)
{
    const auto slot = toSlot (beat);
    const auto slots = getSlotsPerMeasure (measure);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, slots) || chordUsesStaff (part, measure, staff))
        return false;

    auto& target = getMeasure (part, measure);
    const auto s = getLane (staff, voice);
    const auto length = fitNoteLength (toSlot (restLength), slots - slot);

    if (target.rests[s][(size_t) slot] == length)
        return false;

    // The notes starting while it lasts go, and one held over into it ends where it starts, as
    // do tuplets and other rests.
    for (auto covered = slot; covered < slot + length; ++covered)
    {
        target.notes[s][(size_t) covered].clear();
        target.ties[s][(size_t) covered].clear();
        target.lengths[s][(size_t) covered] = slotsPerBeat;
        target.staccato[s][(size_t) covered] = false;
        target.articulations[s][(size_t) covered] = 0;
    }

    for (int earlier = 0; earlier < slot; ++earlier)
        if (! target.notes[s][(size_t) earlier].empty() && earlier + target.lengths[s][(size_t) earlier] > slot)
            target.lengths[s][(size_t) earlier] = fitNoteLength (slot - earlier, slot - earlier);

    target.removeTuplets (staff, slot, slot + length, voice);
    target.clearRests (staff, slot, slot + length, voice);
    target.rests[s][(size_t) slot] = length;

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

std::optional<double> Score::getRestLength (int part, Staff staff, int measure, double beat, int voice) const
{
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, maxSlotsPerMeasure))
        return {};

    if (const auto length = getMeasure (part, measure).rests[getLane (staff, voice)][(size_t) slot]; length > 0)
        return toBeats (length);

    return {};
}

bool Score::removeRest (int part, Staff staff, int measure, double beat, int voice)
{
    if (! getRestLength (part, staff, measure, beat, voice).has_value())
        return false;

    getMeasure (part, measure).rests[getLane (staff, voice)][(size_t) toSlot (beat)] = 0;
    sendSynchronousChangeMessage();
    return true;
}

bool Score::hasNoteAt (int part, Staff staff, int measure, double beat, int step, int voice) const
{
    const auto& notes = getNotes (part, staff, measure, beat, voice);
    return std::any_of (notes.begin(), notes.end(), [step] (const music::Pitch& pitch) { return pitch.step == step; });
}

bool Score::removeNote (int part, Staff staff, int measure, double beat, music::Pitch pitch, int voice)
{
    const auto slot = (size_t) toSlot (beat);
    auto& target = getMeasure (part, measure);
    auto& notes = target.notes[getLane (staff, voice)][slot];

    if (std::erase (notes, pitch) == 0)
        return false;

    if (notes.empty())
    {
        target.lengths[getLane (staff, voice)][slot] = slotsPerBeat;
        target.staccato[getLane (staff, voice)][slot] = false;
        target.articulations[getLane (staff, voice)][slot] = 0;
    }

    pruneTies();
    sendSynchronousChangeMessage();
    return true;
}

bool Score::removeNotesAt (int part, Staff staff, int measure, double beat, int step, int voice)
{
    const auto slot = (size_t) toSlot (beat);
    auto& target = getMeasure (part, measure);
    auto& notes = target.notes[getLane (staff, voice)][slot];

    if (std::erase_if (notes, [step] (const music::Pitch& pitch) { return pitch.step == step; }) == 0)
        return false;

    if (notes.empty())
    {
        target.lengths[getLane (staff, voice)][slot] = slotsPerBeat;
        target.staccato[getLane (staff, voice)][slot] = false;
        target.articulations[getLane (staff, voice)][slot] = 0;
    }

    pruneTies();

    sendSynchronousChangeMessage();
    return true;
}

//==============================================================================
std::optional<music::Dynamic> Score::getDynamic (int part, int measure, double beat) const
{
    return getMeasure (part, measure).dynamics[(size_t) toSlot (beat)];
}

void Score::setDynamic (int part, int measure, double beat, std::optional<music::Dynamic> dynamic)
{
    jassert (juce::isPositiveAndBelow (toSlot (beat), maxSlotsPerMeasure));
    auto& marked = getMeasure (part, measure).dynamics[(size_t) toSlot (beat)];

    if (marked == dynamic)
        return;

    marked = dynamic;
    sendSynchronousChangeMessage();
}

std::optional<music::Dynamic> Score::getDynamicInForce (int part, int measure, double beat) const
{
    for (auto slot = juce::jmin (toSlot (beat), getSlotsPerMeasure (measure) - 1); measure >= 0; --measure, slot = getSlotsPerMeasure (measure) - 1)
        for (; slot >= 0; --slot)
            if (const auto dynamic = getMeasure (part, measure).dynamics[(size_t) slot])
                return dynamic;

    return {};
}

std::vector<HairpinMark> Score::getHairpins (int part) const
{
    const auto scoreEnd = getMeasureStartSlot (getNumMeasures());
    std::vector<HairpinMark> hairpins;

    for (int measure = 0, measureStart = 0; measure < getNumMeasures(); measureStart += getSlotsPerMeasure (measure), ++measure)
        for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
            if (const auto& hairpin = getMeasure (part, measure).hairpins[(size_t) slot])
                hairpins.push_back ({ measure, toBeats (slot), hairpin->type,
                                      toBeats (juce::jmin (hairpin->length, scoreEnd - measureStart - slot)) });

    return hairpins;
}

void Score::setHairpin (int part, const HairpinMark& hairpin)
{
    const auto slot = toSlot (hairpin.beat);

    if (! juce::isPositiveAndBelow (hairpin.measure, getNumMeasures()) || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (hairpin.measure)))
        return;

    // In 64ths from the start of the score, at least an eighth note long if there's room
    const auto start = getMeasureStartSlot (hairpin.measure) + slot;
    const auto room = getMeasureStartSlot (getNumMeasures()) - start;
    const auto end = start + juce::jlimit (juce::jmin (slotsPerBeat / 2, room), room, toSlot (hairpin.length));

    // The hairpins it overlaps make way for it.
    for (const auto& other : getHairpins (part))
    {
        const auto otherStart = getMeasureStartSlot (other.measure) + toSlot (other.beat);

        if (otherStart < end && otherStart + toSlot (other.length) > start)
            getMeasure (part, other.measure).hairpins[(size_t) toSlot (other.beat)].reset();
    }

    getMeasure (part, hairpin.measure).hairpins[(size_t) slot] = HairpinStart { hairpin.type, end - start };
    sendSynchronousChangeMessage();
}

void Score::removeHairpin (int part, int measure, double beat)
{
    auto& hairpin = getMeasure (part, measure).hairpins[(size_t) toSlot (beat)];

    if (! hairpin.has_value())
        return;

    hairpin.reset();
    sendSynchronousChangeMessage();
}

std::vector<SlurMark> Score::getSlurs (int part) const
{
    const auto scoreEnd = getMeasureStartSlot (getNumMeasures());
    std::vector<SlurMark> slurs;

    if (! juce::isPositiveAndBelow (part, getNumParts()))
        return slurs;

    for (int measure = 0, measureStart = 0; measure < getNumMeasures(); measureStart += getSlotsPerMeasure (measure), ++measure)
        for (auto staff : { Staff::treble, Staff::bass })
            for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
                if (const auto& slur = getMeasure (part, measure).slurs[(size_t) staff][(size_t) slot];
                    slur.has_value() && measureStart + slot + slur->length < scoreEnd)
                    slurs.push_back ({ staff, slur->voice, measure, toBeats (slot), toBeats (slur->length) });

    std::stable_sort (slurs.begin(), slurs.end(), [] (const SlurMark& a, const SlurMark& b)
    {
        return a.measure != b.measure ? a.measure < b.measure : a.beat < b.beat;
    });

    return slurs;
}

bool Score::setSlur (int part, const SlurMark& slur)
{
    const auto slot = toSlot (slur.beat);
    const auto length = toSlot (slur.length);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (slur.measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (slur.measure)) || length <= 0)
        return false;

    // In 64ths from the start of the score, to where its last note starts, which has to be in the score
    const auto start = getMeasureStartSlot (slur.measure) + slot;
    const auto end = start + length;

    if (end >= getMeasureStartSlot (getNumMeasures()))
        return false;

    const SlurStart written { juce::jlimit (0, numVoices - 1, slur.voice), length };

    if (getMeasure (part, slur.measure).slurs[(size_t) slur.staff][(size_t) slot] == written)
        return false;

    // The slurs it overlaps on its staff, in its voice, make way for it.
    for (const auto& other : getSlurs (part))
    {
        const auto otherStart = getMeasureStartSlot (other.measure) + toSlot (other.beat);

        if (other.staff == slur.staff && other.voice == written.voice && otherStart < end && otherStart + toSlot (other.length) > start)
            getMeasure (part, other.measure).slurs[(size_t) other.staff][(size_t) toSlot (other.beat)].reset();
    }

    getMeasure (part, slur.measure).slurs[(size_t) slur.staff][(size_t) slot] = written;
    sendSynchronousChangeMessage();
    return true;
}

bool Score::removeSlur (int part, Staff staff, int measure, double beat, int voice)
{
    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return false;

    auto& slur = getMeasure (part, measure).slurs[(size_t) staff][(size_t) juce::jlimit (0, maxSlotsPerMeasure - 1, toSlot (beat))];

    if (! slur.has_value() || slur->voice != voice)
        return false;

    slur.reset();
    sendSynchronousChangeMessage();
    return true;
}

std::vector<PedalSpan> Score::getPedals (int part) const
{
    // Walking through the marks in order: down starts one, up ends it, and another down without
    // an up in between ends it too.
    std::vector<PedalSpan> spans;
    auto down = false;

    for (int measure = 0, measureStart = 0; measure < getNumMeasures(); measureStart += getSlotsPerMeasure (measure), ++measure)
    {
        for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
        {
            const auto marks = getMeasure (part, measure).pedalMarks[(size_t) slot];
            const auto at = toBeats (measureStart + slot);

            if ((marks & pedalUp) != 0 && down)
            {
                spans.back().end = at;
                down = false;
            }

            if ((marks & pedalDown) != 0)
            {
                if (down)
                {
                    spans.back().end = at;
                    spans.back().lifted = false;
                }

                spans.push_back ({ at, at, true });
                down = true;
            }
        }
    }

    if (down)
    {
        spans.back().end = toBeats (getMeasureStartSlot (getNumMeasures()));
        spans.back().lifted = false;
    }

    return spans;
}

void Score::setPedals (int part, const std::vector<PedalSpan>& spans)
{
    const auto scoreEnd = getMeasureStartSlot (getNumMeasures());

    for (int measure = 0; measure < getNumMeasures(); ++measure)
    {
        auto& marks = getMeasure (part, measure).pedalMarks;
        std::fill (marks.begin(), marks.begin() + getSlotsPerMeasure (measure), (juce::uint8) 0);
    }

    const auto mark = [&] (double beats, juce::uint8 what)
    {
        if (const auto at = toSlot (beats); juce::isPositiveAndBelow (at, scoreEnd))
        {
            const auto [measure, slot] = findMeasureSlot (at);
            getMeasure (part, measure).pedalMarks[(size_t) slot] |= what;
        }
    };

    for (const auto& span : spans)
    {
        mark (span.start, pedalDown);

        if (span.lifted)
            mark (span.end, pedalUp);
    }

    sendSynchronousChangeMessage();
}

int Score::getVelocity (int part, int measure, double beat) const
{
    // Everything's counted in 64ths from the start of the score, up to the point asked about.
    const auto point = getMeasureStartSlot (measure) + juce::jmin (toSlot (beat), getSlotsPerMeasure (measure));
    auto velocity = (double) music::unmarkedVelocity;

    /** The hairpin under way: where it ends, and where it's going from, and to, if it has a dynamic to aim for */
    struct Under
    {
        music::Hairpin type;
        int end, from;
        double fromVelocity;
        std::optional<double> target;
        int reachAt = 0;
    };

    std::optional<Under> hairpin;

    // From a point in a hairpin, it aims for the next dynamic marked, reaching it at the
    // dynamic, or the hairpin's end, if that comes first. Not if another hairpin starts after
    // this one before it, or it's the wrong way, louder for a decrescendo or softer for a
    // crescendo; then it goes on towards the loudest or softest.
    const auto aim = [&] (Under& under)
    {
        under.target.reset();

        auto [m, firstSlot] = findMeasureSlot (under.from + 1);

        for (auto position = under.from + 1; m < getNumMeasures(); ++m, firstSlot = 0)
        for (auto slot = (size_t) firstSlot; slot < (size_t) getSlotsPerMeasure (m); ++slot, ++position)
        {
            const auto& marks = getMeasure (part, m);

            if (const auto& dynamic = marks.dynamics[slot])
            {
                const auto target = (double) music::getDynamicVelocity (*dynamic);

                if (under.type == music::Hairpin::crescendo ? target > under.fromVelocity : target < under.fromVelocity)
                {
                    under.target = target;
                    under.reachAt = juce::jmin (position, under.end);
                }

                return;
            }

            if (position >= under.end && marks.hairpins[slot].has_value())
                return;
        }
    };

    const auto moveOn = [&] (int to)
    {
        if (! hairpin.has_value())
            return;

        if (const auto until = juce::jmin (to, hairpin->end); until > hairpin->from)
        {
            if (hairpin->target.has_value())
                velocity = hairpin->fromVelocity + (*hairpin->target - hairpin->fromVelocity)
                                                       * (double) (juce::jmin (until, hairpin->reachAt) - hairpin->from) / (double) (hairpin->reachAt - hairpin->from);
            else
                velocity = music::applyHairpin (hairpin->type, hairpin->fromVelocity, toBeats (until - hairpin->from));
        }

        if (to >= hairpin->end)
            hairpin.reset();
    };

    for (int m = 0, measureStart = 0; m <= measure && m < getNumMeasures(); measureStart += getSlotsPerMeasure (m), ++m)
    {
        for (int slot = 0; slot < getSlotsPerMeasure (m) && measureStart + slot <= point; ++slot)
        {
            const auto position = measureStart + slot;
            const auto& marks = getMeasure (part, m);
            const auto& dynamic = marks.dynamics[(size_t) slot];
            const auto& start = marks.hairpins[(size_t) slot];

            if (! dynamic.has_value() && ! start.has_value())
                continue;

            moveOn (position);

            // A dynamic sets the velocity, and a hairpin moves it on from there. A dynamic in the
            // middle of a hairpin starts it again from there, aiming for the next.
            if (dynamic.has_value())
                velocity = music::getDynamicVelocity (*dynamic);

            if (start.has_value())
                hairpin = Under { start->type, position + start->length, position, velocity };

            if (hairpin.has_value())
            {
                hairpin->from = position;
                hairpin->fromVelocity = velocity;
                aim (*hairpin);
            }
        }
    }

    moveOn (point);
    return juce::jlimit (1, 127, (int) std::lround (velocity));
}

//==============================================================================
const MeasureChord* Score::getChord (int part, int measure, int index) const
{
    const auto& target = getMeasure (part, measure);

    if (! juce::isPositiveAndBelow (index, getNumChords (target, measure)))
        return nullptr;

    const auto& chord = target.getChord (index);
    return chord.has_value() ? &*chord : nullptr;
}

bool Score::canDivide (int division, int measure) const noexcept
{
    const auto beats = getBeatsPerMeasure (measure);
    return division == 1 || (division == 2 && beats % 2 == 0) || (division == 3 && beats == 3) || (division == 4 && beats == 4);
}

int Score::getDivision (const MeasureChord& chord, int measure) const noexcept
{
    return canDivide (chord.style.division, measure) ? chord.style.division : 1;
}

int Score::getNumChords (const Measure& target, int measure) const noexcept
{
    return target.chord.has_value() ? getDivision (*target.chord, measure) : 1;
}

int Score::getNumChords (int part, int measure) const
{
    return getNumChords (getMeasure (part, measure), measure);
}

int Score::getChordIndexAt (int part, int measure, double beat) const
{
    const auto numChords = getNumChords (part, measure);
    return juce::jlimit (0, numChords - 1, toSlot (beat) / (getSlotsPerMeasure (measure) / numChords));
}

int Score::getChordSlots (const MeasureChord& chord, int measure) const
{
    return getSlotsPerMeasure (measure) / getDivision (chord, measure);
}

void Score::setChord (int part, int measure, std::optional<MeasureChord> chord, int index)
{
    auto& target = getMeasure (part, measure);
    target.getChord (index) = std::move (chord);
    tidyMeasureChords (target, measure);
    pruneTies();
    sendSynchronousChangeMessage();
}

std::vector<Score::PlacedChord> Score::placeChords (int firstMeasure, const std::vector<MeasureChord>& chords, const std::vector<int>& chordMeasures,
                                                    const std::vector<int>& chordPositions, int& length) const
{
    std::vector<PlacedChord> placed;
    length = 0;
    std::optional<std::pair<int, int>> group;     // the division and position of the part of a measure before

    for (size_t i = 0; i < chords.size(); ++i)
    {
        const auto& chord = chords[i];
        const auto division = chord.style.division;
        const auto position = i < chordPositions.size() ? chordPositions[i] : 0;

        // On in the same measure while it's a later part of it
        const auto sameMeasure = group.has_value() && group->first == division && position > group->second;

        if (chord.style.isDivided() && canDivide (division, firstMeasure + (sameMeasure ? length - 1 : length)) && ! chord.style.rhythm.has_value()
            && juce::isPositiveAndBelow (position, division))
        {
            if (! sameMeasure)
                ++length;

            placed.push_back ({ length - 1, 1, position });
            group = std::pair (division, position);
            continue;
        }

        group.reset();
        const auto numMeasures = getChordMeasures (chord, firstMeasure + length, chordMeasures, i);
        placed.push_back ({ length, numMeasures, std::nullopt });
        length += juce::jmax (numMeasures, getRhythmMeasureCount (chord, firstMeasure + length), chord.style.measures);
    }

    return placed;
}

void Score::setChords (int part, int firstMeasure, const std::vector<MeasureChord>& chords,
                       const std::vector<int>& chordMeasures, const std::vector<int>& chordPositions)
{
    if (firstMeasure < 0 || chords.empty())
        return;

    auto length = 0;
    const auto placed = placeChords (firstMeasure, chords, chordMeasures, chordPositions, length);
    std::optional<int> groupMeasure;

    for (size_t i = 0; i < chords.size(); ++i)
    {
        const auto measure = firstMeasure + placed[i].measure;

        if (! placed[i].position.has_value())
        {
            auto chord = chords[i];
            chord.style.division = 1;
            putChord (part, measure, chord, placed[i].numMeasures);
            groupMeasure.reset();
            continue;
        }

        while (getNumMeasures() <= measure)
        {
            for (auto& eachPart : parts)
                eachPart.measures.emplace_back();

            repeats.emplace_back();
        }

        // A measure starting afresh has rests in the parts no chord goes in.
        auto& target = getMeasure (part, measure);

        if (groupMeasure != measure)
        {
            target.clearChords();

            for (int index = 0; index < chords[i].style.division; ++index)
                target.getChord (index) = MeasureChord { {}, {}, chords[i].style, {}, {} };

            groupMeasure = measure;
        }

        auto chord = chords[i];
        chord.tiedToNext = false;
        chord.rhythmMeasure = 0;
        chord.style.measures = 1;
        target.getChord (*placed[i].position) = chord;
        tidyMeasureChords (target, measure);
        untieOrphanedChord (part, measure + 1);
    }

    pruneTies();
    sendSynchronousChangeMessage();
}

int Score::getChordsLength (int firstMeasure, const std::vector<MeasureChord>& chords, const std::vector<int>& chordMeasures,
                            const std::vector<int>& chordPositions) const
{
    auto length = 0;
    placeChords (firstMeasure, chords, chordMeasures, chordPositions, length);
    return length;
}

int Score::getChordMeasures (const MeasureChord& chord, int measure, const std::vector<int>& chordMeasures, size_t index) const
{
    // One for each measure it was tied over, or with a rhythm, the rhythm's measures, so the
    // rhythm goes again for each of them.
    const auto tiedOver = index < chordMeasures.size() ? juce::jmax (1, chordMeasures[index]) : 1;
    return tiedOver * getRhythmMeasureCount (chord, measure);
}

int Score::getRhythmMeasureCount (const MeasureChord& chord, int measure) const
{
    return chord.style.rhythm.has_value() ? ::getRhythmMeasureCount (*chord.style.rhythm, getSlotsPerMeasure (measure)) : 1;
}

int Score::putChord (int part, int firstMeasure, const MeasureChord& chord, int numMeasures)
{
    const auto rhythmMeasures = getRhythmMeasureCount (chord, firstMeasure);
    const auto count = juce::jmax (numMeasures, rhythmMeasures, chord.style.measures);

    // A block chord with its note length left to its type, lasting the measure, is tied over
    // from each of its measures to the next, and so is one lasting two measures. One chosen to
    // last the measure is played again.
    const auto tied = chord.style.canTieOver();

    while (getNumMeasures() < firstMeasure + count)
    {
        for (auto& eachPart : parts)
            eachPart.measures.emplace_back();

        repeats.emplace_back();
    }

    for (int i = 0; i < count; ++i)
    {
        auto& target = getMeasure (part, firstMeasure + i);
        target.chord = chord;
        target.chord->style.division = 1;        // lasting the measure, in place of any halves or thirds it had
        target.chord->rhythmMeasure = i % rhythmMeasures;
        target.chord->tiedToNext = tied && i + 1 < count;
        target.secondChord.reset();
        target.thirdChord.reset();
        target.fourthChord.reset();
        tidyMeasureChords (target, firstMeasure + i);
    }

    untieOrphanedChord (part, firstMeasure + count);
    return count;
}

void Score::untieOrphanedChord (int part, int measure)
{
    if (! juce::isPositiveAndBelow (measure, getNumMeasures()) || measure == 0 || isChordTiedOver (part, measure - 1))
        return;

    auto& chord = getMeasure (part, measure).chord;

    // The second measure of one that lasted two, or of one tied over, is a chord of its own now.
    if (chord.has_value() && chord->style.measures > 1)
    {
        chord->style.measures = 1;
        tidyMeasureChords (getMeasure (part, measure), measure);
    }
}

void Score::writeChord (int part, int firstMeasure, std::optional<MeasureChord> chord, int index)
{
    const auto finished = [this]
    {
        pruneTies();
        sendSynchronousChangeMessage();
    };

    // A chord without a rhythm only, in halves or thirds, each on its own staff
    if (chord.has_value() && chord->style.isDivided())
    {
        chord->style.rhythm.reset();
        chord->style.measures = 1;
        chord->rhythmMeasure = 0;
        chord->tiedToNext = false;
    }

    auto& here = getMeasure (part, firstMeasure);

    // One of a measure's halves or thirds, even ones kept for a time signature they fit
    if (here.chord.has_value() && here.chord->style.isDivided())
    {
        const auto parts = here.chord->style.division;
        index = juce::jlimit (0, parts - 1, index);
        auto& slot = here.getChord (index);
        const auto hadNotes = slot.has_value() && slot->hasNotes();
        const MeasureChord* withNotes = nullptr;

        for (int i = 0; i < parts; ++i)
            if (i != index && here.getChord (i).has_value() && here.getChord (i)->hasNotes() && withNotes == nullptr)
                withNotes = &*here.getChord (i);

        if (! chord.has_value())
        {
            // Its part is left with rests, or with nothing in the others either, the measure has no chord.
            if (withNotes == nullptr)
                here.clearChords();
            else
                slot = MeasureChord { {}, {}, withNotes->style, {}, {} };

            tidyMeasureChords (here, firstMeasure);
            untieOrphanedChord (part, firstMeasure + 1);
            return finished();
        }

        if (chord->style.division == parts)
        {
            slot = *chord;

            // The first chord given notes in the measure goes in the others too, to start with.
            if (! hadNotes && chord->hasNotes() && withNotes == nullptr)
                for (int i = 0; i < parts; ++i)
                    here.getChord (i) = *chord;

            tidyMeasureChords (here, firstMeasure);
            return finished();
        }

        // Divided another way, it's in all of them, to start with.
        if (chord->style.isDivided())
        {
            here.clearChords();
            here.chord = *chord;
            tidyMeasureChords (here, firstMeasure);
            return finished();
        }

        // Lasting a measure or two, in place of all of them, and of whatever the next measure has
        here.clearChords();
        putChord (part, firstMeasure, *chord, 1);
        return finished();
    }

    // One tied over several measures goes in all of them still, tied if it can be.
    const auto [first, oldCount] = getChordSpan (part, firstMeasure);
    const auto* oldChord = getChord (part, first);
    const auto wasTied = oldCount > 1 && isChordTiedOver (part, first) && oldChord->style.measures <= 1;
    const auto wasTwoMeasures = oldChord != nullptr && oldChord->style.measures > 1;

    // Lasting half or a third of a measure, each of the measures it was in has it in each half
    // or third, each a chord of its own, to be changed on its own.
    if (chord.has_value() && chord->style.isDivided())
    {
        for (auto i = 0; i < oldCount; ++i)
        {
            auto& target = getMeasure (part, first + i);
            target.clearChords();
            target.chord = *chord;
            tidyMeasureChords (target, first + i);
        }

        untieOrphanedChord (part, first + oldCount);
        return finished();
    }

    const auto measures = wasTied ? oldCount : 1;
    const auto newCount = ! chord.has_value() ? 0 : juce::jmax (measures, getRhythmMeasureCount (*chord, first), chord->style.measures);

    // One lasting two measures chosen to last one leaves the second with the same chord, a
    // chord of its own. Otherwise the measures it no longer takes are left without it.
    for (auto i = newCount; i < oldCount; ++i)
    {
        auto& target = getMeasure (part, first + i);

        if (wasTwoMeasures && chord.has_value())
        {
            target.chord = *chord;
            target.chord->tiedToNext = false;
            target.chord->rhythmMeasure = 0;
            tidyMeasureChords (target, first + i);
        }
        else
        {
            target.clearChords();
        }
    }

    if (chord.has_value())
        putChord (part, first, *chord, measures);

    finished();
}

std::vector<int> Score::getChordsReplacedBy (int part, int measure, int index, const MeasureChord& chord) const
{
    std::vector<int> measures;

    if (! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return measures;

    const auto* old = getChord (part, measure, index);
    const auto& reference = old != nullptr && old->hasNotes() ? *old : chord;

    // Ones that are the same as the chord being changed, but for their length, aren't lost.
    const auto isOther = [&reference] (const std::optional<MeasureChord>& other)
    {
        return other.has_value() && other->hasNotes()
            && ! (other->spec == reference.spec && other->keyboardNotes == reference.keyboardNotes && other->style.staff == reference.style.staff
                  && other->style.type == reference.style.type && other->style.noteLength == reference.style.noteLength
                  && other->alternateNotes == reference.alternateNotes && other->movedNotes == reference.movedNotes);
    };

    const auto addMeasure = [&] (int m, int skipIndex)
    {
        if (! juce::isPositiveAndBelow (m, getNumMeasures()))
            return;

        const auto& target = getMeasure (part, m);

        for (int i = 0; i < getNumChords (target, m); ++i)
            if (i != skipIndex && isOther (target.getChord (i)) && (measures.empty() || measures.back() != m))
                measures.push_back (m);
    };

    if (chord.style.isDivided())
        return measures;

    const auto rhythmMeasures = getRhythmMeasureCount (chord, measure);
    const auto newCount = juce::jmax (rhythmMeasures, chord.style.measures);

    // From one of several in its measure, the others, and the measures after it now takes
    if (hasSeveralChords (part, measure))
    {
        addMeasure (measure, index);

        for (auto m = measure + 1; m < measure + newCount; ++m)
            addMeasure (m, -1);

        return measures;
    }

    const auto [first, oldCount] = getChordSpan (part, measure);

    for (auto m = first + oldCount; m < first + juce::jmax (oldCount, newCount); ++m)
        addMeasure (m, -1);

    return measures;
}

bool Score::isChordTiedOver (int part, int measure) const
{
    if (! juce::isPositiveAndBelow (measure + 1, getNumMeasures()))
        return false;

    const auto* chord = getChord (part, measure);
    const auto* next = getChord (part, measure + 1);

    return chord != nullptr && next != nullptr && chord->tiedToNext && next->hasNotes() && next->spec == chord->spec
        && next->keyboardNotes == chord->keyboardNotes && next->style == chord->style && next->alternateNotes == chord->alternateNotes;
}

std::pair<int, int> Score::getChordSpan (int part, int measure, int index) const
{
    const auto* chord = getChord (part, measure, index);

    if (chord == nullptr || chord->style.isDivided())
        return { measure, 1 };

    // Tied over from one measure to the next, it's the same chord in all of them.
    if (! chord->style.rhythm.has_value())
    {
        auto first = measure, last = measure;

        while (first > 0 && isChordTiedOver (part, first - 1))
            --first;

        while (isChordTiedOver (part, last))
            ++last;

        return { first, last - first + 1 };
    }

    if (chord->rhythmMeasure > measure)
        return { measure, 1 };

    // From its first, as far as each measure has it, the next of its rhythm's measures
    const auto first = measure - chord->rhythmMeasure;
    const auto wanted = getRhythmMeasureCount (*chord, first);
    auto count = 0;

    for (; count < wanted && first + count < getNumMeasures(); ++count)
    {
        const auto* other = getChord (part, first + count);

        if (other == nullptr || other->style.rhythm != chord->style.rhythm || other->rhythmMeasure != count
            || other->spec != chord->spec || other->keyboardNotes != chord->keyboardNotes)
            break;
    }

    if (measure >= first + count)
        return { measure, 1 };

    return { first, count };
}

bool Score::chordsWouldReplace (int part, int firstMeasure, int count, Staff staff) const
{
    const auto bothStaves = getAlternateStaff (part) != music::AlternateStaff::none;
    const auto hasNotes = [] (const Measure& m, Staff s)
    {
        for (int voice = 0; voice < numVoices; ++voice)
        {
            const auto& slots = m.notes[getLane (s, voice)];
            const auto& tuplets = m.tuplets[getLane (s, voice)];

            if (std::any_of (slots.begin(), slots.end(), [] (const std::vector<music::Pitch>& pitches) { return ! pitches.empty(); })
                || std::any_of (tuplets.begin(), tuplets.end(), [] (const auto& tuplet) { return tuplet.has_value(); }))
                return true;
        }

        return false;
    };

    for (auto measure = juce::jmax (0, firstMeasure); measure < juce::jmin (getNumMeasures(), firstMeasure + count); ++measure)
    {
        const auto& m = getMeasure (part, measure);

        if (m.hasChordNotes() || hasNotes (m, staff) || (bothStaves && hasNotes (m, music::getOtherStaff (staff))))
            return true;
    }

    return false;
}

void Score::replaceChordWithNotes (int part, int measure, const std::vector<Note>& notes)
{
    auto& target = getMeasure (part, measure);
    target.clearChords();
    target.clearNotes (Staff::treble);
    target.clearNotes (Staff::bass);

    for (const auto& note : notes)
    {
        const auto slot = toSlot (note.beat);

        if (! juce::isPositiveAndBelow (slot, getSlotsPerMeasure (measure)))
            continue;

        const auto lane = getLane (note.staff, note.voice);
        auto& pitches = target.notes[lane][(size_t) slot];

        if (std::find (pitches.begin(), pitches.end(), note.pitch) == pitches.end())
            pitches.insert (std::lower_bound (pitches.begin(), pitches.end(), note.pitch, comesBefore), note.pitch);

        target.lengths[lane][(size_t) slot] = fitNoteLength (toSlot (note.length), getSlotsPerMeasure (measure) - slot);
        target.staccato[lane][(size_t) slot] = note.staccato;
    }

    pruneTies();
    sendSynchronousChangeMessage();
}

int Score::getChordNoteLength (const MeasureChord& chord, int measure) const
{
    const auto measureLength = getChordSlots (chord, measure);

    if (chord.style.noteLength.has_value())
        return fitNoteLength (*chord.style.noteLength, measureLength);

    if (! music::isMelodic (chord.style.type))
        return measureLength;

    const auto notes = getChordNotes (chord);
    const auto numNotes = notes.has_value() ? (int) notes->tones.size() : 1;
    // As many as fit in the chord's beats: half the measure's, for one lasting half of it
    return slotsPerBeat / music::getArpeggioNotesPerBeat (numNotes, juce::jmax (1, measureLength / slotsPerBeat));
}

std::optional<music::Chord> Score::getChordNotes (int part, int measure, int index) const
{
    if (const auto* chord = getChord (part, measure, index))
        return getChordNotes (*chord);

    return {};
}

std::optional<music::Chord> Score::getChordNotes (const MeasureChord& chord) const
{
    if (chord.keyboardNotes.has_value())
        return music::createChord (getKey(), *chord.keyboardNotes, chord.spec, chord.style.staff);

    if (! chord.spec.isEmpty())
        return music::createChord (getKey(), chord.spec, chord.style.staff);

    return {};
}

bool Score::chordUsesStaff (int part, int measure, Staff staff) const
{
    // A measure's two halves can be on different staves, and then both staves are the chords',
    // each with rests in the half whose chord isn't on it, or the alternate staff's notes.
    const auto& target = getMeasure (part, measure);
    const auto alternate = getAlternateStaff (part) != music::AlternateStaff::none;

    for (int index = 0; index < getNumChords (target, measure); ++index)
        if (const auto& chord = target.getChord (index); chord.has_value() && chord->hasNotes() && (chord->style.staff == staff || alternate))
            return true;

    return false;
}

void Score::toggleChordNote (int part, int measure, int midiNote, const ChordStyle& styleForNewChord, int index)
{
    // A chord in several measures, as its rhythm takes, changes in all of them.
    auto& target = getMeasure (part, measure);
    index = juce::jlimit (0, getNumChords (target, measure) - 1, index);
    const auto [first, count] = getChordSpan (part, measure, index);
    auto& slot = target.getChord (index);

    if (! slot.has_value())
        slot = MeasureChord { {}, {}, styleForNewChord, {}, {} };

    // A half without notes yet takes the staff its first note's clicked on.
    if (! slot->hasNotes())
        slot->style.staff = styleForNewChord.staff;

    toggleChordNote (*slot, midiNote);
    tidyMeasureChords (target, measure);

    for (auto other = first; other < first + count; ++other)
    {
        if (other == measure)
            continue;

        auto& sharing = getMeasure (part, other);
        sharing.chord->spec = target.chord->spec;
        sharing.chord->keyboardNotes = target.chord->keyboardNotes;
        sharing.chord->movedNotes.clear();
        tidyMeasureChords (sharing, other);
    }

    pruneTies();
    sendSynchronousChangeMessage();
}

void Score::toggleChordNote (MeasureChord& chord, int midiNote) const
{
    std::vector<int> midiNotes;

    if (const auto notes = getChordNotes (chord))
        midiNotes = getMidiNotes (*notes);

    if (const auto existing = std::find (midiNotes.begin(), midiNotes.end(), midiNote); existing != midiNotes.end())
        midiNotes.erase (existing);
    else
        midiNotes.push_back (midiNote);

    const auto description = music::describeNotes (getKey(), chord.style.staff, midiNotes);
    chord.spec = description.spec;
    chord.keyboardNotes = description.keyboardNotes;
    chord.movedNotes.clear();
}

void Score::toggleAlternateNote (int part, int measure, const music::KeyboardNote& note, int index)
{
    auto& target = getMeasure (part, measure);
    index = juce::jlimit (0, getNumChords (target, measure) - 1, index);
    const auto span = getChordSpan (part, measure, index);
    auto& slot = target.getChord (index);

    if (! slot.has_value() || ! slot->hasNotes() || getAlternateStaff (part) == music::AlternateStaff::none)
        return;

    auto& chord = *slot;

    if (! chord.alternateNotes.has_value())
    {
        // Start from the notes the chord gives the alternate staff.
        std::vector<music::KeyboardNote> notes;

        for (const auto& tone : getAlternateTones (part, measure, index))
            notes.push_back ({ tone.midi, tone.pitch.getSpelling() });

        chord.alternateNotes = std::move (notes);
    }

    auto& notes = *chord.alternateNotes;

    if (std::erase_if (notes, [&] (const music::KeyboardNote& n) { return n.midi == note.midi; }) == 0)
        notes.push_back (note);

    // A chord in several measures, tied over them or in its rhythm, changes in all of them.
    for (auto other = span.first; other < span.first + span.second; ++other)
        if (other != measure)
            getMeasure (part, other).chord->alternateNotes = chord.alternateNotes;

    sendSynchronousChangeMessage();
}

std::vector<music::Tone> Score::getAlternateTones (int part, int measure, int index) const
{
    const auto* chord = getChord (part, measure, index);
    const auto alternateStaff = getAlternateStaff (part);

    if (chord == nullptr || alternateStaff == music::AlternateStaff::none)
        return {};

    if (chord->alternateNotes.has_value())
        return music::createTones (getKey(), *chord->alternateNotes);

    if (const auto notes = getChordNotes (*chord))
        return music::getAlternateTones (getKey(), *notes, chord->style.staff, alternateStaff);

    return {};
}

void Score::reshuffle (int part, int measure, int index)
{
    // A chord in several measures, as its rhythm takes, goes in the same new order in all of them.
    index = juce::jlimit (0, getNumChords (part, measure) - 1, index);
    const auto [first, count] = getChordSpan (part, measure, index);
    auto& target = getMeasure (part, first);

    if (target.getChord (index).has_value())
        target.getChord (index)->movedNotes.clear();

    tidyMeasureChords (target, first, index);

    for (auto other = first + 1; other < first + count; ++other)
    {
        auto& sharing = getMeasure (part, other);
        sharing.chord->randomOrder = target.chord->randomOrder;
        sharing.chord->movedNotes.clear();
        tidyMeasureChords (sharing, other);
    }

    sendSynchronousChangeMessage();
}

//==============================================================================
bool Score::hasNotes (int part) const
{
    for (const auto& measure : parts[(size_t) part].measures)
    {
        for (const auto& staff : measure.notes)
            for (const auto& notes : staff)
                if (! notes.empty())
                    return true;

        for (const auto& staff : measure.tuplets)
            for (const auto& tuplet : staff)
                if (tuplet.has_value())
                    return true;
    }

    return hasChords (part);
}

bool Score::isMeasureEmpty (int measure) const
{
    for (int part = 0; part < getNumParts(); ++part)
    {
        const auto& target = getMeasure (part, measure);

        if (target.hasChordNotes())
            return false;

        for (const auto& staff : target.notes)
            for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
                if (! staff[(size_t) slot].empty())
                    return false;

        for (int voice = 0; voice < numVoices; ++voice)
            for (auto staff : { Staff::treble, Staff::bass })
                if (! getTuplets (part, staff, measure, voice).empty())
                    return false;
    }

    return true;
}

bool Score::hasSecondVoice (int part, Staff staff, int measure) const
{
    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures()))
        return false;

    const auto& target = getMeasure (part, measure);
    const auto lane = getLane (staff, 1);

    for (int slot = 0; slot < getSlotsPerMeasure (measure); ++slot)
        if (! target.notes[lane][(size_t) slot].empty() || target.rests[lane][(size_t) slot] > 0)
            return true;

    return ! getTuplets (part, staff, measure, 1).empty();
}

namespace
{
    /** A note or chord, tuplet or rest written in one of a staff's voices in a measure, as
        chooseVoice() sees it: from and to which 64th it plays
    */
    struct VoiceItem
    {
        int start = 0, end = 0;
        Score::Adding kind = Score::Adding::note;
        std::vector<music::Pitch> pitches;
    };
}

Score::VoiceChoice Score::chooseVoice (int part, Staff staff, int measure, double beat, double length, Adding adding,
                                       std::optional<music::Pitch> pitch, bool asPlayed) const
{
    const auto slots = getSlotsPerMeasure (measure);
    const auto slot = toSlot (beat);

    if (! juce::isPositiveAndBelow (part, getNumParts()) || ! juce::isPositiveAndBelow (measure, getNumMeasures())
        || ! juce::isPositiveAndBelow (slot, slots) || chordUsesStaff (part, measure, staff))
        return {};

    const auto& target = getMeasure (part, measure);
    const auto end = adding == Adding::tuplet ? juce::jmin (slots, slot + toSlot (length))
                                              : slot + fitNoteLength (toSlot (length), slots - slot);

    const auto getItems = [&] (int voice)
    {
        const auto lane = getLane (staff, voice);
        std::vector<VoiceItem> items;

        for (int at = 0; at < slots; ++at)
        {
            if (const auto& notes = target.notes[lane][(size_t) at]; ! notes.empty())
                items.push_back ({ at, at + target.lengths[lane][(size_t) at], Adding::note, notes });

            if (const auto& tuplet = target.tuplets[lane][(size_t) at])
                items.push_back ({ at, at + tuplet->getLength(), Adding::tuplet, tuplet->pitches });

            if (const auto rest = target.rests[lane][(size_t) at]; rest > 0)
                items.push_back ({ at, at + rest, Adding::rest, {} });
        }

        return items;
    };

    // What's in a voice's way: what plays while it lasts, but notes it joins as a chord, starting
    // together and as long, a rest it cuts short or takes the place of, and a tuplet it takes the
    // place of.
    const auto getInTheWay = [&] (const std::vector<VoiceItem>& items)
    {
        std::vector<VoiceItem> inTheWay;

        for (const auto& item : items)
        {
            if (item.end <= slot || item.start >= end)
                continue;

            const auto together = item.start == slot;

            if ((adding == Adding::note && item.kind == Adding::note && together && item.end == end)
                || (item.kind == Adding::rest && (! together || adding == Adding::rest))
                || (adding == Adding::tuplet && item.kind == Adding::tuplet && together))
                continue;

            inTheWay.push_back (item);
        }

        return inTheWay;
    };

    const auto first = getItems (0), second = getItems (1);
    const auto firstInTheWay = getInTheWay (first), secondInTheWay = getInTheWay (second);

    if (firstInTheWay.empty())
        return { 0, false };

    const auto startsTogether = std::any_of (firstInTheWay.begin(), firstInTheWay.end(), [&] (const VoiceItem& item) { return item.start == slot; });

    // A note held from before, or starting later, is cut short or taken out, as it always was,
    // unless the measure has a second voice already for it to go in, or it was played over it.
    if (! startsTogether && ! asPlayed)
        return { secondInTheWay.empty() && ! second.empty() ? 1 : 0, false };

    // The first voice's notes it's with: their highest and lowest steps
    auto highest = std::numeric_limits<int>::min(), lowest = std::numeric_limits<int>::max();
    auto movingFrom = slot, movingTo = end;

    for (const auto& item : firstInTheWay)
    {
        for (const auto& p : item.pitches)
        {
            highest = juce::jmax (highest, p.step);
            lowest = juce::jmin (lowest, p.step);
        }

        movingFrom = juce::jmin (movingFrom, item.start);
        movingTo = juce::jmax (movingTo, item.end);
    }

    if (secondInTheWay.empty())
    {
        // Higher than them, it goes in the first voice, and they go down to the second, if it
        // has room for them.
        const auto above = pitch.has_value() && highest != std::numeric_limits<int>::min() && pitch->step > highest;
        const auto roomBelow = std::none_of (second.begin(), second.end(), [&] (const VoiceItem& item)
        {
            return item.start < movingTo && item.end > movingFrom;
        });

        if (above && roomBelow)
            return { 0, true };

        return { 1, false };
    }

    // Both voices have something else there: it's the voice it's on the side of.
    return { pitch.has_value() && lowest != std::numeric_limits<int>::max() && pitch->step >= lowest ? 0 : 1, false };
}

void Score::moveToVoice (Measure& target, Staff staff, int slot, int fromVoice, int toVoice)
{
    const auto from = getLane (staff, fromVoice), to = getLane (staff, toVoice);
    const auto at = (size_t) slot;

    target.notes[to][at] = std::exchange (target.notes[from][at], {});
    target.ties[to][at] = std::exchange (target.ties[from][at], {});
    target.lengths[to][at] = std::exchange (target.lengths[from][at], slotsPerBeat);
    target.staccato[to][at] = std::exchange (target.staccato[from][at], false);
    target.articulations[to][at] = std::exchange (target.articulations[from][at], (juce::uint8) 0);
    target.rests[to][at] = std::exchange (target.rests[from][at], 0);
    target.tuplets[to][at] = std::exchange (target.tuplets[from][at], std::nullopt);
}

void Score::moveFirstVoiceDown (int part, Staff staff, int measure, int from, int to)
{
    auto& target = getMeasure (part, measure);
    const auto lane = getLane (staff, 0);

    for (int slot = 0; slot < juce::jmin (to, getSlotsPerMeasure (measure)); ++slot)
    {
        const auto& notes = target.notes[lane][(size_t) slot];
        const auto& tuplet = target.tuplets[lane][(size_t) slot];
        const auto noteEnd = notes.empty() ? 0 : slot + target.lengths[lane][(size_t) slot];
        const auto tupletEnd = tuplet.has_value() ? slot + tuplet->getLength() : 0;

        if (juce::jmax (noteEnd, tupletEnd) > from)
        {
            // Just the note or tuplet: a rest written there stays, for what's added to take the place of.
            const auto rest = std::exchange (target.rests[lane][(size_t) slot], 0);
            moveToVoice (target, staff, slot, 0, 1);
            target.rests[lane][(size_t) slot] = rest;
        }
    }
}

std::optional<int> Score::addNoteInItsVoice (Note note, bool asPlayed)
{
    const auto choice = chooseVoice (note.part, note.staff, note.measure, note.beat, note.length, Adding::note, note.pitch, asPlayed);

    // The note may already be there, in either voice.
    for (int voice = 0; voice < numVoices; ++voice)
    {
        const auto& there = getNotes (note.part, note.staff, note.measure, note.beat, voice);

        if (std::find (there.begin(), there.end(), note.pitch) != there.end())
        {
            note.voice = voice;
            return addNote (note) ? std::optional (voice) : std::nullopt;
        }
    }

    if (choice.firstMovesDown)
        moveFirstVoiceDown (note.part, note.staff, note.measure, toSlot (note.beat), toSlot (note.beat + note.length));

    note.voice = choice.voice;
    return addNote (note) ? std::optional (choice.voice) : std::nullopt;
}

std::optional<int> Score::addRestInItsVoice (int part, Staff staff, int measure, double beat, double length, std::optional<music::Pitch> height)
{
    const auto choice = chooseVoice (part, staff, measure, beat, length, Adding::rest, height);

    if (choice.firstMovesDown)
        moveFirstVoiceDown (part, staff, measure, toSlot (beat), toSlot (beat + length));

    return addRest (part, staff, measure, beat, length, choice.voice) ? std::optional (choice.voice) : std::nullopt;
}

std::optional<int> Score::addTupletInItsVoice (Tuplet tuplet)
{
    const auto choice = chooseVoice (tuplet.part, tuplet.staff, tuplet.measure, tuplet.beat, tuplet.getLength(), Adding::tuplet,
                                     tuplet.pitches.empty() ? std::nullopt : std::optional (tuplet.pitches.front()));

    if (choice.firstMovesDown)
        moveFirstVoiceDown (tuplet.part, tuplet.staff, tuplet.measure, toSlot (tuplet.beat), toSlot (tuplet.beat + tuplet.getLength()));

    tuplet.voice = choice.voice;
    return addTuplet (tuplet) ? std::optional (choice.voice) : std::nullopt;
}

void Score::tidyVoices()
{
    for (int part = 0; part < getNumParts(); ++part)
        for (int measure = 0; measure < getNumMeasures(); ++measure)
            for (auto staff : { Staff::treble, Staff::bass })
            {
                const auto slots = getSlotsPerMeasure (measure);
                auto& target = getMeasure (part, measure);
                const auto firstLane = getLane (staff, 0), secondLane = getLane (staff, 1);

                if (! target.hasAnythingIn (secondLane))
                {
                    // Slurs over a second voice that's gone are the first's.
                    for (auto& slur : target.slurs[(size_t) staff])
                        if (slur.has_value() && slur->voice == 1)
                            slur->voice = 0;

                    continue;
                }

                const auto getEnd = [&] (size_t lane, int slot)
                {
                    const auto& tuplet = target.tuplets[lane][(size_t) slot];
                    return juce::jmax (target.notes[lane][(size_t) slot].empty() ? slot : slot + target.lengths[lane][(size_t) slot],
                                       tuplet.has_value() ? slot + tuplet->getLength() : slot,
                                       slot + target.rests[lane][(size_t) slot]);
                };

                for (int slot = 0; slot < slots; ++slot)
                {
                    const auto end = getEnd (secondLane, slot);

                    if (end == slot)
                        continue;

                    // Not while the first voice has anything
                    auto firstHasRoom = true;

                    for (int other = 0; other < juce::jmin (end, slots) && firstHasRoom; ++other)
                    {
                        const auto otherEnd = getEnd (firstLane, other);
                        firstHasRoom = otherEnd == other || otherEnd <= slot;
                    }

                    if (! firstHasRoom)
                        continue;

                    // Nor tied from a note staying in the second voice: in the measure, or at its
                    // start, the last measure
                    const auto& notes = target.notes[secondLane][(size_t) slot];
                    const auto tiedFrom = [&] (const Measure& earlier, int endingAt)
                    {
                        for (int other = 0; other < juce::jmin (endingAt, slots); ++other)
                            if (! earlier.notes[secondLane][(size_t) other].empty() && other + earlier.lengths[secondLane][(size_t) other] == endingAt)
                                for (const auto& tied : earlier.ties[secondLane][(size_t) other])
                                    if (std::find (notes.begin(), notes.end(), tied) != notes.end())
                                        return true;

                        return false;
                    };

                    if (tiedFrom (target, slot) || (slot == 0 && measure > 0 && tiedFrom (getMeasure (part, measure - 1), slots)))
                        continue;

                    moveToVoice (target, staff, slot, 1, 0);
                }

                // With nothing left in the second voice, its slurs are the first's.
                if (! target.hasAnythingIn (secondLane))
                    for (auto& slur : target.slurs[(size_t) staff])
                        if (slur.has_value() && slur->voice == 1)
                            slur->voice = 0;
            }
}

bool Score::isPartEmpty (int part) const
{
    if (hasNotes (part) || ! getHairpins (part).empty() || ! getSlurs (part).empty() || ! getPedals (part).empty())
        return false;

    for (const auto& measure : parts[(size_t) part].measures)
        for (const auto& dynamic : measure.dynamics)
            if (dynamic.has_value())
                return false;

    return true;
}

bool Score::hasChords (int part) const
{
    const auto& measures = parts[(size_t) part].measures;
    return std::any_of (measures.begin(), measures.end(), [] (const Measure& m) { return m.hasChordNotes(); });
}

void Score::copyChords (int fromPart, int toPart)
{
    jassert (fromPart != toPart);

    const auto& from = parts[(size_t) fromPart];
    auto& to = parts[(size_t) toPart];

    for (size_t m = 0; m < to.measures.size(); ++m)
    {
        auto& measure = to.measures[m];
        measure.clearNotes (Staff::treble);
        measure.clearNotes (Staff::bass);
        measure.chord = from.measures[m].chord;
        measure.secondChord = from.measures[m].secondChord;
        measure.thirdChord = from.measures[m].thirdChord;
        measure.fourthChord = from.measures[m].fourthChord;

        // Notes set by hand were for the other part's alternate staff.
        for (auto* chord : measure.getChords())
            if (chord->has_value() && from.alternateStaff != to.alternateStaff)
                (*chord)->alternateNotes.reset();

        tidyMeasureChords (measure, (int) m);
    }

    pruneTies();
    sendSynchronousChangeMessage();
}

void Score::tidyMeasureChords (Measure& measure, int measureIndex, int reshuffleIndex)
{
    // Without a chord, its notes' articulations go.
    if (! measure.hasChordNotes())
        measure.chordArticulations = {};

    // A chord lasting half, a third or a quarter of the measure has others after it, each on
    // its own staff, and a later one has a first, with rests if it has nothing else.
    if (! measure.chord.has_value())
        for (auto* later : { &measure.secondChord, &measure.thirdChord, &measure.fourthChord })
            if (later->has_value() && ! measure.chord.has_value())
                measure.chord = MeasureChord { {}, {}, (*later)->style, {}, {} };

    const auto division = measure.chord.has_value() ? juce::jlimit (1, Measure::maxChords, measure.chord->style.division) : 1;

    if (measure.chord.has_value())
        measure.chord->style.division = division;

    for (int index = 1; index < Measure::maxChords; ++index)
    {
        auto& later = measure.getChord (index);

        if (index >= division)
        {
            // Lasting longer, there's no room for it.
            later.reset();
            continue;
        }

        if (! later.has_value())
            later = measure.chord;

        later->style.division = division;
    }

    if (! measure.chord.has_value())
        return;

    // The chords replace the quarter notes on their staff. The ones on the alternate staff are
    // only hidden, since the alternate staff can be turned off for a whole part at once. Ones
    // kept for a time signature they fit don't.
    for (int index = 0; index < getNumChords (measure, measureIndex); ++index)
        if (const auto& chord = measure.getChord (index); chord.has_value() && chord->hasNotes())
            measure.clearNotes (chord->style.staff);

    for (int index = 0; index < division; ++index)
        tidyOneChord (*measure.getChord (index), measureIndex, reshuffleIndex == index);
}

void Score::tidyOneChord (MeasureChord& chord, int measure, bool reshuffleRandomOrder)
{
    if (! chord.hasNotes())
        return;

    // Lasting half or a third of a measure, it lasts one, and isn't in a rhythm.
    if (chord.style.isDivided())
    {
        chord.style.rhythm.reset();
        chord.style.measures = 1;
    }

    // Notes moved by hand stay where they were moved while there are as many of them: one for
    // each of its note lengths that fits in the chord, or each note its rhythm writes there.
    const auto* rhythm = chord.style.rhythm.has_value() ? &*chord.style.rhythm : nullptr;

    if (rhythm == nullptr)
        chord.rhythmMeasure = 0;

    // Only a block or rolled chord without a rhythm lasts two measures, and only one that can be
    // is tied over.
    if (rhythm != nullptr || music::isMelodic (chord.style.type))
        chord.style.measures = 1;

    chord.style.measures = juce::jlimit (1, 2, chord.style.measures);

    if (! chord.style.canTieOver())
        chord.tiedToNext = false;

    const auto numWritten = rhythm != nullptr ? (int) layOutRhythm (rhythm->getHitsFor (chord.style.staff), getSlotsPerMeasure (measure), chord.rhythmMeasure).size()
                                              : juce::jmax (1, getChordSlots (chord, measure) / getChordNoteLength (chord, measure));

    if (! music::isMelodic (chord.style.type) || (int) chord.movedNotes.size() != numWritten)
        chord.movedNotes.clear();

    if (chord.style.type != music::ChordType::random)
        return;

    // A Random chord has a note for each of its note lengths that fits in the measure, or each of
    // its rhythm's notes that starts afresh, and keeps its order until its notes or their number
    // change. Every note is in it, if there's room.
    const auto midiNotes = getMidiNotes (*getChordNotes (chord));
    const auto numSlots = rhythm != nullptr ? juce::jmax (1, countRhythmAttacks (rhythm->getHitsFor (chord.style.staff))) : numWritten;

    const auto orderStillFits = (int) chord.randomOrder.size() == numSlots
        && std::all_of (chord.randomOrder.begin(), chord.randomOrder.end(), [&] (int midi)
                        { return std::find (midiNotes.begin(), midiNotes.end(), midi) != midiNotes.end(); })
        && (numSlots < (int) midiNotes.size()
            || std::all_of (midiNotes.begin(), midiNotes.end(), [&] (int midi)
                            { return std::find (chord.randomOrder.begin(), chord.randomOrder.end(), midi) != chord.randomOrder.end(); }));

    if (reshuffleRandomOrder || ! orderStillFits)
        chord.randomOrder = music::createRandomOrder (midiNotes, numSlots, random);
}

//==============================================================================
namespace
{
    constexpr auto formatName = "EZ Composer score";
    constexpr auto oldFormatName = "Anthropocene Music score";     // as scores were saved when the app had its old name
    // 2: the alternate staff is the score's, not each chord's
    // 3: two parts, each with its own measures and alternate staff
    // 4: notes by eighth note, rather than by beat, with their lengths in eighths
    // 5: dynamics
    // 6: crescendos and decrescendos
    // 7: any number of parts
    // 8: notes, dynamics and hairpins by 32nd note, rather than by eighth
    // 9: a chord's note length
    // 10: the sustain pedal
    // 11: minor keys
    // 12: a minor key's chords numbered up its own scale, rather than its relative major's
    // 13: a chord's root raised
    // 14: repeat signs, and first and second endings
    // 15: staccato notes
    // 16: page names
    // 17: arpeggio and Random chord notes moved by hand
    // 18: chords written in a rhythm, in as many measures as it takes
    // 19: block chords tied over to the same chord in the next measure
    // 20: suspended chords, sus2 and sus4
    // 21: block and rolled chords lasting two measures
    // 22: the alternate staff's Root split into Root low and Root high, 5, which now opens as Root
    // 23: Root back on its own, and Octave, Block chord and Rolled chord, placed just past the chord
    // 24: triplets
    // 25: tuplets of 2 to 10 notes
    // 26: everything by 64th note, rather than by 32nd, so notes can be 64ths
    // 28: chords lasting half a measure, two to a measure
    // 29: chords lasting a third of a 3/4 measure, three to a measure
    // 30: chords lasting a quarter of a 4/4 measure, four to a measure
    // 31: a second voice on each staff
    // 32: slurs
    // 33: rit. and a tempo
    // 34: fermatas
    // 35: changes of time signature
    // 36: tenutos and accents
    // 37: articulations on chords' and tuplets' notes
    // 38: rolled chords marked on notes
    constexpr int formatVersion = 38;

    juce::var notesToJSON (const std::vector<music::KeyboardNote>& notes)
    {
        juce::Array<juce::var> list;

        for (const auto& note : notes)
            list.add (juce::Array<juce::var> { note.midi, note.spelling.letter, note.spelling.alter });

        return list;
    }

    /** A number from the file, or the fallback if it's missing or out of range. */
    int readInt (const juce::var& value, int lowest, int highest, int fallback)
    {
        if (! (value.isInt() || value.isInt64() || value.isDouble()))
            return fallback;

        const auto number = (int) value;
        return number >= lowest && number <= highest ? number : fallback;
    }

    /** An item of a JSON list, or nothing if it isn't a list, or it's past the end. */
    juce::var listItem (const juce::var& list, int index)
    {
        if (const auto* items = list.getArray(); items != nullptr && juce::isPositiveAndBelow (index, items->size()))
            return items->getReference (index);

        return {};
    }

    std::optional<std::vector<music::KeyboardNote>> readKeyboardNotes (const juce::var& value)
    {
        const auto* list = value.getArray();

        if (list == nullptr)
            return {};

        std::vector<music::KeyboardNote> notes;

        for (const auto& item : *list)
        {
            const music::KeyboardNote note { readInt (listItem (item, 0), 0, 127, -1),
                                             { readInt (listItem (item, 1), 0, 6, -1), readInt (listItem (item, 2), -2, 2, 99) } };

            // Skip anything that isn't a real note, or whose spelling doesn't match its pitch.
            if (note.midi >= 0 && note.spelling.letter >= 0 && note.spelling.alter != 99
                && note.spelling.getPitchClass() == music::mod (note.midi, 12))
                notes.push_back (note);
        }

        return notes;
    }
}

//==============================================================================
int Rhythm::getLength() const noexcept
{
    return numMeasures * beatsPerMeasure * Score::slotsPerBeat;
}

juce::String Rhythm::describe() const
{
    const auto count = [] (int n) { return juce::String (n) + (n == 1 ? " note" : " notes"); };
    const auto numNotes = [] (const std::vector<Hit>& hits)
    {
        auto n = 0;

        for (const auto& hit : hits)
            n += hit.getNumNotes();

        return n;
    };
    const auto measures = juce::String (numMeasures) + (numMeasures == 1 ? " measure" : " measures") + " of " + juce::String (beatsPerMeasure) + "/4";
    const auto& treble = staves[(size_t) music::Staff::treble];
    const auto& bass = staves[(size_t) music::Staff::bass];

    if (! treble.empty() && ! bass.empty())
        return measures + ": " + count (numNotes (treble)) + " on the treble staff, " + juce::String (numNotes (bass)) + " on the bass";

    return measures + ": " + count (numNotes (treble.empty() ? bass : treble)) + " on one staff";
}

juce::var Rhythm::toJSON() const
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("name", name);
    object->setProperty ("beatsPerMeasure", beatsPerMeasure);
    object->setProperty ("measures", numMeasures);
    object->setProperty ("slotsPerBeat", Score::slotsPerBeat);     // what its hits are counted in

    for (auto staff : { music::Staff::treble, music::Staff::bass })
    {
        juce::Array<juce::var> hits;

        // A tuplet has its notes' length and how many there are after the rest.
        for (const auto& hit : staves[(size_t) staff])
            hits.add (hit.isTuplet() ? juce::Array<juce::var> { hit.onset, hit.length, hit.staccato, false, hit.tupletNoteLength, hit.tupletNotes }
                                      : juce::Array<juce::var> { hit.onset, hit.length, hit.staccato, hit.tiedToNext });

        object->setProperty (staff == music::Staff::treble ? "treble" : "bass", hits);
    }

    return juce::var (object);
}

std::optional<Rhythm> Rhythm::fromJSON (const juce::var& json)
{
    if (! json.isObject())
        return {};

    Rhythm rhythm;
    rhythm.name = json.getProperty ("name", {}).toString().replaceCharacters ("\r\n\t", "   ").trim().substring (0, maxNameLength).trimEnd();
    rhythm.beatsPerMeasure = readInt (json.getProperty ("beatsPerMeasure", {}), 1, Score::maxBeatsPerMeasure, 4);
    rhythm.numMeasures = readInt (json.getProperty ("measures", {}), 1, 1000, 1);

    // Hits are counted in what the rhythm says, or before rhythms said, 32nds, whatever the score counts them in now.
    const auto savedPerBeat = readInt (json.getProperty ("slotsPerBeat", {}), 1, Score::slotsPerBeat, 8);
    const auto scale = Score::slotsPerBeat % savedPerBeat == 0 ? Score::slotsPerBeat / savedPerBeat : 1;

    // Notes in order, each after the one before ends, within the rhythm, as long as a note can be
    for (auto staff : { music::Staff::treble, music::Staff::bass })
    {
        auto& hits = rhythm.staves[(size_t) staff];

        if (const auto* list = json.getProperty (staff == music::Staff::treble ? "treble" : "bass", {}).getArray())
        {
            for (const auto& item : *list)
            {
                Hit hit { readInt (listItem (item, 0), 0, rhythm.getLength() / scale - 1, -1) * scale, readInt (listItem (item, 1), 1, Score::maxSlotsPerMeasure / scale, -1) * scale,
                          (bool) listItem (item, 2), (bool) listItem (item, 3), readInt (listItem (item, 4), 0, Score::maxSlotsPerMeasure / scale, 0) * scale,
                          readInt (listItem (item, 5), Tuplet::minNotes, Tuplet::maxNotes, 3) };   // triplets, saved before other tuplets

                // A tuplet's notes are a length a tuplet's can be, as many of them as its count
                // says it takes the time of, and aren't tied.
                if (! hit.isTuplet())
                    hit.tupletNotes = 0;

                if (hit.isTuplet())
                {
                    const auto allowed = std::any_of (Score::tupletNoteLengths.begin(), Score::tupletNoteLengths.end(),
                                                      [&] (double beats) { return (int) std::lround (beats * Score::slotsPerBeat) == hit.tupletNoteLength; });

                    if (! allowed || hit.length != Tuplet::getNormalCount (hit.tupletNotes) * hit.tupletNoteLength)
                        continue;

                    hit.tiedToNext = false;
                }

                if (hit.onset >= 0 && hit.length > 0 && hit.onset + hit.length <= rhythm.getLength()
                    && (hits.empty() || hits.back().onset + hits.back().length <= hit.onset))
                    hits.push_back (hit);
            }
        }
    }

    if (! rhythm.hasNotes())
        return {};

    return rhythm;
}

int getRhythmMeasureCount (const Rhythm& rhythm, int slotsPerMeasure)
{
    return juce::jmax (1, (rhythm.getLength() + slotsPerMeasure - 1) / juce::jmax (1, slotsPerMeasure));
}

namespace
{
    /** Whether a hit starts afresh, rather than being tied on from the one before */
    bool startsAfresh (const Rhythm::Hit* previous, const Rhythm::Hit& hit)
    {
        return previous == nullptr || ! previous->tiedToNext || previous->onset + previous->length != hit.onset;
    }
}

std::vector<RhythmNote> layOutRhythm (const std::vector<Rhythm::Hit>& hits, int slotsPerMeasure, int measureIndex)
{
    std::vector<RhythmNote> notes;
    const auto from = measureIndex * slotsPerMeasure, to = from + slotsPerMeasure;
    const Rhythm::Hit* previous = nullptr;
    auto attack = -1;

    for (const auto& hit : hits)
    {
        // A tuplet's three notes, each afresh, if it's all in the measure
        if (hit.isTuplet())
        {
            previous = &hit;

            for (int i = 0; i < hit.tupletNotes; ++i)
                if (++attack; hit.onset >= from && hit.onset + hit.length <= to)
                    notes.push_back ({ hit.onset - from, hit.length, hit.staccato, false, attack, hit.tupletNoteLength, i, hit.tupletNotes });

            continue;
        }

        if (startsAfresh (previous, hit))
            ++attack;

        previous = &hit;

        // In notes that fit, as long as they can be, tied together, up to each barline
        const auto end = hit.onset + hit.length;

        for (auto at = hit.onset; at < end;)
        {
            const auto piece = Score::fitNoteLength (end - at, slotsPerMeasure - at % slotsPerMeasure);
            const auto last = at + piece >= end;

            if (at >= from && at < to)
                notes.push_back ({ at - from, piece, last && hit.staccato, ! last || hit.tiedToNext, attack });

            at += piece;
        }
    }

    return notes;
}

int countRhythmAttacks (const std::vector<Rhythm::Hit>& hits)
{
    const Rhythm::Hit* previous = nullptr;
    auto attacks = 0;

    for (const auto& hit : hits)
    {
        attacks += hit.isTuplet() ? hit.tupletNotes : startsAfresh (previous, hit) ? 1 : 0;
        previous = &hit;
    }

    return attacks;
}

void Score::clear()
{
    std::vector<Part> emptied;

    for (int part = 0; part < initialParts; ++part)
        emptied.push_back ({ part < getNumParts() ? parts[(size_t) part].id : nextPartId++ });

    parts = std::move (emptied);
    repeats.assign (initialMeasures, {});
    keyIndex = 0;
    minor = false;
    openingBeatsPerMeasure = 4;
    beatsPerMinute = 120.0;
    name = {};
    sendSynchronousChangeMessage();
}

juce::var Score::toJSON (bool withPartIds) const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("format", formatName);
    root->setProperty ("version", formatVersion);
    root->setProperty ("key", keyIndex);
    root->setProperty ("minor", minor);
    root->setProperty ("beatsPerMeasure", openingBeatsPerMeasure);
    root->setProperty ("beatsPerMinute", beatsPerMinute);

    // The page's name, if it has one
    if (name.isNotEmpty())
        root->setProperty ("name", name);

    // The measures with repeat signs, by number from 0, if there are any
    if (hasRepeats())
    {
        juce::Array<juce::var> starts, ends;

        for (size_t measure = 0; measure < repeats.size(); ++measure)
        {
            if (repeats[measure].start)
                starts.add ((int) measure);

            if (repeats[measure].end)
                ends.add ((int) measure);
        }

        root->setProperty ("repeatStarts", starts);
        root->setProperty ("repeatEnds", ends);
    }

    // The measures in first and second endings, as [measure, ending], if there are any
    if (hasEndings())
    {
        juce::Array<juce::var> endings;

        for (size_t measure = 0; measure < repeats.size(); ++measure)
            if (repeats[measure].ending != 0)
                endings.add (juce::Array<juce::var> { (int) measure, repeats[measure].ending });

        root->setProperty ("endings", endings);
    }

    // The rit. and a tempo marks, as [measure, 64th of the measure], if there are any
    for (const auto [key, kind] : { std::pair { "ritardandos", music::Tempo::ritardando }, { "aTempos", music::Tempo::aTempo } })
    {
        juce::Array<juce::var> marks;

        for (size_t measure = 0; measure < repeats.size(); ++measure)
            if (const auto slot = kind == music::Tempo::ritardando ? repeats[measure].ritardando : repeats[measure].aTempo; slot >= 0)
                marks.add (juce::Array<juce::var> { (int) measure, slot });

        if (! marks.isEmpty())
            root->setProperty (key, marks);
    }

    // The changes of time signature, as [measure, beats], if there are any
    if (hasTimeSignatureChanges())
    {
        juce::Array<juce::var> changes;

        for (int measure = 1; measure < (int) repeats.size(); ++measure)
            if (const auto beats = getTimeSignatureChange (measure))
                changes.add (juce::Array<juce::var> { measure, *beats });

        root->setProperty ("timeSignatures", changes);
    }

    // A measure's chord, or one of its halves'
    const auto chordToJSON = [] (const MeasureChord& chord)
    {
        auto* chordObject = new juce::DynamicObject();
        chordObject->setProperty ("degree", chord.spec.degree);
        chordObject->setProperty ("flat", chord.spec.flat);
        chordObject->setProperty ("sharp", chord.spec.sharp);
        chordObject->setProperty ("minor", chord.spec.minor);
        chordObject->setProperty ("altered", chord.spec.altered);
        chordObject->setProperty ("addedNote", (int) chord.spec.addedNote);
        chordObject->setProperty ("inversion", chord.spec.inversion);
        chordObject->setProperty ("octave", chord.spec.octave);

        if (chord.spec.suspension != music::Suspension::none)
            chordObject->setProperty ("suspension", (int) chord.spec.suspension);
        chordObject->setProperty ("staff", chord.style.staff == Staff::treble ? "treble" : "bass");
        chordObject->setProperty ("type", (int) chord.style.type);

        if (chord.keyboardNotes.has_value())
            chordObject->setProperty ("keyboardNotes", notesToJSON (*chord.keyboardNotes));

        if (chord.alternateNotes.has_value())
            chordObject->setProperty ("alternateNotes", notesToJSON (*chord.alternateNotes));

        if (chord.style.noteLength.has_value())
            chordObject->setProperty ("noteLength", *chord.style.noteLength);

        if (chord.style.rhythm.has_value())
        {
            chordObject->setProperty ("rhythm", chord.style.rhythm->toJSON());
            chordObject->setProperty ("rhythmMeasure", chord.rhythmMeasure);
        }

        if (chord.tiedToNext)
            chordObject->setProperty ("tiedToNext", true);

        if (chord.style.measures > 1)
            chordObject->setProperty ("measures", chord.style.measures);

        if (chord.style.isDivided())
            chordObject->setProperty ("division", chord.style.division);

        juce::Array<juce::var> order;

        for (auto midi : chord.randomOrder)
            order.add (midi);

        chordObject->setProperty ("randomOrder", order);

        if (! chord.movedNotes.empty())
        {
            juce::Array<juce::var> moved;

            for (auto midi : chord.movedNotes)
                moved.add (midi);

            chordObject->setProperty ("movedNotes", moved);
        }

        return juce::var (chordObject);
    };

    const auto measureToJSON = [chordToJSON] (const Measure& measure)
    {
        auto* measureObject = new juce::DynamicObject();

        // By 64th note, every one kept, including ones hidden by a shorter time signature. A
        // staff's second voice, in scores from version 31, only where it has anything.
        for (int voice = 0; voice < numVoices; ++voice)
        for (auto staff : { Staff::treble, Staff::bass })
        {
            const auto lane = getLane (staff, voice);
            const auto key = [&] (const char* suffix)
            {
                return juce::Identifier (juce::String (staff == Staff::treble ? "treble" : "bass") + (voice > 0 ? "2" : "") + suffix);
            };

            if (voice > 0 && ! measure.hasAnythingIn (lane))
                continue;

            juce::Array<juce::var> beats;

            for (const auto& notes : measure.notes[lane])
            {
                juce::Array<juce::var> pitches;

                for (const auto& pitch : notes)
                    pitches.add (juce::Array<juce::var> { pitch.step, pitch.alter });

                beats.add (pitches);
            }

            measureObject->setProperty (key (""), beats);

            // How many 64ths the notes starting at each 64th last
            juce::Array<juce::var> lengths;

            for (auto length : measure.lengths[lane])
                lengths.add (length);

            measureObject->setProperty (key ("Lengths"), lengths);

            // The notes starting at each 64th that are tied to the next
            juce::Array<juce::var> ties;

            for (const auto& tied : measure.ties[lane])
            {
                juce::Array<juce::var> pitches;

                for (const auto& pitch : tied)
                    pitches.add (juce::Array<juce::var> { pitch.step, pitch.alter });

                ties.add (pitches);
            }

            measureObject->setProperty (key ("Ties"), ties);

            // The 64ths whose notes are staccato, if there are any
            juce::Array<juce::var> staccato;

            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (measure.staccato[lane][(size_t) slot])
                    staccato.add (slot);

            if (! staccato.isEmpty())
                measureObject->setProperty (key ("Staccato"), staccato);

            // The tenutos and accents, as [64th, bits], if there are any
            juce::Array<juce::var> articulations;

            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (const auto bits = measure.articulations[lane][(size_t) slot]; bits != 0 && ! measure.notes[lane][(size_t) slot].empty())
                    articulations.add (juce::Array<juce::var> { slot, (int) bits });

            if (! articulations.isEmpty())
                measureObject->setProperty (key ("Articulations"), articulations);

            // The tuplets, if there are any: at which 64th, their notes' length in 64ths,
            // whether they're staccato, and the three notes' pitches
            juce::Array<juce::var> tuplets;

            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
            {
                if (const auto& tuplet = measure.tuplets[lane][(size_t) slot])
                {
                    juce::Array<juce::var> pitches;

                    for (const auto& pitch : tuplet->pitches)
                        pitches.add (juce::Array<juce::var> { pitch.step, pitch.alter });

                    auto* tupletObject = new juce::DynamicObject();
                    tupletObject->setProperty ("at", slot);
                    tupletObject->setProperty ("noteLength", tuplet->noteLength);
                    tupletObject->setProperty ("pitches", pitches);

                    if (tuplet->staccato)
                        tupletObject->setProperty ("staccato", true);

                    // Each note's tenuto, accent and staccato, if any has one
                    if (std::any_of (tuplet->articulations.begin(), tuplet->articulations.end(), [] (auto bits) { return bits != 0; }))
                    {
                        juce::Array<juce::var> noteArticulations;

                        for (auto bits : tuplet->articulations)
                            noteArticulations.add ((int) bits);

                        tupletObject->setProperty ("articulations", noteArticulations);
                    }

                    tuplets.add (tupletObject);
                }
            }

            if (! tuplets.isEmpty())
                measureObject->setProperty (key ("Triplets"), tuplets);

            // The rests written, if there are any: at which 64th, and how many 64ths they last
            juce::Array<juce::var> rests;

            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (const auto length = measure.rests[lane][(size_t) slot]; length > 0)
                    rests.add (juce::Array<juce::var> { slot, length });

            if (! rests.isEmpty())
                measureObject->setProperty (key ("Rests"), rests);
        }

        // The dynamic marked at each 64th, or "" for none, if there are any
        if (std::any_of (measure.dynamics.begin(), measure.dynamics.end(), [] (const auto& d) { return d.has_value(); }))
        {
            juce::Array<juce::var> dynamics;

            for (const auto& dynamic : measure.dynamics)
                dynamics.add (dynamic.has_value() ? music::getDynamicMark (*dynamic) : juce::String());

            measureObject->setProperty ("dynamics", dynamics);
        }

        // The hairpins starting in the measure: at which 64th, which, and how many 64ths long
        juce::Array<juce::var> hairpins;

        for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
        {
            if (const auto& hairpin = measure.hairpins[(size_t) slot])
            {
                auto* hairpinObject = new juce::DynamicObject();
                hairpinObject->setProperty ("at", slot);
                hairpinObject->setProperty ("type", hairpin->type == music::Hairpin::crescendo ? "crescendo" : "decrescendo");
                hairpinObject->setProperty ("length", hairpin->length);
                hairpins.add (hairpinObject);
            }
        }

        if (! hairpins.isEmpty())
            measureObject->setProperty ("hairpins", hairpins);

        // The slurs starting in the measure: on which staff, over which voice, at which 64th, and
        // how many 64ths to where the last note starts
        juce::Array<juce::var> slurs;

        for (auto staff : { Staff::treble, Staff::bass })
        {
            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
            {
                if (const auto& slur = measure.slurs[(size_t) staff][(size_t) slot])
                {
                    auto* slurObject = new juce::DynamicObject();
                    slurObject->setProperty ("staff", staff == Staff::treble ? "treble" : "bass");
                    slurObject->setProperty ("voice", slur->voice);
                    slurObject->setProperty ("at", slot);
                    slurObject->setProperty ("length", slur->length);
                    slurs.add (slurObject);
                }
            }
        }

        if (! slurs.isEmpty())
            measureObject->setProperty ("slurs", slurs);

        // The pedal marks: at which 64th, and whether the pedal comes up, goes down, or both
        juce::Array<juce::var> pedals;

        for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
        {
            if (const auto marks = measure.pedalMarks[(size_t) slot]; marks != 0)
            {
                auto* pedalObject = new juce::DynamicObject();
                pedalObject->setProperty ("at", slot);
                pedalObject->setProperty ("up", (marks & pedalUp) != 0);
                pedalObject->setProperty ("down", (marks & pedalDown) != 0);
                pedals.add (pedalObject);
            }
        }

        if (! pedals.isEmpty())
            measureObject->setProperty ("pedals", pedals);

        // The fermatas: on which staff, and at which 64th
        juce::Array<juce::var> fermatas;

        for (auto staff : { Staff::treble, Staff::bass })
        {
            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
            {
                if (measure.fermatas[(size_t) staff][(size_t) slot])
                {
                    auto* fermataObject = new juce::DynamicObject();
                    fermataObject->setProperty ("staff", staff == Staff::treble ? "treble" : "bass");
                    fermataObject->setProperty ("at", slot);
                    fermatas.add (fermataObject);
                }
            }
        }

        if (! fermatas.isEmpty())
            measureObject->setProperty ("fermatas", fermatas);

        // The rolled chords, each at its 64th, with the lines and spaces it covers unless it's all
        juce::Array<juce::var> rolls;

        for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
        {
            if (const auto& roll = measure.rolls[(size_t) slot])
            {
                auto* rollObject = new juce::DynamicObject();
                rollObject->setProperty ("at", slot);

                if (! roll->coversAll())
                {
                    rollObject->setProperty ("low", roll->low);
                    rollObject->setProperty ("high", roll->high);
                }

                rolls.add (rollObject);
            }
        }

        if (! rolls.isEmpty())
            measureObject->setProperty ("rolls", rolls);

        // The chord's notes' tenutos, accents and staccato, as [staff, 64th, bits], if there are any
        juce::Array<juce::var> chordArticulations;

        for (auto staff : { Staff::treble, Staff::bass })
            for (int slot = 0; slot < maxSlotsPerMeasure; ++slot)
                if (const auto bits = measure.chordArticulations[(size_t) staff][(size_t) slot]; bits != 0)
                    chordArticulations.add (juce::Array<juce::var> { staff == Staff::treble ? "treble" : "bass", slot, (int) bits });

        if (! chordArticulations.isEmpty())
            measureObject->setProperty ("chordArticulations", chordArticulations);

        if (measure.chord.has_value())
            measureObject->setProperty ("chord", chordToJSON (*measure.chord));

        // The second half's or third's, from version 28, the last third's, from version 29, and
        // the last quarter's, from version 30
        if (measure.secondChord.has_value())
            measureObject->setProperty ("secondChord", chordToJSON (*measure.secondChord));

        if (measure.thirdChord.has_value())
            measureObject->setProperty ("thirdChord", chordToJSON (*measure.thirdChord));

        if (measure.fourthChord.has_value())
            measureObject->setProperty ("fourthChord", chordToJSON (*measure.fourthChord));

        return juce::var (measureObject);
    };

    juce::Array<juce::var> partList;

    for (const auto& part : parts)
    {
        juce::Array<juce::var> measureList;

        for (const auto& measure : part.measures)
            measureList.add (measureToJSON (measure));

        auto* partObject = new juce::DynamicObject();

        if (withPartIds)
            partObject->setProperty ("id", part.id);

        partObject->setProperty ("alternateStaff", (int) part.alternateStaff);
        partObject->setProperty ("measures", measureList);
        partList.add (partObject);
    }

    root->setProperty ("parts", partList);
    return root;
}

juce::Result Score::loadJSON (const juce::var& json)
{
    if (const auto format = json.getProperty ("format", {}).toString(); format != formatName && format != oldFormatName)
        return juce::Result::fail ("This isn't an EZ Composer score.");

    // Scores from before version 3 have one part, with its measures and alternate staff at the top.
    juce::Array<juce::var> partList;

    if (const auto* list = json.getProperty ("parts", {}).getArray())
        partList = *list;
    else
        partList.add (json);

    // Scores from before version 3 had a second, empty part all the same.
    std::vector<Part> loadedParts ((size_t) juce::jmax (partList.size(), json.hasProperty ("parts") ? 1 : initialParts));
    auto numMeasures = 0;

    for (int partIndex = 0; partIndex < partList.size(); ++partIndex)
    {
        const auto& partJSON = partList.getReference (partIndex);
        const auto* measureList = partJSON.getProperty ("measures", {}).getArray();

        if (measureList == nullptr)
            continue;

        std::vector<Measure> loaded;
        std::vector<music::AlternateStaff> chordAlternates;     // each chord's own, in scores from before version 2

        // Scores from before version 8 have their notes, dynamics and hairpins by eighth note, and
        // before version 4, by beat, with their lengths the same way.
        const auto version = readInt (json.getProperty ("version", {}), 1, 1000, 1);
        // From then until version 26, they're by 32nd note, and since, by 64th.
        const auto slotsPerEntry = version >= 26 ? 1 : version >= 8 ? slotsPerBeat / 8 : version >= 4 ? slotsPerBeat / 2 : slotsPerBeat;

        for (const auto& item : *measureList)
        {
            Measure measure;

            // A staff's second voice, in scores from version 31
            for (int voice = 0; voice < numVoices; ++voice)
            for (auto staff : { Staff::treble, Staff::bass })
            {
                const auto lane = getLane (staff, voice);
                const auto key = [&] (const char* suffix)
                {
                    return juce::Identifier (juce::String (staff == Staff::treble ? "treble" : "bass") + (voice > 0 ? "2" : "") + suffix);
                };

                const auto* entries = item.getProperty (key (""), {}).getArray();
                const auto* lengths = item.getProperty (key ("Lengths"), {}).getArray();
                const auto* ties = item.getProperty (key ("Ties"), {}).getArray();

                for (int entry = 0; entry < maxSlotsPerMeasure / slotsPerEntry; ++entry)
                {
                    const auto slot = (size_t) (entry * slotsPerEntry);
                    auto& notes = measure.notes[lane][slot];

                    if (const auto* pitches = entries != nullptr && entry < entries->size() ? entries->getReference (entry).getArray() : nullptr)
                        for (const auto& pitch : *pitches)
                            if (const auto step = readInt (pitch[0], 0, 80, -1); step >= 0)
                                notes.push_back ({ step, readInt (pitch[1], -2, 2, 0) });

                    std::sort (notes.begin(), notes.end(), comesBefore);
                    notes.erase (std::unique (notes.begin(), notes.end()), notes.end());

                    // Scores from before notes had lengths have quarter notes.
                    const auto hasLength = lengths != nullptr && entry < lengths->size();
                    const auto length = hasLength ? readInt (lengths->getReference (entry), 1, maxSlotsPerMeasure / slotsPerEntry, 0) * slotsPerEntry : 0;
                    measure.lengths[lane][slot] = notes.empty() || length == 0 ? slotsPerBeat : fitNoteLength (length, maxSlotsPerMeasure - (int) slot);

                    // Ties, from notes that are there. Ones that don't lead anywhere are let go
                    // once the whole score's loaded.
                    if (ties != nullptr && entry < ties->size())
                        if (const auto* pitches = ties->getReference (entry).getArray())
                            for (const auto& pitch : *pitches)
                                if (const music::Pitch tied { readInt (pitch[0], 0, 80, -1), readInt (pitch[1], -2, 2, 0) };
                                    std::find (notes.begin(), notes.end(), tied) != notes.end())
                                    measure.ties[lane][slot].push_back (tied);
                }

                // Staccato, for notes that are there, in scores from version 15
                if (const auto* staccato = item.getProperty (key ("Staccato"), {}).getArray())
                    for (const auto& entry : *staccato)
                        if (const auto slot = readInt (entry, 0, maxSlotsPerMeasure / slotsPerEntry - 1, -1) * slotsPerEntry;
                            slot >= 0 && ! measure.notes[lane][(size_t) slot].empty())
                            measure.staccato[lane][(size_t) slot] = true;

                // Tenutos and accents, in scores from version 36
                if (const auto* articulations = item.getProperty (key ("Articulations"), {}).getArray())
                    for (const auto& entry : *articulations)
                        if (const auto slot = readInt (entry[0], 0, maxSlotsPerMeasure - 1, -1);
                            slot >= 0 && ! measure.notes[lane][(size_t) slot].empty())
                            measure.articulations[lane][(size_t) slot] = (juce::uint8) readInt (entry[1], 0, tenutoBit | accentBit, 0);

                // Tuplets, in scores from version 24, each with notes of a length it can have,
                // in the measure, and not overlapping one before it
                if (const auto* tuplets = item.getProperty (key ("Triplets"), {}).getArray())
                {
                    for (const auto& t : *tuplets)
                    {
                        const auto slot = readInt (t.getProperty ("at", {}), 0, maxSlotsPerMeasure / slotsPerEntry - 1, -1) * slotsPerEntry;
                        const auto noteLength = readInt (t.getProperty ("noteLength", {}), 1, maxSlotsPerMeasure / slotsPerEntry, 0) * slotsPerEntry;
                        const auto* pitches = t.getProperty ("pitches", {}).getArray();
                        const auto lengthAllowed = std::any_of (tupletNoteLengths.begin(), tupletNoteLengths.end(),
                                                                [&] (double allowed) { return toSlot (allowed) == noteLength; });

                        if (slot < 0 || ! lengthAllowed || pitches == nullptr || pitches->size() < Tuplet::minNotes || pitches->size() > Tuplet::maxNotes
                            || slot + Tuplet::getNormalCount (pitches->size()) * noteLength > maxSlotsPerMeasure)
                            continue;

                        Measure::TupletNotes written { noteLength, {}, (bool) t.getProperty ("staccato", false), {} };
                        auto valid = true;

                        written.pitches.resize ((size_t) pitches->size());

                        for (int i = 0; i < pitches->size(); ++i)
                        {
                            const auto& pitch = pitches->getReference (i);
                            written.pitches[(size_t) i] = { readInt (pitch[0], 0, 80, -1), readInt (pitch[1], -2, 2, 0) };
                            valid = valid && written.pitches[(size_t) i].step >= 0;
                        }

                        if (! valid)
                            continue;

                        // Each note's articulations, in scores from version 37
                        if (const auto* articulations = t.getProperty ("articulations", {}).getArray(); articulations != nullptr && articulations->size() == pitches->size())
                            for (const auto& bits : *articulations)
                                written.articulations.push_back ((juce::uint8) readInt (bits, 0, tenutoBit | accentBit | staccatoBit, 0));

                        measure.removeTuplets (staff, slot, slot + written.getLength(), voice);
                        measure.tuplets[lane][(size_t) slot] = written;
                    }
                }

                // Rests written in, in scores from version 27, where nothing else is
                if (const auto* rests = item.getProperty (key ("Rests"), {}).getArray())
                {
                    for (const auto& r : *rests)
                    {
                        const auto slot = readInt (r[0], 0, maxSlotsPerMeasure - 1, -1);
                        const auto length = readInt (r[1], 1, maxSlotsPerMeasure, 0);

                        if (slot < 0 || length == 0)
                            continue;

                        const auto fitted = fitNoteLength (length, maxSlotsPerMeasure - slot);
                        auto clear = true;

                        for (auto covered = slot; covered < slot + fitted; ++covered)
                            clear = clear && measure.notes[lane][(size_t) covered].empty();

                        for (int earlier = 0; earlier < slot + fitted; ++earlier)
                            if (const auto& tuplet = measure.tuplets[lane][(size_t) earlier];
                                tuplet.has_value() && earlier + tuplet->getLength() > slot)
                                clear = false;

                        if (clear)
                        {
                            measure.clearRests (staff, slot, slot + fitted, voice);
                            measure.rests[lane][(size_t) slot] = fitted;
                        }
                    }
                }
            }

            if (const auto* dynamics = item.getProperty ("dynamics", {}).getArray())
                for (int entry = 0; entry < maxSlotsPerMeasure / slotsPerEntry && entry < dynamics->size(); ++entry)
                    measure.dynamics[(size_t) (entry * slotsPerEntry)] = music::findDynamic (dynamics->getReference (entry).toString());

            if (const auto* pedals = item.getProperty ("pedals", {}).getArray())
                for (const auto& pedal : *pedals)
                    if (const auto slot = readInt (pedal.getProperty ("at", {}), 0, maxSlotsPerMeasure / slotsPerEntry - 1, -1) * slotsPerEntry; slot >= 0)
                        measure.pedalMarks[(size_t) slot] = (juce::uint8) (((bool) pedal.getProperty ("up", false) ? pedalUp : 0)
                                                                           | ((bool) pedal.getProperty ("down", false) ? pedalDown : 0));

            if (const auto* hairpins = item.getProperty ("hairpins", {}).getArray())
            {
                for (const auto& hairpin : *hairpins)
                {
                    // By eighth note, under other names, before version 8
                    const auto entry = readInt (hairpin.getProperty (version >= 8 ? "at" : "eighth", {}), 0, maxSlotsPerMeasure / slotsPerEntry - 1, -1);
                    const auto slot = entry * slotsPerEntry;
                    const auto length = readInt (hairpin.getProperty (version >= 8 ? "length" : "eighths", {}), 1, std::numeric_limits<int>::max() / slotsPerEntry, 0) * slotsPerEntry;
                    const auto type = hairpin.getProperty ("type", {}).toString();

                    if (slot >= 0 && length > 0 && (type == "crescendo" || type == "decrescendo"))
                        measure.hairpins[(size_t) slot] = HairpinStart { type == "crescendo" ? music::Hairpin::crescendo : music::Hairpin::decrescendo, length };
                }
            }

            // Rolled chords, in scores from version 38
            if (const auto* rolls = item.getProperty ("rolls", {}).getArray())
            {
                for (const auto& roll : *rolls)
                {
                    const auto slot = readInt (roll.getProperty ("at", {}), 0, maxSlotsPerMeasure - 1, -1);

                    if (slot < 0)
                        continue;

                    RollRange range;

                    if (roll.hasProperty ("low") && roll.hasProperty ("high"))
                    {
                        range.low = readInt (roll.getProperty ("low", {}), 0, 80, 0);
                        range.high = readInt (roll.getProperty ("high", {}), range.low, 80, range.low);
                    }

                    measure.rolls[(size_t) slot] = range;
                }
            }

            // The chord's notes' articulations, in scores from version 37
            if (const auto* chordArticulations = item.getProperty ("chordArticulations", {}).getArray())
            {
                for (const auto& entry : *chordArticulations)
                {
                    const auto staff = entry[0].toString();
                    const auto slot = readInt (entry[1], 0, maxSlotsPerMeasure - 1, -1);

                    if (slot >= 0 && (staff == "treble" || staff == "bass"))
                        measure.chordArticulations[staff == "treble" ? 0 : 1][(size_t) slot] = (juce::uint8) readInt (entry[2], 0, tenutoBit | accentBit | staccatoBit, 0);
                }
            }

            if (const auto* fermatas = item.getProperty ("fermatas", {}).getArray())
            {
                for (const auto& fermata : *fermatas)
                {
                    const auto slot = readInt (fermata.getProperty ("at", {}), 0, maxSlotsPerMeasure - 1, -1);
                    const auto staff = fermata.getProperty ("staff", {}).toString();

                    if (slot >= 0 && (staff == "treble" || staff == "bass"))
                        measure.fermatas[staff == "treble" ? 0 : 1][(size_t) slot] = true;
                }
            }

            if (const auto* slurs = item.getProperty ("slurs", {}).getArray())
            {
                for (const auto& slur : *slurs)
                {
                    const auto slot = readInt (slur.getProperty ("at", {}), 0, maxSlotsPerMeasure - 1, -1);
                    const auto length = readInt (slur.getProperty ("length", {}), 1, std::numeric_limits<int>::max(), 0);
                    const auto staff = slur.getProperty ("staff", {}).toString();

                    if (slot >= 0 && length > 0 && (staff == "treble" || staff == "bass"))
                        measure.slurs[staff == "treble" ? 0 : 1][(size_t) slot] = SlurStart { readInt (slur.getProperty ("voice", {}), 0, numVoices - 1, 0), length };
                }
            }

            // A measure's chord, or one of its halves'
            const auto readChord = [&] (const juce::var& c)
            {
            MeasureChord chord;
            chord.spec.degree = readInt (c.getProperty ("degree", {}), -1, 6, -1);
            chord.spec.flat = (bool) c.getProperty ("flat", false);
            chord.spec.sharp = (bool) c.getProperty ("sharp", false) && ! chord.spec.flat;
            chord.spec.minor = (bool) c.getProperty ("minor", false);
            chord.spec.altered = (bool) c.getProperty ("altered", false);
            chord.spec.addedNote = (music::AddedNote) readInt (c.getProperty ("addedNote", {}), 0, 6, 0);
            chord.spec.inversion = readInt (c.getProperty ("inversion", {}), 0, 3, 0);
            chord.spec.octave = readInt (c.getProperty ("octave", {}), -1, 1, 0);
            chord.spec.suspension = (music::Suspension) readInt (c.getProperty ("suspension", {}), 0, 2, 0);
            music::tidySuspension (chord.spec);
            chord.style.staff = c.getProperty ("staff", {}).toString() == "bass" ? Staff::bass : Staff::treble;
            chord.style.type = (music::ChordType) readInt (c.getProperty ("type", {}), 0, 4, 0);
            chord.keyboardNotes = readKeyboardNotes (c.getProperty ("keyboardNotes", {}));
            chord.alternateNotes = readKeyboardNotes (c.getProperty ("alternateNotes", {}));

            // Keep only the combinations the chord panel allows: an added note suits the chord's
            // quality and can't go with + / °, and only 7th chords have a 3rd inversion.
            const auto choices = music::getAddedNoteChoices (chord.spec.minor);

            if (chord.spec.addedNote != music::AddedNote::none
                && (chord.spec.altered || std::find (choices.begin(), choices.end(), chord.spec.addedNote) == choices.end()))
                chord.spec.addedNote = music::AddedNote::none;

            if (chord.spec.inversion == 3 && chord.spec.addedNote == music::AddedNote::none)
                chord.spec.inversion = 0;

            if (chord.keyboardNotes.has_value() && chord.keyboardNotes->empty())
                chord.keyboardNotes.reset();

            if (const auto* order = c.getProperty ("randomOrder", {}).getArray())
                for (const auto& midi : *order)
                    chord.randomOrder.push_back (readInt (midi, 0, 127, 0));

            // Notes moved by hand, from version 17
            if (const auto* moved = c.getProperty ("movedNotes", {}).getArray())
                for (const auto& midi : *moved)
                    chord.movedNotes.push_back (readInt (midi, 0, 127, 0));

            // One of the note lengths there are, in slots
            if (const auto length = readInt (c.getProperty ("noteLength", {}), 1, maxSlotsPerMeasure / slotsPerEntry, 0) * slotsPerEntry; length > 0)
                chord.style.noteLength = fitNoteLength (length, length);

            // The rhythm it's written in, and which of its measures this is, from version 18
            chord.style.rhythm = Rhythm::fromJSON (c.getProperty ("rhythm", {}));

            if (chord.style.rhythm.has_value())
                chord.rhythmMeasure = readInt (c.getProperty ("rhythmMeasure", {}), 0, chord.style.rhythm->numMeasures * maxBeatsPerMeasure, 0);

            // Tied over to the next measure, from version 19, lasting two measures, from version 21
            chord.tiedToNext = (bool) c.getProperty ("tiedToNext", false);
            chord.style.measures = readInt (c.getProperty ("measures", {}), 1, 2, 1);

            // Lasting half a measure, from version 28, or a third, from version 29
            chord.style.division = c.hasProperty ("division") ? readInt (c.getProperty ("division", {}), 1, Measure::maxChords, 1)
                                                              : (bool) c.getProperty ("halfMeasure", false) ? 2 : 1;

                return chord;
            };

            if (const auto& c = item.getProperty ("chord", {}); c.isObject())
            {
                chordAlternates.push_back ((music::AlternateStaff) readInt (c.getProperty ("alternate", {}), 0, 4, 0));
                measure.chord = readChord (c);
            }

            // The second half's, from version 28
            if (const auto& c = item.getProperty ("secondChord", {}); c.isObject() && measure.chord.has_value())
                measure.secondChord = readChord (c);

            if (const auto& c = item.getProperty ("thirdChord", {}); c.isObject() && measure.chord.has_value())
                measure.thirdChord = readChord (c);

            if (const auto& c = item.getProperty ("fourthChord", {}); c.isObject() && measure.chord.has_value())
                measure.fourthChord = readChord (c);

            loaded.push_back (std::move (measure));
        }

        auto& part = loadedParts[(size_t) partIndex];
        part.measures = std::move (loaded);
        numMeasures = juce::jmax (numMeasures, (int) part.measures.size());

        if (partJSON.hasProperty ("alternateStaff"))
        {
            // 5 was Root high, in scores saved while Root was split into Root low and Root high.
            const auto alternate = readInt (partJSON.getProperty ("alternateStaff", {}), 0, 5, 0);
            part.alternateStaff = alternate == 5 ? music::AlternateStaff::root : (music::AlternateStaff) alternate;
        }
        else
        {
            // Each chord had its own alternate staff, so use the one most of them had. The others'
            // notes set by hand were for a different alternate staff.
            std::array<int, 5> counts {};

            for (auto alternate : chordAlternates)
                ++counts[(size_t) alternate];

            part.alternateStaff = (music::AlternateStaff) std::distance (counts.begin(), std::max_element (counts.begin(), counts.end()));
            size_t chordIndex = 0;

            for (auto& measure : part.measures)
                if (measure.chord.has_value())
                    if (chordAlternates[chordIndex++] != part.alternateStaff)
                        measure.chord->alternateNotes.reset();
        }
    }

    if (numMeasures == 0)
        return juce::Result::fail ("The score has no measures.");

    // Every part has as many measures as the longest.
    for (auto& part : loadedParts)
        part.measures.resize ((size_t) numMeasures);

    // Each part gets the id it was saved with, or the one the part at its place has, or a new one.
    std::vector<int> ids;

    for (size_t part = 0; part < loadedParts.size(); ++part)
    {
        const auto saved = partList.size() > (int) part ? readInt (partList.getReference ((int) part).getProperty ("id", {}), 1, std::numeric_limits<int>::max(), 0) : 0;
        const auto here = part < parts.size() ? parts[part].id : 0;
        const auto unused = [&ids] (int id) { return id > 0 && std::find (ids.begin(), ids.end(), id) == ids.end(); };
        ids.push_back (unused (saved) ? saved : unused (here) ? here : 0);
    }

    nextPartId = juce::jmax (nextPartId, *std::max_element (ids.begin(), ids.end()) + 1);

    for (size_t part = 0; part < loadedParts.size(); ++part)
        loadedParts[part].id = ids[part] > 0 ? ids[part] : nextPartId++;

    parts = std::move (loadedParts);
    keyIndex = readInt (json.getProperty ("key", {}), 0, (int) music::getMajorKeys().size() - 1, 0);
    minor = (bool) json.getProperty ("minor", false);

    // In version 11, a minor key's chords were numbered up its relative major's scale, from a
    // third above its tonic; now they count from its tonic.
    if (minor && readInt (json.getProperty ("version", {}), 1, 1000, 1) == 11)
        for (auto& part : parts)
            for (auto& measure : part.measures)
                for (auto* chord : measure.getChords())
                    if (chord->has_value() && ! (*chord)->spec.isEmpty())
                        (*chord)->spec.degree = ((*chord)->spec.degree + 2) % 7;
    openingBeatsPerMeasure = readInt (json.getProperty ("beatsPerMeasure", {}), 2, maxBeatsPerMeasure, 4);

    const auto tempo = (double) json.getProperty ("beatsPerMinute", 120.0);
    beatsPerMinute = tempo >= minBeatsPerMinute && tempo <= maxBeatsPerMinute ? tempo : 120.0;

    // A page's name, from version 16
    name = tidyName (json.getProperty ("name", {}).toString());

    // Repeat signs, in measures the score has
    repeats.assign ((size_t) getNumMeasures(), {});

    for (const auto [key, isStart] : { std::pair { "repeatStarts", true }, { "repeatEnds", false } })
        if (const auto* list = json.getProperty (key, {}).getArray())
            for (const auto& item : *list)
                if (const auto measure = readInt (item, 0, getNumMeasures() - 1, -1); measure >= 0)
                    (isStart ? repeats[(size_t) measure].start : repeats[(size_t) measure].end) = true;

    if (const auto* list = json.getProperty ("endings", {}).getArray())
        for (const auto& item : *list)
            if (const auto measure = readInt (item[0], 0, getNumMeasures() - 1, -1); measure >= 0)
                repeats[(size_t) measure].ending = readInt (item[1], 0, 2, 0);

    // Rit. and a tempo marks, from version 33
    for (const auto [key, kind] : { std::pair { "ritardandos", music::Tempo::ritardando }, { "aTempos", music::Tempo::aTempo } })
        if (const auto* list = json.getProperty (key, {}).getArray())
            for (const auto& item : *list)
                if (const auto measure = readInt (item[0], 0, getNumMeasures() - 1, -1); measure >= 0)
                    (kind == music::Tempo::ritardando ? repeats[(size_t) measure].ritardando : repeats[(size_t) measure].aTempo)
                        = readInt (item[1], 0, maxSlotsPerMeasure - 1, -1);

    // Changes of time signature, from version 35
    if (const auto* list = json.getProperty ("timeSignatures", {}).getArray())
        for (const auto& item : *list)
            if (const auto measure = readInt (item[0], 1, getNumMeasures() - 1, -1); measure >= 1)
                repeats[(size_t) measure].beatsPerMeasure = readInt (item[1], 2, maxBeatsPerMeasure, 0);

    // A saved random order is kept if it still fits its chord, and made again if not.
    tidyTimeSignatures();
    pruneTies();
    sendSynchronousChangeMessage();
    return juce::Result::ok();
}
