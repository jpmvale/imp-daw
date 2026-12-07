#pragma once
#include <JuceHeader.h>
#include "model/Scales.h"

namespace imp
{
    namespace te = tracktion;

    /** Sheet music from MIDI notes: quantises them, splits them into measures and note
        values that can be written (ties across beats and bar lines), spells the pitches in
        the key, beams eighths and shorter by beat, and splits piano parts on two staves.
        The same score feeds the notation view, the PDF and MusicXML.
        Time signatures are n/4 (the ones Imp has). No tuplets yet. */
    namespace Notation
    {
        struct Note
        {
            double start = 0.0, length = 0.25;   ///< beats
            int pitch = 60, velocity = 100;
            int source = -1;                     ///< index in the list given to build (for editing)
        };

        enum class Clef { automatic, treble, bass, piano, percussion };

        struct KeySig
        {
            int fifths = 0;       ///< -7 (7 flats) .. 7 (7 sharps)
            bool minor = false;
            bool operator== (const KeySig& o) const noexcept   { return fifths == o.fifths && minor == o.minor; }
        };

        /** The key signature for the song's scale (modes use their parent major key). */
        KeySig keyFor (Scales::Scale);
        /** "Sol maior", "Mi menor", "Dó maior"... */
        juce::String describeKey (KeySig);
        /** Alteration (-1, 0, 1) the key gives each step (0 = C .. 6 = B). */
        int keyAlter (KeySig, int step);

        struct Spelling
        {
            int step = 0;     ///< 0 = C, 1 = D ... 6 = B
            int alter = 0;    ///< -2..2
            int octave = 4;   ///< MIDI 60 = C4
            int diatonic() const noexcept   { return octave * 7 + step; }
            int pitch() const noexcept;
        };
        Spelling spell (int pitch, KeySig);
        /** The pitch of a staff position (diatonic index) in the key: F in G major is F#. */
        int pitchOfDiatonic (int diatonic, KeySig);

        /** Drum notes on the percussion staff (General MIDI). */
        struct DrumPlace { int diatonic; bool cross; juce::String name; };
        DrumPlace drumPlace (int pitch);

        enum class Value { whole, half, quarter, eighth, sixteenth, thirtySecond };
        double beatsOf (Value) noexcept;
        int flagsOf (Value) noexcept;   ///< beams or flags: 0 for quarter and longer
        juce::String musicXmlType (Value);

        struct Duration
        {
            Value value = Value::quarter;
            int dots = 0;
            double beats() const noexcept   { return beatsOf (value) * (dots == 1 ? 1.5 : dots == 2 ? 1.75 : 1.0); }
        };

        /** Splits a stretch of a measure into note values that show the beats:
            nothing longer than a beat starts off the beat, short notes don't cross one, and
            in 4/4 only notes from the downbeat cross the middle of the bar. */
        std::vector<Duration> splitDurations (double startInMeasure, double length, int beatsPerMeasure);

        struct Event   ///< a chord or a rest on one staff
        {
            double start = 0.0;          ///< beats from the start of the score
            Duration duration;           ///< as written
            double length = 1.0;         ///< beats (a whole-bar rest is a whole rest in any meter)
            juce::Array<int> pitches;    ///< low to high; empty = rest
            juce::Array<int> sources;    ///< Note::source of each pitch
            bool tieToNext = false;      ///< the chord goes on in the next event
            bool tiedFromPrevious = false;
            int beam = -1;               ///< events with the same number (in a measure) are beamed
            bool isRest() const noexcept  { return pitches.isEmpty(); }
            double end() const noexcept   { return start + length; }
        };

        struct Measure
        {
            int number = 1;
            double start = 0.0;
            int beats = 4;               ///< n/4
            bool showTime = false;       ///< time signature printed here
            std::vector<Event> staves[2];
        };

        struct Score
        {
            juce::String title, subtitle;
            Clef clef = Clef::treble;    ///< resolved: never automatic
            KeySig key;
            double bpm = 120.0;
            double grid = 0.25;
            std::vector<Measure> measures;
            int numStaves() const noexcept   { return clef == Clef::piano ? 2 : 1; }
            Clef staffClef (int staff) const noexcept
            {
                return clef == Clef::piano ? (staff == 0 ? Clef::treble : Clef::bass) : clef;
            }
            double length() const noexcept   { return measures.empty() ? 0.0 : measures.back().start + measures.back().beats; }
        };

        struct TimeSig { double beat; int beats; };

        struct Options
        {
            double grid = 0.25;               ///< quantise to (beats)
            Clef clef = Clef::automatic;
            KeySig key;
            std::vector<TimeSig> timeSigs { { 0.0, 4 } };
            double bpm = 120.0;
            juce::String title, subtitle;
            int splitPitch = 60;              ///< piano: from this up on the upper staff
        };

        /** The clef that fits the notes: treble, bass or both (piano). */
        Clef chooseClef (const std::vector<Note>&);

        Score build (std::vector<Note> notes, double lengthBeats, const Options&);

        //==============================================================================
        /** Notes of a MIDI clip (content beats, as in the piano roll); Note::source is the
            index in clip->getSequence().getNotes(). */
        std::vector<Note> notesOf (te::MidiClip&, double& lengthBeats);
        /** Notes of a step sequencer clip (beats from the clip start), not editable here. */
        std::vector<Note> notesOf (te::StepClip&, double& lengthBeats);
        /** Notes of every MIDI and step clip of a track in the arrangement (beats from the start). */
        std::vector<Note> notesOfTrack (te::AudioTrack&, double& lengthBeats);

        /** Options from the song: key (song scale, or guessed from the notes), time
            signatures and tempo. */
        Options optionsFor (te::Edit&, const std::vector<Note>&, bool wholeSong, double clipStartBeat = 0.0);

        bool isDrumTrack (te::AudioTrack&);
    }
}
