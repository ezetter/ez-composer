#include "InstrumentHost.h"

#include "MeasureContent.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace
{
    constexpr int midiChannel = 1;

    // How loud the metronome is, at its loudest
    constexpr float clickLevel = 0.32f;
    constexpr float clangLevel = 0.36f;

    // A chord's notes sound this far apart, from the bottom up: a little for a block chord, so
    // it doesn't sound machine-struck, and more for a rolled one.
    constexpr double blockChordSpread = 0.012;
    constexpr double rolledChordSpread = 0.06;

    // A staccato note sounds for half its written length, as notation programs play one, and is
    // silent for the rest, so it's detached from the note after it.
    constexpr double staccatoProportion = 0.5;

    // A slurred note is played legato, held on this long into the next note, in seconds, as a
    // pianist's finger stays down until the next key's played, but never longer than half its length.
    constexpr double legatoOverlap = 0.04;

    // How a slur shapes its notes' loudness, as performers do and as performance research models
    // it (see the README): its last note softer, by slurLastNoteLevel decibels, as the second of
    // a two-note slur is played; and in a phrase of three notes or more, each note louder the
    // higher it is, from slurContourSpan / 2 decibels softer at its lowest note to as much louder
    // at its highest, the span spread over the phrase's range, but over a fifth at least, so
    // a phrase moving by step doesn't swell as much as one that leaps.
    constexpr double slurLastNoteLevel = -1.5;
    constexpr double slurContourSpan = 4.0;
    constexpr double slurContourRange = 7.0;

    // Velocity as loudness: a velocity's level is 40 log10 (velocity / 127) decibels, the curve
    // General MIDI gives, so a level change multiplies velocity by 10 ^ (decibels / 40).
    constexpr double velocityDecibels = 40.0;

    // A slur's last note is let go a little early, detached from the next: by this much of its
    // length, but no more than slurEndMaxGap seconds.
    constexpr double slurEndGapProportion = 0.2;
    constexpr double slurEndMaxGap = 0.1;


    /** A note sounding from one time to another, in seconds. */
    struct Sounding
    {
        int noteNumber;
        double start;
        double end;
        int velocity;
        bool tenuto = false;        // held a little longer than it's written
    };

}

InstrumentHost::InstrumentHost()
{
    playedMidi.ensureSize (4096);

    for (int part = 0; part < Score::initialParts; ++part)
        insertPart (part);
}

void InstrumentHost::insertPart (int index)
{
    auto slot = std::make_unique<Slot>();

    {
        const juce::ScopedLock sl (lock);
        jassert (juce::isPositiveAndNotGreaterThan (index, (int) slots.size()));

        slot->midi.ensureSize (4096);

        if (sampleRate > 0.0)
            slot->gain.reset (sampleRate, 0.05);

        // The part the keyboard's playing moves down, if it was there or after.
        if (! slots.empty() && keyboardPart >= index)
            ++keyboardPart;

        slots.insert (slots.begin() + index, std::move (slot));
        nextNoteEvents.insert (nextNoteEvents.begin() + index, 0);

        // Whatever's playing has nothing for it.
        if (index <= (int) passage.events.size())
            passage.events.insert (passage.events.begin() + index, std::vector<NoteEvent>());
    }
}

void InstrumentHost::removePart (int index)
{
    std::unique_ptr<Slot> removed;

    {
        const juce::ScopedLock sl (lock);
        jassert (juce::isPositiveAndBelow (index, (int) slots.size()));

        removed = std::move (slots[(size_t) index]);
        slots.erase (slots.begin() + index);
        nextNoteEvents.erase (nextNoteEvents.begin() + index);

        if (index < (int) passage.events.size())
            passage.events.erase (passage.events.begin() + index);

        // The keyboard moves on to whichever part's active now, which the caller chooses.
        if (keyboardPart > index || keyboardPart >= (int) slots.size())
            keyboardPart = juce::jmax (0, keyboardPart - 1);

        activePart = juce::jlimit (0, juce::jmax (0, (int) slots.size() - 1), activePart.load() > index ? activePart.load() - 1 : activePart.load());
    }

    // Its instrument is released and deleted outside the lock, so the audio thread isn't held up.
    if (removed->instrument != nullptr)
        removed->instrument->releaseResources();
}

void InstrumentHost::setInstrument (int part, std::unique_ptr<juce::AudioPluginInstance> newInstrument)
{
    double currentSampleRate = 0.0;
    int currentBlockSize = 0;

    {
        const juce::ScopedLock sl (lock);
        currentSampleRate = sampleRate;
        currentBlockSize = blockSize;
    }

    if (newInstrument != nullptr)
    {
        newInstrument->setPlayHead (this);

        if (currentSampleRate > 0.0)
        {
            newInstrument->setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);
            newInstrument->prepareToPlay (currentSampleRate, currentBlockSize);
        }
    }

    {
        const juce::ScopedLock sl (lock);
        auto& slot = *slots[(size_t) part];
        std::swap (slot.instrument, newInstrument);
        allocateInstrumentBuffer (slot);
    }

    // The old instrument is released and deleted outside the lock, so the audio thread isn't held up.
    if (newInstrument != nullptr)
        newInstrument->releaseResources();
}

void InstrumentHost::setActivePart (int part)
{
    jassert (juce::isPositiveAndBelow (part, getNumParts()));

    // The audio thread notices, and lets go of the keyboard's notes on the other instrument.
    activePart = part;
}

void InstrumentHost::setVolume (int part, float decibels)
{
    slots[(size_t) part]->volume = juce::jlimit (minVolume, maxVolume, decibels);
}

void InstrumentHost::setMuted (int part, bool shouldBeMuted)
{
    slots[(size_t) part]->muted = shouldBeMuted;
}

//==============================================================================
InstrumentHost::Bus* InstrumentHost::findBus (int busId) const
{
    for (auto& bus : buses)
        if (bus->id == busId)
            return bus.get();

    return nullptr;
}

void InstrumentHost::allocateBusBuffer (Bus& bus)
{
    auto channels = 2;

    for (const auto& effect : bus.effects)
        channels = juce::jmax (channels, effect.plugin->getTotalNumInputChannels(), effect.plugin->getTotalNumOutputChannels());

    bus.buffer.setSize (channels, juce::jmax (blockSize, 1));
    bus.buffer.clear();
}

void InstrumentHost::prepareEffect (juce::AudioPluginInstance& effect)
{
    double currentSampleRate = 0.0;
    int currentBlockSize = 0;

    {
        const juce::ScopedLock sl (lock);
        currentSampleRate = sampleRate;
        currentBlockSize = blockSize;
    }

    effect.setPlayHead (this);

    if (currentSampleRate > 0.0)
    {
        effect.setRateAndBufferSizeDetails (currentSampleRate, currentBlockSize);
        effect.prepareToPlay (currentSampleRate, currentBlockSize);
    }
}

int InstrumentHost::addBus()
{
    auto bus = std::make_unique<Bus>();
    const juce::ScopedLock sl (lock);
    bus->id = nextBusId++;
    allocateBusBuffer (*bus);
    buses.push_back (std::move (bus));
    return buses.back()->id;
}

