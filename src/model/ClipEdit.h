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
    }
}
