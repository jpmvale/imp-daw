#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Modulation: free LFOs on a track (Tracktion LFO modifiers) and the links from an LFO or
        a rack macro to any parameter of the track's plugins, including the ones inside racks.
        A link adds (source value x amount) to the parameter, as a fraction of its range. */
    namespace Modulation
    {
        using Source = te::AutomatableParameter::ModifierSource;

        //==============================================================================
        juce::ReferenceCountedArray<te::LFOModifier> getLfos (te::Track&);
        /** A new LFO: sine, in time with the song, one cycle per bar, swinging both ways. */
        te::LFOModifier::Ptr addLfo (te::Track&);
        /** Removes the LFO and everything it was moving. */
        void removeLfo (te::LFOModifier&);
        juce::String getLfoName (te::Track&, te::LFOModifier&);    // "LFO 1"
        te::Track* getTrackOf (te::LFOModifier&);

        juce::StringArray getWaveNames();     // same order as te::LFOModifier::Wave
        juce::StringArray getSyncNames();     // free, with the song, restart on each note
        juce::StringArray getRateNames();     // same order as te::ModifierCommon::RateType

        //==============================================================================
        struct Link
        {
            te::AutomatableParameter::Ptr param;
            float amount = 0.0f;    // -1..1 of the parameter's range
        };

        /** The parameters a source moves. */
        juce::Array<Link> getLinks (te::Edit&, Source&);
        /** The sources moving a parameter. */
        juce::Array<Source*> getSources (te::AutomatableParameter&);
        /** Links source -> parameter, or changes the amount of an existing link. */
        bool link (te::AutomatableParameter&, Source&, float amount);
        /** The amount of a link (0 when there is none). */
        float getAmount (te::AutomatableParameter&, Source&);
        bool isLinked (te::AutomatableParameter&, Source&);
        void unlink (te::AutomatableParameter&, Source&);
        /** "LFO 1" or the macro's name. */
        juce::String describe (te::Edit&, Source&);

        /** Every parameter of the track's plugins (inside racks too) that a source can move:
            not the meters, the racks' own gains or the LFOs themselves. */
        juce::Array<te::AutomatableParameter*> getParameters (te::Track&);
        /** "Plugin: parameter". */
        juce::String describeParameter (te::AutomatableParameter&);
        /** The parameter's modulated value right now, from 0 to 1 of its range. */
        float getModulatedPosition (te::AutomatableParameter&);

        //==============================================================================
        /** Tracktion writes the moving (modulated) value into the plugin state: before saving,
            note the value the user set in each link, so it comes back on load. */
        void storeBaseValues (te::Edit&);
        void restoreBaseValues (te::Edit&);
    }
}