void InstrumentHost::removeBus (int busId)
{
    std::unique_ptr<Bus> removed;

    {
        const juce::ScopedLock sl (lock);
        const auto found = std::find_if (buses.begin(), buses.end(), [busId] (const auto& bus) { return bus->id == busId; });

        if (found == buses.end())
            return;

        removed = std::move (*found);
        buses.erase (found);

        for (auto& slot : slots)
            if (slot->output == busId)
                slot->output = mainOutput;

        for (auto& bus : buses)
            if (bus->output == busId)
                bus->output = mainOutput;
    }

    // Its effects are released and deleted outside the lock.
    for (auto& effect : removed->effects)
        effect.plugin->releaseResources();
}

void InstrumentHost::removeAllBuses()
{
    for (auto id : getBuses())
        removeBus (id);
}

std::vector<int> InstrumentHost::getBuses() const
{
    std::vector<int> ids;

    for (const auto& bus : buses)
        ids.push_back (bus->id);

    return ids;
}

int InstrumentHost::getBusOutput (int busId) const
{
    const auto* bus = findBus (busId);
    return bus != nullptr ? bus->output : mainOutput;
}

void InstrumentHost::setBusOutput (int busId, int output)
{
    const juce::ScopedLock sl (lock);
    auto* bus = findBus (busId);

    if (bus == nullptr)
        return;

    // Only to a bus after it, so nothing goes round in a loop
    const auto placeOf = [this] (int id) { return std::find_if (buses.begin(), buses.end(), [id] (const auto& b) { return b->id == id; }) - buses.begin(); };

    if (output == mainOutput || (findBus (output) != nullptr && placeOf (output) > placeOf (busId)))
        bus->output = output;
}

int InstrumentHost::getPartOutput (int part) const
{
    return juce::isPositiveAndBelow (part, (int) slots.size()) ? slots[(size_t) part]->output : mainOutput;
}

void InstrumentHost::setPartOutput (int part, int output)
{
    const juce::ScopedLock sl (lock);

    if (juce::isPositiveAndBelow (part, (int) slots.size()) && (output == mainOutput || findBus (output) != nullptr))
        slots[(size_t) part]->output = output;
}

int InstrumentHost::getNumEffects (int busId) const
{
    const auto* bus = findBus (busId);
    return bus != nullptr ? (int) bus->effects.size() : 0;
}

juce::AudioPluginInstance* InstrumentHost::getEffect (int busId, int index) const
{
    const auto* bus = findBus (busId);
    return bus != nullptr && juce::isPositiveAndBelow (index, (int) bus->effects.size()) ? bus->effects[(size_t) index].plugin.get() : nullptr;
}

void InstrumentHost::insertEffect (int busId, int index, std::unique_ptr<juce::AudioPluginInstance> effect)
{
    if (effect == nullptr || findBus (busId) == nullptr)
        return;

    prepareEffect (*effect);

    const juce::ScopedLock sl (lock);

    if (auto* bus = findBus (busId))
    {
        bus->effects.insert (bus->effects.begin() + juce::jlimit (0, (int) bus->effects.size(), index), Effect { std::move (effect), false });
        allocateBusBuffer (*bus);
    }
}

void InstrumentHost::removeEffect (int busId, int index)
{
    std::unique_ptr<juce::AudioPluginInstance> removed;

    {
        const juce::ScopedLock sl (lock);
        auto* bus = findBus (busId);

        if (bus == nullptr || ! juce::isPositiveAndBelow (index, (int) bus->effects.size()))
            return;

        removed = std::move (bus->effects[(size_t) index].plugin);
        bus->effects.erase (bus->effects.begin() + index);
        allocateBusBuffer (*bus);
    }

    removed->releaseResources();
}

void InstrumentHost::moveEffect (int busId, int from, int to)
{
    const juce::ScopedLock sl (lock);
    auto* bus = findBus (busId);

    if (bus == nullptr || ! juce::isPositiveAndBelow (from, (int) bus->effects.size()) || ! juce::isPositiveAndBelow (to, (int) bus->effects.size()))
        return;

    auto effect = std::move (bus->effects[(size_t) from]);
    bus->effects.erase (bus->effects.begin() + from);
    bus->effects.insert (bus->effects.begin() + to, std::move (effect));
}

bool InstrumentHost::isEffectBypassed (int busId, int index) const
{
    const auto* bus = findBus (busId);
    return bus != nullptr && juce::isPositiveAndBelow (index, (int) bus->effects.size()) && bus->effects[(size_t) index].bypassed;
}

void InstrumentHost::setEffectBypassed (int busId, int index, bool bypassed)
{
    const juce::ScopedLock sl (lock);

    if (auto* bus = findBus (busId); bus != nullptr && juce::isPositiveAndBelow (index, (int) bus->effects.size()))
        bus->effects[(size_t) index].bypassed = bypassed;
}

void InstrumentHost::processBuses (juce::AudioBuffer<float>& output, int numSamples)
{
    for (auto& busPointer : buses)
    {
        auto& bus = *busPointer;

        for (auto& effect : bus.effects)
        {
            if (effect.bypassed)
                continue;

            auto& plugin = *effect.plugin;
            const juce::ScopedLock effectLock (plugin.getCallbackLock());

            if (plugin.isSuspended())
                continue;

            // Just the channels the effect has, of the bus's
            const auto channels = juce::jmax (plugin.getTotalNumInputChannels(), plugin.getTotalNumOutputChannels());
            juce::AudioBuffer<float> through (bus.buffer.getArrayOfWritePointers(), juce::jmin (channels, bus.buffer.getNumChannels()), numSamples);
            effectMidi.clear();
            plugin.processBlock (through, effectMidi);
        }

        // On to the main output, through every channel, or to the bus it goes to
        auto* next = bus.output != mainOutput ? findBus (bus.output) : nullptr;
        auto& destination = next != nullptr ? next->buffer : output;
        const auto channels = next != nullptr ? 2 : output.getNumChannels();

        for (int channel = 0; channel < channels; ++channel)
            destination.addFrom (channel, 0, bus.buffer, juce::jmin (channel, 1), 0, numSamples);
    }
}

double InstrumentHost::getSampleRate() const
{
    const juce::ScopedLock sl (lock);
    return sampleRate > 0.0 ? sampleRate : 44100.0;
}

int InstrumentHost::getBlockSize() const
{
    const juce::ScopedLock sl (lock);
    return blockSize > 0 ? blockSize : 512;
}

//==============================================================================
double InstrumentHost::getRunningSampleRate() const
{
    const juce::ScopedLock sl (lock);
    return sampleRate;
}

void InstrumentHost::play (const Score& score, int firstMeasure, int lastMeasure, bool loop, double startBeat)
{
    if (const auto rate = getRunningSampleRate(); rate > 0.0)
        startPassage (createPassage (score, firstMeasure, lastMeasure, rate), loop, startBeat);
}

