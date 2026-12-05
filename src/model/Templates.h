#pragma once
#include <JuceHeader.h>

namespace imp
{
    class Project;

    /** Ways to start a new project. */
    namespace Templates
    {
        enum class Kind { example, beat, song, empty };

        struct Info { Kind kind; juce::String name, description; };
        const juce::Array<Info>& getAll();

        /** Replaces the project with a new one made from the template (unchanged, nothing to undo). */
        void create (Project&, Kind);
    }
}
