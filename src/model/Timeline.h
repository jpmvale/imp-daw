#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** The song's timeline: bars (which follow time-signature changes), tempo changes
        and section markers ("Verso", "Refrão"...).
        Beats are quarter notes from the start of the song. Bars are counted from 0 here
        (the UI shows bar + 1). Time signatures are n/4. */
    namespace Timeline
    {
        //==============================================================================
        // Bars
        double getBarStartBeat (te::Edit&, int bar);
        int getBarAt (te::Edit&, double beat);
        int getBeatsPerBar (te::Edit&, double beat);
        /** Nearest bar start. */
        double snapToBar (te::Edit&, double beat);

        struct Position { int bar = 0, beat = 0, sixteenth = 0; };   ///< all from 0
        Position getPosition (te::Edit&, double beat);

        //==============================================================================
        // Tempo
        struct TempoChange { double beat; double bpm; bool ramp; };   ///< ramp: glides to the next change
        std::vector<TempoChange> getTempoChanges (te::Edit&);
        /** Adds a change at beat (or updates the one already there). */
        void setTempoChange (te::Edit&, double beat, double bpm, bool ramp);
        /** Removes the change at index (the first one, at the start, stays). */
        void removeTempoChange (te::Edit&, int index);
        double getBpmAt (te::Edit&, double beat);

        struct TimeSigChange { int bar; int numerator; };
        std::vector<TimeSigChange> getTimeSigChanges (te::Edit&);
        /** From this bar on the song is in numerator/4 (or updates the change at that bar). */
        void setTimeSig (te::Edit&, int bar, int numerator);
        void removeTimeSig (te::Edit&, int index);
        juce::Array<int> getAllowedNumerators();

        //==============================================================================
        // Markers (saved in the project, undoable)
        struct Marker { double beat; juce::String name; juce::ValueTree state; };
        std::vector<Marker> getMarkers (te::Edit&);
        juce::ValueTree addMarker (te::Edit&, double beat, const juce::String& name);
        void renameMarker (te::Edit&, juce::ValueTree, const juce::String&);
        void moveMarker (te::Edit&, juce::ValueTree, double beat);
        void removeMarker (te::Edit&, juce::ValueTree);
        /** Suggested name for a new marker: Intro, Verso, Refrão, Ponte... then "Seção n". */
        juce::String suggestMarkerName (te::Edit&);
        /** The next/previous marker start from beat, or -1. */
        double getNextMarkerBeat (te::Edit&, double beat);
        double getPreviousMarkerBeat (te::Edit&, double beat);
        /** The section (marker to next marker / song end) containing beat, as beats, or empty. */
        juce::Range<double> getSectionAt (te::Edit&, double beat, double songEndBeat);
    }
}