void InstrumentHost::play (const std::vector<const Score*>& pages, bool loop, double startBeat)
{
    if (const auto rate = getRunningSampleRate(); rate > 0.0 && ! pages.empty())
        startPassage (createPassage (pages, rate), loop, startBeat);
}

void InstrumentHost::startPassage (Passage newPassage, bool loop, double startBeat)
{
    {
        const juce::ScopedLock sl (lock);

        std::swap (passage, newPassage);
        std::fill (nextNoteEvents.begin(), nextNoteEvents.end(), 0);
        nextBeat = 0;
        looping = loop;
        playing = true;

        // From the start, or part way through: the notes that were sounding stop, and the pedal
        // goes where the score has it there.
        position = juce::jlimit ((int64_t) 0, passage.length, passage.getSample (startBeat, sampleRate));
        nextPosition = position;
        catchUp (false);
    }

    // The old passage is freed here, outside the lock.
}

void InstrumentHost::updatePlaying (const Score& score, int firstMeasure, int lastMeasure, std::optional<double> beat)
{
    if (const auto rate = getRunningSampleRate(); rate > 0.0 && getPlaybackPosition().has_value())
        replacePassage (createPassage (score, firstMeasure, lastMeasure, rate), beat);
}

void InstrumentHost::updatePlaying (const std::vector<const Score*>& pages, std::optional<double> beat)
{
    if (const auto rate = getRunningSampleRate(); rate > 0.0 && getPlaybackPosition().has_value() && ! pages.empty())
        replacePassage (createPassage (pages, rate), beat);
}

void InstrumentHost::replacePassage (Passage newPassage, std::optional<double> beat)
{
    {
        const juce::ScopedLock sl (lock);

        if (! playing)
            return;

        // The beat asked for, or the same beat, at the new tempo
        position = juce::jlimit ((int64_t) 0, newPassage.length,
                                 newPassage.getSample (beat.has_value() ? *beat : passage.getBeat (position, sampleRate), sampleRate));

        nextPosition = position;
        std::swap (passage, newPassage);
        catchUp (true);
    }

    // The old passage is freed here, outside the lock.
}

void InstrumentHost::jumpTo (double beat)
{
    const juce::ScopedLock sl (lock);

    if (! playing)
        return;

    position = juce::jlimit ((int64_t) 0, passage.length, passage.getSample (beat, sampleRate));
    nextPosition = position;
    catchUp (false);
}

void InstrumentHost::catchUp (bool keepNotesSounding)
{
    // The metronome carries on from the next beat.
    for (nextBeat = 0; nextBeat < passage.beats.size() && passage.beats[nextBeat].sample < position; ++nextBeat) {}

    // Each part carries on from its first event that hasn't been played yet. What it's played
    // so far is made to match: notes sounding that it wouldn't have stop, or all of them, and the
    // pedal goes where it would be.
    for (size_t part = 0; part < slots.size(); ++part)
    {
        auto& slot = *slots[part];
        auto& next = nextNoteEvents[part];
        std::bitset<128> sounding;
        auto pedalDown = false;
        next = 0;

        if (part < passage.events.size())
        {
            for (const auto& events = passage.events[part]; next < events.size() && events[next].sample < position; ++next)
            {
                if (events[next].isPedal)
                    pedalDown = events[next].isNoteOn;
                else
                    sounding[(size_t) events[next].noteNumber] = events[next].isNoteOn;
            }
        }

        if (! keepNotesSounding)
            sounding.reset();

        slot.pendingNoteOffs |= slot.scoreNotesOn & ~sounding;
        slot.scoreNotesOn &= sounding;

        if (slot.scorePedalDown != pedalDown)
        {
            slot.pendingPedal = pedalDown ? 1 : 0;
            slot.scorePedalDown = pedalDown;
        }
    }

    playbackPosition = getBeatsPlayed();
}

InstrumentHost::Passage InstrumentHost::createPassage (const std::vector<const Score*>& pages, double sampleRate)
{
    // Each page's passage, one after another, at the first page's tempo, which they all share
    Passage result;
    result.events.resize ((size_t) pages.front()->getNumParts());
    auto beat = 0.0;

    for (const auto* page : pages)
    {
        auto pagePassage = createPassage (*page, 0, page->getNumMeasures() - 1, sampleRate);
        const auto offset = result.length;

        for (size_t part = 0; part < result.events.size() && part < pagePassage.events.size(); ++part)
            for (auto event : pagePassage.events[part])
                result.events[part].push_back ({ event.sample + offset, event.noteNumber, event.isNoteOn, event.velocity, event.isPedal });

        for (const auto& pageBeat : pagePassage.beats)
            result.beats.push_back ({ pageBeat.sample + offset, pageBeat.downbeat });

        // Each page at its own tempo, which starts again where it starts
        result.tempo.append (pagePassage.tempo, beat, (double) offset / sampleRate);

        for (const auto& section : pagePassage.sections)
            result.sections.push_back ({ beat + section.beat, section.beatsPerMeasure });

        result.length += pagePassage.length;
        beat += page->getTotalBeats();
    }

    return result;
}

InstrumentHost::Passage InstrumentHost::createPassage (const Score& score, int firstMeasure, int lastMeasure, double sampleRate)
{
    Passage result;

    for (int part = 0; part < score.getNumParts(); ++part)
        result.events.push_back (createNoteEvents (score, part, firstMeasure, lastMeasure, sampleRate));

    result.tempo = score.getTempoMap();
    result.firstBeat = (double) score.getMeasureStart (firstMeasure);
    result.length = result.getSample ((double) score.getMeasureStart (lastMeasure + 1), sampleRate);

    // A section for each time signature, from where it starts
    for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
        if (measure == firstMeasure || score.getBeatsPerMeasure (measure) != score.getBeatsPerMeasure (measure - 1))
            result.sections.push_back ({ (double) score.getMeasureStart (measure), score.getBeatsPerMeasure (measure) });

    // The metronome's beats, the first of each measure its downbeat
    for (auto measure = firstMeasure;; ++measure)
    {
        const auto start = score.getMeasureStart (measure);
        auto finished = false;

        for (int beat = 0; beat < score.getBeatsPerMeasure (measure); ++beat)
        {
            const auto sample = result.getSample ((double) (start + beat), sampleRate);

            if (sample >= result.length)
            {
                finished = true;
                break;
            }

            result.beats.push_back ({ sample, beat == 0 });
        }

        if (finished)
            break;
    }

    // Nothing sounds past the end, so a loop's notes are all finished before it starts again.
    for (auto& events : result.events)
        for (auto& event : events)
            event.sample = juce::jmin (event.sample, result.length);

    return result;
}

void InstrumentHost::setLooping (bool shouldLoop)
{
    const juce::ScopedLock sl (lock);
    looping = shouldLoop;
}

void InstrumentHost::stop()
{
    const juce::ScopedLock sl (lock);

    playing = false;
    releaseScoreNotes = true;
    playbackPosition = -1.0;
}

