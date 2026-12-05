#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Ready-made musical starting points: drum grooves, chord progressions and a
        library of loops (MIDI and WAV) generated on first use, so the app ships
        without third-party content. */
    namespace Patterns
    {
        //==============================================================================
        // Drum grooves (16 steps of 1/16, rows in DrumKit order:
        // kick, snare, clap, closed hat, open hat, tom, rim, crash)
        juce::StringArray getDrumPatternNames();
        void applyDrumPattern (te::StepClip&, int index);
        /** The steps of a groove: rows[row][step] is a velocity 0..127 (0 = off). */
        std::array<std::array<int, 16>, 8> getDrumPattern (int index);
        int getDrumPatternBpm (int index);   // the tempo it is usually played at

        //==============================================================================
        // Chord progressions (one chord per bar)
        struct Progression
        {
            juce::String name;
            bool minor;
            std::vector<int> degrees;   // 0-based scale degrees
        };
        const std::vector<Progression>& getProgressions();

        /** Chords as MIDI notes (close voicings near middle C with smooth voice leading),
            plus a bass note an octave below the root of each chord. */
        std::vector<std::vector<int>> getProgressionChords (int index, int key, bool withBass = true);

        /** Replaces the clip's notes with the progression (1 bar each) and fits the clip to it. */
        void writeProgression (te::MidiClip&, int index, int key);

        juce::StringArray getKeyNames();

        //==============================================================================
        /** Writes the loop library (if missing) into directory/Loops and returns that folder. */
        juce::File getOrCreateLoopLibrary (const juce::File& directory);
    }
}
