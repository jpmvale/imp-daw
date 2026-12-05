#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Starting sounds for the built-in 4OSC synth. */
    struct SynthPresets
    {
        static juce::StringArray getNames();
        static void apply (te::FourOscPlugin&, int index);
        static constexpr int defaultPreset = 1;

        static juce::StringArray getWaveNames();     // matches FourOsc oscillator wave ids
        static juce::StringArray getFilterNames();   // 0 = off, 1 LP, 2 HP, 3 BP, 4 notch
    };
}
