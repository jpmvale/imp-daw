#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Takes from loop recording and comping.

        Recording over a loop keeps every pass as a take of the same clip. Choosing a take
        swaps what the clip plays; to comp, split the clip (S) and choose a take per piece.
        Audio takes are plain files here (Imp edits don't use Tracktion projects), so the
        file-based handling lives here instead of in WaveAudioClip::setCurrentTake. */
    namespace Takes
    {
        /** Number of takes, or 0 when the clip has none. */
        int getNumTakes (te::Clip&);

        /** Index of the take the clip plays, or -1. */
        int getCurrentTake (te::Clip&);

        /** Makes the clip play take index. Returns false if it doesn't exist (e.g. file gone). */
        bool setCurrentTake (te::Clip&, int index);

        /** "Tomada 1", "Tomada 2", ... */
        juce::StringArray getTakeNames (te::Clip&);

        /** Forgets the other takes and keeps the current one (files stay on disk). */
        void keepOnlyCurrentTake (te::Clip&);

        /** After recording: makes each clip play its last take, like other DAWs do. */
        void selectLastTakes (const juce::ReferenceCountedArray<te::Clip>&);
    }
}
