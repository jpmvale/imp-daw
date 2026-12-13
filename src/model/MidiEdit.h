#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Piano roll editing that isn't about single notes: controller lanes
        (pitch bend, modulation, sustain...) and quantising with swing.
        Beats are content beats of the clip, like note positions. */
    namespace MidiEdit
    {
        /** A lane under the notes. type is a CC number (0-127), MidiControllerEvent::pitchWheelType,
            or velocityLane. Values are 14-bit like Tracktion stores them (CC n is n << 7). */
        struct Lane { int type; juce::String name; };
        constexpr int velocityLane = -1;
        const std::vector<Lane>& getLanes();

        int getDefaultValue (int type);
        float toNormalised (int type, int value);
        int fromNormalised (int type, float);
        juce::String describeValue (int type, int value);

        /** The value in effect at a beat: the last event at or before it, or the default. */
        int getValueAt (te::MidiClip&, int type, double beat);

        /** Controller events of one type, in time order. */
        juce::Array<te::MidiControllerEvent*> getEvents (te::MidiClip&, int type);

        /** Draws a straight line between two points (either order), replacing what was there,
            with one event every stepBeats. Dragging the mouse calls this for each movement. */
        void drawLine (te::MidiClip&, int type, double beat1, int value1, double beat2, int value2,
                       double stepBeats, juce::UndoManager*);

        /** Removes the events of a type between two beats (inclusive). */
        void erase (te::MidiClip&, int type, double from, double to, juce::UndoManager*);

        struct QuantiseOptions
        {
            double gridBeats = 0.25;
            double strength = 1.0;   ///< 1 = right on the grid, 0.5 = halfway there (keeps some feel)
            double swing = 0.5;      ///< MPC style: 0.5 straight, 0.66 triplet feel, up to 0.75
            bool lengths = true;     ///< also snap lengths (only at full strength)
        };

        /** Where a beat goes on a swung grid: every second step is pushed late. */
        double swungGridPosition (double beat, double gridBeats, double swing);

        /** Moves notes towards the (swung) grid. */
        void quantise (te::MidiClip&, const QuantiseOptions&, juce::UndoManager*);

        //==============================================================================
        /** Notes of other tracks that sound together with a clip, shown faintly in the
            piano roll. Beats are content beats of the clip being edited. */
        struct GhostNote { double start, length; int pitch; juce::Colour colour; te::EditItemID track; };

        /** Arrangement clip: the MIDI clips of the given tracks (all others when empty) that
            overlap it in time. Session clip: the clips in the same scene, looped to the
            clip's length. Up to `lengthBeats` of content. */
        std::vector<GhostNote> getGhostNotes (te::MidiClip&, const juce::Array<te::EditItemID>& tracks, double lengthBeats);

        /** Tracks that have MIDI clips (other than the clip's own track). */
        juce::Array<te::AudioTrack*> getGhostSourceTracks (te::MidiClip&);

        //==============================================================================
        /** Copied notes (with their MPE expression), starts relative to the earliest one. */
        struct NoteClipboard
        {
            std::vector<juce::ValueTree> notes;
            double lengthBeats = 0.0;    ///< from the earliest start to the latest end
            bool isEmpty() const         { return notes.empty(); }
        };

        NoteClipboard copyNotes (const juce::Array<te::MidiNote*>&);

        /** Adds the copied notes with the earliest at beat. Returns the new notes. */
        juce::Array<te::MidiNote*> pasteNotes (te::MidiClip&, const NoteClipboard&, double beat, juce::UndoManager*);

        /** Copies of the notes right after the latest one ends. */
        juce::Array<te::MidiNote*> duplicateNotes (te::MidiClip&, const juce::Array<te::MidiNote*>&, juce::UndoManager*);

        /** Notes touching the area (beats from..to, pitches low..high, inclusive). */
        juce::Array<te::MidiNote*> notesInArea (te::MidiClip&, double fromBeat, double toBeat, int lowPitch, int highPitch);
    }
}
