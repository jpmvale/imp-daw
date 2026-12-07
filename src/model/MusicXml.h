#pragma once
#include "model/Notation.h"

namespace imp
{
    class Project;

    /** MusicXML 4.0, the format notation apps share (MuseScore, Sibelius, Finale, Dorico):
        export the song or one track as a score, and import a score as tracks with MIDI clips.
        Compressed .mxl files are read too. */
    namespace MusicXml
    {
        struct Part
        {
            juce::String name;
            Notation::Score score;
            int midiProgram = -1;   ///< General MIDI 1..128, or unknown
        };

        std::unique_ptr<juce::XmlElement> write (const std::vector<Part>&, const juce::String& title);
        bool writeFile (const std::vector<Part>&, const juce::String& title, const juce::File&);

        /** Every instrument and drum track with notes, as parts of one score. */
        std::vector<Part> partsOfSong (Project&, double grid = 0.25);

        //==============================================================================
        struct ImportedPart
        {
            juce::String name;
            bool drums = false;
            int midiProgram = -1;
            std::vector<Notation::Note> notes;   ///< beats from the start
        };

        struct Imported
        {
            juce::String title;
            double bpm = 0.0;                     ///< 0 if the score has none
            std::vector<Notation::TimeSig> timeSigs;
            std::optional<Notation::KeySig> key;
            std::vector<ImportedPart> parts;
            double lengthBeats = 0.0;
        };

        std::optional<Imported> parse (const juce::XmlElement&);
        /** .musicxml, .xml or .mxl. */
        std::optional<Imported> read (const juce::File&, juce::String* error = nullptr);

        /** The built-in instrument that fits a part's name (or General MIDI program). */
        juce::String instrumentFor (const juce::String& partName, int midiProgram);

        /** Adds a track with a MIDI clip for each part. In an empty song it also takes the
            score's tempo, meter and key. Returns the new tracks. */
        juce::Array<te::AudioTrack*> importInto (Project&, const juce::File&, juce::String* error = nullptr);
    }
}
