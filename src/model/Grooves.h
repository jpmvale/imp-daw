#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** The groove pool: timing feels (swing, a lazy boom bap, a pushed funk) that MIDI clips
        and drum patterns play with, without moving their notes. One amount for the whole song
        sets how strongly every groove is felt. "Fixar" writes a groove into the notes (timing
        and accents) for good.

        Playback uses Tracktion's groove templates (named "imp:<id>"): the project's grooves are
        registered with the engine when a song opens, and clips carry a copy of theirs. */
    namespace Grooves
    {
        struct Groove
        {
            juce::String id, name;
            int stepsPerBeat = 4;              ///< 4 = sixteenths, 2 = eighths
            std::vector<float> timing;         ///< per step, how late as a share of the step (-0.5..0.5)
            std::vector<float> accent;         ///< per step, velocity scale (1 = as written)

            float timingAt (int step) const    { return timing.empty() ? 0.0f : timing[(size_t) step % timing.size()]; }
            float accentAt (int step) const    { return accent.empty() ? 1.0f : accent[(size_t) step % accent.size()]; }
        };

        /** Swing at MPC percentages and grooves in the style of the Imp's beats. */
        const std::vector<Groove>& getBuiltIn();

        /** Built-ins plus the ones extracted in this song (saved in the Edit). */
        std::vector<Groove> getAll (const te::Edit&);
        std::optional<Groove> find (const te::Edit&, const juce::String& id);

        /** MPC-style swing: 50 = straight, 66 = triplet feel, up to 75. */
        Groove swing (int percent, int stepsPerBeat);

        /** The feel of a played clip: for each sixteenth of a bar, how early or late and how
            loud its notes are on average, compared with the grid. */
        Groove extract (const te::MidiClip&, const juce::String& name);

        /** Keeps an extracted groove in the song. Returns its id. */
        juce::String addToSong (te::Edit&, Groove);

        /** The groove a clip plays with ("" = none). MIDI clips and drum patterns. */
        juce::String getClipGroove (te::Clip&);
        void setClipGroove (te::Clip&, const juce::String& id);

        /** How strongly every groove is felt, 0..1 (stored in the Edit). */
        float getAmount (const te::Edit&);
        void setAmount (te::Edit&, float);

        /** Clips using each groove, for the pool's list. */
        std::map<juce::String, int> countUses (te::Edit&);

        /** Makes sure the engine knows every groove the song uses (call after opening). */
        void registerAll (te::Edit&);

        /** Moves the notes to where the groove plays them and applies its accents (at the
            song's amount), then takes the groove off the clip. */
        void commit (te::MidiClip&, juce::UndoManager*);
        void commit (te::StepClip&, juce::UndoManager*);

        /** Where a content beat lands with a groove at an amount (what playback does). */
        double apply (const Groove&, double beat, float amount);

        juce::String templateName (const juce::String& id);
    }
}
