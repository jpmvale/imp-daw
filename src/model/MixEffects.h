#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** Utilidade: the everyday mixing tool. Gain, balance, stereo width (0% = mono,
        200% = extra wide), "mono below" for the bass (the side signal under a frequency is
        removed, so kick and bass stay centred), phase invert per channel and channel modes
        (left only, right only, swap). */
    class UtilityPlugin : public te::Plugin
    {
    public:
        UtilityPlugin (te::PluginCreationInfo);
        ~UtilityPlugin() override;

        static const char* getPluginName()                  { return "Utilidade"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Utilidade"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Util."; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum class Channels { stereo = 0, leftOnly, rightOnly, swap };
        enum class Phase { normal = 0, invertLeft, invertRight, invertBoth };

        juce::CachedValue<float> gainValue, balanceValue, widthValue, monoBelowValue, phaseValue, channelsValue;
        te::AutomatableParameter::Ptr gainParam, balanceParam, widthParam, monoBelowParam, phaseParam, channelsParam;

    private:
        juce::dsp::LinkwitzRileyFilter<float> sideHighPass;
        juce::LinearSmoothedValue<float> gainL, gainR, width;
        double sampleRate = 44100.0;
        float lastMonoHz = -1.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UtilityPlugin)
    };

    /** Transientes: more or less attack and sustain, without a threshold. Two pairs of
        envelope followers (fast and slow attack, fast and slow release) tell the start of a
        hit from its tail; their difference turns into gain, so a kick gets more click or
        less room no matter how loud it is. */
    class TransientPlugin : public te::Plugin
    {
    public:
        TransientPlugin (te::PluginCreationInfo);
        ~TransientPlugin() override;

        static const char* getPluginName()                  { return "Transientes"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Transientes"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Trans."; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        juce::CachedValue<float> attackValue, sustainValue, outputValue;
        te::AutomatableParameter::Ptr attackParam, sustainParam, outputParam;

        /** Gain change in dB right now (for the meter). */
        float getGainDb() const                             { return shownGainDb.load(); }

    private:
        double sampleRate = 44100.0;
        float peak = 0, attackEnv = 0, sustainEnv = 0, smoothedGainDb = 0;
        int holdLeft = 0;
        std::atomic<float> shownGainDb { 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransientPlugin)
    };

    /** Multibanda (OTT): three bands (graves, médios, agudos), each squeezed from both sides:
        loud parts pushed down, quiet parts pulled up. At full depth this is the "OTT" sound
        of EDM, trap and pop; at low depth, gentle glue. Linkwitz-Riley crossovers keep the
        bands summing flat when the depth is 0. */
    class MultibandPlugin : public te::Plugin
    {
    public:
        MultibandPlugin (te::PluginCreationInfo);
        ~MultibandPlugin() override;

        static const char* getPluginName()                  { return "Multibanda (OTT)"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Multibanda (OTT)"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "OTT"; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        static constexpr int numBands = 3;

        juce::CachedValue<float> depthValue, timeValue, upValue, downValue, inputValue, outputValue,
                                 lowSplitValue, highSplitValue, bandGainValue[numBands];
        te::AutomatableParameter::Ptr depthParam, timeParam, upParam, downParam, inputParam, outputParam,
                                      lowSplitParam, highSplitParam, bandGainParam[numBands];

        /** The gain (dB) the compression gives a band whose level is levelDb, before depth and
            band gain. Public for the tests. */
        static float compressionGainDb (float levelDb, float up, float down);

        /** Gain each band gets right now, in dB (for the meters). */
        float getBandGainDb (int band) const                { return shownGainDb[band].load(); }

    private:
        struct Band
        {
            float env = 0.0f, gainDb = 0.0f;
        };
        juce::dsp::LinkwitzRileyFilter<float> lowSplit, highSplit, lowAllpass;   // the low band also gets the high split's phase
        Band bands[numBands];
        std::atomic<float> shownGainDb[numBands] {};
        juce::AudioBuffer<float> work;
        double sampleRate = 44100.0;
        float lastLowHz = -1.0f, lastHighHz = -1.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MultibandPlugin)
    };
}
