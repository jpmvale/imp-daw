#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Portuguese names for the Tracktion built-in plugins and their parameters (they go through TRANS()).
        Call once at start-up, before the engine creates any plugin. */
    void installTranslations();
}
