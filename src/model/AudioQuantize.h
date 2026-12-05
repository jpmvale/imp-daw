#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Audio quantize: the clip is cut at each hit and every piece is moved onto the grid.
        No stretching, so the attacks land exactly where they should and keep their sound
        (the way "slicing" quantize works in other DAWs). */
    namespace AudioQuantize
    {
        /** Hits in the clip's source file (seconds from the start of the file). */
        juce::Array<double> findOnsets (te::WaveAudioClip&);

        /** Cuts the clip at its hits and moves the pieces toward the nearest grid line
            (gridBeats: 0.25 = 1/16 note), strength 0..1. Returns the pieces, left to right
            (just the clip when nothing had to move). */
        juce::Array<te::WaveAudioClip*> quantize (te::WaveAudioClip&, double gridBeats, float strength = 1.0f);
    }
}
