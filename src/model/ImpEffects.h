#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** Saturação: warmth to grit. Tape (soft, asymmetric), tube (rounder, even harmonics),
        distortion (hard) and lo-fi (bits and rate), with a tone control and dry/wet mix.
        The shaping runs at twice the sample rate to keep the highs clean. */
    class SaturatorPlugin : public te::Plugin
    {
    public:
        SaturatorPlugin (te::PluginCreationInfo);
        ~SaturatorPlugin() override;

        static const char* getPluginName()                  { return juce::CharPointer_UTF8 ("Saturação"); }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Saturação"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Satur."; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        double getLatencySeconds() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum class Type { tape = 0, tube, distortion, lofi };
        static juce::StringArray getTypeNames();

        juce::CachedValue<float> driveValue, typeValue, toneValue, mixValue, outputValue;
        te::AutomatableParameter::Ptr driveParam, typeParam, toneParam, mixParam, outputParam;

        /** The curve for a type at a drive (for drawing and tests): input -1..1 -> output. */
        static float shape (Type, float x);

    private:
        std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
        juce::AudioBuffer<float> dry;
        float toneState[2] {}, held[2] {};
        int holdCounter = 0;
        double sampleRate = 44100.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaturatorPlugin)
    };

    /** Reverb do Imp: a feedback-delay-network hall/room. Eight delay lines mixed by a
        Householder matrix, damped inside the loop, with input diffusion, gentle modulation,
        pre-delay and a decay time in seconds. */
    class ImpReverbPlugin : public te::Plugin
    {
    public:
        ImpReverbPlugin (te::PluginCreationInfo);
        ~ImpReverbPlugin() override;

        static const char* getPluginName()                  { return "Reverb"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Reverb"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Reverb"; }
        juce::String getSelectableDescription() override    { return "Reverb"; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        double getTailLength() const override               { return decayValue.get() * 1.2 + 0.2; }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        juce::CachedValue<float> sizeValue, decayValue, predelayValue, dampValue, widthValue, mixValue;
        te::AutomatableParameter::Ptr sizeParam, decayParam, predelayParam, dampParam, widthParam, mixParam;

    private:
        static constexpr int numLines = 8;
        struct Line { std::vector<float> buf; int pos = 0; float lp = 0.0f; };
        struct Allpass { std::vector<float> buf; int pos = 0; };
        Line lines[numLines];
        Allpass diffusers[4];
        std::vector<float> predelay;
        int predelayPos = 0;
        double sampleRate = 44100.0, lfoPhase = 0.0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ImpReverbPlugin)
    };
}
