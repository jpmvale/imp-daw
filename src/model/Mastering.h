#pragma once
#include <JuceHeader.h>
#include "model/Loudness.h"

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** "Masterizar": one click to get the song ready to release. Listens to the mix, then puts
        a gentle EQ (tonal balance), a glue compressor and the limiter on the master bus, and
        pushes the limiter until the song reaches the target loudness. Run it again after
        changing the mix; "remove" takes it all off (the limiter goes back to its own settings). */
    namespace Mastering
    {
        struct Report
        {
            float mixLufs = -100.0f, finalLufs = -100.0f, finalPeakDb = -100.0f;
            float lowShelfDb = 0.0f, highShelfDb = 0.0f, limiterGainDb = 0.0f;
        };

        juce::Result master (Project&, const Loudness::Target&, Report* = nullptr);

        /** Puts settings chosen elsewhere (the web version) on the master: the shelves and the glue
            compressor when mastered, and the limiter's push (dB, negative turns down) and ceiling. */
        void applySettings (Project&, bool mastered, float lowShelfDb, float highShelfDb, float compThresholdDb,
                            float pushDb, float ceilingDb);
        void remove (Project&);
        bool isMastered (Project&);
        bool isMasteringPlugin (te::Plugin&);

        /** Energy below 150 Hz and above 6 kHz relative to the middle (150 Hz - 4 kHz), in dB. */
        void measureBalance (const juce::AudioBuffer<float>&, double sampleRate, float& lowDb, float& highDb);
    }
}
