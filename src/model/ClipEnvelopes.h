#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Clip envelopes (as in Ableton): movements of a track parameter (volume, pan, a filter,
        any plugin knob) that live inside a clip, so they move, copy and loop with it.
        Built on Tracktion's clip automation curves. Beats are the clip's content beats (like
        MIDI notes); values are normalised 0..1 over the parameter's range. Audio, MIDI and
        drum clips. */
    namespace ClipEnvelopes
    {
        /** What a clip of this track can move: the track's volume and pan, then every
            parameter of its plugins. */
        juce::Array<te::AutomatableParameter*> getTargets (te::Clip&);

        /** A target by its owner (plugin) and parameter ID, for views to keep: a parameter
            must not be held past its plugin (deleting a track, undo), so they look it up again. */
        struct Target
        {
            te::EditItemID owner;
            juce::String paramID;

            static Target of (const te::AutomatableParameter&);
            bool operator== (const Target& o) const     { return owner == o.owner && paramID == o.paramID; }
        };

        /** The clip's target with this identity, or nullptr if it is gone. */
        te::AutomatableParameter* find (te::Clip&, const Target&);

        /** Parameters that have an envelope in this clip. */
        juce::Array<te::AutomatableParameter*> getUsed (te::Clip&);

        /** The envelope's curve, or nullptr (created when asked). */
        te::AutomationCurve* getCurve (te::Clip&, te::AutomatableParameter&, bool create);

        bool has (te::Clip&, te::AutomatableParameter&);

        /** Value (0..1) at a beat: the envelope's, or the parameter's own value if there is no envelope. */
        float getValueAt (te::Clip&, te::AutomatableParameter&, double beat);

        /** Draws a straight line from one point to another, replacing the points between. */
        void drawLine (te::Clip&, te::AutomatableParameter&, double beat1, float value1, double beat2, float value2, juce::UndoManager*);

        /** Points of the envelope, in beats and 0..1. */
        std::vector<std::pair<double, float>> getPoints (te::Clip&, te::AutomatableParameter&);

        /** Removes the points between two beats (the envelope goes when it has none left). */
        void erase (te::Clip&, te::AutomatableParameter&, double from, double to, juce::UndoManager*);

        /** Takes the parameter's envelope out of the clip. */
        void remove (te::Clip&, te::AutomatableParameter&);

        /** "Volume", "Pan", "Filtro: Corte"... */
        juce::String getName (te::AutomatableParameter&);
    }
}