std::optional<double> InstrumentHost::getPlaybackPosition() const noexcept
{
    if (const auto beats = playbackPosition.load(); beats >= 0.0)
        return beats;

    return {};
}

std::vector<InstrumentHost::NoteEvent> InstrumentHost::createNoteEvents (const Score& score, int part, int firstMeasure, int lastMeasure,
                                                                         double sampleRate)
{
    // When each beat comes, from the start of the first measure, at the tempo, slowing after a rit.
    const auto tempo = score.getTempoMap();
    const auto firstBeat = (double) score.getMeasureStart (firstMeasure);
    const auto firstSeconds = tempo.getSeconds (firstBeat);
    const auto secondsAt = [&] (double beat) { return tempo.getSeconds (beat) - firstSeconds; };
    std::vector<Sounding> soundings;

    // Notes tied to the next note of the same pitch, by staff and voice and pitch, waiting for that note
    // to hold them on through it, rather than playing it again
    std::map<std::pair<size_t, int>, size_t> tiedOn;

    // The slurs, from where their first notes start to where their last notes do, in beats from
    // the start of the score
    std::vector<std::pair<SlurMark, double>> slurs;     // each with where it starts

    for (const auto& slur : score.getSlurs (part))
        slurs.push_back ({ slur, score.getMeasureStart (slur.measure) + slur.beat });

    // How each slur shapes its notes' loudness: the notes under it, by where they start, in beats
    // from the start of the score, and the pitch of each, its top note for a chord, and its
    // lowest and highest.
    struct SlurNotes
    {
        std::vector<std::pair<double, int>> notes;
        int lowest = 127, highest = 0;
    };

    std::vector<SlurNotes> slurNotes;
    std::map<int, MeasureContent> contents;

    const auto contentOf = [&] (int measure) -> const MeasureContent&
    {
        if (const auto found = contents.find (measure); found != contents.end())
            return found->second;

        return contents.emplace (measure, getMeasureContent (score, part, measure)).first->second;
    };

    for (const auto& [slur, slurStart] : slurs)
    {
        SlurNotes shape;
        const auto slurEnd = slurStart + slur.length;
        constexpr auto tolerance = 0.5 / Score::slotsPerBeat;

        for (auto measure = slur.measure; measure < score.getNumMeasures() && score.getMeasureStart (measure) < slurEnd + tolerance; ++measure)
        {
            const auto& content = contentOf (measure);
            const auto* voice = slur.voice == 0 ? &content.staves[(size_t) slur.staff]
                              : content.secondVoices[(size_t) slur.staff].has_value() ? &*content.secondVoices[(size_t) slur.staff] : nullptr;

            if (voice == nullptr)
                continue;

            for (const auto& event : voice->events)
            {
                const auto at = score.getMeasureStart (measure) + event.onset;

                if (event.isRest() || at < slurStart - tolerance || at > slurEnd + tolerance)
                    continue;

                auto top = 0;

                for (const auto& tone : event.tones)
                    top = juce::jmax (top, tone.midi);

                shape.notes.push_back ({ at, top });
                shape.lowest = juce::jmin (shape.lowest, top);
                shape.highest = juce::jmax (shape.highest, top);
            }
        }

        slurNotes.push_back (std::move (shape));
    }

    /** How much louder or softer a slur makes a note starting at a beat, in decibels: its last
        note a little softer, and in a phrase of three notes or more, each louder the nearer it is
        to the phrase's highest note, rising towards it and falling away from it.
    */
    const auto getSlurLevel = [&] (Staff staff, int voice, double beat)
    {
        constexpr auto tolerance = 0.5 / Score::slotsPerBeat;
        std::optional<double> ending;   // as a slur's last note, if it's that, in case another slur starts on it

        for (size_t i = 0; i < slurs.size(); ++i)
        {
            const auto& [slur, slurStart] = slurs[i];
            const auto& shape = slurNotes[i];

            if (slur.staff != staff || slur.voice != voice || shape.notes.size() < 2)
                continue;

            const auto note = std::find_if (shape.notes.begin(), shape.notes.end(),
                                            [&] (const auto& n) { return std::abs (n.first - beat) < tolerance; });

            if (note == shape.notes.end())
                continue;

            auto level = 0.0;

            if (shape.notes.size() > 2)
            {
                const auto range = juce::jmax (slurContourRange, (double) (shape.highest - shape.lowest));
                level += slurContourSpan * ((double) (note->second - shape.lowest) / range - 0.5);
            }

            // A note one slur ends on and the next starts on begins the next phrase.
            if (note != shape.notes.end() - 1)
                return level;

            ending = level + slurLastNoteLevel;
        }

        return ending.value_or (0.0);
    };

    /** How a slur has a note played: in one, legato, or as its last note, detached a little */
    enum class Slurred { no, legato, last };

    const auto getSlurred = [&] (Staff staff, int voice, double beat)
    {
        for (const auto& [slur, start] : slurs)
        {
            const auto end = start + slur.length;

            // Within half a 64th, as a tuplet's notes needn't start on one
            constexpr auto tolerance = 0.5 / Score::slotsPerBeat;

            if (slur.staff == staff && slur.voice == voice && beat > start - tolerance && beat < end + tolerance)
                return beat > end - tolerance ? Slurred::last : Slurred::legato;
        }

        return Slurred::no;
    };

    for (auto measure = firstMeasure; measure <= lastMeasure; ++measure)
    {
        const auto start = (double) score.getMeasureStart (measure);
        const auto content = getMeasureContent (score, part, measure);

        // The rolled chords marked: for each, the notes it covers on both staves, in either
        // voice, from the bottom up, each starting a little after the one below it
        std::vector<std::pair<double, std::vector<int>>> rolls;

        for (const auto& [beat, range] : score.getRolls (part, measure))
        {
            std::vector<int> covered;

            for (const auto& staffContent : content.staves)
                for (const auto& event : staffContent.events)
                    if (std::abs (event.onset - beat) < 0.5 / Score::slotsPerBeat)
                        for (const auto& tone : event.tones)
                            if (range.covers (tone.pitch.step))
                                covered.push_back (tone.midi);

            for (const auto& second : content.secondVoices)
                if (second.has_value())
                    for (const auto& event : second->events)
                        if (std::abs (event.onset - beat) < 0.5 / Score::slotsPerBeat)
                            for (const auto& tone : event.tones)
                                if (range.covers (tone.pitch.step))
                                    covered.push_back (tone.midi);

            std::sort (covered.begin(), covered.end());
            covered.erase (std::unique (covered.begin(), covered.end()), covered.end());

            if (covered.size() > 1)
                rolls.push_back ({ beat, std::move (covered) });
        }

        const auto getRollDelay = [&] (const StaffEvent& event, const music::Tone& tone) -> std::optional<double>
        {
            for (const auto& [beat, covered] : rolls)
                if (std::abs (event.onset - beat) < 0.5 / Score::slotsPerBeat)
                    if (const auto at = std::find (covered.begin(), covered.end(), tone.midi); at != covered.end()
                        && score.getRoll (part, measure, beat)->covers (tone.pitch.step))
                        return (double) (at - covered.begin()) * rolledChordSpread;

            return {};
        };

        // Each staff's first voice, then the second, where it has one
        for (size_t lane = 0; lane < 2 * content.staves.size(); ++lane)
        {
            const auto* voice = lane < content.staves.size() ? &content.staves[lane]
                              : content.secondVoices[lane - content.staves.size()] ? &*content.secondVoices[lane - content.staves.size()]
                                                                                   : nullptr;

            if (voice == nullptr)
                continue;

            const auto& staff = *voice;

            for (const auto& event : staff.events)
            {
                // Every note is held for exactly as long as it's written: a beat for a quarter note,
                // four for a whole note, whatever wrote it. A chord written as a whole note lasts
                // the measure because that's how long a whole note is in 4/4. Only a staccato note
                // is let go sooner.
                const auto onset = secondsAt (start + event.onset);
                const auto end = secondsAt (start + event.onset + event.getPlayedBeats());

                // As loud as the dynamics and hairpins before it make it, wherever playing started
                // An accent makes it a dynamic louder, and a tenuto a little louder.
                auto velocity = score.getVelocity (part, measure, event.onset);

                if (event.accent)
                    velocity = music::getAccentedVelocity (velocity);

                if (event.tenuto)
                    velocity = juce::jmin (music::loudestVelocity, velocity + music::tenutoVelocityBump);

                // Shaped by the slur it's in, as a phrase
                if (const auto level = getSlurLevel ((Staff) (lane % 2), (int) (lane / 2), start + event.onset);
                    std::abs (level) > 1.0e-9)
                    velocity = juce::jlimit (1, music::loudestVelocity, (int) std::lround (velocity * std::pow (10.0, level / velocityDecibels)));

                // A block or rolled chord, the chord's or the alternate staff's, is spread from the
                // bottom up as it starts; everything else starts together.
                const auto* chordPlayed = content.getChordAt (event.onset);
                const auto source = staff.getSourceAt (event.onset);
                const auto spreadAsChord = source == StaffContent::Source::alternate
                                        || (source == StaffContent::Source::chord && chordPlayed != nullptr && ! music::isMelodic (chordPlayed->style.type));
                const auto spread = ! spreadAsChord ? 0.0 : event.rolled ? rolledChordSpread : blockChordSpread;
                auto tones = event.tones;

                if (spreadAsChord)
                    std::sort (tones.begin(), tones.end(), [] (const music::Tone& a, const music::Tone& b) { return a.midi < b.midi; });

                for (size_t toneIndex = 0; toneIndex < tones.size(); ++toneIndex)
                {
                    const auto& tone = tones[toneIndex];
                    const auto key = std::pair { lane, tone.midi };
                    size_t index;

                    // A note a tie leads to holds the note before it on, to its own end, as loud as it
                    // started, a chord's notes as spread as they were.
                    if (const auto held = tiedOn.find (key); held != tiedOn.end() && std::abs (soundings[held->second].end - onset) < 1.0e-9)
                    {
                        index = held->second;
                        soundings[index].end = end;
                        tiedOn.erase (held);
                    }
                    else
                    {
                        index = soundings.size();
                        // A rolled chord marked on it rolls it with the notes it covers on the other staff too.
                        const auto delay = getRollDelay (event, tone).value_or ((double) toneIndex * spread);
                        soundings.push_back ({ tone.midi, onset + delay, end, velocity, event.tenuto });
                    }

                    const auto& tied = staff.tiedNotes;

                    if (std::any_of (tied.begin(), tied.end(), [&] (const auto& t) { return juce::exactlyEqual (t.first, event.onset) && t.second == tone.pitch; }))
                    {
                        tiedOn[key] = index;
                        continue;
                    }

                    tiedOn.erase (key);

                    // A staccato note is let go part of the way through. Tied to the next, it's
                    // held on into that instead, and it's the last of the tied notes that says
                    // whether they're let go early. Under a slur, a note's held on into the next,
                    // and the slur's last is let go a little early, unless it's staccato.
                    if (event.staccato)
                    {
                        soundings[index].end = onset + staccatoProportion * (end - onset);
                    }
                    else if (const auto slurred = getSlurred ((Staff) (lane % 2), (int) (lane / 2), start + event.onset);
                             slurred == Slurred::legato)
                    {
                        soundings[index].end = end + juce::jmin (legatoOverlap, (end - onset) / 2.0);
                    }
                    else if (slurred == Slurred::last)
                    {
                        soundings[index].end = end - juce::jmin (slurEndMaxGap, slurEndGapProportion * (end - onset));
                    }

                    // A tenuto note, unless it's staccato too, is held on a little past its end,
                    // by a share of all of its length, tied notes and all.
                    if (soundings[index].tenuto && ! event.staccato)
                        soundings[index].end = juce::jmax (soundings[index].end,
                                                           soundings[index].start + music::tenutoHold * (end - soundings[index].start));
                }
            }
        }
    }

    // While the sustain pedal is down, a note that's still sounding as it goes down, or that ends
    // before it comes up, is held until it comes up.
    for (const auto& pedal : score.getPedals (part))
    {
        const auto down = secondsAt (pedal.start);
        const auto up = secondsAt (pedal.end);

        for (auto& sounding : soundings)
            if (sounding.end > down + 1.0e-9 && sounding.end < up - 1.0e-9)
                sounding.end = up;
    }

    // A note that starts again while it's still sounding is cut off first, as one key can't be
    // down twice.
    std::sort (soundings.begin(), soundings.end(), [] (const Sounding& a, const Sounding& b)
    {
        return a.noteNumber != b.noteNumber ? a.noteNumber < b.noteNumber : a.start < b.start;
    });

    for (size_t i = 0; i < soundings.size(); ++i)
    {
        auto& sounding = soundings[i];

        if (i + 1 < soundings.size() && soundings[i + 1].noteNumber == sounding.noteNumber)
            sounding.end = juce::jmin (sounding.end, soundings[i + 1].start);
    }

    std::vector<NoteEvent> events;

    for (const auto& sounding : soundings)
    {
        const auto startSample = (int64_t) std::llround (sounding.start * sampleRate);
        const auto endSample = (int64_t) std::llround (sounding.end * sampleRate);

        // A note cut off before it starts doesn't play at all.
        if (endSample <= startSample)
            continue;

        events.push_back ({ startSample, sounding.noteNumber, true, (juce::uint8) sounding.velocity });
        events.push_back ({ endSample, sounding.noteNumber, false });
    }

    // The instrument hears the sustain pedal too, as well as the notes being held for it: down
    // from where it goes down, or the start if it's down already, until it comes up, or the end.
    // Lifted and put straight down again, it goes down a moment after it comes up, so the
    // instrument hears it lift.
    constexpr double relift = 0.05;
    const auto passageSeconds = secondsAt ((double) score.getMeasureStart (lastMeasure + 1));
    const auto pedals = score.getPedals (part);

    for (size_t i = 0; i < pedals.size(); ++i)
    {
        const auto& pedal = pedals[i];
        const auto liftedJustBefore = i > 0 && pedals[i - 1].lifted && juce::exactlyEqual (pedals[i - 1].end, pedal.start);
        const auto down = secondsAt (pedal.start) + (liftedJustBefore ? relift : 0.0);
        const auto up = secondsAt (pedal.end);

        if (up <= 0.0 || down >= passageSeconds || down >= up)
            continue;

        events.push_back ({ (int64_t) std::llround (juce::jmax (0.0, down) * sampleRate), -1, true, 127, true });
        events.push_back ({ (int64_t) std::llround (juce::jmin (up, passageSeconds) * sampleRate), -1, false, 0, true });
    }

    // At the same moment, notes stop first, then the pedal comes up and goes down again, then
    // notes start: so a note that ends just as the same note starts again stops before it
    // restarts, and the pedal catches the notes starting with it, not the ones ending.
    const auto order = [] (const NoteEvent& e) { return e.isPedal ? (e.isNoteOn ? 2 : 1) : (e.isNoteOn ? 3 : 0); };

    std::stable_sort (events.begin(), events.end(), [&order] (const NoteEvent& a, const NoteEvent& b)
    {
        if (a.sample != b.sample)
            return a.sample < b.sample;

        return order (a) < order (b);
    });

    return events;
}

