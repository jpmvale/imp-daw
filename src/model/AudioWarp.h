#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Warp markers (as in Ableton): pins that tie a moment of the audio to a beat. Dragging
        one stretches the audio before it and squeezes the audio after it, so a loose
        recording or a sample can be lined up with the grid without cutting it.

        The original file is never changed: the markers are rendered into a new file at a
        fixed tempo (the warp tempo), and the clip plays that file following the project tempo.
        Each stretch between two markers is rendered on its own (Signalsmith, with context
        around it), so every marker lands on its beat to the sample. */
    namespace AudioWarp
    {
        struct Marker
        {
            double source = 0.0;   ///< seconds in the original file
            double beat = 0.0;     ///< beats from the start of the audio, at the warp tempo
            bool operator== (const Marker& o) const   { return juce::exactlyEqual (source, o.source) && juce::exactlyEqual (beat, o.beat); }
        };
        using Markers = std::vector<Marker>;

        /** Does the clip play a warp render? */
        bool isWarped (te::WaveAudioClip&);

        /** The file before warping. */
        juce::File getOriginalFile (te::WaveAudioClip&);

        /** Tempo the markers' beats are counted in: the clip's own BPM when it follows the
            project, otherwise the project's. */
        double getBpm (te::WaveAudioClip&);

        /** The clip's markers (a first and a last one when it isn't warped yet). */
        Markers getMarkers (te::WaveAudioClip&);

        /** Where a beat falls in the original (and back), between the markers. */
        double beatToSource (const Markers&, double beat);
        double sourceToBeat (const Markers&, double source);

        /** The audio with every marker moved to its beat, at the warp tempo. */
        juce::AudioBuffer<float> render (const juce::AudioBuffer<float>& original, double sampleRate, const Markers&, double bpm);

        /** Renders the markers, saves the file in audioFolder and makes the clip play it
            (undoable). Markers that change nothing take the clip back to the original. */
        bool apply (te::WaveAudioClip&, Markers, double bpm, const juce::File& audioFolder);

        /** A marker at the audio that plays at that beat now. Returns its index, or -1. */
        int addMarker (te::WaveAudioClip&, double beat, const juce::File& audioFolder);

        /** Moves a marker to another beat (it stays between its neighbours). The first
            marker stays at the start of the audio. */
        bool moveMarker (te::WaveAudioClip&, int index, double beat, const juce::File& audioFolder);

        /** Takes a marker out (not the first or the last). */
        bool removeMarker (te::WaveAudioClip&, int index, const juce::File& audioFolder);

        /** Puts a marker on every hit of the audio and moves it toward the nearest grid line
            (gridBeats: 0.25 = 1/16), strength 0..1: quantizing by stretching, without cuts. */
        bool warpToGrid (te::WaveAudioClip&, double gridBeats, float strength, const juce::File& audioFolder);

        /** Back to the original, forgetting the markers. */
        void revert (te::WaveAudioClip&);
    }
}
