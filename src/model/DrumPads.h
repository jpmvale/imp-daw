#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Choke groups for a drum track: a hit on one note of a group stops the other notes of
        the same group still ringing (the open hi-hat stops when the closed one plays).
        Sits before the kit's sampler. Notes in a group are played "gated" by the sampler, so
        this plugin holds back their note-offs (a one-shot pad keeps ringing after its step)
        and sends a note-off only when another note of the group chokes it. */
    class ChokePlugin : public te::Plugin
    {
    public:
        ChokePlugin (te::PluginCreationInfo);
        ~ChokePlugin() override;

        static const char* getPluginName()                  { return "Choke"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Choke"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Choke"; }
        juce::String getSelectableDescription() override    { return "Choke"; }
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
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;

        /** Group of a note (0 = none, 1-8). */
        int getGroup (int note) const;
        void setGroup (int note, int group);
        /** A gated pad in a group: its own note-offs pass (it stops when the step ends). */
        bool isGated (int note) const;
        void setGated (int note, bool);

        static constexpr int maxGroups = 8;

        /** "note:group[:g] ..." */
        juce::CachedValue<juce::String> padsValue;

    private:
        std::array<std::atomic<juce::uint8>, 128> groups {}, gated {};
        std::array<bool, 128> sounding {};
        void parse();
        void write (int note, int group, bool gate);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChokePlugin)
    };

    /** The pads of a drum track: each row of the step sequencer is a note, played by one
        sound of the track's sampler. Changes go through the edit's undo manager. */
    namespace DrumPads
    {
        struct Pad
        {
            int note = -1;
            int soundIndex = -1;
            juce::String name;
            juce::File file;
            float gainDb = 0.0f, pan = 0.0f;
            int tuneSemitones = 0;
            int chokeGroup = 0;
            bool oneShot = true;     ///< plays to the end of the sound (false: stops when the step ends)
        };

        te::SamplerPlugin* getSampler (te::AudioTrack&);
        ChokePlugin* getChoke (te::AudioTrack&, bool createIfMissing);

        /** The sampler sound that plays a note, or -1. */
        int findSound (te::SamplerPlugin&, int note);

        Pad getPad (te::AudioTrack&, int note);
        juce::Array<Pad> getPads (te::AudioTrack&);

        /** Puts a sample on a pad (adds the sound if the note has none). Renames the rows. */
        bool setSample (te::AudioTrack&, int note, const juce::File&);

        /** A new row with this sample on every step clip of the track, on the next free note.
            Returns the note, or -1. */
        int addPad (te::AudioTrack&, const juce::File&);

        /** Takes the row out of the step clips and the sound out of the sampler. */
        bool removePad (te::AudioTrack&, int note);

        void setGain (te::AudioTrack&, int note, float gainDb, float pan);
        void setTune (te::AudioTrack&, int note, int semitones);
        void setChokeGroup (te::AudioTrack&, int note, int group);
        void setOneShot (te::AudioTrack&, int note, bool);

        /** New and old kits: every pad one-shot, the hi-hats (42, 44, 46) choking each other.
            Runs once per track (marks it with impPads). */
        void applyDefaults (te::AudioTrack&);

        /** Is it a sound file the sampler can play? */
        bool isAudioFile (const juce::File&);

        /** The pads a song from the Imp LITE describes (an IMPPADS tree: PAD note, name, sample,
            gain, pan, tune, choke, gated): the kit's sampler gets exactly these sounds and
            settings. A sample is "impkit:<kit>/<file>" (a sound of the built-in kits), a path
            relative to the song's file, or a full path. */
        void applyLitePads (te::AudioTrack&, const juce::ValueTree& pads, const juce::File& songFile);
    }
}
