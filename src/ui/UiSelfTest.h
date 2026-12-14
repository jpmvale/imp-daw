#pragma once
#include "ui/MainComponent.h"

namespace imp
{
    /** Drives the real window like a person would: opens every tab, selects clips with the
        lasso, copies, pastes, drags a group, edits notes, bounces, switches to the Session View,
        and saves a picture of each screen. Runs when IMP_UI_SELFTEST=<folder> is set (CI does it
        on every OS) and quits with 0 when everything checked out, 1 otherwise. */
    class UiSelfTest : private juce::Timer
    {
    public:
        UiSelfTest (MainComponent&, const juce::File& outputFolder);
        ~UiSelfTest() override;

        static bool isRequested();
        static juce::File getRequestedFolder();

    private:
        MainComponent& main;
        juce::File folder;
        std::vector<std::pair<juce::String, std::function<void()>>> steps;
        size_t next = 0;
        int checks = 0, failures = 0;
        bool running = false;
        int waitTicks = 0;
        std::function<bool()> waitUntil;
        void waitBeforeNextStep (std::function<bool()> condition, int maxTicks);
        juce::String log;
        juce::Time started;

        void timerCallback() override;
        void check (bool, const juce::String&);
        void snapshot (const juce::String& name);
        void finish();
        void build();

        // Mouse and keys as the user makes them
        juce::MouseEvent mouse (juce::Component&, juce::Point<float> pos, juce::Point<float> downPos,
                                juce::ModifierKeys, bool dragged) const;
        void drag (juce::Component&, juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys = {});
        int countClips() const;
        juce::Array<te::Clip*> allClips() const;
    };
}
