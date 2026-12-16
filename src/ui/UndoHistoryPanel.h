#pragma once
#include <JuceHeader.h>
#include "model/Project.h"

namespace imp
{
    /** The list of every step that can be undone or redone: clicking a step goes back (or
        forward) to right after it. Steps ahead of the current one are greyed: they can still be
        redone until something new is done. */
    class UndoHistoryPanel : public juce::Component,
                             private juce::ListBoxModel,
                             private juce::Timer
    {
    public:
        explicit UndoHistoryPanel (Project&);

        void paint (juce::Graphics&) override;
        void resized() override;

        /** Rereads the steps now (the panel also does it a few times a second). */
        void refresh();
        juce::ListBox& getList()   { return list; }
        int getNumSteps() const    { return steps.size(); }
        int getCurrentRow() const  { return current + 1; }

    private:
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;
        juce::String getTooltipForRow (int row) override;
        void timerCallback() override   { refresh(); }

        Project& project;
        juce::Label title;
        juce::ListBox list { {}, this };
        juce::StringArray steps;
        int current = -1;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UndoHistoryPanel)
    };

    /** A window with the panel, kept open next to the main window. */
    class UndoHistoryWindow : public juce::DocumentWindow
    {
    public:
        explicit UndoHistoryWindow (Project&);
        void closeButtonPressed() override   { setVisible (false); }
        UndoHistoryPanel& getPanel()         { return *panel; }

    private:
        UndoHistoryPanel* panel = nullptr;
    };
}
