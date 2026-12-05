#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Helpers for drawing parameter automation on the timeline. Positions are in beats. */
    struct Automation
    {
        /** Every parameter of a track that can be automated: volume, pan, then each plugin's. */
        static juce::Array<te::AutomatableParameter*> getParameters (te::AudioTrack&);

        /** A stable id ("pluginID/paramID") so the choice survives reloading. */
        static juce::String getID (te::AutomatableParameter&);
        static te::AutomatableParameter* find (te::AudioTrack&, const juce::String& id);
        static juce::String getDisplayName (te::AutomatableParameter&);

        static int addPoint (te::AutomatableParameter&, double beat, float value, juce::UndoManager*);
        static int movePoint (te::AutomatableParameter&, int index, double beat, float value, juce::UndoManager*);
        static void removePoint (te::AutomatableParameter&, int index, juce::UndoManager*);
        static double getPointBeat (te::AutomatableParameter&, int index);
        static float getValueAtBeat (te::AutomatableParameter&, double beat);
        static void clear (te::AutomatableParameter&, juce::UndoManager*);
    };
}
