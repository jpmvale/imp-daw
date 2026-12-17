#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace imp
{
    namespace te = tracktion;

    /** Reverb de convolução: the reverb of a real space, from an impulse response (IR).
        Comes with six spaces made by the Imp (Quarto, Estúdio, Sala, Hall, Igreja, Placa) and
        takes any IR file (wav/aiff/flac). The input is summed to mono and convolved with
        the IR's left and right channels, so even a mono voice gets a stereo room. Zero
        latency (JUCE's non-uniform partitioned convolution).

        The space is not automatable: changing it builds a new IR on the message thread, and
        the audio thread picks it up without locking (with a short crossfade). */
    class ConvolutionReverbPlugin : public te::Plugin
    {
    public:
        ConvolutionReverbPlugin (te::PluginCreationInfo);
        ~ConvolutionReverbPlugin() override;

        static const char* getPluginName()                  { return "Reverb de convolucao"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return "Reverb de convolução"_t; }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Conv."; }
        juce::String getSelectableDescription() override    { return getName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int) override  { return 2; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        //==============================================================================
        static juce::StringArray getRoomNames();
        /** The IR of one of the built-in spaces at the given rate (stereo, energy 1 per channel). */
        static juce::AudioBuffer<float> makeRoom (int index, double sampleRate);

        /** Index of the built-in space, or -1 when an IR file is in use. */
        int getRoom() const;
        void setRoom (int index);
        /** Uses an IR file; false (and nothing changes) if it can't be read. */
        bool setIrFile (const juce::File&);
        juce::File getIrFile() const;
        /** True if the IR file was set but couldn't be found or read (a built-in room plays instead). */
        bool isIrFileMissing() const                        { return fileMissing; }
        /** Length of the IR in use, in seconds. */
        double getIrSeconds() const;

        juce::CachedValue<float> predelayValue, lowCutValue, highCutValue, widthValue, mixValue;
        te::AutomatableParameter::Ptr predelayParam, lowCutParam, highCutParam, widthParam, mixParam;

    private:
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
        void rebuildIr();
        void install (juce::AudioBuffer<float>&&, double rate);

        juce::dsp::Convolution convolution { juce::dsp::Convolution::NonUniform { 512 } };
        juce::dsp::StateVariableTPTFilter<float> lowCut, highCut;
        juce::AudioBuffer<float> work, predelayLine;
        int predelayPos = 0, maxBlock = 512;
        double sampleRate = 44100.0;
        bool prepared = false;

        // The IR handed from the message thread to the audio thread
        juce::SpinLock irLock;
        juce::AudioBuffer<float> currentIr, pendingIr;
        double currentIrRate = 48000.0, pendingIrRate = 48000.0;
        std::atomic<bool> hasPendingIr { false };
        bool fileMissing = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ConvolutionReverbPlugin)
    };
}
