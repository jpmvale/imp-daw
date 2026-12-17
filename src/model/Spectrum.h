#pragma once
#include <JuceHeader.h>
#include "model/Language.h"

namespace te = tracktion;

namespace imp
{
    /** "Analisador de espectro": passes the sound through untouched and keeps the newest
        samples so the screen can show the spectrum of the track at that point of its chain.
        Right after an equaliser, the EQ's graph draws it behind the curve. */
    class SpectrumPlugin : public te::Plugin
    {
    public:
        SpectrumPlugin (te::PluginCreationInfo);
        ~SpectrumPlugin() override;

        static const char* getPluginName()                  { return "Analisador de espectro"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Espectro"_t; }
        juce::String getSelectableDescription() override    { return getPluginName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override {}
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return numInputChannels; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;

        static constexpr int historySize = 8192;

        /** Copies the newest samples (mono), oldest first, and returns how many samples have
            ever been written, so a reader can tell whether anything new came in. Safe from
            any number of readers on other threads (a block being written may tear, which a
            display does not notice). */
        juce::uint64 copyLatest (float* dest, int numSamples) const;
        juce::uint64 getWriteCount() const              { return written.load(); }
        /** The sample rate of the samples in the history: the rate of the graph that last
            played through the analyser (an export can run at another rate than the device). */
        double getSampleRate() const                    { return historyRate.load (std::memory_order_acquire); }

        /** Another track whose analyser is drawn over this one (its item ID, "" = none),
            to see where two sounds fight for the same frequencies. */
        juce::CachedValue<juce::String> compareTrack;

    private:
        std::vector<float> history = std::vector<float> ((size_t) historySize, 0.0f);
        std::atomic<juce::uint64> written { 0 };
        std::atomic<double> historyRate { 44100.0 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumPlugin)
    };

    namespace Spectrum
    {
        /** FFT of the newest samples with a falling display (peaks jump up, then ease down),
            levels tilted +3 dB per octave around 1 kHz so a balanced mix looks flat.
            Shared by the master tab, the analyser card and the EQ graph. */
        class Analyser
        {
        public:
            static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;

            /** Feeds new mono samples (any count). */
            void push (const float* samples, int numSamples, double sampleRate);
            /** Takes whatever the analyser plugin got since the last call. Returns true if there was something new. */
            bool pull (const SpectrumPlugin&);
            /** Lets the display fall when nothing plays. */
            void decay (float db = 2.0f);
            void clear();

            /** Level (dB, tilted) around a frequency: the power over 1/6 octave. */
            float levelAt (float hz) const;
            bool isSilent() const;
            double getSampleRate() const                { return sampleRate; }

        private:
            juce::dsp::FFT fft { fftOrder };
            juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann, false };
            std::vector<float> ring = std::vector<float> ((size_t) fftSize, 0.0f);
            std::vector<float> fftData = std::vector<float> ((size_t) fftSize * 2, 0.0f);
            std::vector<float> db = std::vector<float> ((size_t) fftSize / 2, -120.0f);
            int ringPos = 0;
            juce::uint64 lastCount = 0;
            double sampleRate = 44100.0;

            void analyse();
        };

        /** The analyser plugin right after this one in its chain, if there is one. */
        SpectrumPlugin* getAfter (te::Plugin&);
        /** Puts an analyser right after this plugin (or returns the one already there). */
        SpectrumPlugin* addAfter (te::Plugin&);
        /** First analyser on a track. */
        SpectrumPlugin* getOnTrack (te::Track&);
        /** Tracks of the edit that have an analyser, other than this one (for "Comparar com"). */
        juce::Array<te::Track*> getTracksWithAnalyser (te::Edit&, const te::Track* except = nullptr);
    }
}
