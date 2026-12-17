#pragma once
#include <JuceHeader.h>
#include "model/Templates.h"
#include "model/Language.h"

namespace imp
{
    /** Shown when the app opens (and for "Novo projeto"): start from a template, open a recent
        project, a few tips, and whether to show it next time. Covers the window until closed. */
    class WelcomeScreen : public juce::Component
    {
    public:
        WelcomeScreen (const juce::StringArray& recentFiles, bool showOnStartup);
        ~WelcomeScreen() override;

        std::function<void (Templates::Kind, int variant)> onTemplate;
        std::function<void (const juce::File&)> onOpenRecent;
        std::function<void()> onOpen, onClose, onLearn;
        std::function<void (bool)> onShowOnStartupChanged;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        struct Card;
        juce::OwnedArray<Card> cards;
        juce::OwnedArray<juce::TextButton> recentButtons;
        juce::StringArray recent;
        juce::Image icon;
        juce::String tip;
        juce::TextButton openButton { "Abrir projeto..."_t }, closeButton { "Fechar"_t }, learnButton { "Aprender o básico"_t };
        juce::ToggleButton showToggle { "Mostrar ao abrir o Imp"_t };
        juce::Rectangle<int> panel() const;
    };
}