//==============================================================================
void InstrumentHost::prepareToPlay (double newSampleRate, int maximumBlockSize)
{
    const juce::ScopedLock sl (lock);

    sampleRate = newSampleRate;
    blockSize = maximumBlockSize;
    midiInput.reset (newSampleRate);
    clickSound = createClick (sampleRate);
    clangSound = createClang (sampleRate);
    metronomeVoices = {};
    midiInputReady = true;

    for (auto& slotPointer : slots)
    {
        auto& slot = *slotPointer;
        slot.midi.ensureSize (4096);
        slot.gain.reset (sampleRate, 0.05);
        slot.gain.setCurrentAndTargetValue (slot.muted ? 0.0f : juce::Decibels::decibelsToGain (slot.volume.load(), minVolume));

        if (slot.instrument != nullptr)
        {
            slot.instrument->setRateAndBufferSizeDetails (sampleRate, blockSize);
            slot.instrument->prepareToPlay (sampleRate, blockSize);
            allocateInstrumentBuffer (slot);
        }
    }

    for (auto& bus : buses)
    {
        for (auto& effect : bus->effects)
        {
            effect.plugin->setRateAndBufferSizeDetails (sampleRate, blockSize);
            effect.plugin->prepareToPlay (sampleRate, blockSize);
        }

        allocateBusBuffer (*bus);
    }
}

