#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Built-in sampled instruments (pianos, organ, strings, guitars, basses, winds, choir,
        mallets and bells), synthesised by
        the app the first time they're needed, so it ships without third-party samples.
        Each instrument is a folder with one WAV per zone and an instrument.xml that the
        Sampler loads (zones, loop points, envelope). */
    namespace InstrumentLibrary
    {
        struct Info
        {
            juce::String id;       // folder name, stable
            juce::String name;     // shown to the user
            juce::String description;
            juce::String category;  // Teclas, Cordas, Sopros e vozes...
        };

        const std::vector<Info>& getInstruments();

        /** The categories in the order they first appear in the list. */
        juce::StringArray getCategories();

        juce::File getDefaultDirectory();

        /** Writes the instrument if missing (or from an older version) and returns its instrument.xml. */
        juce::File getOrCreate (const juce::String& id, const juce::File& directory = getDefaultDirectory());

        /** Name shown for an instrument.xml (or empty if it isn't one). */
        juce::String getNameFor (const juce::File& instrumentXml);

        static constexpr int version = 2;
    }
}
