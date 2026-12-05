#pragma once
#include <JuceHeader.h>

namespace imp
{
    /** Calls `onChange` (asynchronously, coalesced) whenever anything in a ValueTree changes. */
    class TreeWatcher : private juce::ValueTree::Listener, private juce::AsyncUpdater
    {
    public:
        TreeWatcher() = default;
        ~TreeWatcher() override { tree.removeListener (this); }

        void watch (juce::ValueTree t)
        {
            tree.removeListener (this);
            tree = t;
            tree.addListener (this);
        }

        std::function<void()> onChange;

    private:
        juce::ValueTree tree;

        void handleAsyncUpdate() override                                              { if (onChange) onChange(); }
        void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { triggerAsyncUpdate(); }
        void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override           { triggerAsyncUpdate(); }
        void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override    { triggerAsyncUpdate(); }
        void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override            { triggerAsyncUpdate(); }
    };
}