void InstrumentHost::releaseResources()
{
    const juce::ScopedLock sl (lock);

    for (auto& slot : slots)
    {
        if (slot->instrument != nullptr)
            slot->instrument->releaseResources();

        slot->scoreNotesOn.reset();
    }

    for (auto& bus : buses)
        for (auto& effect : bus->effects)
            effect.plugin->releaseResources();

    sampleRate = 0.0;
    midiInputReady = false;
    playing = false;
    playbackPosition = -1.0;
}

void InstrumentHost::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    prepareToPlay (device->getCurrentSampleRate(), device->getCurrentBufferSizeSamples());
}

void InstrumentHost::audioDeviceStopped()
{
    releaseResources();
}

void InstrumentHost::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                       float* const* outputChannelData, int numOutputChannels,
                                                       int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    juce::AudioBuffer<float> output (outputChannelData, numOutputChannels, numSamples);
    output.clear();

    const juce::ScopedLock sl (lock);

    // While one score's parts make way for another's, there can briefly be none.
    if (slots.empty())
        return;

    for (auto& slot : slots)
        slot->midi.clear();

    for (auto& bus : buses)
    {
        bus->buffer.setSize (bus->buffer.getNumChannels(), numSamples, false, false, true);
        bus->buffer.clear();
    }

    // The keyboard's notes stop on the instrument it was playing when another part becomes active.
    if (const auto part = activePart.load(); part != keyboardPart)
    {
        letGoOfKeyboardNotes (*slots[(size_t) keyboardPart]);
        keyboardPart = part;
    }

    auto& keyboardSlot = *slots[(size_t) keyboardPart];
    addScoreEvents (numSamples);

    // What's played: the MIDI controllers' notes, which show on the on-screen keyboard, and the
    // notes played on it. Kept apart from the score's notes, it can be recorded.
    playedMidi.clear();
    midiInput.removeNextBlockOfMessages (playedMidi, numSamples);
    keyboardState.processNextMidiBuffer (playedMidi, 0, numSamples, true);
    recordKeys (playedMidi);

    // The active part's notes from the score show on the keyboard too.
    keyboardState.processNextMidiBuffer (keyboardSlot.midi, 0, numSamples, false);
    keyboardSlot.midi.addEvents (playedMidi, 0, numSamples, 0);

    for (auto& slotPointer : slots)
    {
        auto& slot = *slotPointer;
        auto* instrument = slot.instrument.get();

        if (instrument == nullptr)
            continue;

        const juce::ScopedLock instrumentLock (instrument->getCallbackLock());

        if (instrument->isSuspended())
            continue;

        slot.buffer.setSize (slot.buffer.getNumChannels(), numSamples, false, false, true);
        slot.buffer.clear();
        instrument->processBlock (slot.buffer, slot.midi);

        slot.gain.setTargetValue (slot.muted ? 0.0f : juce::Decibels::decibelsToGain (slot.volume.load(), minVolume));
        slot.gain.applyGain (slot.buffer, numSamples);

        // The instruments are mixed together, each at its volume, a mono one playing through every
        // output channel, or through both of its bus's, if it goes to one.
        if (const auto numInstrumentOutputs = instrument->getTotalNumOutputChannels(); numInstrumentOutputs > 0)
        {
            auto* bus = slot.output != mainOutput ? findBus (slot.output) : nullptr;
            auto& destination = bus != nullptr ? bus->buffer : output;
            const auto channels = bus != nullptr ? 2 : numOutputChannels;

            for (int channel = 0; channel < channels; ++channel)
                destination.addFrom (channel, 0, slot.buffer, juce::jmin (channel, numInstrumentOutputs - 1), 0, numSamples);
        }
    }

    processBuses (output, numSamples);

    // What's heard is written as it is, before the metronome's added.
    writeSoundFile (output, numSamples);
    addMetronome (output, numSamples);
    advancePlayback();
}

//==============================================================================
bool InstrumentHost::startSoundFile (const juce::File& wav)
{
    const auto rate = getRunningSampleRate();

    if (rate <= 0.0 || isWritingSoundFile())
        return false;

    wav.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (wav);

    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        return false;

    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate)
                                                                                                  .withNumChannels (2)
                                                                                                  .withBitsPerSample (24));

    if (writer == nullptr)
        return false;

    // A few seconds' room, while the thread writes it out
    soundFileThread.startThread();
    auto threaded = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), soundFileThread, (int) (rate * 4));

    const juce::ScopedLock sl (lock);
    soundFileWriter = std::move (threaded);
    soundFile = wav;
    dyingAwaySamples = std::numeric_limits<int64_t>::max() / 2;     // nothing to die away until it's played
    quietSamples = 0;
    soundFileState = SoundFileState::writing;
    return true;
}

