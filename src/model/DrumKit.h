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

        /** Writes (if missing) and returns the 8 kit sounds, in step-sequencer row order.
            kit: one of getKitIds() ("eletronico" is the original kit). */
        static juce::Array<Sound> getOrCreate (const juce::File& directory, const juce::String& kit = "eletronico");

        static const juce::StringArray& getKitIds();
        static juce::StringArray getKitNames();   // same order, for the user

        static juce::File getDefaultDirectory();

        /** A long 808-style bass note (C2, MIDI 36) for the sampler, written if missing. */
        static juce::File getOrCreate808 (const juce::File& directory);
        static constexpr int bass808RootNote = 36;
    };
}
