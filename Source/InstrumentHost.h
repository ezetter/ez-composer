#pragma once

#include "Score.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bitset>
#include <optional>
#include <vector>

/** Hosts an instrument plugin for each of the score's parts, and plays them from the score,
    in time together. The on-screen keyboard and MIDI controllers play the active part's instrument.

    It's an audio device callback, so it can play straight through an audio device. Apart from the
    callbacks, everything here has to be called on the message thread.
*/
class InstrumentHost final : public juce::AudioIODeviceCallback,
                             public juce::MidiInputCallback,
                             private juce::AudioPlayHead
{
public:
    /** It starts with a slot for each part of a new score, without instruments. */
    InstrumentHost();

    /** The active part's instrument hears the notes played on this keyboard, and the active part's
        notes from the score show up on it.
    */
    juce::MidiKeyboardState& getKeyboardState() noexcept { return keyboardState; }

    /** How many parts there are instruments for, which has to keep up with the score's parts. */
    int getNumParts() const noexcept { return (int) slots.size(); }

    /** Makes room for a new part's instrument, before the part at that index, or at the end.
        It doesn't have an instrument yet, and plays at 0 dB.
    */
    void insertPart (int index);

    /** Takes out a part's instrument, deleting it. The parts after it move up. */
    void removePart (int index);

    /** A part's instrument, or null if it doesn't have one yet. */
    juce::AudioPluginInstance* getInstrument (int part) const noexcept { return slots[(size_t) part]->instrument.get(); }

    /** Replaces a part's instrument, deleting the old one. */
    void setInstrument (int part, std::unique_ptr<juce::AudioPluginInstance>);

    /** Chooses the part whose instrument the keyboard and MIDI controllers play. Notes they're
        holding on the other part's instrument are let go.
    */
    void setActivePart (int part);
    int getActivePart() const noexcept { return activePart; }

    /** How loud a part's instrument is in the mix, in decibels. At minVolume or below, it's silent. */
    void setVolume (int part, float decibels);
    float getVolume (int part) const noexcept { return slots[(size_t) part]->volume; }

    static constexpr float minVolume = -60.0f, maxVolume = 6.0f;

    /** Silences a part's instrument, or lets it play again at its volume. */
    void setMuted (int part, bool);
    bool isMuted (int part) const noexcept { return slots[(size_t) part]->muted; }

    //==============================================================================
    /** Effect buses: chains of effect plugins. A bus takes in the instruments sent to it, plays
        them through its effects one after another, and sends what comes out on to the main output,
        or to a bus after it, so buses can be chained. Each is known by an id, which stays the same
        as buses come and go; the main output's is mainOutput.
    */
    static constexpr int mainOutput = 0;

    /** Adds a bus after the others, without effects, going to the main output, and returns its id. */
    int addBus();

    /** Takes out a bus, deleting its effects. The instruments and buses going to it go to the
        main output instead.
    */
    void removeBus (int busId);

    /** Takes out every bus. */
    void removeAllBuses();

    /** The buses' ids, in order. */
    std::vector<int> getBuses() const;

    /** Where a bus goes: the main output, or a bus after it. */
    int getBusOutput (int busId) const;
    void setBusOutput (int busId, int output);

    /** Where a part's instrument goes: the main output, or a bus. */
    int getPartOutput (int part) const;
    void setPartOutput (int part, int output);

    /** A bus's effects, in the order they play. */
    int getNumEffects (int busId) const;
    juce::AudioPluginInstance* getEffect (int busId, int index) const;

    /** Puts an effect in a bus's chain, before the one at an index, or at the end. */
    void insertEffect (int busId, int index, std::unique_ptr<juce::AudioPluginInstance>);

    /** Takes an effect out of a bus's chain, deleting it. */
    void removeEffect (int busId, int index);

    /** Moves an effect along its bus's chain, to another index. */
    void moveEffect (int busId, int from, int to);

    /** Whether an effect is passed over, as if it weren't there. */
    bool isEffectBypassed (int busId, int index) const;
    void setEffectBypassed (int busId, int index, bool);

    /** The sample rate and block size to create a new instrument with. */
    double getSampleRate() const;
    int getBlockSize() const;

    /** Plays some measures of the score, as they are now, every part on its own instrument. Does
        nothing unless the audio is running. When looping, they play over and over until stopped.
    */
    void play (const Score&, int firstMeasure, int lastMeasure, bool loop = false, double startBeat = 0.0);

    /** Plays scores one after another, as the pages of a piece, each in its own time signature,
        from a beat counted from the start of the first. They all have the same parts, and the
        first one's tempo is theirs. When looping, they play over and over until stopped.
    */
    void play (const std::vector<const Score*>& pages, bool loop = false, double startBeat = 0.0);
    void stop();

    /** Jumps to a beat, counted from the start of the score, while it's playing, carrying on
        from there. The score's notes that were sounding stop, and the sustain pedal goes where
        the score has it there. Notes that started before the beat aren't started part way.
    */
    void jumpTo (double beat);

    /** Whether playback goes back to the start of the measures it's playing when it reaches the
        end of them, rather than stopping. This can change while they're playing.
    */
    void setLooping (bool);

    /** Changes the measures being played to the score as it is now, straight away, carrying on
        from the beat playback has got to: notes added ahead of it play when it reaches them, and
        a new tempo takes over from there. Notes sounding that the score no longer has there stop,
        and the sustain pedal goes down or comes up if the score now says it should be. With a
        beat, it carries on from that beat instead, as when the score's repeats have changed what
        comes where.
    */
    void updatePlaying (const Score&, int firstMeasure, int lastMeasure, std::optional<double> beat = {});

    /** The same, for the pages of a piece being played one after another. */
    void updatePlaying (const std::vector<const Score*>& pages, std::optional<double> beat = {});

    /** Turns the metronome on or off: while the score plays, it sounds each beat, a clang on the
        first beat of each measure and a click on the others. This can change while it plays.
    */
    void setMetronome (bool shouldTick) noexcept { metronome = shouldTick; }
    bool isMetronomeOn() const noexcept { return metronome; }

    /** How far playback has got, in beats from the start of the score, or nothing if it's stopped. */
    std::optional<double> getPlaybackPosition() const noexcept;

    /** A key going down or coming up, on the on-screen keyboard or a MIDI controller, while
        recording, and where the score had got to, in beats from its start.
    */
    struct RecordedKey
    {
        int noteNumber = 0;
        bool isDown = false;
        double beat = 0.0;
    };

    /** Starts or stops noting the keys played while the score plays, for takeRecordedKeys(). */
    void setRecording (bool shouldRecord) noexcept { recording = shouldRecord; }
    bool isRecording() const noexcept { return recording; }

    /** Starts or stops noting the keys played while the score isn't playing, for entering notes
        a step at a time, for takeRecordedKeys(). Their beats don't mean anything.
    */
    void setStepRecording (bool shouldRecord) noexcept { stepRecording = shouldRecord; }

    /** The keys played while recording since this was last called, in the order they were played. */
    std::vector<RecordedKey> takeRecordedKeys();

    //==============================================================================
    /** Starts writing what's heard as the score plays to a WAV file, in stereo, at the sample rate
        the audio's running at: the instruments and their effects, as they come out of the
        speakers, and the notes played on the keyboard, but not the metronome. While it's stopped
        or paused, nothing's written, but for the sound dying away each time it stops. Returns
        false if the audio isn't running, or the file can't be written.
    */
    bool startSoundFile (const juce::File& wav);

    /** Whether a sound file's being written, or has been and is waiting to be closed. */
    bool isWritingSoundFile() const;

    /** Has the sound file finished once what's heard has died away, with the score stopped, or
        straight away, if it's playing.
    */
    void finishSoundFileWhenQuiet();

    /** Whether the sound file's finished, all that's going in it written, ready to be closed. */
    bool isSoundFileFinished() const noexcept { return soundFileState == SoundFileState::finished; }

    /** Closes the sound file, finished or not, with everything written to it so far, and returns it. */
    juce::File closeSoundFile();

    /** How long the sound dying away after it stops goes on at most, and how long it has to have
        been quiet for, in seconds, and how quiet that is, in decibels.
    */
    static constexpr double maxDyingAwaySeconds = 5.0, quietSeconds = 0.3;
    static constexpr float quietDecibels = -70.0f;

    void prepareToPlay (double sampleRate, int maximumBlockSize);
    void releaseResources();

    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData, int numInputChannels,
                                           float* const* outputChannelData, int numOutputChannels,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;

    /** Plays a message from a MIDI controller. Its notes show on the on-screen keyboard too.
        This can be called on any thread.
    */
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;

private:
    /** A note starting or stopping, or the sustain pedal going down or coming up. */
    struct NoteEvent
    {
        int64_t sample;
        int noteNumber;                 // -1 for the pedal
        bool isNoteOn;                  // for the pedal, whether it goes down
        juce::uint8 velocity = 0;       // a note-on's, from 1 to 127
        bool isPedal = false;
    };

    /** A beat, for the metronome: where it is, and whether it's the first of its measure. */
    struct Beat
    {
        int64_t sample;
        bool downbeat;
    };

    /** Where a passage's time signature starts, as one page follows another. */
    struct Section
    {
        double beat;                    // in beats from the start of the score
        int beatsPerMeasure;
    };

    /** Some measures of the score, or of the pages of a piece, ready to play. */
    struct Passage
    {
        std::vector<std::vector<NoteEvent>> events;     // for each part
        std::vector<Beat> beats;
        int64_t length = 0;             // in samples
        TempoMap tempo;                 // when each beat comes, from the start of the score
        double firstBeat = 0.0;         // where it starts, in beats from the start of the score
        std::vector<Section> sections;  // in order, the first starting at the first beat

        /** How far into it a beat comes, in samples, and the beat that far in. */
        int64_t getSample (double beat, double rate) const
        {
            return (int64_t) std::llround ((tempo.getSeconds (beat) - tempo.getSeconds (firstBeat)) * rate);
        }

        double getBeat (int64_t sample, double rate) const
        {
            return tempo.getBeat (tempo.getSeconds (firstBeat) + (double) sample / rate);
        }
    };

    static Passage createPassage (const Score&, int firstMeasure, int lastMeasure, double sampleRate);
    static Passage createPassage (const std::vector<const Score*>& pages, double sampleRate);

    /** The sample rate, if the audio's running, or 0. */
    double getRunningSampleRate() const;

    /** Starts playing a passage, from a beat, or plays it in place of what's playing, carrying on
        from a beat, or from the same beat at its tempo.
    */
    void startPassage (Passage, bool loop, double startBeat);
    void replacePassage (Passage, std::optional<double> beat);
    static std::vector<NoteEvent> createNoteEvents (const Score&, int part, int firstMeasure, int lastMeasure, double sampleRate);

    /** A part's instrument, and what it plays. */
    struct Slot
    {
        std::unique_ptr<juce::AudioPluginInstance> instrument;
        juce::AudioBuffer<float> buffer;
        juce::MidiBuffer midi;
        std::bitset<128> scoreNotesOn;      // notes from the score that are sounding
        bool scorePedalDown = false;        // whether the score has the sustain pedal down
        std::bitset<128> pendingNoteOffs;   // notes to stop at the start of the next block, as the score's changed
        int pendingPedal = -1;              // and the pedal to put down (1) or let up (0) then, if it needs to
        std::atomic<float> volume { 0.0f };                 // in decibels
        std::atomic<bool> muted { false };
        juce::SmoothedValue<float> gain { 1.0f };           // following the volume, so changes don't click
        int output = mainOutput;                            // the main output, or a bus
    };

    /** A metronome sound playing, and how far it's got. */
    struct MetronomeVoice
    {
        const std::vector<float>* sound = nullptr;     // null when it's finished
        size_t played = 0;
        int delay = 0;                                  // the samples into the block before it starts
    };

    /** The metronome's sounds, at a sample rate: a short woody click, and a sharp metallic clang,
        for the first beat of each measure.
    */
    static std::vector<float> createClick (double sampleRate);
    static std::vector<float> createClang (double sampleRate);

    void startMetronomeSound (bool downbeat, int delay);
    void addMetronome (juce::AudioBuffer<float>& output, int numSamples);

    /** Writes what's heard to the sound file, if there is one, as it should be. */
    void writeSoundFile (const juce::AudioBuffer<float>& output, int numSamples);

    enum class SoundFileState { none, writing, finishing, finished };

    juce::Optional<PositionInfo> getPosition() const override;

    /** Where playback is, in beats from the start of the score, a number of samples into the block being played. */
    double getBeatsPlayed (int64_t samplesIntoBlock = 0) const noexcept;

    /** With the lock held, after the position's moved or the passage has changed: carries on from
        the first notes and beats not played yet, stopping the score's notes that are sounding,
        all of them or the ones the passage doesn't have sounding there, and putting the pedal
        where the passage has it.
    */
    void catchUp (bool keepNotesSounding);
    void recordKeys (const juce::MidiBuffer&);
    void allocateInstrumentBuffer (Slot&);

    /** An effect in a bus's chain. */
    struct Effect
    {
        std::unique_ptr<juce::AudioPluginInstance> plugin;
        bool bypassed = false;
    };

    /** A chain of effects, and what's going through it. */
    struct Bus
    {
        int id = 0;
        std::vector<Effect> effects;
        int output = mainOutput;
        juce::AudioBuffer<float> buffer;    // as many channels as its effects need, at least two
    };

    /** A bus by its id, or null. Call with the lock held, or on the message thread. */
    Bus* findBus (int busId) const;
    void allocateBusBuffer (Bus&);
    void prepareEffect (juce::AudioPluginInstance&);

    /** Plays the buses' effects, and sends what comes out of each where it goes. */
    void processBuses (juce::AudioBuffer<float>& output, int numSamples);
    void addScoreEvents (int numSamples);
    void letGoOfKeyboardNotes (Slot&);
    void advancePlayback();

    juce::MidiKeyboardState keyboardState;
    juce::MidiMessageCollector midiInput;     // messages from MIDI controllers, waiting for the next block
    juce::MidiBuffer playedMidi;              // what the keyboard and MIDI controllers play in a block

    std::atomic<bool> recording { false };
    std::atomic<bool> stepRecording { false };
    juce::AbstractFifo recordedKeysFifo { 1024 };
    std::array<RecordedKey, 1024> recordedKeys;     // played on the audio thread, waiting to be taken on the message thread
    std::atomic<bool> midiInputReady { false };

    // Everything below is shared with the audio thread, which holds this lock while it's working.
    mutable juce::CriticalSection lock;
    std::vector<std::unique_ptr<Slot>> slots;      // for each part
    std::atomic<int> activePart { 0 };
    int keyboardPart = 0;               // the part the keyboard played in the last block
    double sampleRate = 0.0;
    int blockSize = 0;

    Passage passage;                    // what's playing
    std::vector<size_t> nextNoteEvents;            // for each part
    size_t nextBeat = 0;                            // the next of the passage's beats for the metronome
    std::atomic<bool> metronome { false };
    std::vector<float> clickSound, clangSound;
    std::array<MetronomeVoice, 6> metronomeVoices;
    std::vector<std::unique_ptr<Bus>> buses;        // in order, each going to the main output or a bus after it
    int nextBusId = 1;
    juce::MidiBuffer effectMidi;                    // nothing, for the effects
    int64_t position = 0;               // in samples since this time through started, at the start of the block being played
    int64_t nextPosition = 0;           // where the next block starts, once this one's been played
    bool looping = false;
    bool playing = false;
    bool releaseScoreNotes = false;     // whether the score's notes that are sounding need turning off

    std::atomic<double> playbackPosition { -1.0 };    // negative when stopped

    // What's heard, as it's written to a file, on a thread of its own, and how far the sound
    // dying away has got since it stopped, and how long it's been quiet
    juce::TimeSliceThread soundFileThread { "Sound file" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> soundFileWriter;
    juce::File soundFile;
    std::atomic<SoundFileState> soundFileState { SoundFileState::none };
    int64_t dyingAwaySamples = 0, quietSamples = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InstrumentHost)
};
