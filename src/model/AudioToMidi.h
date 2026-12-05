#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;
    class Project;

    /** Turning a recorded audio clip into MIDI notes on a new track. */
    namespace AudioToMidi
    {
        enum class Mode
        {
            melody,   // one note at a time (voice, bass, whistle, a solo): new instrument track
            drums     // hits (beatbox, a drum loop): new drum track with kick, snare and hi-hat
        };

        /** The clip as it sounds (gain, transpose, warp, fades; no track effects): one channel, or two with mono = false. */
        bool renderClip (te::WaveAudioClip&, juce::AudioBuffer<float>& dest, double& sampleRate, bool mono = true);

        /** Analyses the clip and puts the notes on a new track at the same place in the song.
            Returns the new MIDI clip, or nullptr if nothing usable was found (error says why). */
        te::MidiClip* convert (Project&, te::WaveAudioClip&, Mode, juce::String* error = nullptr);

        /** Drum notes used for the three kinds of hit. */
        constexpr int kickNote = 36, snareNote = 38, hatNote = 42;
    }
}
