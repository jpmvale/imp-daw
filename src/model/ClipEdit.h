#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Editing clips in the arrangement: split, join, normalise, crossfades. */
    namespace ClipEdit
    {
        /** Cuts the clip in two at a time inside it. Returns the right-hand part, or nullptr. */
        te::Clip* split (te::Clip&, te::TimePosition);

        /** Clips can be joined when they are on the same track and of the same kind (MIDI or audio). */
        bool canJoin (const juce::Array<te::Clip*>&);

        /** Joins clips into one: MIDI clips are merged; audio pieces of the same file that follow
            each other are put back together; other audio is rendered into a new file
            (in folder) and replaces them. Returns the resulting clip. */
        te::Clip* join (const juce::Array<te::Clip*>&, const juce::File& folder);

        /** The next clip on the same track (the one starting after this one), or nullptr. */
        te::Clip* getNextClip (te::Clip&);

        /** Sets the clip gain so its loudest sample reaches targetDb. Returns the gain set (dB). */
        float normalise (te::WaveAudioClip&, float targetDb = -0.3f);

        /** Peak of the part of the source file the clip plays (linear, before clip gain). */
        float getSourcePeak (te::WaveAudioClip&);

        /** New audio clips crossfade automatically where they overlap another clip. */
        void enableAutoCrossfade (te::AudioClipBase&);

        //==============================================================================
        // Editing a stretch of time inside an audio clip (non-destructive: the clip is split)

        /** Splits the clip where the range starts and ends (when inside it) and returns the piece
            that covers the range, or nullptr if the range doesn't overlap the clip. */
        te::WaveAudioClip* isolate (te::WaveAudioClip&, te::TimeRange);

        /** Removes the range from the clip. With closeGap the audio after it moves left to fill the hole.
            Returns the piece after the range (or before it, when nothing is left after), or nullptr. */
        te::WaveAudioClip* removeRange (te::WaveAudioClip&, te::TimeRange, bool closeGap);

        /** Keeps only the range of the clip. Returns what is left. */
        te::WaveAudioClip* keepRange (te::WaveAudioClip&, te::TimeRange);

        /** Changes the gain (dB, added to the current gain), normalises or reverses only the range.
            Return the edited piece. */
        te::WaveAudioClip* changeGainInRange (te::WaveAudioClip&, te::TimeRange, float deltaDb);
        te::WaveAudioClip* normaliseRange (te::WaveAudioClip&, te::TimeRange, float targetDb = -0.3f);
        te::WaveAudioClip* reverseRange (te::WaveAudioClip&, te::TimeRange);

        /** Quiet stretches of a mono buffer: at least minLength seconds below thresholdDb (RMS over
            10 ms windows). Ranges are in seconds from the start of the buffer. */
        juce::Array<juce::Range<double>> findSilences (const juce::AudioBuffer<float>&, double sampleRate,
                                                       float thresholdDb = -45.0f, double minLength = 0.3);

        /** Cuts the quiet stretches out of the clip (leaving 20 ms around the sound so nothing is
            chopped). Returns how many were removed. */
        int removeSilences (te::WaveAudioClip&, float thresholdDb = -45.0f, double minLength = 0.3);
    }
}
