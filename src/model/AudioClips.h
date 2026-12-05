#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Audio clip settings: time-stretch to the project tempo ("warp"), transpose,
        gain, fades, reverse and looping. */
    namespace AudioClips
    {
        /** Guesses the tempo of an audio file: from a number in its name ("beat_92bpm.wav")
            or by analysing it. Returns 0 if it can't tell. The result is folded into 70..180. */
        double detectBpm (te::Engine&, const juce::File&);

        /** Like detectBpm, then nudged so the file holds a whole number of beats
            (a whole bar if that is within 3 %), which is what loops usually are. */
        double guessLoopBpm (te::Engine&, const juce::File&);

        /** Called after importing: short files (1 to 30 s) that look like loops
            start following the project tempo. Returns true if it did. */
        bool prepareImported (te::WaveAudioClip&);

        //==============================================================================
        bool isFollowingTempo (te::WaveAudioClip&);
        /** Makes the clip play at the project tempo (time-stretched). If sourceBpm is 0 it is detected.
            The clip keeps its start and covers the same number of beats as the audio. */
        void setFollowTempo (te::WaveAudioClip&, bool shouldFollow, double sourceBpm = 0.0);

        double getSourceBpm (te::WaveAudioClip&);
        void setSourceBpm (te::WaveAudioClip&, double bpm);

        float getTranspose (te::WaveAudioClip&);
        void setTranspose (te::WaveAudioClip&, float semitones);   // -24..24, keeps the length

        bool isReversed (te::WaveAudioClip&);
        void setReversed (te::WaveAudioClip&, bool);

        float getGainDb (te::WaveAudioClip&);
        void setGainDb (te::WaveAudioClip&, float);

        double getFadeIn (te::WaveAudioClip&);
        double getFadeOut (te::WaveAudioClip&);
        void setFadeIn (te::WaveAudioClip&, double seconds);
        void setFadeOut (te::WaveAudioClip&, double seconds);

        /** Looping: stretching the clip in the arrangement repeats the audio. */
        bool isLooping (te::WaveAudioClip&);
        void setLooping (te::WaveAudioClip&, bool);

        enum class Quality { high, light };
        Quality getQuality (te::WaveAudioClip&);
        void setQuality (te::WaveAudioClip&, Quality);

        /** How many seconds of the source file play per second of the Edit
            (> 1 when sped up). Used to draw the waveform under the right beats. */
        double getSourceSecondsPerEditSecond (te::WaveAudioClip&);

        /** Length of the source file in seconds. */
        double getSourceSeconds (te::WaveAudioClip&);

        /** Stretches (or squeezes) the clip to a new length without changing the pitch: the same audio
            plays faster or slower. The clip then follows the project tempo. Not for looping clips. */
        bool stretchTo (te::WaveAudioClip&, te::TimeDuration newLength);

        /** Waits (pumping messages) until every audio clip of the edit can be read: a reversed clip
            plays from a file Tracktion renders in the background, and rendering the edit before it
            exists crashes the stretcher. Returns false on timeout. */
        bool waitUntilPlayable (te::Edit&, int timeoutMs = 30000);
    }
}
