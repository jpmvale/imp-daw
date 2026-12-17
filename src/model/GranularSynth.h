#pragma once
#include <JuceHeader.h>
#include "model/ImpSynth.h"

namespace imp
{
    /** Imp's granular synth: plays a sound as a cloud of tiny overlapping grains. Position
        picks where in the sound the grains come from, spray scatters them, scan moves
        through the sound by itself (0 freezes it), and each key plays the cloud at its pitch.
        The sound is any audio file or one of Imp's instruments. */
    class GranularSynth : public ImpSynth
    {
    public:
        GranularSynth (te::PluginCreationInfo);
        ~GranularSynth() override;

        static const char* getPluginName()                  { return "Granular"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Granular"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Granular"; }
        juce::String getSelectableDescription() override    { return "Granular"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        //==============================================================================
        /** Built-in sources: Imp instruments that make good clouds. */
        struct Source { juce::String id, name; };
        static const std::vector<Source>& getSources();

        /** Loads one of the sources (the instrument's note nearest C4). */
        bool loadSource (const juce::String& id);
        /** Loads any audio file; rootNote is the note it plays at its own pitch. */
        bool loadSound (const juce::File&, int rootNote = 60);
        juce::String getSoundName() const;
        bool hasSound() const;
        juce::AudioBuffer<float> getWaveformForDisplay (int maxPoints) const;
        /** Where each voice's scan is now (0..1), for drawing; -1 when silent. */
        float getPlayPosition() const                       { return playPosition.load(); }

        juce::CachedValue<juce::String> soundPath, sourceId;
        juce::CachedValue<int> rootNote, voiceMode;
        juce::CachedValue<float> positionValue, sprayValue, sizeValue, densityValue, scanValue, pitchRandValue, spreadValue,
                                 reverseValue, attackValue, decayValue, sustainValue, releaseValue, glideValue, gainValue;
        te::AutomatableParameter::Ptr positionParam, sprayParam, sizeParam, densityParam, scanParam, pitchRandParam, spreadParam,
                                      reverseParam, attackParam, decayParam, sustainParam, releaseParam, glideParam, gainParam;

        struct Preset { juce::String name; std::function<void (GranularSynth&)> apply; };
        static const std::vector<Preset>& getPresets();
        static juce::StringArray getPresetNames();
        void applyPreset (int index);
        void set (const juce::String& paramId, float value);

        static constexpr int maxGrains = 40;   // per voice

    protected:
        bool isMono() const override                         { return voiceMode.get() == 1; }
        float getGlideMs() const override                    { return glideParam->getCurrentValue(); }
        juce::ADSR::Parameters getAmpEnvelope() const override;
        void voiceStarted (int index) override;
        void prepareBlock() override;
        void renderVoice (int index, float* left, float* right, int numSamples) override;

    private:
        struct Sound
        {
            juce::AudioBuffer<float> audio;   // stereo
            double sampleRate = 44100.0;
            juce::String name;
        };
        struct Grain
        {
            double pos = 0, inc = 0;          // in source samples
            int length = 0, age = 0;
            float gainL = 0, gainR = 0;
            bool active = false;
        };
        struct VoiceState
        {
            Grain grains[maxGrains];
            double untilNext = 0;             // samples until the next grain
            double scan = 0;                  // offset from the position knob, 0..1
            juce::Random random;
        };

        std::shared_ptr<Sound> sound;
        VoiceState states[maxVoices];
        std::map<juce::String, float> defaults;
        std::atomic<float> playPosition { -1.0f };

        struct Block
        {
            float position = 0, spray = 0, pitchRand = 0, spread = 0, reverse = 0, gain = 1;
            double grainLength = 0, interval = 0, scanPerSample = 0;
        } block;

        void loadFromState();
        std::shared_ptr<Sound> readSound (const juce::File&) const;
        void spawnGrain (VoiceState&, double pitchRatio, const Sound&, double positionOffset);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularSynth)
    };
}
