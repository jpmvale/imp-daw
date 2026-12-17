#pragma once
#include "model/Project.h"

namespace imp
{
    /** The sound files a project uses, and gathering them next to the project file so it
        can be moved to another folder or computer ("Salvar com todos os sons"). */
    namespace ProjectFiles
    {
        /** A sound the project points to. */
        struct Reference
        {
            juce::File file;
            bool exists = false;
            bool inProject = false;     ///< already inside the project's folder
            bool generated = false;     ///< made by Imp on any computer (kits, instruments): never copied
        };

        /** Every file the project's clips, takes, samplers and granular synths use. */
        std::vector<Reference> findReferences (Project&);

        struct Report
        {
            int copied = 0;
            juce::StringArray missing;   ///< files that could not be found (names)
        };

        /** Copies every sound from outside the project's folder into its audio folder
            ("<name> - áudio"), points the project at the copies and saves. The project must
            have a file. */
        juce::Result collectAndSave (Project&, Report&);

        /** A project in a .zip (what the Imp LITE saves when it has recorded or imported sounds, or a
            project folder someone zipped): unpacks it into a new folder beside the zip and gives the
            .impdaw inside. Fails if the zip can't be read or has no project. */
        juce::Result unpackZip (const juce::File& zip, juce::File& projectFile);

        /** A sound that is no longer where the project said: the file with the same name in the
            project's audio folder, when it is there (a project moved with its sounds). */
        juce::File findMoved (te::Edit&, const juce::File& original);
    }
}
