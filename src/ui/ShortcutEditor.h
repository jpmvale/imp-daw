#pragma once
#include <JuceHeader.h>
#include "model/Shortcuts.h"
#include "model/Language.h"

namespace imp
{
    /** Lists every command with its key; click a key and press the new one. */
    class ShortcutEditor : public juce::Component
    {
    public:
        explicit ShortcutEditor (Shortcuts&);
        ~ShortcutEditor() override;
        void resized() override;
        void paint (juce::Graphics&) override;
        bool keyPressed (const juce::KeyPress&) override;

    private:
        struct Row;
        Shortcuts& shortcuts;
        juce::Viewport viewport;
        juce::Component list;
        juce::OwnedArray<Row> rows;
        juce::OwnedArray<juce::Label> headers;
        juce::TextButton resetButton { "Restaurar os atalhos padrão"_t };
        juce::Label note;
        juce::String listeningFor;

        void refresh();
        void startListening (const juce::String& id);
        void layoutList();
    };
}
