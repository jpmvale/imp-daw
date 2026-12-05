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
        /** Loads a sound file (any format the engine reads). Returns false if it can't be read. */
        bool loadSound (const juce::File&, int rootNote = 60);
        juce::File getSoundFile() const;
        bool hasSound() const;

        /** A copy of the loaded audio (mono mix), for drawing the waveform. */
        juce::AudioBuffer<float> getWaveformForDisplay (int maxPoints) const;

        enum class VoiceMode { poly = 0, mono = 1 };

        juce::CachedValue<juce::String> soundPath;
        juce::CachedValue<int> rootNote, voiceMode;
        juce::CachedValue<bool> loopOn;
        juce::CachedValue<float> attackValue, decayValue, sustainValue, releaseValue, gainValue,
                                 tuneValue, startValue, endValue, glideValue;

        te::AutomatableParameter::Ptr attackParam, decayParam, sustainParam, releaseParam, gainParam,
                                      tuneParam, startParam, endParam, glideParam;

        static constexpr int maxVoices = 16;

    private:
        struct Sound
        {
            juce::AudioBuffer<float> audio;   // stereo
            double sampleRate = 44100.0;
        };

        struct Voice
        {
            int note = -1;
            float velocity = 0;
            double position = 0;              // in source samples
            double pitch = 1, targetPitch = 1;  // playback ratio, glides toward the target
            bool held = false;
            bool sustained = false;           // key up while the sustain pedal is down
            juce::ADSR adsr;
            juce::uint32 startedAt = 0;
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
        void releaseSustained();

        void loadFromPath();
        double pitchFor (int note) const;
        void startNote (int note, float velocity);
        void stopNote (int note);
        void renderVoices (juce::AudioBuffer<float>&, int start, int num, const Sound&);
        juce::ADSR::Parameters getAdsr() const;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerInstrument)
    };
}
