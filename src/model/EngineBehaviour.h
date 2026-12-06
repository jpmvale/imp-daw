#pragma once
#include <JuceHeader.h>

namespace imp
{
    namespace te = tracktion;

    /** Runs Tracktion's background jobs (rendering, etc.) on a worker thread while
        keeping the message loop alive, so it works both in the app and headless. */
    struct EngineBehaviour : public te::UIBehaviour
    {
        void runTaskWithProgressBar (te::ThreadPoolJobWithProgress& task) override
        {
            struct Runner : public juce::Thread
            {
                explicit Runner (te::ThreadPoolJobWithProgress& t) : juce::Thread (t.getJobName()), job (t) { startThread(); }
                ~Runner() override { job.signalJobShouldExit(); waitForThreadToExit (10000); }
                void run() override
                {
                    while (! threadShouldExit())
                        if (job.runJob() == juce::ThreadPoolJob::jobHasFinished)
                            break;
                }
                te::ThreadPoolJobWithProgress& job;
            };

            Runner runner (task);

            while (runner.isThreadRunning())
                if (! juce::MessageManager::getInstance()->runDispatchLoopUntil (10))
                    break;
        }

        void showWarningMessage (const juce::String& message) override
        {
            // Creating a group adds its volume plugin to a folder: that is how a group is made, not news
            if (message == TRANS ("Converted to submix track"))
                return;

            if (headless)
                std::cerr << "Aviso: " << message << std::endl;
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Imp", message);
        }

        bool headless = false;
    };

    /** Engine-wide limits: the master bus holds the limiter, meters and the mastering
        chain, more than Tracktion's default of 4 plugins. */
    struct ImpEngineSettings : public te::EngineBehaviour
    {
        te::EditLimits getEditLimits() override
        {
            te::EditLimits l;
            l.maxNumMasterPlugins = 16;
            l.maxPluginsOnTrack = 24;
            return l;
        }
    };
}
