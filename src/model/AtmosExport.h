#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** The Dolby Atmos master: an ADM BWF file (ITU-R BS.2076 metadata in a BW64 file,
        BS.2088), as Atmos renderers and music distributors take it. Instead of speaker
        channels, every track goes in as audio objects (its left and right, or one object when
        it is narrowed to a point) with its place in the room from the Surround card, over
        time when the position is automated. Follows Dolby's "Atmos Master ADM profile":
        48 kHz, 24 bits, Objects with cartesian positions, IDs from AO_100b, at most 118. */
    namespace Atmos
    {
        static constexpr double sampleRate = 48000.0;
        static constexpr int maxObjects = 118;

        /** One stretch of time where an object stays put (or jumps there). */
        struct Block
        {
            double start = 0.0, duration = 0.0;   // seconds
            float x = 0.0f, y = 1.0f, z = 0.0f, size = 0.0f;
        };

        struct Object
        {
            juce::String name;
            std::vector<Block> blocks;
        };

        /** The ADM XML (the "axml" chunk) for these objects, one track each, in this order. */
        juce::String buildAdmXml (const juce::String& programmeName, const std::vector<Object>&,
                                  const juce::StringArray& contentNames, const std::vector<int>& contentOfObject,
                                  double lengthSeconds, int bitDepth);

        /** The "chna" chunk: track n is ATU n, of object n. */
        juce::MemoryBlock buildChna (int numObjects);

        /** BS.2076 time: hh:mm:ss.zzzzz */
        juce::String formatTime (double seconds);

        struct Report
        {
            int numObjects = 0, numTracks = 0;
            bool lfeLeftOut = false;   // some track sends to the LFE, which objects don't carry
            juce::StringArray skipped; // tracks past the object limit
        };

        /** Renders every track that sounds (and the returns something sends to) and writes the
            master. Needs a surround project (the positions come from the panners). */
        juce::Result exportMaster (Project&, const juce::File& dest, Report* = nullptr);

        /** Reads back what a master holds (for checks): channels, rate, the chna entries
            (track, UID, track format, pack) and the XML. */
        struct Contents
        {
            int numChannels = 0, bitsPerSample = 0;
            double sampleRate = 0.0;
            juce::int64 numFrames = 0;
            struct Entry { int track; juce::String uid, trackFormat, packFormat; };
            std::vector<Entry> chna;
            juce::String axml;
            bool isBw64 = false;
        };
        juce::Result read (const juce::File&, Contents&);
    }
}
