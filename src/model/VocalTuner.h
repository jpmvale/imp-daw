#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** "Afinador": pitch correction for a single voice (auto-tune style).
        Finds the sung pitch (YIN), picks the nearest note of the chosen key and scale and
        shifts the voice there (delay line read faster or slower, spliced on whole periods). Speed 0 snaps at once (the robotic effect);
        higher values glide to the note like a natural correction. */
    class VocalTunerPlugin : public te::Plugin
    {
    public:
        VocalTunerPlugin (te::PluginCreationInfo);
        ~VocalTunerPlugin() override;

        static const char* getPluginName()                  { return "Afinador"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Afinador"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Afinador"_t; }
        juce::String getSelectableDescription() override    { return "Afinador de voz"_t; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        double getLatencySeconds() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        juce::CachedValue<float> keyValue, scaleValue, speedValue, amountValue, minHzValue;
        te::AutomatableParameter::Ptr keyParam, scaleParam, speedParam, amountParam, minHzParam;

        /** What the tuner heard and where it's taking it (MIDI, -1 = nothing), for the UI. */
        float getDetectedMidi() const   { return detected.load(); }
        int getTargetMidi() const       { return target.load(); }

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
        std::atomic<float> detected { -1.0f };
        std::atomic<int> target { -1 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalTunerPlugin)
    };
}
