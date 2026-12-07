#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Plays one sound across the keyboard, like Ableton's Simpler or FL's Sampler:
        root note, start/end, loop, ADSR, tuning, and a mono mode with glide (808 basses).
        The sound file's path is stored in the plugin state, so projects reopen with it. */
    class SamplerInstrument : public te::Plugin
    {
    public:
        SamplerInstrument (te::PluginCreationInfo);
        ~SamplerInstrument() override;

        static const char* getPluginName()                  { return "Sampler"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Sampler"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Sampler"; }
        juce::String getSelectableDescription() override    { return "Sampler"; }
        bool isSynth() override                             { return true; }
        bool takesMidiInput() override                      { return true; }
        bool takesAudioInput() override                     { return false; }
        bool producesAudioWhenNoAudioInput() override       { return true; }
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        //==============================================================================
        /** Loads a sound file (any format the engine reads), or a multi-sampled instrument
            (an instrument.xml from InstrumentLibrary). Returns false if it can't be read. */
        bool loadSound (const juce::File&, int rootNote = 60);
        juce::File getSoundFile() const;
        bool hasSound() const;

        /** Loads one of the built-in instruments (InstrumentLibrary id: "piano", "cordas"...). */
        bool loadInstrument (const juce::String& id);
        /** True when a multi-sampled instrument is loaded (root, start/end and loop don't apply). */
        bool isInstrument() const;
        juce::String getInstrumentName() const;

        /** A copy of the loaded audio (mono mix), for drawing the waveform. */
        juce::AudioBuffer<float> getWaveformForDisplay (int maxPoints) const;

        enum class VoiceMode { poly = 0, mono = 1 };

        juce::CachedValue<juce::String> soundPath, instrumentId;
        juce::CachedValue<int> rootNote, voiceMode;
        juce::CachedValue<bool> loopOn, mpe;   // mpe: notes on channels 2-16 bend and press on their own
        juce::CachedValue<float> attackValue, decayValue, sustainValue, releaseValue, gainValue,
                                 tuneValue, startValue, endValue, glideValue;

        te::AutomatableParameter::Ptr attackParam, decayParam, sustainParam, releaseParam, gainParam,
                                      tuneParam, startParam, endParam, glideParam;

        static constexpr int maxVoices = 16;

    private:
        struct Zone
        {
            juce::AudioBuffer<float> audio;   // stereo
            double sampleRate = 44100.0;
            int root = 60, low = 0, high = 127;
            int loopStart = -1, loopEnd = -1; // in samples; -1 = plays once
        };

        struct Sound
        {
            std::vector<Zone> zones;          // one for a plain sound file
            bool multi = false;               // an instrument: zones have their own roots
            bool velocityTone = false;        // softer notes are darker (piano, guitar...)
            juce::String name;
        };

        struct Voice
        {
            int note = -1;
            int channel = 1;                  // MPE: each note on its own channel
            float velocity = 0;
            double position = 0;              // in source samples
            double pitch = 1, targetPitch = 1;  // playback ratio, glides toward the target
            bool held = false;
            bool sustained = false;           // key up while the sustain pedal is down
            juce::ADSR adsr;
            juce::uint32 startedAt = 0;
            int zone = 0;
            float toneCoef = 1.0f, lpL = 0.0f, lpR = 0.0f;   // velocity tone: one-pole low-pass
            bool isActive() const             { return adsr.isActive(); }
        };

        std::shared_ptr<Sound> sound;         // swapped under the lock
        juce::CriticalSection lock;
        Voice voices[maxVoices];
        juce::Array<int> heldNotes;           // mono mode: notes still down, newest last
        juce::uint32 voiceCounter = 0;
        double bendRatio = 1.0;               // pitch wheel, +-2 semitones
        bool pedalDown = false;               // sustain pedal (CC64)
        static constexpr double bendSemitones = 2.0;
        // MPE (state "mpe"): channels 2-16 bend +-48 semitones and press each note
        bool mpeOn = false;
        double chanBendRatio[17] {};
        float chanPressure[17] {};
        void resetChannels();
        void releaseSustained();

        void loadFromPath();
        std::shared_ptr<Sound> readSound (const juce::File&) const;
        int zoneFor (const Sound&, int note) const;
        double pitchFor (int note, int zone) const;
        void startNote (int note, float velocity, int channel);
        void stopNote (int note, int channel);
        void renderVoices (juce::AudioBuffer<float>&, int start, int num, const Sound&);
        juce::ADSR::Parameters getAdsr() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerInstrument)
    };
}
