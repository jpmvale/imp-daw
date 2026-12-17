#pragma once
#include <JuceHeader.h>
#include "model/Assistant.h"

namespace imp
{
    /** The conversation, as bubbles (the user's on the right, Claude's on the left, the
        changes it made as small lines in between). */
    class AssistantTranscript : public juce::Component
    {
    public:
        void setEntries (const std::vector<Assistant::Entry>&, int width);
        void paint (juce::Graphics&) override;

    private:
        struct Laid
        {
            Assistant::Entry::Type type;
            juce::TextLayout text;
            juce::Rectangle<float> bubble;
        };
        std::vector<Laid> laid;
    };

    /** Chat with the production assistant: the API key (with what it costs and what is
        sent), the conversation, examples to start from and the message box. */
    class AssistantView : public juce::Component,
                          private juce::Timer
    {
    public:
        explicit AssistantView (Assistant&);
        ~AssistantView() override;

        void resized() override;
        void paint (juce::Graphics&) override;
        void update();
        void showKeyPanel (bool);
        bool isShowingKeyPanel() const          { return keyPanelShown; }

        // For the interface test
        juce::TextEditor input, keyBox;
        juce::TextButton sendButton, retryButton, newButton, keyButton, saveKeyButton, forgetKeyButton;
        juce::OwnedArray<juce::TextButton> examples;
        AssistantTranscript& getTranscript()    { return transcript; }
        void sendInput();

    private:
        Assistant& assistant;
        juce::Label title, keyInfo, status;
        juce::HyperlinkButton keyLink;
        juce::Viewport viewport;
        AssistantTranscript transcript;
        bool keyPanelShown = false;
        int dots = 0;

        void timerCallback() override;
        void layoutTranscript();
    };

    class AssistantWindow : public juce::DocumentWindow
    {
    public:
        explicit AssistantWindow (Assistant&);
        void closeButtonPressed() override   { setVisible (false); }
        AssistantView& getView()             { return *view; }

    private:
        AssistantView* view = nullptr;
    };
}