bool InstrumentHost::isWritingSoundFile() const
{
    return soundFileState != SoundFileState::none;
}

void InstrumentHost::finishSoundFileWhenQuiet()
{
    auto writing = SoundFileState::writing;
    soundFileState.compare_exchange_strong (writing, SoundFileState::finishing);
}

juce::File InstrumentHost::closeSoundFile()
{
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> writer;
    juce::File file;

    {
        const juce::ScopedLock sl (lock);
        writer = std::move (soundFileWriter);
        file = std::exchange (soundFile, juce::File());
        soundFileState = SoundFileState::none;
    }

    // Outside the lock, as the last of it's written out, and the file closed
    writer = nullptr;
    return file;
}

void InstrumentHost::writeSoundFile (const juce::AudioBuffer<float>& output, int numSamples)
{
    const auto state = soundFileState.load();

    if (soundFileWriter == nullptr || state == SoundFileState::none || state == SoundFileState::finished)
        return;

    // Both channels, or the one twice
    const float* channels[2] { output.getReadPointer (0), output.getReadPointer (juce::jmin (1, output.getNumChannels() - 1)) };

    // Finished while it plays, it ends here.
    if (playing && state == SoundFileState::finishing)
    {
        soundFileState = SoundFileState::finished;
        return;
    }

    // Playing, everything's written.
    if (playing)
    {
        soundFileWriter->write (channels, numSamples);
        dyingAwaySamples = 0;
        quietSamples = 0;
        return;
    }

    // Stopped or paused, the sound dying away, until it's been quiet a moment, or long enough
    const auto rate = sampleRate > 0.0 ? sampleRate : 48000.0;

    if (dyingAwaySamples < (int64_t) (maxDyingAwaySeconds * rate) && quietSamples < (int64_t) (quietSeconds * rate))
    {
        soundFileWriter->write (channels, numSamples);
        dyingAwaySamples += numSamples;
        const auto quiet = output.getMagnitude (0, numSamples) < juce::Decibels::decibelsToGain (quietDecibels);
        quietSamples = quiet ? quietSamples + numSamples : 0;
        return;
    }

    if (state == SoundFileState::finishing)
        soundFileState = SoundFileState::finished;
}

void InstrumentHost::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    // Until the audio has started there's nothing to play it, and nowhere for it to wait.
    if (midiInputReady)
        midiInput.addMessageToQueue (message);
}

//==============================================================================
juce::Optional<juce::AudioPlayHead::PositionInfo> InstrumentHost::getPosition() const
{
    const auto beats = getBeatsPlayed();

    // The time signature of the page it's on, with its bars counted from where the page starts
    Section section { passage.firstBeat, 4 };

    for (const auto& s : passage.sections)
        if (s.beat <= beats)
            section = s;

    const auto beatsPerBar = (double) section.beatsPerMeasure;

    PositionInfo info;
    info.setIsPlaying (playing);
    info.setBpm (passage.tempo.getBeatsPerMinute (beats));
    info.setTimeSignature (TimeSignature { section.beatsPerMeasure, 4 });
    info.setPpqPosition (beats);
    info.setPpqPositionOfLastBarStart (section.beat + std::floor ((beats - section.beat) / beatsPerBar) * beatsPerBar);
    info.setTimeInSeconds (passage.tempo.getSeconds (beats));
    info.setTimeInSamples ((int64_t) std::llround (passage.tempo.getSeconds (beats) * sampleRate));
    return info;
}

double InstrumentHost::getBeatsPlayed (int64_t samplesIntoBlock) const noexcept
{
    // Past the end of a loop is back at the beginning.
    const auto played = position + samplesIntoBlock;
    const auto samples = looping && passage.length > 0 && played >= passage.length ? played - passage.length : played;
    return passage.getBeat (samples, sampleRate);
}

void InstrumentHost::recordKeys (const juce::MidiBuffer& midi)
{
    if (! (recording && playing) && ! stepRecording)
        return;

    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();

        if (! message.isNoteOnOrOff())
            continue;

        // If the message thread's fallen so far behind there's no room, the key's lost.
        const RecordedKey key { message.getNoteNumber(), message.isNoteOn(), getBeatsPlayed (metadata.samplePosition) };
        recordedKeysFifo.write (1).forEach ([&] (int index) { recordedKeys[(size_t) index] = key; });
    }
}

std::vector<InstrumentHost::RecordedKey> InstrumentHost::takeRecordedKeys()
{
    std::vector<RecordedKey> keys;
    const auto scope = recordedKeysFifo.read (recordedKeysFifo.getNumReady());
    scope.forEach ([&] (int index) { keys.push_back (recordedKeys[(size_t) index]); });
    return keys;
}

void InstrumentHost::allocateInstrumentBuffer (Slot& slot)
{
    if (auto* instrument = slot.instrument.get())
        slot.buffer.setSize (juce::jmax (instrument->getTotalNumInputChannels(), instrument->getTotalNumOutputChannels()),
                             juce::jmax (blockSize, 1));
}

void InstrumentHost::letGoOfKeyboardNotes (Slot& slot)
{
    // The keys that are down, apart from the score's own notes, which play on regardless.
    for (int channel = 1; channel <= 16; ++channel)
    {
        for (int noteNumber = 0; noteNumber < 128; ++noteNumber)
            if (keyboardState.isNoteOn (channel, noteNumber) && ! slot.scoreNotesOn[(size_t) noteNumber])
                slot.midi.addEvent (juce::MidiMessage::noteOff (channel, noteNumber), 0);

        slot.midi.addEvent (juce::MidiMessage::controllerEvent (channel, 64, 0), 0);     // the sustain pedal
    }

    keyboardState.reset();
}

