#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** A built-in drum kit, synthesised procedurally the first time it is needed so the
        app ships without third-party samples. */
    struct DrumKit
    {
        struct Sound
        {
            juce::String name;
            juce::File file;
            int noteNumber;   // General MIDI drum note
        };

        /** Writes (if missing) and returns the 8 kit sounds, in step-sequencer row order. */
        static juce::Array<Sound> getOrCreate (const juce::File& directory);

        static juce::File getDefaultDirectory();
    };
}
