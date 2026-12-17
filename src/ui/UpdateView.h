#pragma once
#include <JuceHeader.h>
#include "model/Updater.h"

namespace imp
{
    /** "Versão nova do Imp": what changed, and a button that downloads it, swaps the Imp and
        reopens it with the song. Ajuda > Procurar atualizações opens it, and so does the
        start-up check when there is a newer version (once a day at most). */
    class UpdateView : public juce::Component, private juce::Timer
    {
    public:
        explicit UpdateView (const juce::String& currentVersion);
        ~UpdateView() override;

        void showChecking();
        /** A newer version: notes and the update button. */
        void showRelease (const Updater::Release&);
        /** Nothing newer than this one. */
        void showUpToDate (const Updater::Release&);
        void showError (const juce::String&);

        bool isBusy() const   { return state == State::downloading; }
        void cancel();

        void paint (juce::Graphics&) override;
        void resized() override;

        /** The new Imp is in place: reopen (MainComponent asks to save first). */
        std::function<void (const juce::File& app)> onRestart;
        std::function<void()> onClose;

        /** What gets replaced (the UI test points it at a fake app). */
        juce::File appToReplace = Updater::installedApp();

        juce::Label title, info, status;
        juce::TextEditor notes;
        juce::ToggleButton checkOnStart;
        juce::TextButton updateButton, skipButton, laterButton, siteButton;

        enum class State { checking, available, upToDate, error, downloading, installed };
        State getState() const   { return state; }

    private:
        struct Job { std::atomic<bool> cancel { false }; std::atomic<float> progress { 0.0f }; };
        State state = State::checking;
        juce::String current;
        Updater::Release release;
        double progress = 0.0;
        juce::ProgressBar progressBar { progress };
        std::shared_ptr<Job> job;

        void setState (State);
        void startUpdate();
        void finished (juce::Result);
        void timerCallback() override;
    };

    class UpdateWindow : public juce::DocumentWindow
    {
    public:
        explicit UpdateWindow (const juce::String& currentVersion);
        void closeButtonPressed() override;
        UpdateView& getView()   { return *view; }

    private:
        UpdateView* view = nullptr;
    };

    /** Asks GitHub on a thread; `done` runs on the message thread unless this was deleted first. */
    class UpdateCheck
    {
    public:
        UpdateCheck (const juce::String& currentVersion, std::function<void (juce::Result, const Updater::Release&)> done);
        ~UpdateCheck();

    private:
        std::shared_ptr<std::atomic<bool>> alive;
    };
}
