#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Loudness as streaming services measure it (ITU-R BS.1770 / EBU R128, in LUFS). */
    namespace Loudness
    {
        /** Measures K-weighted loudness: momentary (400 ms), short-term (3 s) and integrated
            (the whole time since reset, with the standard gates), plus the sample peak.
            Allocates only in prepare(), so it can run on the audio thread. */
        class Meter
        {
        public:
            void prepare (double sampleRate);
            void reset();

            static constexpr int maxChannels = 16;

            /** right may be null for mono. */
            void process (const float* left, const float* right, int numSamples);

            /** Any number of channels (surround), each with its BS.1770 weight (null = all 1). */
            void process (const float* const* channels, int numChannels, int numSamples, const float* weights);

            float getMomentary() const     { return momentary; }    // LUFS, -inf as -100
            float getShortTerm() const     { return shortTerm; }
            float getIntegrated() const    { return integrated; }
            float getPeakDb() const        { return juce::Decibels::gainToDecibels (peak, -100.0f); }
            double getSecondsMeasured() const   { return steps * 0.1; }

        private:
            struct Biquad
            {
                double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1[maxChannels] {}, z2[maxChannels] {};
                float process (int ch, float x)
                {
                    const double y = b0 * x + z1[ch];
                    z1[ch] = b1 * x - a1 * y + z2[ch];
                    z2[ch] = b2 * x - a2 * y;
                    return (float) y;
                }
            };
            Biquad shelf, highPass;
            double sampleRate = 44100.0;
            int stepLength = 4410, inStep = 0;
            double stepEnergy = 0.0;
            std::array<double, 30> recent {};      // energy of the last 30 steps of 100 ms
            int recentPos = 0;
            long steps = 0;
            std::array<double, 800> binEnergy {};  // 400 ms blocks by loudness, 0.1 LU bins from -70 LUFS
            std::array<int, 800> binCount {};
            float momentary = -100.0f, shortTerm = -100.0f, integrated = -100.0f, peak = 0.0f;

            void endOfStep();
            void updateIntegrated();
        };

        /** Integrated loudness of a whole buffer (LUFS, -100 when silent). Six, eight or twelve
            channels are taken as 5.1, 7.1 and 7.1.4 (LFE left out, side surrounds weighted). */
        float measureIntegrated (const juce::AudioBuffer<float>&, double sampleRate);
        float measurePeakDb (const juce::AudioBuffer<float>&);

        /** Where to aim: streaming services normalise to these levels. */
        struct Target { juce::String name; float lufs; float ceilingDb; };
        const std::vector<Target>& getTargets();
    }

    /** Sits at the end of the master bus and measures what comes out: loudness and the
        spectrum, for the Master tab. Passes the sound through untouched. */
    class LoudnessMeterPlugin : public te::Plugin
    {
    public:
        LoudnessMeterPlugin (te::PluginCreationInfo);
        ~LoudnessMeterPlugin() override;

        static const char* getPluginName()                  { return "Medidor de loudness"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "LUFS"; }
        juce::String getSelectableDescription() override    { return getPluginName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override {}
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return numInputChannels; }
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;

        float getMomentary() const     { return momentary.load(); }
        float getShortTerm() const     { return shortTerm.load(); }
        float getIntegrated() const    { return integrated.load(); }
        float getPeakDb() const        { return peakDb.load(); }
        double getSecondsMeasured() const   { return seconds.load(); }
        double getSampleRate() const   { return sampleRate; }

        /** Starts the integrated measurement over (also happens when playback starts). */
        void requestReset()            { resetRequested.store (true); }

        /** The newest mono samples, for the spectrum (call from one thread only). Returns how many were read. */
        int readSamples (float* dest, int maxSamples);

    private:
        Loudness::Meter meter;
        float weights[Loudness::Meter::maxChannels] {};
        int weightsFor = 0;
        bool wasPlaying = false;
        std::atomic<bool> resetRequested { false };
        std::atomic<float> momentary { -100.0f }, shortTerm { -100.0f }, integrated { -100.0f }, peakDb { -100.0f };
        std::atomic<double> seconds { 0.0 };
        juce::AbstractFifo fifo { 16384 };
        std::vector<float> fifoData = std::vector<float> (16384);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoudnessMeterPlugin)
    };
}
