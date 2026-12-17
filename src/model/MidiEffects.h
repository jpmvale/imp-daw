#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** Notes waiting to be sent in a later audio block (strums, arpeggio steps, note-offs). */
    struct MidiScheduler
    {
        struct Event { double time; juce::MidiMessage message; };

        MidiScheduler()                                     { events.reserve (512); }
        void add (double timeSeconds, const juce::MidiMessage& m)
        {
            if (events.size() < events.capacity())
                events.push_back ({ timeSeconds, m });
        }
        /** Moves everything due in this block into out (times relative to the block start). */
        void flush (te::MidiMessageArray& out, double blockSeconds, double offset);
        void clear()                                        { events.clear(); }
        bool isEmpty() const                                { return events.empty(); }

        std::vector<Event> events;
    };

    /** Arpeggiator: hold a chord and it plays the notes one at a time, in time with the song. */
    class ArpeggiatorPlugin : public te::Plugin
    {
    public:
        ArpeggiatorPlugin (te::PluginCreationInfo);
        ~ArpeggiatorPlugin() override;

        static const char* getPluginName()                  { return "Arpejador"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Arpejador"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Arp"; }
        juce::String getSelectableDescription() override    { return "Arpejador"_t; }
        bool takesMidiInput() override                      { return true; }
        bool takesAudioInput() override                     { return false; }
        bool producesAudioWhenNoAudioInput() override       { return false; }
        bool canBeAddedToClip() override                    { return false; }
        int getNumOutputChannelsGivenInputs (int) override  { return 0; }
        BusLayout getBusses() const override                { return {}; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum Mode { up, down, upDown, random, asPlayed, numModes };
        static juce::StringArray getRateNames();
        static juce::StringArray getModeNames();
        static double getRateBeats (int rateIndex);

        juce::CachedValue<float> rateValue, modeValue, octavesValue, gateValue;
        te::AutomatableParameter::Ptr rateParam, modeParam, octavesParam, gateParam;

    private:
        struct Held { int note; float velocity; int order; };
        std::vector<Held> held;
        std::vector<int> pattern;
        int orderCounter = 0, step = 0, channel = 1;
        float velocity = 0.8f;
        double lastTrigger = -1.0e9;
        double pendingStart = -1.0;     // first step of a new chord waits a moment for the other keys
        static constexpr double chordWindowSeconds = 0.012;
        int sounding = -1;              // the arp note currently on
        double offBeat = 0.0;           // when it goes off
        double beat = 0.0;              // running clock (beats), follows the song when playing
        bool wasPlaying = false;
        juce::Random rng;
        std::unique_ptr<te::tempo::Sequence::Position> tempoPosition;

        void buildPattern();
        int nextNote();

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArpeggiatorPlugin)
    };

    /** Chord generator: each note you play becomes a chord (in the key, or a fixed chord shape). */
    class ChordPlugin : public te::Plugin
    {
    public:
        ChordPlugin (te::PluginCreationInfo);
        ~ChordPlugin() override;

        static const char* getPluginName()                  { return "Acordes"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Acordes"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Acordes"_t; }
        juce::String getSelectableDescription() override    { return "Acordes"_t; }
        bool takesMidiInput() override                      { return true; }
        bool takesAudioInput() override                     { return false; }
        bool producesAudioWhenNoAudioInput() override       { return false; }
        bool canBeAddedToClip() override                    { return false; }
        int getNumOutputChannelsGivenInputs (int) override  { return 0; }
        BusLayout getBusses() const override                { return {}; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum Type { inKeyTriad, inKeySeventh, major, minor, dominant7, major7, minor7, sus2, sus4, power, numTypes };
        static juce::StringArray getTypeNames();
        static juce::StringArray getKeyNames();

        /** The notes a played note turns into (first is the played note). */
        static juce::Array<int> getChordNotes (int note, int type, int key, bool minorScale);
        static constexpr int maxChordNotes = 6;
        /** Same, into a fixed array (safe on the audio thread). Returns the number of notes. */
        static int fillChord (int note, int type, int key, bool minorScale, int* out);

        juce::CachedValue<float> typeValue, keyValue, scaleValue, strumValue;
        te::AutomatableParameter::Ptr typeParam, keyParam, scaleParam, strumParam;

    private:
        struct Sent { int count = 0; int notes[maxChordNotes] {}; };
        std::array<Sent, 128> playing;                  // chord notes sent for each input note
        int channel = 1;
        MidiScheduler scheduler;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChordPlugin)
    };
    /** Note range: lets through only the notes (and velocities) inside a range, optionally
        transposed. Used for keyboard splits and velocity layers inside racks. */
    class NoteRangePlugin : public te::Plugin
    {
    public:
        NoteRangePlugin (te::PluginCreationInfo);
        ~NoteRangePlugin() override;

        static const char* getPluginName()                  { return "Faixa de notas"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Faixa de notas"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Faixa"_t; }
        juce::String getSelectableDescription() override    { return "Faixa de notas"_t; }
        bool takesMidiInput() override                      { return true; }
        bool takesAudioInput() override                     { return false; }
        bool producesAudioWhenNoAudioInput() override       { return false; }
        bool canBeAddedToClip() override                    { return false; }
        int getNumOutputChannelsGivenInputs (int) override  { return 0; }
        BusLayout getBusses() const override                { return {}; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        /** Does a note-on with this note and velocity (1-127) pass? */
        bool passes (int note, int velocity) const;
        void setRange (int lowNote, int highNote);

        juce::CachedValue<float> lowValue, highValue, lowVelocityValue, highVelocityValue, transposeValue;
        te::AutomatableParameter::Ptr lowParam, highParam, lowVelocityParam, highVelocityParam, transposeParam;

    private:
        std::array<std::array<juce::uint8, 128>, 16> sent {};   // note sent for each (channel, note) held, +1; 0 = none

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NoteRangePlugin)
    };
}
