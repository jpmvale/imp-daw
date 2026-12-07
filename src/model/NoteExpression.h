#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** MPE: expression per note (pitch, pressure, timbre), stored the way Tracktion keeps it
        (PITCHBEND / PRESSURE / TIMBRE children of the note, beats relative to the note start).
        A clip in MPE mode plays each note on its own channel, so plugins that understand
        MPE (4OSC, Imp's Wavetable, Granular and sampled instruments, MPE VSTs) bend, press
        and slide each note.
        Pitch is in semitones (-48..48), pressure and timbre 0..1. */
    namespace NoteExpression
    {
        enum class Type { pitch, pressure, timbre };

        const juce::Identifier& getID (Type);
        juce::String getName (Type);
        float getDefault (Type);
        juce::Range<float> getRange (Type);

        struct Point { double beat; float value; };   ///< beat from the note's start

        std::vector<Point> getPoints (const te::MidiNote&, Type);
        /** The value at a beat from the note's start: the last point at or before it, or the
            note's initial value. */
        float getValueAt (const te::MidiNote&, Type, double beat);
        bool hasExpression (const te::MidiNote&);
        bool hasExpression (const te::MidiNote&, Type);

        /** Draws a straight line between two points (beats from the note's start, either order),
            replacing what was there, with a point every stepBeats. */
        void drawLine (te::MidiClip&, te::MidiNote&, Type, double beat1, float value1, double beat2, float value2,
                       double stepBeats, juce::UndoManager*);
        void erase (te::MidiClip&, te::MidiNote&, Type, double from, double to, juce::UndoManager*);
        void clear (te::MidiClip&, te::MidiNote&, Type, juce::UndoManager*);

        /** Slides the note's pitch into the next note's (nearest note starting at or after its end,
            within a beat), over the last `glideBeats` of the note. Returns false if there is none. */
        bool glideToNext (te::MidiClip&, te::MidiNote&, double glideBeats, juce::UndoManager*);
        /** Adds vibrato (depth in semitones, rate in cycles per beat) after a delay. */
        void addVibrato (te::MidiClip&, te::MidiNote&, float depth, double cyclesPerBeat, double delayBeats, juce::UndoManager*);

        /** Turns MPE on or off for a clip and syncs the track's instruments. */
        void setClipMPE (te::MidiClip&, bool, juce::UndoManager*);
        /** Puts the track's MPE-capable instruments (4OSC, Wavetable, Granular, Imp sampler) in MPE mode
            when any of its MIDI clips is in MPE mode, and back otherwise. */
        void syncTrack (te::AudioTrack&);

        /** MIDI inputs whose recordings keep per-note expression (Seaboard, LinnStrument,
            Osmose...), or every input when the user said so. */
        bool looksLikeMPEController (const juce::String& deviceName);
        bool isRecordingAllInputsAsMPE();
        void setRecordAllInputsAsMPE (bool);
        void applyRecordingMode (te::Engine&);

        /** Reads a MIDI file with MPE (notes on their own channels with bends/pressure)
            into per-note expression. Returns the notes, or nothing if the file isn't MPE. */
        std::unique_ptr<te::MidiList> readMPEFile (const juce::File&);
    }
}
