#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Keeps a third-party plugin that crashes from taking Imp down again and again.
        Just before a VST3/AU is created Imp notes its name in a file, and removes it a few
        seconds later. If the note is still there at the next start, that plugin crashed
        Imp while loading: it is switched off (blocked) until the user turns it back on.
        Safe mode opens a project with no third-party plugin loaded at all. */
    namespace PluginGuard
    {
        struct Entry { juce::String id, name; };

        /** Where the lists live (Imp's settings folder by default; tests use a temp folder). */
        void setFolder (const juce::File&);
        juce::File getFolder();

        /** Called by the engine before creating a plugin. False = leave it unloaded. */
        bool shouldLoad (const juce::String& id, const juce::String& name);

        /** Notes that a plugin is being created / is done. */
        void markLoading (const Entry&);
        void markLoaded (const juce::String& id);

        /** At start-up: the plugins that were loading when Imp last died. They are blocked and
            the note is cleared. */
        juce::Array<Entry> takeCrashedWhileLoading();

        juce::Array<Entry> getBlocked();
        bool isBlocked (const juce::String& id);
        void block (const Entry&);
        void unblock (const juce::String& id);

        /** No third-party plugin loads while on (recovering after a crash). */
        void setSafeMode (bool);
        bool isSafeMode();

        /** The plugins found blocked at this start, for telling the user once. */
        juce::Array<Entry>& crashedAtStartup();
    }
}
