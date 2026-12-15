#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Vocoder: makes another sound "talk" with this track's voice. The voice (the modulator)
        is split into 20 bands; how loud each band is shapes the same band of the carrier.
        The carrier can be another track (sidechain, e.g. a synth playing chords), a sawtooth
        at a fixed note (robot voice) or noise (whisper). Formant moves the carrier's bands
        up or down (smaller or bigger "mouth"); Sibilância lets the voice's s and t through. */
    class VocoderPlugin : public te::Plugin
    {
    public:
        VocoderPlugin (te::PluginCreationInfo);
        ~VocoderPlugin() override;

        static const char* getPluginName()                  { return "Vocoder"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Vocoder"; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Voc."; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return juce::jmin (numInputChannels, 2); }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        enum class Carrier { sidechain = 0, saw, noise };
        static juce::StringArray getCarrierNames();
        static constexpr int numBands = 20;
        /** Centre of a band in Hz (100 Hz to 8 kHz, a third of an octave apart). */
        static float getBandHz (int band);

        juce::CachedValue<float> carrierValue, noteValue, formantValue, attackValue, releaseValue,
                                 sibilanceValue, mixValue, outputValue;
        te::AutomatableParameter::Ptr carrierParam, noteParam, formantParam, attackParam, releaseParam,
                                      sibilanceParam, mixParam, outputParam;

    private:
        struct Biquad
        {
            float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
            void setBandpass (double hz, double q, double rate);
            void setHighpass (double hz, double q, double rate);
            float process (float x) noexcept
            {
                const float y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
            void clear() noexcept       { z1 = z2 = 0.0f; }
        };
        struct Band
        {
            Biquad voice[2], carrier[2];
            float voiceEnv = 0.0f, carrierEnv = 0.0f;
        };

        void setCarrierBands (float formant);

        Band bands[numBands];
        Biquad sibilance[2];
        double sampleRate = 44100.0, sawPhase = 0.0;
        float lastFormant = -100.0f;
        juce::Random noise { 77 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocoderPlugin)
    };
}
