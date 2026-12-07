#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** A brick-wall peak limiter with a short look-ahead, for the master bus.
        The gain needed for every sample is known 1.5 ms in advance, held over twice that
        window and then smoothed with a moving average of the window's length, so the gain
        is always low enough when a peak passes: the output never goes over the ceiling,
        and the gain moves smoothly enough not to click. */
    class LimiterPlugin : public te::Plugin
    {
    public:
        LimiterPlugin (te::PluginCreationInfo);
        ~LimiterPlugin() override;

        static const char* getPluginName()                  { return "Limiter"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Limiter"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Limiter"; }
        juce::String getSelectableDescription() override    { return "Limiter"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        double getLatencySeconds() override                 { return lookaheadSeconds; }
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return numInputChannels; }   // linked over every channel (surround too)
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        /** How far the gain went down in the last block, in dB (0 = not limiting). */
        float getGainReductionDb() const                    { return gainReductionDb.load(); }

        juce::CachedValue<float> gainValue, ceilingValue, releaseValue;
        te::AutomatableParameter::Ptr gainParam, ceilingParam, releaseParam;

        static constexpr double lookaheadSeconds = 0.0015;

    private:
        int lookahead = 1;
        static constexpr int maxChannels = 16;
        std::vector<float> delay[maxChannels];
        std::vector<float> wanted;      // gain each recent sample needs, 2 x lookahead long
        std::vector<double> smoothing;  // last lookahead gains, for the moving average
        int delayPos = 0, wantedPos = 0, smoothPos = 0;
        double smoothSum = 0.0;
        float released = 1.0f;
        std::atomic<float> gainReductionDb { 0.0f };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LimiterPlugin)
    };

    /** Registers Imp's own plugin types with the engine (call once after creating it). */
    void registerImpPlugins (te::Engine&);
}
