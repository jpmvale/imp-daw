#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** The song's key and scale, for the piano roll: rows outside the scale are shaded
        (or hidden), new and moved notes land on the scale and arrows step by degrees.
        Scale indices are those of PitchDetect::getScaleNames (0 = chromatic = off). */
    namespace Scales
    {
        struct Scale
        {
            int key = 0;     ///< 0 = C
            int scale = 0;   ///< 0 = chromatic (no scale)
            bool isOn() const noexcept                       { return scale > 0; }
            bool operator== (const Scale& o) const noexcept   { return key == o.key && scale == o.scale; }
        };

        /** Stored in the Edit (impScaleKey / impScale), so it is saved with the song. */
        Scale get (const te::Edit&);
        void set (te::Edit&, Scale, juce::UndoManager*);

        /** "C maior", "A menor", "Sem escala". */
        juce::String describe (Scale);
        juce::StringArray getKeyNames();

        bool contains (Scale, int pitch);
        bool isRoot (Scale, int pitch);
        /** Nearest pitch of the scale (the pitch itself when there is no scale). */
        int snap (Scale, int pitch);
        /** Moves by degrees of the scale (semitones when there is no scale). A pitch off the
            scale first lands on the next scale note in that direction. */
        int step (Scale, int pitch, int degrees);

        /** The piano roll's rows from the top (127) down: every pitch, or only the scale's. */
        std::vector<int> getRows (Scale, bool onlyScale);

        /** Moves every note of the clip off the scale to the nearest scale note.
            Returns how many moved. */
        int conform (te::MidiClip&, Scale, juce::UndoManager*);

        /** Guesses the key from the notes (Krumhansl-Kessler profiles, weighted by length):
            a major or a minor scale. Returns chromatic if there are too few notes. */
        Scale detect (const te::MidiList&);
        Scale detect (const juce::Array<int>& pitches, const juce::Array<double>& weights);
    }
}
