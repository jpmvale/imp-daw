#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** "Editor de afinação": the notes sung in a voice clip, each one movable to another pitch,
        with its vibrato and drift flattened if wanted (Melodyne style). The original file is
        never changed: edits are rendered to a new file that the clip plays instead. */
    namespace PitchEdit
    {
        /** One sung note. Times are seconds in the source file. */
        struct Note
        {
            double start = 0.0, end = 0.0;
            double centre = 60.0;     // the note's own pitch (MIDI, fractional): median of its frames
            float shift = 0.0f;       // semitones to move it (fractional = cents)
            float flatten = 0.0f;     // 0..1: pulls vibrato and drift towards the centre

            double getEditedCentre() const   { return centre + shift; }
            bool isEdited() const            { return std::abs (shift) > 0.001f || flatten > 0.001f; }
        };

        /** What was heard: the pitch every few ms and the notes it forms. */
        struct Analysis
        {
            double sampleRate = 44100.0;
            double frameSeconds = 0.008;        // frame i is at time i * frameSeconds
            std::vector<float> pitch;           // MIDI, < 0 where there is no clear pitch
            std::vector<Note> notes;
            double length = 0.0;                // seconds

            bool isEmpty() const                 { return pitch.empty(); }
            int frameAt (double seconds) const   { return juce::jlimit (0, std::max (0, (int) pitch.size() - 1), (int) std::lround (seconds / frameSeconds)); }
        };

        Analysis analyse (const juce::AudioBuffer<float>&, double sampleRate, float lowestHz = 70.0f);

        /** Pitch after the edits at frame i (MIDI, < 0 where unpitched). */
        float getEditedPitch (const Analysis&, const std::vector<Note>&, int frame);

        /** The source with the edits applied (same length and channels). */
        juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& source, const Analysis&, const std::vector<Note>&);

        /** Moves every note (or only those in indices) to the nearest note of the scale.
            amount 1 = exactly on the note, 0.5 = half way. Also sets flatten. */
        void correctToScale (std::vector<Note>&, int key, int scale, float amount, float flatten,
                             const juce::Array<int>* indices = nullptr);

        //==============================================================================
        // Clip level

        /** Whether the clip can be edited; why not, if not (time-stretched, reversed...). */
        bool canEdit (te::WaveAudioClip&, juce::String* whyNot = nullptr);

        /** The file the analysis is made from: the one before any pitch edit. */
        juce::File getOriginalFile (te::WaveAudioClip&);
        bool hasEdits (te::WaveAudioClip&);

        /** Reads the original file. */
        bool loadOriginal (te::WaveAudioClip&, juce::AudioBuffer<float>&, double& sampleRate);

        /** Notes saved in the clip by apply(), or {} if there are none (or they are stale). */
        std::vector<Note> getSavedNotes (te::WaveAudioClip&);

        /** Renders the edits to a new file in the project's audio folder and makes the clip play it.
            The notes are saved in the clip (undoable). Edits that change nothing go back to the original. */
        bool apply (te::WaveAudioClip&, const juce::AudioBuffer<float>& original, const Analysis&,
                    const std::vector<Note>&, const juce::File& audioFolder);

        /** Back to the original file, forgetting the edits. */
        void revert (te::WaveAudioClip&);
    }
}
