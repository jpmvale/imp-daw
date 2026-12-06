#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** De-esser: turns down only the hiss of "s", "x" and "ch" sounds. The top of the
        spectrum (above the chosen frequency) is split off, and when it gets louder than the
        threshold it is pulled down, by at most the chosen range. The rest of the voice is untouched. */
    class DeEsserPlugin : public te::Plugin
    {
    public:
        DeEsserPlugin (te::PluginCreationInfo);
        ~DeEsserPlugin() override;

        static const char* getPluginName()                  { return "De-esser"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "De-esser"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "De-ess"; }
        juce::String getSelectableDescription() override    { return "De-esser"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        juce::CachedValue<float> freqValue, thresholdValue, rangeValue, listenValue;
        te::AutomatableParameter::Ptr freqParam, thresholdParam, rangeParam, listenParam;

        /** How much it is turning the hiss down right now (dB, >= 0), for the UI. */
        float getReductionDb() const   { return reduction.load(); }

    private:
        juce::dsp::LinkwitzRileyFilter<float> lowSplit, highSplit;
        double sampleRate = 44100.0;
        float envelope = 0.0f, gainDb = 0.0f, lastFreq = 0.0f;
        std::atomic<float> reduction { 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeEsserPlugin)
    };

    /** Noise gate: silences the track when nothing is played or sung (breaths, room noise,
        headphone bleed). Opens above the threshold, holds a moment, then closes smoothly,
        down by the chosen range. */
    class GatePlugin : public te::Plugin
    {
    public:
        GatePlugin (te::PluginCreationInfo);
        ~GatePlugin() override;

        static const char* getPluginName()                  { return "Noise gate"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Noise gate"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Gate"; }
        juce::String getSelectableDescription() override    { return "Noise gate"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        juce::CachedValue<float> thresholdValue, rangeValue, attackValue, holdValue, releaseValue;
        te::AutomatableParameter::Ptr thresholdParam, rangeParam, attackParam, holdParam, releaseParam;

        bool isOpen() const   { return open.load(); }

    private:
        double sampleRate = 44100.0;
        float envelope = 0.0f, gainDb = 0.0f;
        int holdLeft = 0;
        bool gateOpen = false;
        std::atomic<bool> open { false };
        juce::IIRFilter keyFilter[2];   // the level is judged without the rumble below ~80 Hz

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GatePlugin)
    };

    /** Ready vocal chains: gate, EQ, compressor, de-esser (and colour or reverb) set up for a style. */
    namespace VocalChains
    {
        enum class Style { pop = 0, rap, podcast };
        juce::StringArray getNames();
        juce::String getDescription (Style);

        /** Replaces the chain a previous call added (the user's own effects stay) and returns the new effects. */
        juce::Array<te::Plugin*> apply (Project&, te::AudioTrack&, Style);
        void remove (Project&, te::AudioTrack&);
        bool isChainPlugin (te::Plugin&);
    }
}
