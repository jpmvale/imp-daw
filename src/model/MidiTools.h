#pragma once
#include <JuceHeader.h>
#include "model/Scales.h"

namespace imp
{
    namespace te = tracktion;

    /** Piano roll tools that change many notes at once, like Live 12's MIDI Tools:
        humanise and randomise, transformations (strum, flam, chop, arpeggiate, reverse,
        mirror, legato) and generators (euclidean rhythms, a melody in the scale, variations).
        Notes: the ones to change; empty means every note of the clip. Beats are the clip's
        content beats. Each function is one undoable change. Functions that add notes return
        the notes that are new (or replace), so the piano roll can select them. */
    namespace MidiTools
    {
        using Notes = juce::Array<te::MidiNote*>;

        //==============================================================================
        struct Humanise
        {
            double timingBeats = 0.02;   ///< largest push early or late (0.02 beats ~ 10 ms at 120 BPM)
            int velocity = 12;           ///< largest change of velocity, up or down
            double length = 0.1;         ///< largest change of length, as a proportion
            juce::int64 seed = 1;
        };

        /** Small random changes of timing, velocity and length, so it sounds played. */
        void humanise (te::MidiClip&, const Notes&, const Humanise&, juce::UndoManager*);

        /** Each note gets a random velocity between low and high (1-127). */
        void randomiseVelocity (te::MidiClip&, const Notes&, int low, int high, juce::int64 seed, juce::UndoManager*);

        //==============================================================================
        /** Notes that start together (a chord) are spread out, lowest first (or highest
            first when down), stepBeats apart, keeping their ends. */
        void strum (te::MidiClip&, const Notes&, double stepBeats, bool down, juce::UndoManager*);

        /** A grace note (same pitch, softer) just before each note. Returns the new notes. */
        Notes flam (te::MidiClip&, const Notes&, double beforeBeats, juce::UndoManager*);

        /** Each note becomes `pieces` repeats of equal length. Returns all the pieces. */
        Notes chop (te::MidiClip&, const Notes&, int pieces, juce::UndoManager*);

        enum class ArpOrder { up, down, upDown };
        /** Chords become arpeggios: across the chord's length, one note every rateBeats.
            Returns the new notes. */
        Notes arpeggiate (te::MidiClip&, const Notes&, double rateBeats, ArpOrder, juce::UndoManager*);

        /** Plays the notes backwards in time (inside the span they cover). */
        void reverse (te::MidiClip&, const Notes&, juce::UndoManager*);

        /** Turns the melody upside down around its middle pitch (in the scale, if one is on). */
        void mirror (te::MidiClip&, const Notes&, Scales::Scale, juce::UndoManager*);

        /** Each note lasts until the next one starts (the last keeps its length). */
        void legato (te::MidiClip&, const Notes&, juce::UndoManager*);

        //==============================================================================
        /** Euclidean pattern: `pulses` hits spread as evenly as possible over `steps`. */
        std::vector<bool> euclid (int pulses, int steps, int rotation);

        /** Writes a euclidean rhythm on one pitch over the clip's length, replacing the notes
            of that pitch. Returns the new notes. */
        Notes generateEuclid (te::MidiClip&, int pitch, int pulses, int steps, int rotation, double stepBeats,
                              double lengthBeats, int velocity, juce::UndoManager*);

        struct MelodyOptions
        {
            Scales::Scale scale { 0, 1 };   ///< C major if none
            int low = 60, high = 76;        ///< range of pitches
            double stepBeats = 0.25;        ///< grid
            double density = 0.6;           ///< 0..1, share of steps that start a note
            double lengthBeats = 4.0;       ///< how much to fill
            juce::int64 seed = 1;
        };

        /** A new melody in the scale (a random walk that prefers small steps and the strong
            beats). Replaces the clip's notes in that span. Same seed, same melody. */
        Notes generateMelody (te::MidiClip&, const MelodyOptions&, juce::UndoManager*);

        /** A variation of the notes: some move by a scale step, some move to a neighbouring
            step, a few drop out. amount 0..1. */
        void vary (te::MidiClip&, const Notes&, Scales::Scale, double amount, double gridBeats, juce::int64 seed, juce::UndoManager*);
    }
}