void InstrumentHost::addScoreEvents (int numSamples)
{
    if (releaseScoreNotes)
    {
        for (auto& slot : slots)
        {
            for (int noteNumber = 0; noteNumber < (int) slot->scoreNotesOn.size(); ++noteNumber)
                if (slot->scoreNotesOn[(size_t) noteNumber])
                    slot->midi.addEvent (juce::MidiMessage::noteOff (midiChannel, noteNumber), 0);

            slot->scoreNotesOn.reset();

            if (slot->scorePedalDown)
                slot->midi.addEvent (juce::MidiMessage::controllerEvent (midiChannel, 64, 0), 0);

            slot->scorePedalDown = false;
        }

        releaseScoreNotes = false;
    }

    // Notes the score no longer has where they were sounding, and the pedal, as it's changed
    for (auto& slot : slots)
    {
        for (size_t noteNumber = 0; noteNumber < slot->pendingNoteOffs.size(); ++noteNumber)
            if (slot->pendingNoteOffs[noteNumber])
                slot->midi.addEvent (juce::MidiMessage::noteOff (midiChannel, (int) noteNumber), 0);

        slot->pendingNoteOffs.reset();

        if (slot->pendingPedal >= 0)
        {
            slot->midi.addEvent (juce::MidiMessage::controllerEvent (midiChannel, 64, slot->pendingPedal > 0 ? 127 : 0), 0);
            slot->scorePedalDown = slot->pendingPedal > 0;
        }

        slot->pendingPedal = -1;
    }

    if (! playing)
        return;

    // Where this time through the measures started, relative to the start of the block
    auto start = -position;

    for (;;)
    {
        auto allPlayed = true;

        // A part added since the passage was made has nothing to play yet.
        for (size_t part = 0; part < slots.size() && part < passage.events.size(); ++part)
        {
            auto& slot = *slots[part];
            const auto& events = passage.events[part];
            auto& next = nextNoteEvents[part];

            for (; next < events.size(); ++next)
            {
                const auto& event = events[next];
                const auto samplePosition = start + event.sample;

                if (samplePosition >= numSamples)
                    break;

                const auto at = (int) juce::jmax ((int64_t) 0, samplePosition);

                // The sustain pedal is controller 64: all the way down, or up.
                if (event.isPedal)
                {
                    slot.midi.addEvent (juce::MidiMessage::controllerEvent (midiChannel, 64, event.isNoteOn ? 127 : 0), at);
                    slot.scorePedalDown = event.isNoteOn;
                    continue;
                }

                // A note that didn't start, as playing started after it, isn't stopped, in case
                // the same key's being played.
                if (! event.isNoteOn && ! slot.scoreNotesOn[(size_t) event.noteNumber])
                    continue;

                slot.midi.addEvent (event.isNoteOn ? juce::MidiMessage::noteOn (midiChannel, event.noteNumber, event.velocity)
                                                   : juce::MidiMessage::noteOff (midiChannel, event.noteNumber),
                                    at);

                slot.scoreNotesOn[(size_t) event.noteNumber] = event.isNoteOn;
            }

            allPlayed = allPlayed && next == events.size();
        }

        // The metronome's beats, heard only while it's on
        for (; nextBeat < passage.beats.size(); ++nextBeat)
        {
            const auto& beat = passage.beats[nextBeat];
            const auto samplePosition = start + beat.sample;

            if (samplePosition >= numSamples)
                break;

            if (metronome)
                startMetronomeSound (beat.downbeat, (int) juce::jmax ((int64_t) 0, samplePosition));
        }

        allPlayed = allPlayed && nextBeat == passage.beats.size();

        // When looping, the next time through can start part way through the block, once
        // everything in this one has been played.
        if (! looping || passage.length <= 0 || ! allPlayed || start + passage.length >= numSamples)
            break;

        start += passage.length;
        std::fill (nextNoteEvents.begin(), nextNoteEvents.end(), 0);
        nextBeat = 0;
    }

    nextPosition = numSamples - start;
}

void InstrumentHost::advancePlayback()
{
    if (! playing)
        return;

    // addScoreEvents() has worked out where the next block starts, back at the beginning if it looped.
    position = nextPosition;

    if (! looping && position >= passage.length)
    {
        playing = false;
        releaseScoreNotes = true;
    }

    playbackPosition = playing ? getBeatsPlayed() : -1.0;
}

//==============================================================================
std::vector<float> InstrumentHost::createClick (double rate)
{
    // A woodblock's knock: two high partials dying away in a few milliseconds, over a burst of noise
    std::vector<float> sound ((size_t) std::lround (0.05 * rate));
    juce::Random noise (1);

    for (size_t i = 0; i < sound.size(); ++i)
    {
        const auto t = (double) i / rate;
        const auto tone = 0.65 * std::sin (juce::MathConstants<double>::twoPi * 1900.0 * t)
                        + 0.35 * std::sin (juce::MathConstants<double>::twoPi * 3100.0 * t);
        sound[i] = clickLevel * (float) (tone * std::exp (-t / 0.006)
                                         + 0.35 * (noise.nextDouble() * 2.0 - 1.0) * std::exp (-t / 0.0012));
    }

    return sound;
}

std::vector<float> InstrumentHost::createClang (double rate)
{
    // A sharp clang, like a cowbell's: struck metal that's gone in a moment rather than ringing
    // on. Two tones a little under a fifth apart, as in the classic drum machine cowbell, and
    // higher, inharmonic overtones, all dying away fast, over a burst of noise for the strike, and
    // driven a little hard for a metallic edge.
    struct Partial { double frequency, amplitude, decay; };
    constexpr Partial partials[] { { 830.0, 1.0, 0.06 }, { 1205.0, 0.8, 0.045 }, { 2470.0, 0.45, 0.028 },
                                   { 3540.0, 0.3, 0.018 }, { 5310.0, 0.2, 0.01 } };
    std::vector<float> sound ((size_t) std::lround (0.25 * rate));
    juce::Random noise (2);
    auto peak = 0.0f;

    for (size_t i = 0; i < sound.size(); ++i)
    {
        const auto t = (double) i / rate;
        auto value = 0.0;

        for (const auto& partial : partials)
            value += partial.amplitude * std::sin (juce::MathConstants<double>::twoPi * partial.frequency * t) * std::exp (-t / partial.decay);

        // Loudest as it's struck, settling quickly into what's left of the clang
        value *= 0.55 + 0.45 * std::exp (-t / 0.01);
        value += 0.6 * (noise.nextDouble() * 2.0 - 1.0) * std::exp (-t / 0.0015);
        sound[i] = (float) std::tanh (1.6 * value);
        peak = juce::jmax (peak, std::abs (sound[i]));
    }

    for (auto& sample : sound)
        sample *= clangLevel / peak;

    return sound;
}

void InstrumentHost::startMetronomeSound (bool downbeat, int delay)
{
    const auto* sound = downbeat ? &clangSound : &clickSound;

    if (sound->empty())
        return;

    // A free voice, or else the one that's played longest, which is nearly finished
    auto* voice = &metronomeVoices.front();

    for (auto& candidate : metronomeVoices)
    {
        if (candidate.sound == nullptr)
        {
            voice = &candidate;
            break;
        }

        if (candidate.played > voice->played)
            voice = &candidate;
    }

    *voice = { sound, 0, delay };
}

void InstrumentHost::addMetronome (juce::AudioBuffer<float>& output, int numSamples)
{
    for (auto& voice : metronomeVoices)
    {
        if (voice.sound == nullptr)
            continue;

        const auto& sound = *voice.sound;
        const auto from = juce::jmin (voice.delay, numSamples);
        const auto count = (int) juce::jmin ((size_t) (numSamples - from), sound.size() - voice.played);

        for (int channel = 0; channel < output.getNumChannels(); ++channel)
            output.addFrom (channel, from, sound.data() + voice.played, count);

        voice.played += (size_t) count;
        voice.delay = juce::jmax (0, voice.delay - numSamples);

        if (voice.played >= sound.size())
            voice.sound = nullptr;
    }
}
