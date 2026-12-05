#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Keyboard shortcuts the user can change (saved in the app's settings folder, not in projects). */
    class Shortcuts
    {
    public:
        struct Command
        {
            juce::String id, name, category;
            juce::KeyPress defaultKey;
        };

        /** settingsFile: where the user's choices are kept (empty = don't save). */
        explicit Shortcuts (juce::File settingsFile = getDefaultFile());

        static juce::File getDefaultFile();
        static const std::vector<Command>& getCommands();
        static const Command* findCommand (const juce::String& id);

        juce::KeyPress getKey (const juce::String& id) const;
        /** Gives id this key. If another command had it, that one loses it; its id is returned. */
        juce::String setKey (const juce::String& id, const juce::KeyPress&);
        void clearKey (const juce::String& id);
        void resetToDefaults();
        bool isDefault (const juce::String& id) const;

        /** The command a key press triggers, or empty. Letters match either case. */
        juce::String getCommandFor (const juce::KeyPress&) const;
        /** The command that already uses key (other than exceptId), or empty. */
        juce::String findConflict (const juce::KeyPress&, const juce::String& exceptId = {}) const;

        /** How a key is written in menus: "Ctrl+S" / "⌘S", "Espaço", "PgDn"... */
        static juce::String describe (const juce::KeyPress&);
        juce::String describe (const juce::String& id) const   { return describe (getKey (id)); }

        bool save() const;
        void load();

        std::function<void()> onChange;

    private:
        juce::File file;
        std::map<juce::String, juce::KeyPress> keys;   // only the ones the user changed (invalid = none)

        static bool sameKey (const juce::KeyPress&, const juce::KeyPress&);
    };
}
