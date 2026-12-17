#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** A guided tour inside the app: each step points at a part of the screen and says what
        to do there. The step moves on by itself when its condition becomes true (the track was
        created, the tab opened...), or with "Próximo" when it only explains something. */
    struct Tutorial
    {
        struct Step
        {
            juce::String text;                           ///< with **bold** marks
            std::function<juce::Component*()> target;    ///< what to point at (may be null)
            std::function<bool()> done;                  ///< null: the user clicks Next
        };
        juce::String id, title, description;
        std::vector<Step> steps;
    };

    /** Finds a showing component by its component ID (set with setComponentID). */
    juce::Component* findComponentById (juce::Component& root, const juce::String& id);

    /** Covers the window, lets clicks through to the app, darkens everything but the
        step's target and shows the step's text in a bubble next to it. */
    class TutorialOverlay : public juce::Component,
                            private juce::Timer
    {
    public:
        explicit TutorialOverlay (Tutorial);
        ~TutorialOverlay() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        std::function<void()> onClose;

        void next();
        void close();
        int getStep() const                { return step; }
        int getNumSteps() const            { return (int) tutorial.steps.size(); }
        const Tutorial& getTutorial() const { return tutorial; }
        juce::Rectangle<int> getTargetArea() const   { return targetArea; }
        juce::String getStepText() const;

        /** The bubble with the text and its buttons. */
        struct Bubble : public juce::Component
        {
            Bubble();
            void paint (juce::Graphics&) override;
            void resized() override;
            int getHeightFor (int width) const;
            juce::TextLayout layout;
            juce::String text, counter;
            juce::TextButton nextButton, closeButton;
        };
        Bubble bubble;

    private:
        Tutorial tutorial;
        int step = 0;
        juce::Rectangle<int> targetArea;
        juce::Component::SafePointer<juce::Component> target;
        bool finished = false;

        void showStep();
        void placeBubble();
        void timerCallback() override;
    };
}
