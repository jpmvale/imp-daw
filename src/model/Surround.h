#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;
    class SurroundPanner;
    class SurroundMonitor;

    /** Surround and immersive mixing (5.1, 7.1 and 7.1.4, the speaker layout Dolby Atmos music
        is mixed on).
        The project picks a speaker format; then every track ends in a SurroundPanner that
        places it in the room, the master bus carries all the speakers (limiter and loudness
        meter included), and a SurroundMonitor at the very end folds them down to headphones
        (binaural) or stereo while you mix. Exports write one channel per speaker. */
    namespace Surround
    {
        enum class Format { stereo, s5_1, s7_1, s7_1_4, numFormats };
        static constexpr int maxChannels = 12;

        struct Speaker
        {
            const char* label;      // as studios call them: L, R, C, LFE, Ls, Rs, Lrs, Rrs, Ltf...
            const char* name;       // Portuguese, for tooltips
            juce::AudioChannelSet::ChannelType type;
            float x, y, z;          // in the room (ADM cartesian): x -1 left..1 right, y -1 back..1 front, z 0 ears..1 ceiling
            float azimuth, elevation;   // degrees, azimuth positive to the left (ITU BS.2051)
            bool lfe;
        };

        juce::StringArray getFormatNames();
        juce::String getShortName (Format);          // "5.1", "7.1.4"
        int getNumChannels (Format);
        bool hasHeight (Format);
        /** The format with this many channels (6, 8, 12); anything else is stereo. */
        Format formatForChannels (int numChannels);
        /** One entry per channel, in file order (the order WAV channel masks use). */
        const std::vector<Speaker>& getSpeakers (Format);
        juce::AudioChannelSet getChannelSet (Format);
        int getLfeChannel (Format);                  // -1 in stereo

        /** BS.1770 weights for a buffer with this many channels: LFE 0, speakers to the side
            (60 to 120 degrees) 1.41, the others 1. */
        std::vector<float> getLoudnessWeights (int numChannels);
        void fillLoudnessWeights (int numChannels, float* weights);   // no allocation

        /** Gains (one per channel, 0 for the LFE) that put a sound at x, y, z (same ranges as
            Speaker) spread by size 0..1 (0 = a point, 1 = the whole room). The squares add up
            to 1, so the sound keeps its loudness wherever it goes. Never allocates. */
        void computeGains (Format, float x, float y, float z, float size, float* gains);

        //==============================================================================
        Format getFormat (const te::Edit&);
        inline bool isOn (const te::Edit& e)         { return getFormat (e) != Format::stereo; }

        /** Changes the project's format. In surround every track gets its panner (kept, switched
            off, when going back to stereo, so positions are remembered), stereo-only effects on
            the master are bypassed, and the monitor goes last on the master. */
        void setFormat (Project&, Format);
        /** True for a master effect switched off because it only works in stereo. */
        bool isBypassedBySurround (te::Plugin&);

        /** Puts in place what the current format needs: on load and for new tracks. */
        void prepare (Project&);

        /** How you listen while mixing: the speakers folded to headphones (binaural), folded to
            plain stereo (the downmix a stereo player would make), or one output per speaker
            (needs an audio interface with that many outputs). */
        enum class Monitor { headphones, stereo, speakers, numModes };
        juce::StringArray getMonitorNames (Format);
        Monitor getMonitor (const te::Edit&);
        void setMonitor (te::Edit&, Monitor);

        SurroundPanner* getPanner (te::Track&);
        SurroundMonitor* getMonitorPlugin (te::Edit&);

        /** Downmix coefficients of each channel into the left and right of a stereo fold (ITU BS.775). */
        void getDownmixGains (Format, int channel, float& toLeft, float& toRight);
    }

    //==============================================================================
    /** The last plugin of every track in a surround project: puts the track's stereo sound at
        a point in the room. Left and right go to x - width and x + width; size spreads them
        over more speakers; a share of the low end can go to the LFE (crossover at 120 Hz).
        Outputs one channel per speaker; in a stereo project it is switched off. */
    class SurroundPanner : public te::Plugin
    {
    public:
        SurroundPanner (te::PluginCreationInfo);
        ~SurroundPanner() override;

        static const char* getPluginName()                  { return "Surround"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Surround"; }
        juce::String getSelectableDescription() override    { return getPluginName(); }
        bool canBeAddedToClip() override                    { return false; }
        bool canBeAddedToRack() override                    { return false; }
        bool canBeAddedToMaster() override                  { return false; }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override;
        BusLayout getBusses() const override                { return BusLayout::singleStereoInOut(); }
        void applyToBuffer (const te::PluginRenderContext&) override;
        void restorePluginStateFromValueTree (const juce::ValueTree&) override;

        /** The format the graph should be built for (set by Surround::prepare). */
        void setFormat (Surround::Format f)                 { format.store ((int) f); }
        Surround::Format getFormat() const                  { return (Surround::Format) format.load(); }

        /** While the Atmos master renders the track as objects, the panner steps aside. */
        void setBypassedForObjects (bool b)                 { bypassedForObjects.store (b); }

        /** Where the left and right inputs land, for the room view. */
        void getSourcePositions (float& leftX, float& rightX) const;

        juce::CachedValue<float> xValue, yValue, zValue, widthValue, sizeValue, lfeValue;
        te::AutomatableParameter::Ptr xParam, yParam, zParam, widthParam, sizeParam, lfeParam;

    private:
        std::atomic<int> format { (int) Surround::Format::stereo };
        std::atomic<bool> bypassedForObjects { false };
        float lastLeft[Surround::maxChannels] {}, lastRight[Surround::maxChannels] {};
        bool hasLast = false;
        int lastNumChannels = 0;
        double lfeB0 = 0, lfeB1 = 0, lfeB2 = 0, lfeA1 = 0, lfeA2 = 0;   // 4th-order Linkwitz-Riley = two of these
        double lfeZ[2][2] {};
        float lastLfe = 0.0f;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SurroundPanner)
    };

    //==============================================================================
    /** The very last plugin on the master in a surround project: what you hear while mixing.
        Folds the speakers into headphones (a spherical-head model: the delay between the ears
        and the head's shadow for each speaker's direction) or into a stereo downmix, or passes
        them through to an interface with enough outputs. Exports switch it to what they need. */
    class SurroundMonitor : public te::Plugin
    {
    public:
        SurroundMonitor (te::PluginCreationInfo);
        ~SurroundMonitor() override;

        static const char* getPluginName()                  { return "Monitor surround"; }
        static const char* xmlTypeName;

        juce::String getName() const override               { return getPluginName(); }
        juce::String getPluginType() override               { return xmlTypeName; }
        juce::String getShortName (int) override            { return "Monitor"; }
        juce::String getSelectableDescription() override    { return getPluginName(); }

        void initialise (const te::PluginInitialisationInfo&) override;
        void deinitialise() override {}
        void reset() override;
        int getNumOutputChannelsGivenInputs (int numInputChannels) override  { return numInputChannels; }
        BusLayout getBusses() const override                { return BusLayout::singlePassThrough(); }
        void applyToBuffer (const te::PluginRenderContext&) override;

        void setMode (Surround::Monitor m)                  { mode.store ((int) m); }
        Surround::Monitor getMode() const                   { return (Surround::Monitor) mode.load(); }

        /** The highest level each channel reached since the last call (linear), for the room view. */
        float takePeak (int channel);

    private:
        std::atomic<int> mode { (int) Surround::Monitor::headphones };
        std::atomic<float> peaks[Surround::maxChannels];

        struct Ear
        {
            float delay = 0.0f;                            // samples
            float b0 = 1, b1 = 0, a1 = 0, x1 = 0, y1 = 0;  // head shadow
            float rb0 = 1, rb1 = 0, ra1 = 0, rx1 = 0, ry1 = 0;   // behind the head: the pinna dulls the highs
            float process (float x)
            {
                float y = b0 * x + b1 * x1 - a1 * y1;
                x1 = x; y1 = y;
                const float z = rb0 * y + rb1 * rx1 - ra1 * ry1;
                rx1 = y; ry1 = z;
                return z;
            }
        };
        static constexpr int delaySize = 256;
        Ear ears[Surround::maxChannels][2];
        float delayLines[Surround::maxChannels][delaySize] {};
        int delayPos = 0;
        int preparedFor = 0;    // channel count the ears were set up for
        void setUpEars (Surround::Format);

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SurroundMonitor)
    };
}
