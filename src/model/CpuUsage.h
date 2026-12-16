#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** How much of the audio budget each plugin and track takes (1.0 = the whole time of one
        audio block on one core), so the heavy ones can be frozen or swapped before the sound
        breaks up. Tracktion measures every plugin as it plays. */
    namespace CpuUsage
    {
        double ofPlugin (te::Plugin&);
        /** Everything on the track (instrument, effects, racks). Muted and frozen tracks don't
            play their plugins: 0. */
        double ofTrack (te::Track&);
        /** The whole audio callback (Tracktion's measure of the device). */
        double total (te::Engine&);

        struct Load
        {
            te::Track* track = nullptr;
            te::Plugin* plugin = nullptr;
            double usage = 0.0;
        };
        /** The heaviest plugins now, heaviest first (only the ones above minUsage). */
        std::vector<Load> heaviest (te::Edit&, int maxCount, double minUsage = 0.005);

        /** "12%", "<1%" or "" when nothing is measured. */
        juce::String describe (double usage);
        /** Colour hint: 0 ok, 1 heavy (above 25% of a core), 2 too heavy (above 60%). */
        int severity (double usage);
    }

    /** Power saving (laptops on battery, heavy projects): a bigger audio buffer (fewer, larger
        blocks: more latency, much less CPU), half the cores for audio and screens redrawn less
        often. The choice is kept between sessions. */
    namespace PowerSaving
    {
        bool isOn();
        /** Turns it on or off, changing the device's buffer and the Edit's audio threads. */
        void setOn (te::Engine&, bool);
        /** Reapplies a saved choice at start (call once the device is open). */
        void restore (te::Engine&);

        /** The buffer to use when saving power: the smallest size of at least 1024 samples the
            device offers (or its largest), never smaller than the current one. */
        int chooseBufferSize (const juce::Array<int>& available, int current);
        /** Audio threads to use: half the cores when saving power. */
        int numAudioThreads (int numCpus);
        /** Redraw rate for a screen that normally refreshes hz times a second. */
        int uiRate (int hz);

        juce::File getSettingsFile();
        void setSettingsFile (const juce::File&);   // tests
    }
}
